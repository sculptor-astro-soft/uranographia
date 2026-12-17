#include "starlib.h"
#include "../core/sas_compat.h"
#include "json.h"
#include "i18n.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct { char file[64]; double lo, hi; long long stars, bytes; char sha[72]; } PackInfo;

typedef struct {
    GtkWidget *dlg, *view, *bar, *msg, *get, *del, *cancel;
    GtkListStore *store;
    Sky *sky;
    void (*changed)(void);
    PackInfo packs[32]; int npacks;
    /* downloads in progress: indexes into packs */
    int queue[32], nqueue, current;
    GPid pid; guint watch, timer;
    char part[1024];
    int busy;
} Lib;

enum { LC_BAND, LC_STARS, LC_SIZE, LC_STATE, LC_INDEX, LC_N };

static int installed(Lib *L, const PackInfo *p) {
    char path[1024]; snprintf(path, sizeof path, "%s/%s", L->sky->packdir, p->file);
    return access(path, R_OK) == 0;
}

static const char *fetcher(void) {
    static char prog[16];
    char *c = g_find_program_in_path("curl");
    if (c) { g_free(c); snprintf(prog, sizeof prog, "curl"); return prog; }
    c = g_find_program_in_path("wget");
    if (c) { g_free(c); snprintf(prog, sizeof prog, "wget"); return prog; }
    return NULL;
}

/* argv for downloading url into path */
static char **fetch_argv(const char *url, const char *path) {
    const char *f = fetcher();
    if (!f) return NULL;
    if (!strcmp(f, "curl")) {
        const char *a[] = { "curl", "-fsL", "--retry", "2", "--connect-timeout", "20", "-o", path, url, NULL };
        return g_strdupv((char **)a);
    }
    const char *a[] = { "wget", "-q", "-T", "20", "-O", path, url, NULL };
    return g_strdupv((char **)a);
}


/* Starts a download without waiting. On Windows without a console window (g_spawn opens one for curl). */
static gboolean spawn_quiet(char **argv, GPid *pid) {
#ifdef _WIN32
    void *proc = NULL; int errfd = -1;
    if (sas_spawn_hidden(argv, &proc, &errfd) != 0) return FALSE;
    if (errfd >= 0) close(errfd);
    *pid = proc;
    return TRUE;
#else
    return g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL |
                         G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, pid, NULL);
#endif
}

/* The list of packs: from the release when online, otherwise the copy kept from the last time. */
static void read_manifest(Lib *L) {
    char path[1024], tmp[1100];
    snprintf(path, sizeof path, "%s/manifest.json", L->sky->packdir);
    snprintf(tmp, sizeof tmp, "%s.dl", path);
    g_mkdir_with_parents(L->sky->packdir, 0755);
    char **argv = fetch_argv(STARLIB_RELEASE "manifest.json", tmp);
    if (argv) {
        int status = -1;
#ifdef _WIN32
        int ran = (status = sas_run(argv)) >= 0;   /* without a console window */
#else
        int ran = g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                               NULL, NULL, NULL, NULL, &status, NULL);
#endif
        if (ran && status == 0) rename(tmp, path);
        else unlink(tmp);
        g_strfreev(argv);
    }
    L->npacks = 0;
    JVal *o = json_load(path);
    JVal *a = json_get(o, "packs");
    for (int i = 0; i < json_len(a) && L->npacks < 32; i++) {
        JVal *p = json_at(a, i);
        PackInfo *q = &L->packs[L->npacks];
        snprintf(q->file, sizeof q->file, "%s", json_str(json_get(p, "file"), ""));
        if (!q->file[0] || strchr(q->file, '/')) continue;
        q->lo = json_num(json_get(p, "mag_min"), 0); q->hi = json_num(json_get(p, "mag_max"), 0);
        q->stars = (long long)json_num(json_get(p, "stars"), 0); q->bytes = (long long)json_num(json_get(p, "bytes"), 0);
        snprintf(q->sha, sizeof q->sha, "%s", json_str(json_get(p, "sha256"), ""));
        L->npacks++;
    }
    json_free(o);
    for (int i = 0; i < L->npacks; i++) for (int j = i + 1; j < L->npacks; j++)
        if (L->packs[j].lo < L->packs[i].lo) { PackInfo t = L->packs[i]; L->packs[i] = L->packs[j]; L->packs[j] = t; }
}

static void fill(Lib *L) {
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(L->view));
    GtkTreeModel *m; GtkTreeIter it; int keep = -1;
    if (gtk_tree_selection_get_selected(sel, &m, &it)) gtk_tree_model_get(m, &it, LC_INDEX, &keep, -1);
    gtk_list_store_clear(L->store);
    for (int i = 0; i < L->npacks; i++) {
        PackInfo *p = &L->packs[i];
        char band[48], stars[32], size[32], state[48];
        snprintf(band, sizeof band, "V %.1f – %.1f", p->lo, p->hi);
        snprintf(stars, sizeof stars, _("%.1f millones"), p->stars / 1e6);
        snprintf(size, sizeof size, "%.0f MB", p->bytes / 1e6);
        int queued = 0;
        for (int k = 0; k < L->nqueue; k++) if (L->queue[k] == i) queued = 1;
        snprintf(state, sizeof state, "%s", installed(L, p) ? "instalado" : (L->busy && L->current == i ? _("bajando…") : (queued ? _("en espera") : "—")));
        GtkTreeIter r;
        gtk_list_store_append(L->store, &r);
        gtk_list_store_set(L->store, &r, LC_BAND, band, LC_STARS, stars, LC_SIZE, size, LC_STATE, state, LC_INDEX, i, -1);
        if (i == keep) gtk_tree_selection_select_iter(sel, &r);
    }
    char msg[512];
    snprintf(msg, sizeof msg, _("Estrellas instaladas hasta magnitud %.1f.  Carpeta: %s"), sky_reach(L->sky), L->sky->packdir);
    if (!L->npacks) snprintf(msg, sizeof msg, _("No pude leer la lista de paquetes (sin conexión, o falta curl/wget). Carpeta: %s"), L->sky->packdir);
    if (!L->busy) gtk_label_set_text(GTK_LABEL(L->msg), msg);
    gtk_widget_set_sensitive(L->cancel, L->busy);
}

static void next_download(Lib *L);

/* ---------- checksum in a thread ---------- */

typedef struct { Lib *L; char path[1024]; char want[72]; int ok; } Sum;

static gboolean sum_done(gpointer d) {
    Sum *s = d; Lib *L = s->L;
    PackInfo *p = &L->packs[L->current];
    if (s->ok) {
        char final[1024]; snprintf(final, sizeof final, "%s/%s", L->sky->packdir, p->file);
        rename(L->part, final);
        sky_load_packs(L->sky);
        if (L->changed) L->changed();
    } else {
        unlink(L->part);
        char m[256]; snprintf(m, sizeof m, _("%s llegó dañado (no coincide la suma SHA-256); se descartó."), p->file);
        gtk_label_set_text(GTK_LABEL(L->msg), m);
        L->nqueue = 0;
    }
    g_free(s);
    L->busy = 0;
    next_download(L);
    return FALSE;
}

static gpointer sum_thread(gpointer d) {
    Sum *s = d;
    GChecksum *c = g_checksum_new(G_CHECKSUM_SHA256);
    FILE *f = fopen(s->path, "rb");
    if (f) {
        unsigned char buf[1 << 16]; size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) g_checksum_update(c, buf, (gssize)n);
        fclose(f);
        s->ok = !s->want[0] || !g_ascii_strcasecmp(g_checksum_get_string(c), s->want);
    }
    g_checksum_free(c);
    g_idle_add(sum_done, s);
    return NULL;
}

/* ---------- downloads ---------- */

static gboolean on_tick(gpointer d) {
    Lib *L = d;
    if (!L->busy) return FALSE;
    struct stat st; long long got = stat(L->part, &st) == 0 ? (long long)st.st_size : 0;
    PackInfo *p = &L->packs[L->current];
    double f = p->bytes > 0 ? (double)got / p->bytes : 0;
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(L->bar), f > 1 ? 1 : f);
    char t[160]; snprintf(t, sizeof t, _("%s: %.0f de %.0f MB"), p->file, got / 1e6, p->bytes / 1e6);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(L->bar), t);
    return TRUE;
}

static void on_fetch_exit(GPid pid, gint status, gpointer d) {
    Lib *L = d;
    g_spawn_close_pid(pid);
    L->pid = 0; L->watch = 0;
    if (L->timer) { g_source_remove(L->timer); L->timer = 0; }
    if (!L->busy) return;   /* cancelled */
    if (status != 0) {
        unlink(L->part);
        char m[256]; snprintf(m, sizeof m, _("No pude bajar %s (¿sin conexión?)."), L->packs[L->current].file);
        gtk_label_set_text(GTK_LABEL(L->msg), m);
        L->busy = 0; L->nqueue = 0;
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(L->bar), 0);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(L->bar), "");
        fill(L);
        return;
    }
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(L->bar), _("Verificando la suma SHA-256…"));
    Sum *s = g_new0(Sum, 1);
    s->L = L;
    snprintf(s->path, sizeof s->path, "%s", L->part);
    snprintf(s->want, sizeof s->want, "%s", L->packs[L->current].sha);
    g_thread_unref(g_thread_new("sha256", sum_thread, s));
}

static void next_download(Lib *L) {
    fill(L);
    if (L->busy) return;
    while (L->nqueue && installed(L, &L->packs[L->queue[0]])) {
        memmove(L->queue, L->queue + 1, sizeof(int) * (size_t)(--L->nqueue));
    }
    if (!L->nqueue) {
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(L->bar), 0);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(L->bar), "");
        fill(L);
        return;
    }
    L->current = L->queue[0];
    memmove(L->queue, L->queue + 1, sizeof(int) * (size_t)(--L->nqueue));
    PackInfo *p = &L->packs[L->current];
    snprintf(L->part, sizeof L->part, "%s/%s.part", L->sky->packdir, p->file);
    char url[512]; snprintf(url, sizeof url, "%s%s", STARLIB_RELEASE, p->file);
    char **argv = fetch_argv(url, L->part);
    if (!argv) { gtk_label_set_text(GTK_LABEL(L->msg), _("Hace falta curl o wget para bajar los paquetes.")); L->nqueue = 0; return; }
    if (!spawn_quiet(argv, &L->pid)) {
        gtk_label_set_text(GTK_LABEL(L->msg), _("No pude empezar la descarga."));
        g_strfreev(argv);
        L->nqueue = 0;
        return;
    }
    g_strfreev(argv);
    L->busy = 1;
    L->watch = g_child_watch_add(L->pid, on_fetch_exit, L);
    L->timer = g_timeout_add(300, on_tick, L);
    char m[256]; snprintf(m, sizeof m, _("Bajando %s (%.0f MB)…"), p->file, p->bytes / 1e6);
    gtk_label_set_text(GTK_LABEL(L->msg), m);
    fill(L);
}

static int selected(Lib *L) {
    GtkTreeModel *m; GtkTreeIter it; int i = -1;
    if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(L->view)), &m, &it))
        gtk_tree_model_get(m, &it, LC_INDEX, &i, -1);
    return i;
}

/* Downloads the chosen band and every brighter one still missing, so there are no gaps. */
static void on_get(GtkButton *b, Lib *L) {
    (void)b;
    int i = selected(L);
    if (i < 0) return;
    for (int k = 0; k <= i; k++) {
        if (installed(L, &L->packs[k])) continue;
        int dup = 0;
        for (int q = 0; q < L->nqueue; q++) if (L->queue[q] == k) dup = 1;
        if (L->busy && L->current == k) dup = 1;
        if (!dup && L->nqueue < 32) L->queue[L->nqueue++] = k;
    }
    next_download(L);
}

/* Removes the chosen band and every fainter one (they would leave a gap). */
static void on_del(GtkButton *b, Lib *L) {
    (void)b;
    int i = selected(L);
    if (i < 0 || L->busy) return;
    for (int k = i; k < L->npacks; k++) {
        char path[1024]; snprintf(path, sizeof path, "%s/%s", L->sky->packdir, L->packs[k].file);
        unlink(path);
    }
    sky_load_packs(L->sky);
    if (L->changed) L->changed();
    fill(L);
}

static void on_cancel(GtkButton *b, Lib *L) {
    (void)b;
    if (!L->busy) return;
    L->busy = 0; L->nqueue = 0;
#ifdef _WIN32
    if (L->pid) sas_terminate(L->pid);
#else
    if (L->pid) kill(L->pid, SIGTERM);
#endif
    unlink(L->part);
    gtk_label_set_text(GTK_LABEL(L->msg), _("Descarga cancelada."));
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(L->bar), 0);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(L->bar), "");
    fill(L);
}

void starlib_dialog(GtkWindow *win, Sky *sky, void (*changed)(void)) {
    Lib *L = g_new0(Lib, 1);
    L->sky = sky; L->changed = changed;
    L->dlg = gtk_dialog_new_with_buttons(_("Repositorio de estrellas"), win, GTK_DIALOG_MODAL, _("_Cerrar"), GTK_RESPONSE_CLOSE, NULL);
    gtk_window_set_default_size(GTK_WINDOW(L->dlg), 560, 380);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(L->dlg));
    GtkWidget *v = gtk_vbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(v), 8);
    gtk_box_pack_start(GTK_BOX(box), v, TRUE, TRUE, 0);
    GtkWidget *intro = gtk_label_new(_("Estrellas más débiles, de Gaia DR3, en paquetes por banda de magnitud (los mismos de "
                                     "Uranographia para Android). Las incluidas llegan a magnitud 11. Bajar una banda baja también "
                                     "las más brillantes que falten; borrar una borra también las más débiles."));
    gtk_label_set_line_wrap(GTK_LABEL(intro), TRUE);
    gtk_misc_set_alignment(GTK_MISC(intro), 0, 0);
    gtk_widget_set_size_request(intro, 520, -1);
    gtk_box_pack_start(GTK_BOX(v), intro, FALSE, FALSE, 0);
    L->store = gtk_list_store_new(LC_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
    L->view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(L->store));
    gtk_tree_view_set_rules_hint(GTK_TREE_VIEW(L->view), TRUE);
    const char *t[] = { _("Banda"), _("Estrellas"), _("Tamaño"), _("Estado") };
    for (int i = 0; i < 4; i++) {
        GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(t[i], gtk_cell_renderer_text_new(), "text", i, NULL);
        gtk_tree_view_column_set_expand(c, i == 0);
        gtk_tree_view_append_column(GTK_TREE_VIEW(L->view), c);
    }
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sw), L->view);
    gtk_box_pack_start(GTK_BOX(v), sw, TRUE, TRUE, 0);
    GtkWidget *hb = gtk_hbox_new(FALSE, 6);
    L->get = gtk_button_new_with_mnemonic(_("_Bajar hasta esta banda"));
    L->del = gtk_button_new_with_mnemonic(_("_Borrar desde esta banda"));
    L->cancel = gtk_button_new_with_mnemonic(_("Cancelar _descarga"));
    gtk_box_pack_start(GTK_BOX(hb), L->get, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), L->del, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(hb), L->cancel, FALSE, FALSE, 0);
    g_signal_connect(L->get, "clicked", G_CALLBACK(on_get), L);
    g_signal_connect(L->del, "clicked", G_CALLBACK(on_del), L);
    g_signal_connect(L->cancel, "clicked", G_CALLBACK(on_cancel), L);
    gtk_box_pack_start(GTK_BOX(v), hb, FALSE, FALSE, 0);
    L->bar = gtk_progress_bar_new();
    gtk_box_pack_start(GTK_BOX(v), L->bar, FALSE, FALSE, 0);
    L->msg = gtk_label_new(_("Consultando la lista de paquetes…"));
    gtk_label_set_line_wrap(GTK_LABEL(L->msg), TRUE);
    gtk_misc_set_alignment(GTK_MISC(L->msg), 0, 0.5);
    gtk_box_pack_start(GTK_BOX(v), L->msg, FALSE, FALSE, 0);
    gtk_widget_show_all(L->dlg);
    while (gtk_events_pending()) gtk_main_iteration();
    GdkCursor *wait = gdk_cursor_new(GDK_WATCH);
    gdk_window_set_cursor(gtk_widget_get_window(L->dlg), wait);
    while (gtk_events_pending()) gtk_main_iteration();
    read_manifest(L);
    gdk_window_set_cursor(gtk_widget_get_window(L->dlg), NULL);
    gdk_cursor_unref(wait);
    fill(L);
    for (;;) {
        gtk_dialog_run(GTK_DIALOG(L->dlg));
        if (!L->busy) break;
        GtkWidget *q = gtk_message_dialog_new(GTK_WINDOW(L->dlg), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                                              _("Hay una descarga en curso. ¿Cancelarla y cerrar?"));
        gtk_dialog_add_buttons(GTK_DIALOG(q), _("_Seguir bajando"), GTK_RESPONSE_CANCEL, _("Cancelar y _cerrar"), GTK_RESPONSE_OK, NULL);
        int r = gtk_dialog_run(GTK_DIALOG(q));
        gtk_widget_destroy(q);
        if (r == GTK_RESPONSE_OK) { on_cancel(NULL, L); break; }
    }
    if (L->watch) g_source_remove(L->watch);
    if (L->timer) g_source_remove(L->timer);
    gtk_widget_destroy(L->dlg);
    g_free(L);
}
