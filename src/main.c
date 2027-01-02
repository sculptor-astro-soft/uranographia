/*
 * Uranographia — classic star charts for the Unix desktop (GTK2 + Cairo).
 * Sculptor Astro Soft. GPL v3 or later.
 *
 * Two modes in the same window:
 * - Mapas: maps are generated for a region (recipes kept as cards) and viewed like a sheet of paper on the table:
 *   zoom, pan and rotation stay within the sheet.
 * - SkyView: the whole sky, free, in the gnomonic projection of a CCD; work fields with oculars, CCD frames, lines
 *   and texts, and DSS images behind the stars.
 */
#include <gtk/gtk.h>
#include <cairo-pdf.h>
#include <gdk/gdkkeysyms.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "about.h"
#include "sculptor_icons.h"
#include "newmap.h"
#include "pdf.h"
#include "render.h"
#include "search.h"
#include "sheet.h"
#include "skyimg.h"
#include "vizier.h"
#include "splash.h"
#include "../core/sas_compat.h"
#include "app_icon.h"
#include "splash_img.h"
#include "starlib.h"
#include "i18n.h"

#define APP_NAME "Uranographia"
#define APP_VERSION "0.2"
#define ZOOM_MAX 40.0
#define THUMB_W 46

#ifndef DATADIR
#define DATADIR "/usr/local/share/uranographia"
#endif

typedef struct {
    Sky sky;
    Style styles[NSTYLES]; int nstyles;
    MapList maps;
    long long cur;              /* the map on the table, 0 = none */
    int night, theme, page;     /* page: index in PAGE_SIZES for the PDF */
    int last_desk;              /* version to go back to when Field is turned off */
    char observer[64];
    /* the view of the sheet: never saved in the map */
    double zoom, offx, offy;

    GtkWidget *win, *area, *status, *entry, *cards_view, *objects_view, *info_view, *toolbar, *menubar;
    GtkWidget *size_scale, *size_lab, *density_scale, *density_lab, *mag_scale, *mag_lab, *dial, *dial_lab, *group_combo;
    int orient;                 /* the orientation button: 0 north up, 1 south up */
    int no_splash;              /* do not show the presentation window */
    GtkWidget *sliders;
    GtkWidget *cards_frame, *info_frame, *objects_frame;
    int full;                   /* full screen: only the chart, with floating controls */
    int group;                  /* how the map list is grouped: 0 date, 1 style, 2 version, 3 magnitude, 4 field, 5 constellation */
    int mode;                   /* 0 Mapas (the atlas on the table), 1 SkyView (the free sky, as a CCD sees it) */
    MapRecipe sv;               /* the field on the screen in SkyView: ra, dec, fov (width), rot, style, layers, notes */
    MapList fields; char fields_path[600], sv_path[600];
    long long cur_field;        /* the work field open in SkyView (its notes are shared with sv), 0 = none */
    GtkWidget *notebook, *sv_entry, *sv_fov, *fields_view;
    GtkListStore *fields_store;
    Proj drag_proj;             /* SkyView: the view when the drag started */
    guint sv_timer;             /* SkyView: object list and saving, a moment after the view stops moving */
    int survey;                 /* SkyView: the survey of the next picture (index in skyimg) */
    int img_variant;            /* how the pictures are drawn now (normal, night, print) */
    /* SkyView: what is shown (stars, objects, labels, notes, pictures) and the panel that replaces the object list */
    int sv_show[5];
    GtkWidget *sv_panel, *objlist_frame, *sv_checks[8];
    GtkTreeStore *cat_store;
    GtkTreeViewColumn *cat_icon_col;
    guint cat_timer;
    struct { double x, y, w, h; const char *action; } fb[12]; int nfb;   /* floating buttons */
    int drawing; double line[2 * 64]; int nline;   /* a line annotation being drawn, point by point */
    NoteType draw_type;                            /* NOTE_LINE (a path) or NOTE_SEGMENT (two points) */
    /* the last CCD field, and the sensor and focal length it was worked out from */
    double ccd_w, ccd_h, ccd_pa, ccd_px_w, ccd_px_h, ccd_um, ccd_focal;
    double mouse_x, mouse_y;
    GtkTreeStore *cards;
    GtkListStore *objects;
    GtkUIManager *ui;
    GtkActionGroup *actions;
    GHashTable *thumbs;         /* map id → GdkPixbuf */
    int updating;

    cairo_surface_t *img; int img_w, img_h;
    Proj proj; double mlim, mm;
    DrawnList drawn;
    guint idle;

    int dragging, rotating; double px0, py0, ox0, oy0, rot0;
    int has_sel; double sel_ra, sel_dec;

    char **rc_default;
    char datadir[512], confdir[512], maps_path[600];
} App;

static App A;

static void queue_render(void);
static void fill_cards(void);
static void fill_objects(void);
static void sync_actions(void);
static void open_map(long long id);
static void update_depth_bar(void);
static void draw_floating(cairo_t *cr, int w);
static int is_locked(void);
static double cur_rot(void);
static void end_line(int keep);
static void note_key(int what);

/* ---------- helpers ---------- */

static MapRecipe *cur_map(void) {
    if (A.mode == 1) return &A.sv;
    return A.cur ? maps_get(&A.maps, A.cur) : NULL;
}

/* A point of the sky that is on the chart: on the sheet in Mapas, on the screen in SkyView. */
static int in_view(const MapRecipe *r, double ra, double dec) {
    if (A.mode == 1) {
        double x, y;
        return proj_xy(&A.proj, ra, dec, &x, &y) > 0.05 && x >= 0 && y >= 0 && x <= A.img_w && y <= A.img_h;
    }
    return map_contains_sheet(r, ra, dec);
}

/* SkyView, further down */
static void sv_moved(void);
static void sv_refine_image(void);
static void sv_image_at(double ra, double dec);
static void sv_image_key(void);
static void sv_menu_items(GtkWidget *m, double ra, double dec);
static void sv_new_field(void);
static void save_field(int as_new);
static void fov_text(double fov, char *o, size_t n);
static void sv_checks_sync(void);
static void side_for_mode(void);
static void show_cat_info(int k, int row);
static void sv_export(int pdf);

static const Style *style_by_id(const char *id) {
    for (int i = 0; i < A.nstyles; i++) if (!strcmp(A.styles[i].id, id)) return &A.styles[i];
    return &A.styles[0];
}
static int style_index(const char *id) {
    for (int i = 0; i < A.nstyles; i++) if (!strcmp(A.styles[i].id, id)) return i;
    return 0;
}

static void fmt_ra(double ra, char *o, size_t n) {
    double h = ra / 15; int hh = (int)h; double m = (h - hh) * 60; int mm = (int)m; double s = (m - mm) * 60;
    if (s >= 59.95) { s = 0; mm++; }
    if (mm >= 60) { mm = 0; hh = (hh + 1) % 24; }
    snprintf(o, n, "%02dh %02dm %04.1fs", hh, mm, s);
}
static void fmt_dec(double dec, char *o, size_t n) {
    double a = fabs(dec); int d = (int)a; double m = (a - d) * 60; int mm = (int)m; double s = (m - mm) * 60;
    if (s >= 59.5) { s = 0; mm++; }
    if (mm >= 60) { mm = 0; d++; }
    snprintf(o, n, "%s%02d° %02d′ %02.0f″", dec < 0 ? "−" : "+", d, mm, s);
}

static void mkdirs(const char *path) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
    mkdir(tmp, 0755);
}

/* SkyView: the field on the screen (one recipe of its own), and the open work field, whose notes it shares. */
static void save_sv(void) {
    char *dir = g_path_get_dirname(A.sv_path); mkdirs(dir); g_free(dir);
    MapList one = { &A.sv, 1, 1 };
    maps_save(&one, A.sv_path);
    MapRecipe *f = A.cur_field ? maps_get(&A.fields, A.cur_field) : NULL;
    if (f) { f->notes = A.sv.notes; f->images = A.sv.images; maps_save(&A.fields, A.fields_path); }
}

static void save_maps(void) {
    if (A.mode == 1) { save_sv(); return; }
    char *dir = g_path_get_dirname(A.maps_path); mkdirs(dir); g_free(dir);
    if (maps_save(&A.maps, A.maps_path) < 0) {
        GtkWidget *m = gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE,
                                              _("No pude guardar los mapas en %s"), A.maps_path);
        gtk_dialog_run(GTK_DIALOG(m)); gtk_widget_destroy(m);
    }
}

static void say(const char *msg) {
    gtk_statusbar_pop(GTK_STATUSBAR(A.status), 2);
    gtk_statusbar_push(GTK_STATUSBAR(A.status), 2, msg);
}

/* ---------- themes ---------- */

static void apply_theme(void) {
    sculptor_toolbar_apply(A.toolbar, A.night);
#ifdef _WIN32
    /* The MS-Windows theme draws entries, lists, buttons and the toolbar with Windows itself and ignores the
     * colours of the rc files: night vision came out half white. With them on, the plain Raleigh theme, which
     * takes them; the Windows look again when they are off. */
    g_object_set(gtk_settings_get_default(), "gtk-theme-name", A.night || A.theme == 1 ? "Raleigh" : "MS-Windows", NULL);
#endif
    int n = 0;
    while (A.rc_default && A.rc_default[n]) n++;
    char **files = g_new0(char *, n + 3);
    int k = 0;
    for (int i = 0; i < n; i++) files[k++] = g_strdup(A.rc_default[i]);
    if (A.theme == 1) files[k++] = g_build_filename(A.datadir, "themes", "classic.gtkrc", NULL);
    if (A.night) files[k++] = g_build_filename(A.datadir, "themes", "night.gtkrc", NULL);
    gtk_rc_set_default_files(files);
    gtk_rc_reparse_all_for_settings(gtk_settings_get_default(), TRUE);
    gtk_rc_reset_styles(gtk_settings_get_default());
    g_strfreev(files);
}

/* ---------- settings ---------- */

static void load_settings(void) {
    char path[1024]; snprintf(path, sizeof path, "%s/desktop.ini", A.confdir);
    GKeyFile *k = g_key_file_new();
    if (g_key_file_load_from_file(k, path, 0, NULL)) {
        GError *e = NULL;
        int v = g_key_file_get_integer(k, "app", "theme", &e); if (!e) A.theme = v; else g_clear_error(&e);
        v = g_key_file_get_integer(k, "app", "orient", &e); if (!e) A.orient = v != 0; else g_clear_error(&e);
        v = g_key_file_get_integer(k, "app", "splash", &e); if (!e) A.no_splash = v == 0; else g_clear_error(&e);
        v = g_key_file_get_integer(k, "app", "group", &e); if (!e && v >= 0 && v < 6) A.group = v; else g_clear_error(&e);
        v = g_key_file_get_integer(k, "app", "page", &e); if (!e && v >= 0 && v < NPAGE_SIZES) A.page = v; else g_clear_error(&e);
        v = g_key_file_get_integer(k, "app", "mode", &e); if (!e) A.mode = v == 1; else g_clear_error(&e);
        v = g_key_file_get_integer(k, "skyview", "survey", &e); if (!e && v >= 0 && v < SKYIMG_NSURVEYS) A.survey = v; else g_clear_error(&e);
        for (int i = 0; i < 5; i++) {
            char key[16]; snprintf(key, sizeof key, "show%d", i);
            v = g_key_file_get_integer(k, "skyview", key, &e); if (!e) A.sv_show[i] = v != 0; else g_clear_error(&e);
        }
        for (int i = 0; i < vizier_count(); i++) {
            v = g_key_file_get_integer(k, "catalogs", vizier_def(i)->id, &e); if (!e) vizier_data(i)->on = v != 0; else g_clear_error(&e);
        }
        double *cv[] = { &A.ccd_w, &A.ccd_h, &A.ccd_pa, &A.ccd_px_w, &A.ccd_px_h, &A.ccd_um, &A.ccd_focal };
        const char *cn[] = { "width", "height", "pa", "px_w", "px_h", "pixel_um", "focal_mm" };
        for (int i = 0; i < 7; i++) { double x = g_key_file_get_double(k, "ccd", cn[i], &e); if (!e) *cv[i] = x; else g_clear_error(&e); }
        char *f = g_key_file_get_string(k, "app", "field", NULL);
        if (f) { A.cur_field = g_ascii_strtoll(f, NULL, 10); g_free(f); }
        char *s = g_key_file_get_string(k, "app", "last_map", NULL);
        if (s) { A.cur = g_ascii_strtoll(s, NULL, 10); g_free(s); }
        s = g_key_file_get_string(k, "app", "observer", NULL);
        if (s) { snprintf(A.observer, sizeof A.observer, "%s", s); g_free(s); }
    }
    g_key_file_free(k);
}

static void save_settings(void) {
    mkdirs(A.confdir);
    GKeyFile *k = g_key_file_new();
    g_key_file_set_integer(k, "app", "theme", A.theme);
    g_key_file_set_integer(k, "app", "page", A.page);
    g_key_file_set_integer(k, "app", "group", A.group);
    g_key_file_set_integer(k, "app", "orient", A.orient);
    g_key_file_set_integer(k, "app", "splash", !A.no_splash);
    char id[32]; snprintf(id, sizeof id, "%lld", A.cur);
    g_key_file_set_string(k, "app", "last_map", id);
    g_key_file_set_integer(k, "app", "mode", A.mode);
    g_key_file_set_integer(k, "skyview", "survey", A.survey);
    for (int i = 0; i < 5; i++) { char key[16]; snprintf(key, sizeof key, "show%d", i); g_key_file_set_integer(k, "skyview", key, A.sv_show[i]); }
    for (int i = 0; i < vizier_count(); i++) g_key_file_set_integer(k, "catalogs", vizier_def(i)->id, vizier_data(i)->on);
    {
        double cv[] = { A.ccd_w, A.ccd_h, A.ccd_pa, A.ccd_px_w, A.ccd_px_h, A.ccd_um, A.ccd_focal };
        const char *cn[] = { "width", "height", "pa", "px_w", "px_h", "pixel_um", "focal_mm" };
        for (int i = 0; i < 7; i++) g_key_file_set_double(k, "ccd", cn[i], cv[i]);
    }
    snprintf(id, sizeof id, "%lld", A.cur_field);
    g_key_file_set_string(k, "app", "field", id);
    g_key_file_set_string(k, "app", "observer", A.observer);
    char path[1024]; snprintf(path, sizeof path, "%s/desktop.ini", A.confdir);
    gsize len; char *data = g_key_file_to_data(k, &len, NULL);
    g_file_set_contents(path, data, (gssize)len, NULL);
    g_free(data); g_key_file_free(k);
}

/* ---------- the chart on the table ---------- */

static double fit_scale(const MapRecipe *r, int w, int h) {
    const Style *st = style_by_id(r->style);
    double m = st ? sheet_margin(r, st, A.mm) : 0;   /* room for the numbers outside the frame */
    return fmin(fmax(w * 0.47 - m, 10) / map_outer_w(r), fmax(h * 0.47 - m, 10) / map_outer_h(r));
}

static void make_proj(const MapRecipe *r, Proj *p, int w, int h) {
    if (A.mode == 1) {   /* SkyView: the window is the field, fov across its width, as on a CCD */
        proj_init(p, r->ra, r->dec, proj_scale_for(1, r->fov, w), w / 2.0, h / 2.0, r->rot, r->mirror, 0);
        p->gnomonic = 1;
        return;
    }
    proj_init(p, r->ra, r->dec, fit_scale(r, w, h) * A.zoom, w / 2.0 + A.offx, h / 2.0 + A.offy, r->rot, r->mirror, 0);
}

/* Faintest stars at the present zoom: fewer when the whole sheet is seen, all of them up close (as on Android). */
static double shown_mag(const MapRecipe *r, const Style *st, const Proj *p) {
    double mm_per_deg = p->scale * D2R / A.mm;
    double local = sky_local_density(&A.sky, r->ra, r->dec, fmax(5.0, fmin(r->fov, 60)));
    double m = mag_for_density(st->density * (r->density > 0 ? r->density : 1), mm_per_deg, local);
    double top = fmin(r->mlim, sky_reach(&A.sky));
    return fmax(fmin(m, top), fmin(top, 5.0));
}

static void table_color(cairo_t *cr, int version) {
    if (A.night) cairo_set_source_rgb(cr, 0.03, 0, 0);
    else if (version == 1) cairo_set_source_rgb(cr, 0.16, 0.16, 0.17);
    else cairo_set_source_rgb(cr, 0.50, 0.50, 0.51);
}

static int collect_subs(long long id, MapRecipe *out, int max) {
    int n = 0;
    for (int i = 0; i < A.maps.n && n < max; i++) if (A.maps.items[i].parent_id == id) out[n++] = A.maps.items[i];
    return n;
}

static void update_status(double mx, double my, int has_mouse);
static void sv_backdrop_opts(ChartOpts *o);
static void cat_status(void);

static void render_now(void) {
    GtkAllocation al; gtk_widget_get_allocation(A.area, &al);
    int w = al.width, h = al.height;
    if (w < 8 || h < 8) return;
    if (!A.img || A.img_w != w || A.img_h != h) {
        if (A.img) cairo_surface_destroy(A.img);
        A.img = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
        A.img_w = w; A.img_h = h;
    }
    cairo_t *cr = cairo_create(A.img);
    MapRecipe *r = cur_map();
    drawn_clear(&A.drawn);
    if (!r) {
        table_color(cr, 0); cairo_paint(cr);
        PangoLayout *ly = pango_cairo_create_layout(cr);
        PangoFontDescription *fd = pango_font_description_from_string("Sans 11");
        pango_layout_set_font_description(ly, fd);
        pango_layout_set_alignment(ly, PANGO_ALIGN_CENTER);
        pango_layout_set_text(ly, _("Todavía no hay mapas.\n\nArchivo → Nuevo mapa (Ctrl+N)\no escribí un objeto en «Nuevo mapa» y Enter."), -1);
        int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
        cairo_set_source_rgb(cr, A.night ? 0.6 : 0.95, A.night ? 0 : 0.95, A.night ? 0 : 0.95);
        cairo_move_to(cr, (w - tw) / 2.0, (h - th) / 2.0);
        pango_cairo_show_layout(cr, ly);
        pango_font_description_free(fd); g_object_unref(ly);
        cairo_destroy(cr);
        update_status(0, 0, 0);
        return;
    }
    const Style *st = style_by_id(r->style);
    int ver = recipe_version(r);
    Palette nb; const Palette *pal = sheet_palette(st, ver, A.night, &nb);
    make_proj(r, &A.proj, w, h);
    A.mlim = shown_mag(r, st, &A.proj);
    ChartOpts o; sheet_opts(r, st, &o);
    o.adaptive_size = 1;
    o.dso_per_cm2 = st->density * (r->density > 0 ? r->density : 1) / st->dso_ratio;
    if (A.mode == 1) {
        /* SkyView: the sky fills the window; the coordinates are written at its edges */
        o.edge_labels = r->edge_labels;   /* along the edges of the window */
        o.stars = A.sv_show[0]; o.dso = A.sv_show[1]; o.labels = A.sv_show[2];
        if (A.sv_show[4]) sv_backdrop_opts(&o);
        render_chart(cr, w, h, &A.proj, &A.sky, st, pal, &o, A.mm, A.mlim, &A.drawn);
        vizier_draw(cr, &A.proj, w, h, A.mm, A.sv_show[2], A.night, A.mlim);
        cat_status();   /* how many of each are on the screen */
        if (A.sv_show[3] && r->notes && r->notes->n) draw_notes(cr, r, &A.proj, pal, A.mm);
    } else {
        table_color(cr, ver); cairo_paint(cr);
        MapRecipe subs[64]; int ns = collect_subs(r->id, subs, 64);
        Col frame = { 0.1, 0.1, 0.1, 1 };
        if (A.night) { frame.r = 0.5; frame.g = 0; frame.b = 0; }
        draw_sheet(cr, w, h, r, &A.proj, &A.sky, st, pal, &o, A.mm, A.mlim, frame, subs, ns, &A.drawn);
    }

    if (A.has_sel && in_view(r, A.sel_ra, A.sel_dec)) {
        double x, y;
        if (proj_xy(&A.proj, A.sel_ra, A.sel_dec, &x, &y) > 0) {
            cairo_set_source_rgb(cr, A.night ? 0.85 : 0.85, A.night ? 0 : 0.1, A.night ? 0 : 0.1);
            cairo_set_line_width(cr, 1.5);
            cairo_new_path(cr);
            cairo_arc(cr, x, y, 3.2 * A.mm, 0, 2 * M_PI); cairo_stroke(cr);
            for (int k = 0; k < 4; k++) {
                double a = k * M_PI / 2;
                cairo_move_to(cr, x + 3.2 * A.mm * cos(a), y + 3.2 * A.mm * sin(a));
                cairo_line_to(cr, x + 5 * A.mm * cos(a), y + 5 * A.mm * sin(a));
            }
            cairo_stroke(cr);
        }
    }
    /* orientation rose, lower right: N and E where the view is centred, inked like the sheet with a halo, so it reads
       over the table and over the sheet in every version */
    {
        double cx = w - 10 * A.mm, cy = h - 10 * A.mm, L = 6 * A.mm, vra, vdec;
        proj_inv(&A.proj, w / 2.0, h / 2.0, &vra, &vdec);
        double na = proj_north_angle(&A.proj, vra, vdec);
        double ea = na - proj_east_sign(&A.proj, vra, vdec) * M_PI / 2;
        Col ink = pal->text, halo = pal->bg;
        PangoLayout *ly = pango_cairo_create_layout(cr);
        PangoFontDescription *fd = pango_font_description_from_string("Sans Bold 8");
        pango_layout_set_font_description(ly, fd);
        const char *lt[2] = { "N", "E" }; double an[2] = { na, ea }; double ln[2] = { L, L * 0.7 };
        for (int pass = 0; pass < 2; pass++) {
            Col c = pass == 0 ? halo : ink;
            cairo_set_source_rgb(cr, c.r, c.g, c.b);
            cairo_set_line_width(cr, pass == 0 ? 4.0 : 1.4);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND); cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
            for (int k = 0; k < 2; k++) {
                cairo_new_path(cr);
                cairo_move_to(cr, cx, cy); cairo_line_to(cr, cx + ln[k] * cos(an[k]), cy + ln[k] * sin(an[k])); cairo_stroke(cr);
                pango_layout_set_text(ly, lt[k], -1);
                int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
                cairo_move_to(cr, cx + (ln[k] + 2 * A.mm) * cos(an[k]) - tw / 2.0, cy + (ln[k] + 2 * A.mm) * sin(an[k]) - th / 2.0);
                pango_cairo_layout_path(cr, ly);
                if (pass == 0) { cairo_set_line_width(cr, 3.0); cairo_stroke(cr); } else cairo_fill(cr);
            }
        }
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
        pango_font_description_free(fd); g_object_unref(ly);
    }
    if (A.full) draw_floating(cr, w);
    cairo_destroy(cr);
    update_status(0, 0, 0);
}

static gboolean idle_render(gpointer d) {
    (void)d;
    A.idle = 0;
    render_now();
    gtk_widget_queue_draw(A.area);
    return FALSE;
}

static void queue_render(void) {
    if (!A.idle) A.idle = g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, idle_render, NULL, NULL);
}

static gboolean on_expose(GtkWidget *w, GdkEventExpose *ev, gpointer d) {
    (void)d;
    GtkAllocation al; gtk_widget_get_allocation(w, &al);
    if (!A.img || A.img_w != al.width || A.img_h != al.height) render_now();
    if (!A.img) return TRUE;
    cairo_t *cr = gdk_cairo_create(gtk_widget_get_window(w));
    gdk_cairo_region(cr, ev->region); cairo_clip(cr);
    cairo_set_source_surface(cr, A.img, 0, 0);
    cairo_paint(cr);
    if (A.drawing && A.nline) {
        cairo_set_source_rgb(cr, 0.85, 0.15, 0.1);
        cairo_set_line_width(cr, 1.5);
        double dsh[2] = { 6, 4 }; cairo_set_dash(cr, dsh, 2, 0);
        for (int k = 0; k < A.nline; k++) {
            double x, y; proj_xy(&A.proj, A.line[2 * k], A.line[2 * k + 1], &x, &y);
            if (k == 0) cairo_move_to(cr, x, y); else cairo_line_to(cr, x, y);
        }
        cairo_line_to(cr, A.mouse_x, A.mouse_y);
        cairo_stroke(cr);
    }
    cairo_destroy(cr);
    return TRUE;
}

/* ---------- status bar ---------- */

static void update_status(double mx, double my, int has_mouse) {
    char buf[512], ra[32], de[32];
    MapRecipe *r = cur_map();
    size_t l = 0;
    if (!r) { gtk_statusbar_pop(GTK_STATUSBAR(A.status), 1); gtk_statusbar_push(GTK_STATUSBAR(A.status), 1, _(" Sin mapa")); return; }
    const Style *st = style_by_id(r->style);
    static const char *VER[] = { "Desk", "Field", "Color" };
    if (A.mode == 1) {
        if (has_mouse) {
            double a, d; proj_inv(&A.proj, mx, my, &a, &d);
            fmt_ra(a, ra, sizeof ra); fmt_dec(d, de, sizeof de);
            l += (size_t)snprintf(buf + l, sizeof buf - l, _(" AR %s  Dec %s  %s  │"), ra, de, sky_constellation_at(&A.sky, a, d));
        }
        char fw[32], fh[32]; fov_text(r->fov, fw, sizeof fw);
        fov_text(A.img_w > 0 ? 2 * atan(A.img_h / 2.0 / A.proj.scale) / D2R : r->fov, fh, sizeof fh);
        l += (size_t)snprintf(buf + l, sizeof buf - l, _("  SkyView%s%s  │  %s %s  │  %s × %s  │  mag %.1f"),
                              A.cur_field ? " · " : "", A.cur_field ? r->name : "", st->sigla,
                              A.night ? _("Noche") : VER[recipe_version(r)], fw, fh, A.mlim);
        if (fabs(r->rot) > 0.01) l += (size_t)snprintf(buf + l, sizeof buf - l, "  │  rot %.0f°", r->rot);
        if (r->mirror) l += (size_t)snprintf(buf + l, sizeof buf - l, "  │  ESPEJADO");
        if (r->locked) snprintf(buf + l, sizeof buf - l, "  │  BLOQUEADO (L)");
        gtk_statusbar_pop(GTK_STATUSBAR(A.status), 1);
        gtk_statusbar_push(GTK_STATUSBAR(A.status), 1, buf);
        return;
    }
    if (has_mouse) {
        double a, d; proj_inv(&A.proj, mx, my, &a, &d);
        if (in_view(r, a, d)) {
            fmt_ra(a, ra, sizeof ra); fmt_dec(d, de, sizeof de);
            l += (size_t)snprintf(buf + l, sizeof buf - l, _(" AR %s  Dec %s  %s  │"), ra, de, sky_constellation_at(&A.sky, a, d));
        }
    }
    l += (size_t)snprintf(buf + l, sizeof buf - l, _("  %s  │  %s %s  │  %.1f° × %.1f°  │  mag "), r->name, st->sigla,
                          A.night ? _("Noche") : VER[recipe_version(r)], r->fov, map_fov_h(r));
    if (A.mlim < r->mlim - 0.05) l += (size_t)snprintf(buf + l, sizeof buf - l, "%.1f/", A.mlim);
    l += (size_t)snprintf(buf + l, sizeof buf - l, "%.1f", r->mlim);
    if (A.zoom > 1.01) l += (size_t)snprintf(buf + l, sizeof buf - l, "  │  ×%.1f", A.zoom);
    if (fabs(r->rot) > 0.01) l += (size_t)snprintf(buf + l, sizeof buf - l, "  │  rot %.0f°", r->rot);
    if (r->mirror) l += (size_t)snprintf(buf + l, sizeof buf - l, "  │  ESPEJADO");
    if (r->locked) snprintf(buf + l, sizeof buf - l, "  │  BLOQUEADO (L)");
    gtk_statusbar_pop(GTK_STATUSBAR(A.status), 1);
    gtk_statusbar_push(GTK_STATUSBAR(A.status), 1, buf);
}

/* ---------- cards ---------- */

enum { CC_THUMB, CC_TEXT, CC_ID, CC_N };

static GdkPixbuf *to_pixbuf(cairo_surface_t *s) {
    int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s);
    GdkPixbuf *pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, w, h);
    cairo_surface_flush(s);
    unsigned char *src = cairo_image_surface_get_data(s), *dst = gdk_pixbuf_get_pixels(pb);
    int ss = cairo_image_surface_get_stride(s), ds = gdk_pixbuf_get_rowstride(pb);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        unsigned v = *(unsigned *)(src + y * ss + 4 * x), a = v >> 24;
        unsigned char *o = dst + y * ds + 4 * x;
        o[0] = a ? (unsigned char)(((v >> 16) & 255) * 255 / a) : 0;
        o[1] = a ? (unsigned char)(((v >> 8) & 255) * 255 / a) : 0;
        o[2] = a ? (unsigned char)((v & 255) * 255 / a) : 0;
        o[3] = (unsigned char)a;
    }
    return pb;
}

static GdkPixbuf *thumb_for(const MapRecipe *r) {
    char key[64]; snprintf(key, sizeof key, "%s/%d/%d", r->style, recipe_version(r), A.night);
    GdkPixbuf *pb = g_hash_table_lookup(A.thumbs, key);
    if (pb) return pb;
    cairo_surface_t *s = style_thumbnail(style_by_id(r->style), recipe_version(r), A.night, THUMB_W);
    pb = to_pixbuf(s);
    cairo_surface_destroy(s);
    g_hash_table_insert(A.thumbs, g_strdup(key), pb);
    return pb;
}

/* Three short lines: name; field, magnitude, submaps and annotations; date, constellation and observer in grey. */
static void card_text(const MapRecipe *r, char *o, size_t n) {
    GDateTime *dt = g_date_time_new_from_unix_local(r->created / 1000);
    char *date = dt ? g_date_time_format(dt, "%d/%m/%Y") : g_strdup("");
    if (dt) g_date_time_unref(dt);
    GString *l2 = g_string_new(NULL), *l3 = g_string_new(NULL);
    g_string_append_printf(l2, _("%.0f°×%.0f° · mag %.1f"), r->fov, map_fov_h(r), r->mlim);
    int ns = maps_count_subs(&A.maps, r->id);
    if (ns) g_string_append_printf(l2, " · ❐ %d", ns);
    if (r->notes && r->notes->n) g_string_append_printf(l2, " · ✎ %d", r->notes->n);
    if (r->locked) g_string_append(l2, " · 🔒");
    g_string_append(l3, date);
    if (r->con[0]) g_string_append_printf(l3, " · %s", sky_con_name(&A.sky, r->con));
    if (r->observer[0]) g_string_append_printf(l3, " · %s", r->observer);
    char *name = g_markup_escape_text(r->name, -1), *a = g_markup_escape_text(l2->str, -1), *b = g_markup_escape_text(l3->str, -1);
    snprintf(o, n, "<b>%s</b>\n<small>%s</small>\n<small><span foreground=\"#777777\">%s</span></small>", name, a, b);
    g_free(name); g_free(a); g_free(b); g_free(date);
    g_string_free(l2, TRUE); g_string_free(l3, TRUE);
}

/* The group a map falls in, for the chosen grouping; sort key first (so groups come in a sensible order). */
static void group_of(const MapRecipe *r, char *key, size_t kn, char *label, size_t ln) {
    static const char *VER[] = { "Desk", "Field", "Color" };
    switch (A.group) {
    case 1: {
        const Style *st = style_by_id(r->style);
        snprintf(key, kn, "%d", style_index(r->style));
        style_label(st, label, ln);
        break;
    }
    case 2: snprintf(key, kn, "%d", recipe_version(r)); snprintf(label, ln, "%s", VER[recipe_version(r)]); break;
    case 3: {
        static const double lim[] = { 7, 9, 11, 13 };
        int k = 0; while (k < 4 && r->mlim > lim[k] + 1e-9) k++;
        static const char *L[] = { N_("Hasta mag 7"), "Mag 7 a 9", "Mag 9 a 11", "Mag 11 a 13", N_("Más débil que mag 13") };
        snprintf(key, kn, "%d", k); snprintf(label, ln, "%s", _(L[k]));
        break;
    }
    case 4: {
        static const double lim[] = { 3, 10, 30 };
        int k = 0; while (k < 3 && r->fov >= lim[k]) k++;
        static const char *L[] = { N_("Campo menor de 3°"), N_("Campo de 3° a 10°"), N_("Campo de 10° a 30°"), N_("Campo de 30° o más") };
        snprintf(key, kn, "%d", 3 - k); snprintf(label, ln, "%s", _(L[k]));
        break;
    }
    case 5: {
        const char *n = r->con[0] ? sky_con_name(&A.sky, r->con) : "—";
        snprintf(key, kn, "%s", n); snprintf(label, ln, "%s", n);
        break;
    }
    default: {
        GDateTime *dt = g_date_time_new_from_unix_local(r->created / 1000);
        static const char *DAY[] = { "", N_("lunes"), N_("martes"), N_("miércoles"), N_("jueves"), N_("viernes"), N_("sábado"), N_("domingo") };
        static const char *MON[] = { "", N_("enero"), N_("febrero"), N_("marzo"), N_("abril"), N_("mayo"), N_("junio"), N_("julio"), N_("agosto"),
                                     N_("septiembre"), N_("octubre"), N_("noviembre"), N_("diciembre") };
        int y = g_date_time_get_year(dt), mo = g_date_time_get_month(dt), da = g_date_time_get_day_of_month(dt);
        /* newest day first */
        snprintf(key, kn, "%08d", 99999999 - (y * 10000 + mo * 100 + da));
        snprintf(label, ln, _("%s %d de %s de %d"), _(DAY[g_date_time_get_day_of_week(dt)]), da, _(MON[mo]), y);
        g_date_time_unref(dt);
    }
    }
}


typedef struct { MapRecipe *r; char key[96], label[128]; } Row;
static int cmp_rows(const void *a, const void *b) {
    const Row *x = a, *y = b;
    int c = strcmp(x->key, y->key);
    if (c) return c;
    return x->r->created < y->r->created ? 1 : (x->r->created > y->r->created ? -1 : 0);
}

static void fill_cards(void) {
    A.updating++;
    gtk_tree_store_clear(A.cards);
    int n = A.maps.n;
    Row *v = malloc(sizeof(Row) * (size_t)(n > 0 ? n : 1)); int nv = 0;
    for (int i = 0; i < n; i++) {
        MapRecipe *r = &A.maps.items[i];
        if (r->parent_id && maps_get(&A.maps, r->parent_id)) continue;
        v[nv].r = r; group_of(r, v[nv].key, sizeof v[nv].key, v[nv].label, sizeof v[nv].label); nv++;
    }
    qsort(v, (size_t)nv, sizeof(Row), cmp_rows);
    MapRecipe **subs = malloc(sizeof(MapRecipe *) * (size_t)(n > 0 ? n : 1));
    GtkTreeIter sel_it, grp; int have_sel = 0;
    const char *last = NULL;
    for (int i = 0; i < nv; i++) {
        if (!last || strcmp(last, v[i].key)) {
            char m[300]; char *e = g_markup_escape_text(v[i].label, -1);
            snprintf(m, sizeof m, "<b>%s</b>", e); g_free(e);
            gtk_tree_store_append(A.cards, &grp, NULL);
            gtk_tree_store_set(A.cards, &grp, CC_THUMB, NULL, CC_TEXT, m, CC_ID, (gint64)0, -1);
            last = v[i].key;
        }
        GtkTreeIter it; char text[1024];
        card_text(v[i].r, text, sizeof text);
        gtk_tree_store_append(A.cards, &it, &grp);
        gtk_tree_store_set(A.cards, &it, CC_THUMB, thumb_for(v[i].r), CC_TEXT, text, CC_ID, v[i].r->id, -1);
        if (v[i].r->id == A.cur) { sel_it = it; have_sel = 1; }
        int ns = 0;
        for (int k = 0; k < n; k++) if (A.maps.items[k].parent_id == v[i].r->id) subs[ns++] = &A.maps.items[k];
        for (int a = 0; a < ns; a++) for (int b = a + 1; b < ns; b++) if (subs[b]->created < subs[a]->created) { MapRecipe *t = subs[a]; subs[a] = subs[b]; subs[b] = t; }
        for (int k = 0; k < ns; k++) {
            GtkTreeIter ch;
            card_text(subs[k], text, sizeof text);
            gtk_tree_store_append(A.cards, &ch, &it);
            gtk_tree_store_set(A.cards, &ch, CC_THUMB, thumb_for(subs[k]), CC_TEXT, text, CC_ID, subs[k]->id, -1);
            if (subs[k]->id == A.cur) { sel_it = ch; have_sel = 1; }
        }
    }
    free(v); free(subs);
    /* groups open, submaps folded under their map (❐ on the card) except the branch being viewed */
    GtkTreeIter g;
    for (int ok = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(A.cards), &g); ok; ok = gtk_tree_model_iter_next(GTK_TREE_MODEL(A.cards), &g)) {
        GtkTreePath *p = gtk_tree_model_get_path(GTK_TREE_MODEL(A.cards), &g);
        gtk_tree_view_expand_row(GTK_TREE_VIEW(A.cards_view), p, FALSE);
        gtk_tree_path_free(p);
    }
    if (have_sel) {
        GtkTreePath *p = gtk_tree_model_get_path(GTK_TREE_MODEL(A.cards), &sel_it);
        gtk_tree_view_expand_to_path(GTK_TREE_VIEW(A.cards_view), p);
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(A.cards_view)), p);
        gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(A.cards_view), p, NULL, FALSE, 0, 0);
        gtk_tree_path_free(p);
    }
    A.updating--;
}

/* Group rows cannot be selected. */
static gboolean card_selectable(GtkTreeSelection *sel, GtkTreeModel *m, GtkTreePath *p, gboolean cur, gpointer d) {
    (void)sel; (void)cur; (void)d;
    GtkTreeIter it; gint64 id = 0;
    if (gtk_tree_model_get_iter(m, &it, p)) gtk_tree_model_get(m, &it, CC_ID, &id, -1);
    return id != 0;
}

static void on_group(GtkComboBox *c, gpointer d) {
    (void)d;
    if (A.updating) return;
    A.group = gtk_combo_box_get_active(c);
    fill_cards();
    save_settings();
}

static void on_card_selected(GtkTreeSelection *sel, gpointer d) {
    (void)d;
    GtkTreeModel *m; GtkTreeIter it; gint64 id;
    if (A.updating || !gtk_tree_selection_get_selected(sel, &m, &it)) return;
    gtk_tree_model_get(m, &it, CC_ID, &id, -1);
    if (id && id != A.cur) open_map(id);
}

/* The map changed: save it, redraw its card and the chart. */
static void map_changed(void) {
    save_maps();
    fill_cards();
    fill_objects();
    sync_actions();
    queue_render();
}

/* ---------- objects and information ---------- */

enum { OC_NAME, OC_TYPE, OC_MAG, OC_RA, OC_DEC, OC_N };

static void mag_cell(GtkTreeViewColumn *c, GtkCellRenderer *r, GtkTreeModel *m, GtkTreeIter *it, gpointer d) {
    (void)c; (void)d;
    double v; char buf[16] = "";
    gtk_tree_model_get(m, it, OC_MAG, &v, -1);
    if (fabs(v) < 0.05) v = 0;
    if (v < 90) snprintf(buf, sizeof buf, "%.1f", v);
    g_object_set(r, "text", buf, "xalign", 1.0, NULL);
}

static void fill_objects(void) {
    gtk_list_store_clear(A.objects);
    MapRecipe *r = cur_map();
    if (!r) return;
    MapRecipe view;
    if (A.mode == 1) {   /* SkyView: what is on the screen, down to the magnitude shown */
        if (A.img_w <= 0) return;
        view = *r; view.notes = NULL; view.aspect = ASPECT_SQUARE; view.ratio = 0; view.overlap = 0; view.rot = 0;
        double ra0, de0; proj_inv(&A.proj, 0, 0, &ra0, &de0);
        view.fov = fmin(2.1 * ang_sep(r->ra, r->dec, ra0, de0), 170); view.mlim = A.mlim;
        r = &view;
    }
    MapObject *o; int n = map_objects(r, &A.sky, &o);
    int shown = 0;
    for (int i = 0; i < n; i++) {
        Target t; const char *type = "";
        double mag = o[i].mag;
        if (o[i].kind == 0) { star_target(&A.sky, &A.sky.stars[o[i].index], &t); type = _("Estr."); }
        else if (o[i].kind == 1) { dso_target(&A.sky.dso[o[i].index], &t); type = dso_type_short(A.sky.dso[o[i].index].type); }
        else {
            const Variable *v = &A.sky.vars[o[i].index];
            memset(&t, 0, sizeof t);
            snprintf(t.label, sizeof t.label, "%s %s", v->name, sky_constellation_at(&A.sky, v->ra, v->dec));
            t.ra = v->ra; t.dec = v->dec; type = _("Var.");
        }
        if (A.mode == 1) {
            if (!in_view(r, t.ra, t.dec)) continue;
            if (++shown > 2500) break;   /* a long list helps nobody; the faintest are on the screen */
        }
        GtkTreeIter it;
        gtk_list_store_append(A.objects, &it);
        gtk_list_store_set(A.objects, &it, OC_NAME, t.label, OC_TYPE, type, OC_MAG, mag, OC_RA, t.ra, OC_DEC, t.dec, -1);
    }
    free(o);
}

static void info_set(const char *markup) { gtk_label_set_markup(GTK_LABEL(A.info_view), markup); }

/* "Key value" pairs side by side on one line of the information panel. */
static void kv(GString *g, const char *k, const char *v) {
    char *ke = g_markup_escape_text(k, -1), *ve = g_markup_escape_text(v, -1);
    g_string_append_printf(g, "%s<span foreground=\"#777777\">%s</span> %s", g->len ? "     " : "", ke, ve);
    g_free(ke); g_free(ve);
}

static const char *INFO_HELP =
    N_("<span foreground=\"#777777\">Clic en una estrella o un objeto para ver su información.     "
    "Arrastrar mueve · rueda acerca · Mayús+arrastrar rota · doble clic abre un submapa · botón derecho: submapas y anotaciones\n"
    "M espejo · F Field · L candado · V noche · P pantalla completa · t/T tamaño · e/E densidad · r/R rotar · "
    "A X O W anotar · F1 todas las teclas</span>");

typedef struct { double ra, dec, tol, best, m, bra, bdec; } FaintHit;
static void faint_hit(double ra, double dec, double m, void *ud) {
    FaintHit *h = ud;
    double d = ang_sep(ra, dec, h->ra, h->dec);
    if (d < h->tol && d < h->best) { h->best = d; h->m = m; h->bra = ra; h->bdec = dec; }
}

static void show_info_point(double ra_click, double dec_click, double x, double y) {
    /* the nearest thing to the click, measured to the edge of each disc or symbol: a faint star right under the
       pointer wins over a bright one whose disc is merely close */
    double tol = 2.0 * A.mm; int bi = -1; double be = 1e9;
    for (int i = 0; i < A.drawn.n; i++) {
        Drawn *d = &A.drawn.items[i];
        double dd = hypot(d->x - x, d->y - y), edge;
        if (d->kind == 1) edge = dd <= d->r ? 0.6 * tol * dd / fmax(d->r, 1) : dd - d->r;   /* inside a symbol: still close */
        else edge = fmax(dd - d->r, 0);
        if (edge < tol && edge < be) { be = edge; bi = i; }
    }
    FaintHit h = { ra_click, dec_click, (tol + 1.0 * A.mm) / A.proj.scale / D2R, 1e9, 0, 0, 0 };
    if (A.sky.has_deep) starfile_each(&A.sky.deep, ra_click, dec_click, h.tol, A.mlim, faint_hit, &h);
    for (int i = 0; i < A.sky.npacks; i++) starfile_each(&A.sky.packs[i], ra_click, dec_click, h.tol, A.mlim, faint_hit, &h);
    if (h.best < 1e8) {
        double edge = fmax(h.best * D2R * A.proj.scale - 0.4 * A.mm, 0);
        if (edge < be) bi = -1;   /* the faint star is nearer */
    }
    GString *head = g_string_new(NULL), *data = g_string_new(NULL), *where = g_string_new(NULL);
    char a[64], b[64], c[160], title[160] = "", sub[200] = "";
    if (bi >= 0) {
        Drawn *d = &A.drawn.items[bi];
        if (d->kind == 0) {
            const Star *s = &A.sky.stars[d->index];
            Target t; star_target(&A.sky, s, &t);
            snprintf(title, sizeof title, "%s", t.label);
            if (strcmp(t.label, "Estrella")) snprintf(sub, sizeof sub, _("Estrella"));
            char g[16];
            if (s->bayer[0] && bayer_greek(s->bayer, g, sizeof g)) { snprintf(c, sizeof c, "%s %s", g, s->con); kv(data, "Bayer", c); }
            if (s->flam[0]) { snprintf(c, sizeof c, "%s %s", s->flam, s->con); kv(data, "Flamsteed", c); }
            snprintf(c, sizeof c, "%.2f", s->mag); kv(data, "Mag. V", c);
            A.sel_ra = s->ra; A.sel_dec = s->dec;
        } else if (d->kind == 1) {
            const Dso *o = &A.sky.dso[d->index];
            Target t; dso_target(o, &t);
            snprintf(title, sizeof title, "%s", t.label);
            snprintf(sub, sizeof sub, "%s%s%s", dso_type_name(o->type), o->common[0] && strcmp(o->common, t.label) ? " · " : "",
                     o->common[0] && strcmp(o->common, t.label) ? o->common : "");
            snprintf(c, sizeof c, "%s %s", o->cat, o->num); kv(data, _("Catálogo"), c);
            if (o->messier[0]) { snprintf(c, sizeof c, "M %d", atoi(o->messier)); kv(data, "Messier", c); }
            if (o->caldwell[0]) { snprintf(c, sizeof c, "C %d", atoi(o->caldwell)); kv(data, "Caldwell", c); }
            if (!isnan(o->mag)) { snprintf(c, sizeof c, "%.1f", o->mag); kv(data, _("Mag."), c); }
            if (!isnan(o->maj)) {
                if (!isnan(o->min)) snprintf(c, sizeof c, "%.1f′ × %.1f′", o->maj, o->min); else snprintf(c, sizeof c, "%.1f′", o->maj);
                kv(data, _("Tamaño"), c);
            }
            if (!isnan(o->pa)) { snprintf(c, sizeof c, "%.0f°", o->pa); kv(data, _("Áng. pos."), c); }
            A.sel_ra = o->ra; A.sel_dec = o->dec;
        } else {
            const Variable *v = &A.sky.vars[d->index];
            snprintf(title, sizeof title, "%s %s", v->name, sky_constellation_at(&A.sky, v->ra, v->dec));
            snprintf(sub, sizeof sub, _("Estrella variable"));
            snprintf(c, sizeof c, "%.2f – %.2f", v->vmax, v->vmin); kv(data, _("Rango V"), c);
            A.sel_ra = v->ra; A.sel_dec = v->dec;
        }
    } else {
        if (h.best < 1e8) {
            snprintf(title, sizeof title, _("Estrella de magnitud %.1f"), h.m);
            snprintf(sub, sizeof sub, "%s", h.m <= 11.0 ? "AT-HYG v3.2" : _("Gaia DR3 (paquete)"));
            snprintf(c, sizeof c, "%.2f", h.m); kv(data, "Mag. V", c);
            A.sel_ra = h.bra; A.sel_dec = h.bdec;
        } else {
            snprintf(title, sizeof title, _("Punto del cielo"));
            A.sel_ra = ra_click; A.sel_dec = dec_click;
        }
    }
    fmt_ra(A.sel_ra, a, sizeof a); fmt_dec(A.sel_dec, b, sizeof b);
    kv(where, "AR", a);
    kv(where, "Dec", b);
    const char *con = sky_constellation_at(&A.sky, A.sel_ra, A.sel_dec);
    if (con[0]) {
        const char *es = con_name_es(con);
        snprintf(c, sizeof c, "%s%s%s", sky_con_name(&A.sky, con), es ? " · " : "", es ? es : "");
        kv(where, _("Constelación"), c);
    }
    MapRecipe *r = cur_map();
    if (r) { snprintf(c, sizeof c, "%.2f°", ang_sep(A.sel_ra, A.sel_dec, r->ra, r->dec)); kv(where, _("Al centro"), c); }
    char *te = g_markup_escape_text(title, -1), *se = g_markup_escape_text(sub, -1);
    g_string_append_printf(head, "<big><b>%s</b></big>%s<span foreground=\"#777777\">%s</span>", te, sub[0] ? "   " : "", se);
    if (data->len) g_string_append_printf(head, "\n%s", data->str);
    g_string_append_printf(head, "\n%s", where->str);
    g_free(te); g_free(se);
    A.has_sel = 1;
    info_set(head->str);
    g_string_free(head, TRUE); g_string_free(data, TRUE); g_string_free(where, TRUE);
    queue_render();
}

static void on_object_activated(GtkTreeView *tv, GtkTreePath *path, GtkTreeViewColumn *col, gpointer d) {
    (void)col; (void)d;
    GtkTreeIter it; double ra, dec;
    GtkTreeModel *m = gtk_tree_view_get_model(tv);
    if (!gtk_tree_model_get_iter(m, &it, path)) return;
    gtk_tree_model_get(m, &it, OC_RA, &ra, OC_DEC, &dec, -1);
    double x, y; proj_xy(&A.proj, ra, dec, &x, &y);
    show_info_point(ra, dec, x, y);
}

/* ---------- opening, creating and deleting maps ---------- */

static void reset_view(void) { A.zoom = 1; A.offx = A.offy = 0; }

static void open_map(long long id) {
    A.cur = maps_get(&A.maps, id) ? id : 0;
    reset_view();
    A.has_sel = 0;
    MapRecipe *r = cur_map();
    if (r && recipe_version(r) != 1) A.last_desk = recipe_version(r);
    info_set(r ? _(INFO_HELP) : "");
    fill_objects();
    sync_actions();
    update_depth_bar();
    if (!A.updating) fill_cards();
    save_settings();
    queue_render();
}

static NewMapEnv env(void) {
    NewMapEnv e = { &A.sky, A.styles, A.nstyles, A.observer, sky_reach(&A.sky) };
    return e;
}

static void remember_observer(const MapRecipe *r) {
    if (r->observer[0]) snprintf(A.observer, sizeof A.observer, "%s", r->observer);
}

static void new_map_with(const char *query) {
    MapRecipe r; NewMapEnv e = env();
    if (!newmap_dialog(GTK_WINDOW(A.win), &e, 0, &r, NULL, 0, 0, 0, query)) return;
    maps_put(&A.maps, &r);
    remember_observer(&r);
    save_maps();
    A.cur = r.id;
    fill_cards();
    open_map(r.id);
}

static void act_new(GtkAction *a, gpointer d) { (void)a; (void)d; if (A.mode == 1) sv_new_field(); else new_map_with(NULL); }

static void on_entry(GtkEntry *e, gpointer d) {
    (void)d;
    char q[256]; snprintf(q, sizeof q, "%s", gtk_entry_get_text(e));
    gtk_entry_set_text(e, "");
    new_map_with(q);
}

static void new_submap_at(double ra, double dec) {
    MapRecipe *p = cur_map();
    if (!p) return;
    if (p->parent_id) {   /* one level only, as on Android: a submap of a submap hangs from the main map */
        MapRecipe *pp = maps_get(&A.maps, p->parent_id);
        if (pp) p = pp;
    }
    MapRecipe parent = *p, r; NewMapEnv e = env();
    if (!newmap_dialog(GTK_WINDOW(A.win), &e, 2, &r, &parent, maps_count_subs(&A.maps, parent.id), ra, dec, NULL)) return;
    maps_put(&A.maps, &r);
    save_maps();
    A.cur = r.id;
    fill_cards();
    open_map(r.id);
}

static void act_new_sub(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    MapRecipe *r = cur_map();
    if (r) new_submap_at(r->ra, r->dec);
}

static void act_props(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    MapRecipe *r = cur_map();
    if (!r || is_locked()) return;
    MapRecipe c = *r, parent; NewMapEnv e = env();
    const MapRecipe *pp = r->parent_id ? maps_get(&A.maps, r->parent_id) : NULL;   /* a submap stays inside its chart */
    if (pp) parent = *pp;
    if (!newmap_dialog(GTK_WINDOW(A.win), &e, 1, &c, pp ? &parent : NULL, 0, 0, 0, NULL)) return;
    maps_put(&A.maps, &c);
    remember_observer(&c);
    reset_view();
    map_changed();
}

static void act_rename(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    MapRecipe *r = cur_map();
    if (!r) return;
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Renombrar mapa"), GTK_WINDOW(A.win), GTK_DIALOG_MODAL,
        _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Aceptar"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(e), r->name);
    gtk_entry_set_width_chars(GTK_ENTRY(e), 40);
    gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
    gtk_container_set_border_width(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), 8);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), e, FALSE, FALSE, 0);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK && *gtk_entry_get_text(GTK_ENTRY(e))) {
        snprintf(r->name, sizeof r->name, "%s", gtk_entry_get_text(GTK_ENTRY(e)));
        map_changed();
    }
    gtk_widget_destroy(dlg);
}

static void act_delete(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    MapRecipe *r = cur_map();
    if (!r) return;
    int ns = maps_count_subs(&A.maps, r->id);
    GtkWidget *q = gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
        ns ? ngettext("¿Borrar el mapa «%s» y su submapa?", "¿Borrar el mapa «%s» y sus %d submapas?", ns) : _("¿Borrar el mapa «%s»?"), r->name, ns);
    gtk_dialog_add_buttons(GTK_DIALOG(q), _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Borrar"), GTK_RESPONSE_OK, NULL);
    if (gtk_dialog_run(GTK_DIALOG(q)) == GTK_RESPONSE_OK) {
        long long parent = r->parent_id;
        maps_delete(&A.maps, r->id);
        save_maps();
        long long next = parent && maps_get(&A.maps, parent) ? parent : 0;
        if (!next && A.maps.n) {
            long long best = 0;
            for (int i = 0; i < A.maps.n; i++) if (!A.maps.items[i].parent_id && A.maps.items[i].created > best) { best = A.maps.items[i].created; next = A.maps.items[i].id; }
        }
        A.cur = next;
        fill_cards();
        open_map(next);
    }
    gtk_widget_destroy(q);
}

/* ---------- export ---------- */

static char *safe_name(const char *name, const char *ext) {
    GString *s = g_string_new(NULL);
    for (const char *p = name; *p; p++) g_string_append_c(s, (*p == '/' || *p == '\\' || *p == ':') ? '_' : *p);
    if (!s->len) g_string_append(s, _("mapa"));
    g_string_append(s, ext);
    return g_string_free(s, FALSE);
}

static void fill_job(PdfJob *j, const MapRecipe *r, MapRecipe *subs, int *ns, int version, int refs, int page) {
    memset(j, 0, sizeof *j);
    j->map = r; j->sky = &A.sky; j->style = style_by_id(r->style); j->version = version; j->references = refs; j->notes = 1;
    j->page_w = PAGE_SIZES[page].w; j->page_h = PAGE_SIZES[page].h;
    *ns = collect_subs(r->id, subs, 64);
    j->subs = subs; j->nsubs = *ns;
    if (r->parent_id) {
        const MapRecipe *p = maps_get(&A.maps, r->parent_id);
        if (p) {
            j->parent = p;
            int k = 0;
            for (int i = 0; i < A.maps.n; i++) {
                const MapRecipe *m = &A.maps.items[i];
                if (m->parent_id == p->id && m->created <= r->created) k++;
            }
            j->sub_index = k;
        }
    }
}

static int default_page(const MapRecipe *r) { (void)r; return 0; }

static void act_pdf(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    if (A.mode == 1) { sv_export(1); return; }
    MapRecipe *r = cur_map();
    if (!r) return;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("Exportar PDF"), GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_SAVE,
        _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Guardar"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    char *fn = safe_name(r->name, ".pdf");
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), fn);
    g_free(fn);
    GtkWidget *hb = gtk_hbox_new(FALSE, 6);
    gtk_box_pack_start(GTK_BOX(hb), gtk_label_new(_("Página:")), FALSE, FALSE, 0);
    GtkWidget *page = gtk_combo_box_new_text();
    for (int i = 0; i < NPAGE_SIZES; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(page), _(PAGE_SIZES[i].name));
    gtk_combo_box_set_active(GTK_COMBO_BOX(page), A.page < NPAGE_SIZES ? A.page : 0);
    gtk_box_pack_start(GTK_BOX(hb), page, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), gtk_label_new(_("   Versión:")), FALSE, FALSE, 0);
    GtkWidget *ver = gtk_combo_box_new_text();
    gtk_combo_box_append_text(GTK_COMBO_BOX(ver), "Desk");
    gtk_combo_box_append_text(GTK_COMBO_BOX(ver), "Field");
    gtk_combo_box_append_text(GTK_COMBO_BOX(ver), "Color");
    gtk_combo_box_set_active(GTK_COMBO_BOX(ver), recipe_version(r));
    gtk_box_pack_start(GTK_BOX(hb), ver, FALSE, FALSE, 0);
    GtkWidget *refs = gtk_check_button_new_with_mnemonic(_("Con _referencias"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(refs), TRUE);
    gtk_box_pack_start(GTK_BOX(hb), refs, FALSE, FALSE, 12);
    GtkWidget *notes = gtk_check_button_new_with_mnemonic(_("Con a_notaciones"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(notes), TRUE);
    gtk_widget_set_sensitive(notes, r->notes && r->notes->n);
    gtk_box_pack_start(GTK_BOX(hb), notes, FALSE, FALSE, 0);
    gtk_widget_show_all(hb);
    gtk_file_chooser_set_extra_widget(GTK_FILE_CHOOSER(dlg), hb);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        A.page = gtk_combo_box_get_active(GTK_COMBO_BOX(page)); if (A.page < 0) A.page = 0;
        PdfJob j; MapRecipe subs[64]; int ns;
        fill_job(&j, r, subs, &ns, gtk_combo_box_get_active(GTK_COMBO_BOX(ver)), gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(refs)), A.page);
        j.notes = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(notes));
        char err[256], msg[1200];
        if (pdf_write(file, &j, err, sizeof err) == 0) snprintf(msg, sizeof msg, _(" PDF guardado: %s"), file);
        else snprintf(msg, sizeof msg, _(" No pude escribir el PDF: %s"), err);
        say(msg);
        save_settings();
        g_free(file);
    }
    gtk_widget_destroy(dlg);
}

static void act_png(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    if (A.mode == 1) { sv_export(0); return; }
    if (!A.img || !cur_map()) return;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("Exportar imagen PNG"), GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_SAVE,
        _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Guardar"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    char *fn = safe_name(cur_map()->name, ".png");
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), fn);
    g_free(fn);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        cairo_surface_write_to_png(A.img, file);
        g_free(file);
    }
    gtk_widget_destroy(dlg);
}

static void act_export_card(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    MapRecipe *r = cur_map();
    if (!r) return;
    long long id = r->parent_id && maps_get(&A.maps, r->parent_id) ? r->parent_id : r->id;
    const MapRecipe *top = maps_get(&A.maps, id);
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("Exportar ficha (con sus submapas)"), GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_SAVE,
        _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Guardar"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    char *fn = safe_name(top->name, ".uranographia.json");
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), fn);
    g_free(fn);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        char msg[1200];
        if (maps_export(&A.maps, id, file) == 0) snprintf(msg, sizeof msg, _(" Ficha exportada: %s (se abre también en Uranographia para Android)"), file);
        else snprintf(msg, sizeof msg, _(" No pude escribir %s"), file);
        say(msg);
        g_free(file);
    }
    gtk_widget_destroy(dlg);
}

static void act_import(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(_("Importar fichas"), GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_OPEN,
        _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Abrir"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(dlg), TRUE);
    GtkFileFilter *f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Fichas de Uranographia (.json)"));
    gtk_file_filter_add_pattern(f, "*.json");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), f);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        GSList *files = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(dlg));
        int total = 0, bad = 0; long long first = 0;
        for (GSList *p = files; p; p = p->next) {
            long long id = 0;
            int n = maps_import(&A.maps, p->data, &id);
            if (n < 0) bad++; else { total += n; if (!first && id) first = id; }
            g_free(p->data);
        }
        g_slist_free(files);
        char msg[256];
        snprintf(msg, sizeof msg, ngettext(" %d mapa importado%s", " %d mapas importados%s", total), total, bad ? _(" (algún archivo no era de Uranographia)") : "");
        say(msg);
        if (total) { save_maps(); A.cur = first; fill_cards(); open_map(first); }
    }
    gtk_widget_destroy(dlg);
}

/* ---------- star packs ---------- */

static void update_depth_bar(void);

static void packs_changed(void) {
    update_depth_bar();
    queue_render();
}

static void act_packs(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    starlib_dialog(GTK_WINDOW(A.win), &A.sky, packs_changed);
}

/* A map deeper than the stars installed here (made on a phone with more packs, or before removing some). */
static GtkWidget *depth_bar, *depth_lab;

static void update_depth_bar(void) {
    if (!depth_bar) return;
    MapRecipe *r = cur_map();
    double reach = sky_reach(&A.sky);
    if (r && r->mlim > reach + 0.05 && !A.full) {
        char t[256];
        snprintf(t, sizeof t, _("Este mapa llega a magnitud %.1f y las estrellas instaladas llegan a %.1f. "
                              "Bajá los paquetes que faltan del repositorio de estrellas."), r->mlim, reach);
        gtk_label_set_text(GTK_LABEL(depth_lab), t);
        gtk_widget_show(depth_bar);
    } else gtk_widget_hide(depth_bar);
}

static void on_depth_response(GtkInfoBar *b, gint id, gpointer d) {
    (void)b; (void)d;
    if (id == GTK_RESPONSE_ACCEPT) act_packs(NULL, NULL);
    else gtk_widget_hide(depth_bar);
}

/* ---------- navigation on the sheet ---------- */

/* Keeps the sheet on the screen: its centre no farther than its half diagonal. */
static void clamp_view(void) {
    MapRecipe *r = cur_map();
    if (!r || A.mode == 1) return;
    double s = fit_scale(r, A.img_w, A.img_h) * A.zoom;
    double reach = hypot(map_outer_w(r) * s, map_outer_h(r) * s);
    double d = hypot(A.offx, A.offy);
    if (d > reach) { A.offx *= reach / d; A.offy *= reach / d; }
}


/* SkyView: the centre moves so that the sky at screen (x, y) comes to (tx, ty). */
static void sv_shift(const Proj *from, double x, double y, double tx, double ty) {
    double ra, dec; proj_inv(from, from->cx + (x - tx), from->cy + (y - ty), &ra, &dec);
    A.sv.ra = ra; A.sv.dec = dec;
}

static void zoom_by(double f, double x, double y) {
    if (A.mode == 1) {
        /* SkyView: a field from 3′ to 100°, the sky under the pointer stays under it */
        MapRecipe *r = &A.sv;
        double nf = fmin(fmax(r->fov / f, 0.05), 100.0);
        if (x >= 0 && A.img_w > 0) {
            double ra, dec; proj_inv(&A.proj, x, y, &ra, &dec);
            r->fov = nf;
            Proj p; make_proj(r, &p, A.img_w, A.img_h);
            double nx, ny; proj_xy(&p, ra, dec, &nx, &ny);
            sv_shift(&p, nx, ny, x, y);
        } else r->fov = nf;
        sv_moved();
        return;
    }
    if (!cur_map()) return;
    double z = fmin(fmax(A.zoom * f, 1.0), ZOOM_MAX);
    f = z / A.zoom;
    if (x < 0) { x = A.img_w / 2.0; y = A.img_h / 2.0; }
    double cx = A.img_w / 2.0 + A.offx, cy = A.img_h / 2.0 + A.offy;
    double ncx = x + (cx - x) * f, ncy = y + (cy - y) * f;
    A.zoom = z;
    A.offx = ncx - A.img_w / 2.0; A.offy = ncy - A.img_h / 2.0;
    if (A.zoom <= 1.0001) A.offx = A.offy = 0;
    clamp_view();
    queue_render();
}

static void popup_menu(GdkEventButton *ev, double ra, double dec);

/* The map's settings are frozen: say so and keep everything as it is. */
static int is_locked(void) {
    MapRecipe *r = cur_map();
    if (r && r->locked) { say(_(" Mapa bloqueado: se puede mover y acercar, pero no cambiar. L para desbloquear.")); return 1; }
    return 0;
}

static void set_rot(double deg, int save) {
    MapRecipe *r = cur_map();
    if (!r || r->locked) return;
    if (A.mode == 1) {   /* SkyView: the centre of the window is the centre of the field */
        r->rot = fmod(fmod(deg, 360) + 360, 360);
        if (A.dial) gtk_widget_queue_draw(A.dial);
        if (A.dial_lab) { char t[16]; snprintf(t, sizeof t, "%.0f°", r->rot); gtk_label_set_text(GTK_LABEL(A.dial_lab), t); }
        if (save) save_sv();
        queue_render();
        return;
    }
    /* turn about the middle of the view: the sky there stays there */
    double vra = r->ra, vdec = r->dec;
    int have = A.img_w > 0;
    if (have) { Proj p; make_proj(r, &p, A.img_w, A.img_h); proj_inv(&p, A.img_w / 2.0, A.img_h / 2.0, &vra, &vdec); }
    r->rot = fmod(fmod(deg, 360) + 360, 360);
    if (fabs(r->rot - 360) < 1e-9) r->rot = 0;
    if (have) {
        Proj p; make_proj(r, &p, A.img_w, A.img_h);
        double x, y; proj_xy(&p, vra, vdec, &x, &y);
        A.offx -= x - A.img_w / 2.0; A.offy -= y - A.img_h / 2.0;
        A.proj = p;
    }
    if (save) save_maps();
    if (A.dial) gtk_widget_queue_draw(A.dial);
    if (A.dial_lab) { char t[16]; snprintf(t, sizeof t, "%.0f°", r->rot); gtk_label_set_text(GTK_LABEL(A.dial_lab), t); }
    queue_render();
}

static void floating_click(double x, double y, int *hit);

static gboolean on_button(GtkWidget *w, GdkEventButton *ev, gpointer d) {
    (void)d;
    gtk_widget_grab_focus(w);
    MapRecipe *r = cur_map();
    if (!r) return TRUE;
    double ra, dec; proj_inv(&A.proj, ev->x, ev->y, &ra, &dec);
    if (A.drawing) {
        if (ev->type == GDK_2BUTTON_PRESS || ev->button == 3) { end_line(1); return TRUE; }
        if (ev->type == GDK_BUTTON_PRESS && ev->button == 1) {
            if (A.nline < 64) { A.line[2 * A.nline] = ra; A.line[2 * A.nline + 1] = dec; A.nline++; }
            if (A.draw_type == NOTE_SEGMENT && A.nline == 2) { end_line(1); return TRUE; }
            queue_render();
        }
        return TRUE;
    }
    if (ev->type == GDK_2BUTTON_PRESS && ev->button == 1 && A.mode == 1) {
        r->ra = ra; r->dec = dec; sv_moved();   /* SkyView: centre the field there */
        return TRUE;
    }
    if (ev->type == GDK_2BUTTON_PRESS && ev->button == 1) {
        /* on a submap outline: open it; elsewhere: the whole sheet */
        MapRecipe subs[64]; int ns = collect_subs(r->id, subs, 64);
        for (int i = 0; i < ns; i++) if (map_contains(&subs[i], ra, dec)) { open_map(subs[i].id); return TRUE; }
        reset_view(); queue_render();
        return TRUE;
    }
    if (ev->type != GDK_BUTTON_PRESS) return TRUE;
    if (A.full && ev->button == 1) { int hit; floating_click(ev->x, ev->y, &hit); if (hit) return TRUE; }
    if (ev->button == 3) { popup_menu(ev, ra, dec); return TRUE; }
    A.rotating = (ev->state & (GDK_SHIFT_MASK | GDK_CONTROL_MASK)) != 0 && !r->locked;
    A.dragging = !A.rotating;
    A.px0 = ev->x; A.py0 = ev->y; A.ox0 = A.offx; A.oy0 = A.offy; A.rot0 = r->rot;
    A.drag_proj = A.proj;
    return TRUE;
}

static gboolean on_release(GtkWidget *w, GdkEventButton *ev, gpointer d) {
    (void)w; (void)d;
    int moved = hypot(ev->x - A.px0, ev->y - A.py0) > 3;
    if (ev->button == 1 && !moved && A.mode == 1) {
        int row, k = vizier_pick(&A.proj, ev->x, ev->y, 2.5 * A.mm, &row);
        if (k >= 0) {
            /* an atlas star right there wins only if it is nearer */
            double best = 1e9;
            for (int i = 0; i < A.drawn.n; i++) {   /* stars only: a nebula covers what lies inside it */
                const Drawn *dw = &A.drawn.items[i];
                if (dw->kind != 1) best = fmin(best, hypot(dw->x - ev->x, dw->y - ev->y) - dw->r);
            }
            const CatRow *cr0 = &vizier_data(k)->rows[row]; double cx, cy; proj_xy(&A.proj, cr0->ra, cr0->dec, &cx, &cy);
            if (hypot(cx - ev->x, cy - ev->y) <= fmax(best, 0) + 1) { show_cat_info(k, row); A.dragging = A.rotating = 0; return TRUE; }
        }
    }
    if (ev->button == 1 && !moved && cur_map()) {
        double ra, dec; proj_inv(&A.proj, ev->x, ev->y, &ra, &dec);
        if (in_view(cur_map(), ra, dec)) show_info_point(ra, dec, ev->x, ev->y);
    }
    if (A.rotating) save_maps();
    A.dragging = A.rotating = 0;
    return TRUE;
}

static gboolean on_motion(GtkWidget *w, GdkEventMotion *ev, gpointer d) {
    (void)w; (void)d;
    A.mouse_x = ev->x; A.mouse_y = ev->y;
    if (A.drawing) gtk_widget_queue_draw(A.area);
    if (A.dragging && A.mode == 1) {
        sv_shift(&A.drag_proj, A.px0, A.py0, ev->x, ev->y);   /* the sky follows the hand */
        sv_moved();
    } else if (A.dragging) {
        A.offx = A.ox0 + (ev->x - A.px0); A.offy = A.oy0 + (ev->y - A.py0);
        clamp_view();
        queue_render();
    } else if (A.rotating) {
        double cx = A.img_w / 2.0, cy = A.img_h / 2.0;
        double a0 = atan2(A.py0 - cy, A.px0 - cx), a1 = atan2(ev->y - cy, ev->x - cx);
        set_rot(A.rot0 + (a1 - a0) / D2R, 0);
    }
    if (cur_map()) update_status(ev->x, ev->y, 1);
    if (ev->is_hint) gdk_window_get_pointer(ev->window, NULL, NULL, NULL);
    return TRUE;
}

static gboolean on_scroll(GtkWidget *w, GdkEventScroll *ev, gpointer d) {
    (void)w; (void)d;
    if (ev->direction == GDK_SCROLL_UP) zoom_by(1.25, ev->x, ev->y);
    else if (ev->direction == GDK_SCROLL_DOWN) zoom_by(1 / 1.25, ev->x, ev->y);
    return TRUE;
}

static void activate(const char *name) {
    GtkAction *a = gtk_action_group_get_action(A.actions, name);
    if (a && gtk_action_is_sensitive(a)) gtk_action_activate(a);
}

static void step_size(double dv);
static void step_density(double dt);
static void step_mag(double dm);
static void set_full(int on);

/*
 * Every control has a key. The window sees the keys first: one-letter keys act on the map unless a text box has the
 * focus (so they never steal letters while typing); arrows move the map only when it has the focus.
 */
static gboolean on_win_key(GtkWidget *w, GdkEventKey *ev, gpointer d) {
    (void)w; (void)d;
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(A.win));
    if (focus && GTK_IS_EDITABLE(focus)) return FALSE;
    if (ev->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return FALSE;
    int on_map = A.full || focus == A.area;
    double step = fmin(A.img_w, A.img_h) / 8.0;
    switch (ev->keyval) {
    case GDK_KEY_Escape:
        if (A.drawing) { end_line(0); return TRUE; }
        if (A.full) { set_full(0); return TRUE; }
        return FALSE;
    case GDK_KEY_Return: case GDK_KEY_KP_Enter: if (A.drawing) { end_line(1); return TRUE; } return FALSE;
    case GDK_KEY_a: case GDK_KEY_A: note_key(NOTE_TEXT); return TRUE;
    case GDK_KEY_x: case GDK_KEY_X: note_key(NOTE_MARK); return TRUE;
    case GDK_KEY_o: case GDK_KEY_O: note_key(NOTE_CIRCLE); return TRUE;
    case GDK_KEY_w: case GDK_KEY_W: note_key(3); return TRUE;
    case GDK_KEY_k: case GDK_KEY_K: note_key(NOTE_RECT); return TRUE;
    case GDK_KEY_j: case GDK_KEY_J: note_key(NOTE_SEGMENT); return TRUE;
    case GDK_KEY_b: case GDK_KEY_B: sv_image_key(); return TRUE;
    case GDK_KEY_F2: gtk_notebook_set_current_page(GTK_NOTEBOOK(A.notebook), !A.mode); return TRUE;
    case GDK_KEY_Left: case GDK_KEY_Right: case GDK_KEY_Up: case GDK_KEY_Down:
        if (!on_map) return FALSE;
        if (A.mode == 1) {
            double dx = ev->keyval == GDK_KEY_Left ? -step : ev->keyval == GDK_KEY_Right ? step : 0;
            double dy = ev->keyval == GDK_KEY_Up ? -step : ev->keyval == GDK_KEY_Down ? step : 0;
            sv_shift(&A.proj, A.img_w / 2.0 + dx, A.img_h / 2.0 + dy, A.img_w / 2.0, A.img_h / 2.0);
            sv_moved();
            return TRUE;
        }
        if (ev->keyval == GDK_KEY_Left) A.offx += step; else if (ev->keyval == GDK_KEY_Right) A.offx -= step;
        else if (ev->keyval == GDK_KEY_Up) A.offy += step; else A.offy -= step;
        break;
    case GDK_KEY_plus: case GDK_KEY_KP_Add: case GDK_KEY_equal: zoom_by(1.25, -1, -1); return TRUE;
    case GDK_KEY_minus: case GDK_KEY_KP_Subtract: zoom_by(1 / 1.25, -1, -1); return TRUE;
    case GDK_KEY_0: case GDK_KEY_KP_0: case GDK_KEY_h: case GDK_KEY_H: activate("Fit"); return TRUE;
    case GDK_KEY_m: case GDK_KEY_M: activate("Mirror"); return TRUE;
    case GDK_KEY_f: case GDK_KEY_F: activate("FieldTog"); return TRUE;
    case GDK_KEY_d: case GDK_KEY_D: activate("Desk"); return TRUE;
    case GDK_KEY_c: case GDK_KEY_C: activate("Color"); return TRUE;
    case GDK_KEY_n: case GDK_KEY_N: activate("North"); return TRUE;
    case GDK_KEY_s: case GDK_KEY_S: activate("South"); return TRUE;
    case GDK_KEY_bracketleft: activate("RotL"); return TRUE;
    case GDK_KEY_bracketright: activate("RotR"); return TRUE;
    case GDK_KEY_r: if (!is_locked()) set_rot(cur_rot() + 5, 1); return TRUE;
    case GDK_KEY_R: if (!is_locked()) set_rot(cur_rot() - 5, 1); return TRUE;
    case GDK_KEY_t: step_size(-0.05); return TRUE;
    case GDK_KEY_T: step_size(0.05); return TRUE;
    case GDK_KEY_g: step_mag(-0.1); return TRUE;
    case GDK_KEY_G: step_mag(0.1); return TRUE;
    case GDK_KEY_Home: activate("Orient"); return TRUE;
    case GDK_KEY_e: step_density(-0.05); return TRUE;
    case GDK_KEY_E: step_density(0.05); return TRUE;
    case GDK_KEY_l: case GDK_KEY_L: activate("Lock"); return TRUE;
    case GDK_KEY_v: case GDK_KEY_V: activate("Night"); return TRUE;
    case GDK_KEY_p: case GDK_KEY_P: activate("Full"); return TRUE;
    case GDK_KEY_u: case GDK_KEY_U: activate("NewSub"); return TRUE;
    case GDK_KEY_i: case GDK_KEY_I: activate("Props"); return TRUE;
    case GDK_KEY_question: activate("Keys"); return TRUE;
    default: return FALSE;
    }
    clamp_view();
    queue_render();
    return TRUE;
}

/* ---------- full screen ---------- */

static void set_full(int on) {
    if (A.full == on) return;
    A.full = on;
    GtkWidget *hide[] = { A.menubar, A.toolbar, A.sliders, A.cards_frame, A.info_frame, A.objects_frame, A.status };
    for (size_t i = 0; i < G_N_ELEMENTS(hide); i++) { if (on) gtk_widget_hide(hide[i]); else gtk_widget_show(hide[i]); }
    if (on) gtk_window_fullscreen(GTK_WINDOW(A.win)); else gtk_window_unfullscreen(GTK_WINDOW(A.win));
    update_depth_bar();
    gtk_widget_grab_focus(A.area);
    sync_actions();
    queue_render();
}

/* The minimal controls floating on the chart in full screen, each with its key. */
static const struct { const char *action, *label, *key; } FLOAT[] = {
    { "Night", N_("Noche"), "V" }, { "Lock", N_("Candado"), "L" }, { "Mirror", N_("Espejo"), "M" }, { "FieldTog", "Field", "F" },
    { "ZoomOut", "−", "−" }, { "ZoomIn", "+", "+" }, { "Fit", N_("Hoja"), "H" }, { "RotL", "⟲", "[" }, { "RotR", "⟳", "]" },
    { "Full", N_("Salir"), "Esc" },
};

static void draw_floating(cairo_t *cr, int w) {
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("Sans Bold 9");
    PangoFontDescription *fk = pango_font_description_from_string("Sans 7");
    double pad = 7, h = 34, x = w - 10, y = 10;
    A.nfb = 0;
    for (int i = (int)G_N_ELEMENTS(FLOAT) - 1; i >= 0; i--) {
        pango_layout_set_font_description(ly, fd);
        pango_layout_set_text(ly, _(FLOAT[i].label), -1);
        int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
        double bw = fmax(tw + 2 * pad, 30);
        x -= bw;
        GtkAction *a = gtk_action_group_get_action(A.actions, FLOAT[i].action);
        int on = GTK_IS_TOGGLE_ACTION(a) && gtk_toggle_action_get_active(GTK_TOGGLE_ACTION(a));
        int sens = gtk_action_is_sensitive(a);
        if (A.night) cairo_set_source_rgba(cr, on ? 0.35 : 0.12, 0, 0, 0.9);
        else if (on) cairo_set_source_rgba(cr, 0.32, 0.36, 0.44, 0.92);
        else cairo_set_source_rgba(cr, 0.1, 0.1, 0.12, 0.78);
        cairo_rectangle(cr, x, y, bw, h); cairo_fill(cr);
        if (A.night) cairo_set_source_rgb(cr, sens ? 0.85 : 0.35, 0, 0);
        else cairo_set_source_rgb(cr, sens ? 0.95 : 0.5, sens ? 0.95 : 0.5, sens ? 0.95 : 0.5);
        cairo_move_to(cr, x + (bw - tw) / 2, y + 4);
        pango_cairo_show_layout(cr, ly);
        pango_layout_set_font_description(ly, fk);
        pango_layout_set_text(ly, FLOAT[i].key, -1);
        pango_layout_get_pixel_size(ly, &tw, &th);
        cairo_move_to(cr, x + (bw - tw) / 2, y + h - th - 2);
        pango_cairo_show_layout(cr, ly);
        A.fb[A.nfb].x = x; A.fb[A.nfb].y = y; A.fb[A.nfb].w = bw; A.fb[A.nfb].h = h; A.fb[A.nfb].action = FLOAT[i].action;
        A.nfb++;
        x -= 3;
    }
    pango_font_description_free(fd); pango_font_description_free(fk); g_object_unref(ly);
}

static void floating_click(double x, double y, int *hit) {
    *hit = 0;
    for (int i = 0; i < A.nfb; i++)
        if (x >= A.fb[i].x && x <= A.fb[i].x + A.fb[i].w && y >= A.fb[i].y && y <= A.fb[i].y + A.fb[i].h) {
            *hit = 1;
            activate(A.fb[i].action);
            return;
        }
}

static double menu_ra, menu_dec;
static void on_menu_sub(GtkMenuItem *i, gpointer d) { (void)i; (void)d; new_submap_at(menu_ra, menu_dec); }
static void on_menu_fit(GtkMenuItem *i, gpointer d) { (void)i; (void)d; reset_view(); queue_render(); }
static void on_menu_props(GtkMenuItem *i, gpointer d) { (void)i; (void)d; act_props(NULL, NULL); }
static void on_menu_open(GtkMenuItem *i, gpointer d) { (void)i; open_map(*(long long *)d); }

/* ---------- annotations ---------- */

static NoteList *notes_of(MapRecipe *r) {
    if (!r->notes) r->notes = calloc(1, sizeof(NoteList));
    return r->notes;
}

/* A one-line question; returns a new string or NULL. */
static char *ask_text(const char *title, const char *label, const char *initial) {
    GtkWidget *dlg = gtk_dialog_new_with_buttons(title, GTK_WINDOW(A.win), GTK_DIALOG_MODAL,
        _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Aceptar"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *hb = gtk_hbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(hb), 8);
    gtk_box_pack_start(GTK_BOX(hb), gtk_label_new(label), FALSE, FALSE, 0);
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(e), 90);
    gtk_entry_set_width_chars(GTK_ENTRY(e), 36);
    gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
    if (initial) gtk_entry_set_text(GTK_ENTRY(e), initial);
    gtk_box_pack_start(GTK_BOX(hb), e, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), hb, FALSE, FALSE, 0);
    gtk_widget_show_all(dlg);
    char *out = NULL;
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) out = g_strdup(gtk_entry_get_text(GTK_ENTRY(e)));
    gtk_widget_destroy(dlg);
    return out;
}

static void notes_changed(void) { save_maps(); fill_cards(); queue_render(); }

static GtkWidget *spin(double lo, double hi, double step, int digits, double v) {
    GtkWidget *s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), (guint)digits);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
    gtk_entry_set_activates_default(GTK_ENTRY(s), TRUE);
    return s;
}

typedef struct { GtkWidget *w, *h, *pxw, *pxh, *um, *focal, *res; } CcdDlg;

/* The field of a sensor at a focal length: arcmin = pixels × pixel size / focal length. */
static void ccd_compute(GtkWidget *b, CcdDlg *c) {
    (void)b;
    double um = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c->um)), f = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c->focal));
    double k = um * 1e-3 / f * 180 / M_PI * 60;
    double w = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c->pxw)) * k, h = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c->pxh)) * k;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(c->w), w);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(c->h), h);
    char t[96]; snprintf(t, sizeof t, _("%.2f″ por píxel"), k * 60);
    gtk_label_set_text(GTK_LABEL(c->res), t);
}

/* A CCD frame: its size straight in arcmin, or worked out from the sensor and the focal length. */
static int ccd_dialog(Note *n) {
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Campo de CCD"), GTK_WINDOW(A.win), GTK_DIALOG_MODAL,
        _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Aceptar"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    CcdDlg c;
    c.w = spin(0.1, 1200, 0.5, 2, A.ccd_w); c.h = spin(0.1, 1200, 0.5, 2, A.ccd_h);
    GtkWidget *pa = spin(-360, 360, 1, 1, A.ccd_pa);
    c.pxw = spin(1, 100000, 1, 0, A.ccd_px_w); c.pxh = spin(1, 100000, 1, 0, A.ccd_px_h);
    c.um = spin(0.1, 100, 0.01, 2, A.ccd_um); c.focal = spin(1, 100000, 1, 0, A.ccd_focal);
    c.res = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(c.res), 0, 0.5);
    GtkWidget *lab = gtk_entry_new(); gtk_entry_set_activates_default(GTK_ENTRY(lab), TRUE);
    GtkWidget *t = gtk_table_new(7, 4, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(t), 8);
    gtk_table_set_row_spacings(GTK_TABLE(t), 4); gtk_table_set_col_spacings(GTK_TABLE(t), 6);
#define L(txt, r, c0) do { GtkWidget *l_ = gtk_label_new_with_mnemonic(txt); gtk_misc_set_alignment(GTK_MISC(l_), 1, 0.5); \
        gtk_table_attach(GTK_TABLE(t), l_, c0, c0 + 1, r, r + 1, GTK_FILL, 0, 0, 0); } while (0)
#define W(wd, r, c0) gtk_table_attach(GTK_TABLE(t), wd, c0, c0 + 1, r, r + 1, GTK_FILL, 0, 0, 0)
    L(_("_Ancho (′):"), 0, 0); W(c.w, 0, 1); L(_("A_lto (′):"), 0, 2); W(c.h, 0, 3);
    L(_("Ángulo de _posición (°):"), 1, 0); W(pa, 1, 1);
    GtkWidget *ph = gtk_label_new(_("del lado alto, de norte hacia el este"));
    gtk_misc_set_alignment(GTK_MISC(ph), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), ph, 2, 4, 1, 2, GTK_FILL, 0, 0, 0);
    GtkWidget *sep = gtk_hseparator_new();
    gtk_table_attach(GTK_TABLE(t), sep, 0, 4, 2, 3, GTK_FILL, 0, 0, 4);
    L(_("Sensor (px):"), 3, 0); W(c.pxw, 3, 1); L("×", 3, 2); W(c.pxh, 3, 3);
    L(_("Píxel (µm):"), 4, 0); W(c.um, 4, 1); L(_("Focal (mm):"), 4, 2); W(c.focal, 4, 3);
    GtkWidget *calc = gtk_button_new_with_mnemonic(_("_Calcular el campo"));
    g_signal_connect(calc, "clicked", G_CALLBACK(ccd_compute), &c);
    W(calc, 5, 1);
    gtk_table_attach(GTK_TABLE(t), c.res, 2, 4, 5, 6, GTK_FILL, 0, 0, 0);
    L(_("_Rótulo:"), 6, 0);
    gtk_table_attach(GTK_TABLE(t), lab, 1, 4, 6, 7, GTK_FILL | GTK_EXPAND, 0, 0, 0);
#undef L
#undef W
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), t, FALSE, FALSE, 0);
    gtk_widget_show_all(dlg);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    int ok = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK;
    if (ok) {
        n->w = A.ccd_w = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c.w));
        n->h = A.ccd_h = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c.h));
        n->pa = A.ccd_pa = gtk_spin_button_get_value(GTK_SPIN_BUTTON(pa));
        A.ccd_px_w = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c.pxw)); A.ccd_px_h = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c.pxh));
        A.ccd_um = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c.um)); A.ccd_focal = gtk_spin_button_get_value(GTK_SPIN_BUTTON(c.focal));
        snprintf(n->text, sizeof n->text, "%s", gtk_entry_get_text(GTK_ENTRY(lab)));
        save_settings();
    }
    gtk_widget_destroy(dlg);
    return ok;
}

static void add_note_at(NoteType type, double ra, double dec) {
    MapRecipe *r = cur_map();
    if (!r || is_locked()) return;
    Note n; memset(&n, 0, sizeof n);
    n.type = type; n.ra = ra; n.dec = dec;
    if (type == NOTE_TEXT) {
        char *t = ask_text(_("Anotación"), _("Texto:"), NULL);
        if (!t || !*t) { g_free(t); return; }
        snprintf(n.text, sizeof n.text, "%s", t); g_free(t);
    } else if (type == NOTE_MARK) {
        char *t = ask_text(_("Marca"), _("Rótulo (opcional):"), NULL);
        if (!t) return;
        snprintf(n.text, sizeof n.text, "%s", t); g_free(t);
    } else if (type == NOTE_CIRCLE) {
        GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Círculo de ocular"), GTK_WINDOW(A.win), GTK_DIALOG_MODAL,
            _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Aceptar"), GTK_RESPONSE_OK, NULL);
        gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
        GtkWidget *t = gtk_table_new(3, 2, FALSE);
        gtk_container_set_border_width(GTK_CONTAINER(t), 8);
        gtk_table_set_row_spacings(GTK_TABLE(t), 4); gtk_table_set_col_spacings(GTK_TABLE(t), 6);
        GtkWidget *diam = gtk_spin_button_new_with_range(1, 600, 1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(diam), 60);
        gtk_entry_set_activates_default(GTK_ENTRY(diam), TRUE);
        GtkWidget *lab = gtk_entry_new();
        gtk_entry_set_activates_default(GTK_ENTRY(lab), TRUE);
        GtkWidget *hint = gtk_label_new(_("Campo real = campo aparente ÷ aumentos.\nEj.: ocular de 52° a 48× → 65′."));
        gtk_misc_set_alignment(GTK_MISC(hint), 0, 0.5);
        GtkWidget *l1 = gtk_label_new(_("Diámetro (′):")), *l2 = gtk_label_new(_("Rótulo:"));
        gtk_misc_set_alignment(GTK_MISC(l1), 1, 0.5); gtk_misc_set_alignment(GTK_MISC(l2), 1, 0.5);
        gtk_table_attach(GTK_TABLE(t), l1, 0, 1, 0, 1, GTK_FILL, 0, 0, 0);
        gtk_table_attach(GTK_TABLE(t), diam, 1, 2, 0, 1, GTK_FILL, 0, 0, 0);
        gtk_table_attach(GTK_TABLE(t), l2, 0, 1, 1, 2, GTK_FILL, 0, 0, 0);
        gtk_table_attach(GTK_TABLE(t), lab, 1, 2, 1, 2, GTK_FILL | GTK_EXPAND, 0, 0, 0);
        gtk_table_attach(GTK_TABLE(t), hint, 0, 2, 2, 3, GTK_FILL, 0, 0, 4);
        gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), t, FALSE, FALSE, 0);
        gtk_widget_show_all(dlg);
        gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    int ok = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK;
        n.radius = gtk_spin_button_get_value(GTK_SPIN_BUTTON(diam)) / 2;
        snprintf(n.text, sizeof n.text, "%s", gtk_entry_get_text(GTK_ENTRY(lab)));
        gtk_widget_destroy(dlg);
        if (!ok) return;
    } else if (type == NOTE_RECT) {
        if (!ccd_dialog(&n)) return;
    }
    notes_add(notes_of(r), &n);
    notes_changed();
}

/* Line mode: every click adds a point; double click, Enter or the right button ends it, Esc cancels. */
static void start_line(double ra, double dec, NoteType type) {
    if (!cur_map() || is_locked()) return;
    A.drawing = 1; A.nline = 1; A.line[0] = ra; A.line[1] = dec; A.draw_type = type;
    say(type == NOTE_SEGMENT ? _(" Recta: clic en el otro extremo; Esc cancela.")
                             : _(" Camino: clic para agregar puntos; doble clic, Enter o botón derecho para terminar; Esc cancela."));
    queue_render();
}
static void end_line(int keep) {
    MapRecipe *r = cur_map();
    if (keep && r && A.nline >= 2) {
        Note n; memset(&n, 0, sizeof n);
        n.type = A.draw_type; n.npts = A.nline;
        n.pts = malloc(sizeof(double) * 2 * (size_t)A.nline);
        memcpy(n.pts, A.line, sizeof(double) * 2 * (size_t)A.nline);
        char *t = ask_text(A.draw_type == NOTE_SEGMENT ? _("Recta") : _("Camino"), _("Rótulo (opcional):"), NULL);
        if (t) { snprintf(n.text, sizeof n.text, "%s", t); g_free(t); }
        notes_add(notes_of(r), &n);
        save_maps(); fill_cards();
    }
    A.drawing = 0; A.nline = 0;
    say(keep ? _(" Anotación agregada.") : _(" Anotación cancelada."));
    queue_render();
}

static int menu_note = -1;
static void on_note_text(GtkMenuItem *i, gpointer d) { (void)i; add_note_at((NoteType)GPOINTER_TO_INT(d), menu_ra, menu_dec); }
static void on_note_line(GtkMenuItem *i, gpointer d) { (void)i; start_line(menu_ra, menu_dec, (NoteType)GPOINTER_TO_INT(d)); }
static void on_note_delete(GtkMenuItem *i, gpointer d) {
    (void)i; (void)d;
    MapRecipe *r = cur_map();
    if (!r || !r->notes || is_locked()) return;
    notes_remove(r->notes, menu_note);
    notes_changed();
}
static void on_note_edit(GtkMenuItem *i, gpointer d) {
    (void)i; (void)d;
    MapRecipe *r = cur_map();
    if (!r || !r->notes || menu_note < 0 || menu_note >= r->notes->n || is_locked()) return;
    Note *n = &r->notes->items[menu_note];
    char *t = ask_text(_("Anotación"), _("Texto:"), n->text);
    if (!t) return;
    snprintf(n->text, sizeof n->text, "%s", t); g_free(t);
    notes_changed();
}

static void act_clear_notes(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    MapRecipe *r = cur_map();
    if (!r || !r->notes || !r->notes->n || is_locked()) return;
    GtkWidget *q = gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                                          _("¿Borrar las %d anotaciones de «%s»?"), r->notes->n, r->name);
    gtk_dialog_add_buttons(GTK_DIALOG(q), _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Borrar"), GTK_RESPONSE_OK, NULL);
    if (gtk_dialog_run(GTK_DIALOG(q)) == GTK_RESPONSE_OK) { while (r->notes->n) notes_remove(r->notes, 0); notes_changed(); }
    gtk_widget_destroy(q);
}

/* Annotation keys act where the pointer is. */
static void note_key(int what) {
    if (!cur_map()) return;
    double ra, dec; proj_inv(&A.proj, A.mouse_x, A.mouse_y, &ra, &dec);
    if (!in_view(cur_map(), ra, dec)) { ra = cur_map()->ra; dec = cur_map()->dec; }
    if (what == NOTE_LINE || what == NOTE_SEGMENT) start_line(ra, dec, (NoteType)what); else add_note_at((NoteType)what, ra, dec);
}

/* A menu entry with its icon (a stock id: GTK's or one of ours), shown even where the theme hides menu icons. */
/* Mapa → Agregar: the same as the right button, at the centre of the view. */
static void act_add_note(GtkAction *a, gpointer d) {
    (void)d;
    const char *n = gtk_action_get_name(a);
    MapRecipe *r = cur_map();
    if (!r) return;
    double ra = r->ra, dec = r->dec;
    if (A.img_w > 0) proj_inv(&A.proj, A.img_w / 2.0, A.img_h / 2.0, &ra, &dec);
    if (!strcmp(n, "AddImage")) { if (A.mode == 1) sv_image_at(ra, dec); else say(_(" Las imágenes del cielo van en SkyView.")); return; }
    if (!strcmp(n, "AddField")) { if (A.mode == 1) sv_new_field(); else say(_(" Los campos de trabajo van en SkyView.")); return; }
    if (!strcmp(n, "AddSub")) { if (A.mode == 0) new_submap_at(ra, dec); else say(_(" Los submapas van en la pestaña Mapas.")); return; }
    NoteType t = !strcmp(n, "AddText") ? NOTE_TEXT : !strcmp(n, "AddMark") ? NOTE_MARK : !strcmp(n, "AddOcular") ? NOTE_CIRCLE
               : !strcmp(n, "AddCcd") ? NOTE_RECT : !strcmp(n, "AddLine") ? NOTE_SEGMENT : NOTE_LINE;
    if (t == NOTE_LINE || t == NOTE_SEGMENT) start_line(ra, dec, t); else add_note_at(t, ra, dec);
}

static void menu_add_icon(GtkWidget *m, const char *label, const char *stock, GCallback cb, gpointer d) {
    GtkWidget *it = gtk_image_menu_item_new_with_mnemonic(label);
    if (stock) {
        gtk_image_menu_item_set_image(GTK_IMAGE_MENU_ITEM(it), gtk_image_new_from_stock(stock, GTK_ICON_SIZE_MENU));
        gtk_image_menu_item_set_always_show_image(GTK_IMAGE_MENU_ITEM(it), TRUE);
    }
    g_signal_connect(it, "activate", cb, d);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
}


static void popup_menu(GdkEventButton *ev, double ra, double dec) {
    MapRecipe *r = cur_map();
    if (!r) return;
    menu_ra = ra; menu_dec = dec;
    GtkWidget *m = gtk_menu_new();
    menu_note = note_at(r, &A.proj, ev->x, ev->y, 3 * A.mm);
    if (menu_note >= 0 && !r->locked) {
        if (r->notes->items[menu_note].type != NOTE_LINE || 1) menu_add_icon(m, _("_Editar el texto de la anotación…"), GTK_STOCK_EDIT, G_CALLBACK(on_note_edit), NULL);
        menu_add_icon(m, _("_Borrar esta anotación"), GTK_STOCK_DELETE, G_CALLBACK(on_note_delete), NULL);
        gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    }
    if (in_view(r, ra, dec) && !r->locked) {
        menu_add_icon(m, _("Anotar _texto aquí…  (A)"), "ura-add-text", G_CALLBACK(on_note_text), GINT_TO_POINTER(NOTE_TEXT));
        menu_add_icon(m, _("Poner una _marca aquí…  (X)"), "ura-add-mark", G_CALLBACK(on_note_text), GINT_TO_POINTER(NOTE_MARK));
        menu_add_icon(m, _("_Círculo de ocular aquí…  (O)"), "ura-add-ocular", G_CALLBACK(on_note_text), GINT_TO_POINTER(NOTE_CIRCLE));
        menu_add_icon(m, _("Campo de C_CD aquí…  (K)"), "ura-add-ccd", G_CALLBACK(on_note_text), GINT_TO_POINTER(NOTE_RECT));
        menu_add_icon(m, _("_Recta desde aquí  (J)"), "ura-add-line", G_CALLBACK(on_note_line), GINT_TO_POINTER(NOTE_SEGMENT));
        menu_add_icon(m, _("Ca_mino desde aquí  (W)"), "ura-add-path", G_CALLBACK(on_note_line), GINT_TO_POINTER(NOTE_LINE));
        gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    }
    if (A.mode == 1) {   /* SkyView: the sky photograph, the field and the rest of the work */
        sv_menu_items(m, ra, dec);
        gtk_widget_show_all(m);
        gtk_menu_popup(GTK_MENU(m), NULL, NULL, NULL, NULL, ev->button, ev->time);
        return;
    }
    static long long sub_ids[16];
    MapRecipe subs[64]; int ns = collect_subs(r->id, subs, 64), k = 0;
    for (int i = 0; i < ns && k < 16; i++) if (map_contains(&subs[i], ra, dec)) {
        char s[160]; snprintf(s, sizeof s, _("Abrir «%s»"), subs[i].name);
        GtkWidget *it = gtk_image_menu_item_new_with_label(s);
        gtk_image_menu_item_set_image(GTK_IMAGE_MENU_ITEM(it), gtk_image_new_from_stock(GTK_STOCK_OPEN, GTK_ICON_SIZE_MENU));
        gtk_image_menu_item_set_always_show_image(GTK_IMAGE_MENU_ITEM(it), TRUE);
        sub_ids[k] = subs[i].id;
        g_signal_connect(it, "activate", G_CALLBACK(on_menu_open), &sub_ids[k]);
        gtk_menu_shell_append(GTK_MENU_SHELL(m), it); k++;
    }
    if (k) gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    if (in_view(r, ra, dec)) menu_add_icon(m, _("Nuevo _submapa aquí…  (U)"), "ura-add-sub", G_CALLBACK(on_menu_sub), NULL);
    menu_add_icon(m, _("_Hoja completa"), GTK_STOCK_ZOOM_FIT, G_CALLBACK(on_menu_fit), NULL);
    menu_add_icon(m, _("_Propiedades del mapa…"), GTK_STOCK_PROPERTIES, G_CALLBACK(on_menu_props), NULL);
    gtk_widget_show_all(m);
    gtk_menu_popup(GTK_MENU(m), NULL, NULL, NULL, NULL, ev->button, ev->time);
}

static gboolean on_cards_button(GtkWidget *w, GdkEventButton *ev, gpointer d) {
    (void)d;
    if (ev->type != GDK_BUTTON_PRESS || ev->button != 3) return FALSE;
    GtkTreePath *p;
    if (gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(w), (gint)ev->x, (gint)ev->y, &p, NULL, NULL, NULL)) {
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(w)), p);
        gtk_tree_path_free(p);
    }
    if (!cur_map()) return TRUE;
    GtkWidget *m = gtk_ui_manager_get_widget(A.ui, "/CardMenu");
    gtk_menu_popup(GTK_MENU(m), NULL, NULL, NULL, NULL, ev->button, ev->time);
    return TRUE;
}

/* ---------- actions ---------- */

static void act_quit(GtkAction *a, gpointer d) { (void)a; (void)d; save_settings(); gtk_main_quit(); }
static void act_zoom_in(GtkAction *a, gpointer d) { (void)a; (void)d; zoom_by(1.25, -1, -1); }
static void act_zoom_out(GtkAction *a, gpointer d) { (void)a; (void)d; zoom_by(1 / 1.25, -1, -1); }
static void act_fit(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    if (A.mode == 1) {   /* SkyView: back to the open work field as it was saved */
        MapRecipe *f = A.cur_field ? maps_get(&A.fields, A.cur_field) : NULL;
        if (f) { A.sv.ra = f->ra; A.sv.dec = f->dec; A.sv.fov = f->fov; A.sv.rot = f->rot; sv_moved(); }
        return;
    }
    reset_view(); queue_render();
}
static double cur_rot(void) { MapRecipe *r = cur_map(); return r ? r->rot : 0; }
static void act_rot_l(GtkAction *a, gpointer d) { (void)a; (void)d; if (!is_locked()) set_rot(cur_rot() - 15, 1); }
static void act_rot_r(GtkAction *a, gpointer d) { (void)a; (void)d; if (!is_locked()) set_rot(cur_rot() + 15, 1); }
static void act_north(GtkAction *a, gpointer d) { (void)a; (void)d; if (!is_locked()) set_rot(0, 1); }
static void act_south(GtkAction *a, gpointer d) { (void)a; (void)d; if (!is_locked()) set_rot(180, 1); }

static void orient_label(void) {
    GtkAction *a = gtk_action_group_get_action(A.actions, "Orient");
    gtk_action_set_short_label(a, A.orient ? _("Sur") : _("Norte"));
    gtk_action_set_tooltip(a, A.orient ? _("Sur arriba (Inicio); se cambia en Preferencias") : _("Norte arriba (Inicio); se cambia en Preferencias"));
}
static void act_orient(GtkAction *a, gpointer d) { (void)a; (void)d; if (!is_locked()) set_rot(A.orient ? 180 : 0, 1); }

static void act_prefs(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Preferencias"), GTK_WINDOW(A.win), GTK_DIALOG_MODAL,
        _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Aceptar"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *t = gtk_table_new(4, 2, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(t), 10);
    gtk_table_set_row_spacings(GTK_TABLE(t), 6); gtk_table_set_col_spacings(GTK_TABLE(t), 8);
    GtkWidget *lang = i18n_combo_new(), *l3 = gtk_label_new(_("Idioma:"));
    gtk_misc_set_alignment(GTK_MISC(l3), 1, 0.5);
    gtk_table_attach(GTK_TABLE(t), l3, 0, 1, 3, 4, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(t), lang, 1, 2, 3, 4, GTK_FILL, 0, 0, 0);
    GtkWidget *spl = gtk_check_button_new_with_mnemonic(_("Mostrar la _presentación al iniciar"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(spl), !A.no_splash);
    gtk_table_attach(GTK_TABLE(t), spl, 1, 2, 2, 3, GTK_FILL, 0, 0, 0);
    GtkWidget *n = gtk_radio_button_new_with_mnemonic(NULL, _("_Norte arriba"));
    GtkWidget *sth = gtk_radio_button_new_with_mnemonic_from_widget(GTK_RADIO_BUTTON(n), _("_Sur arriba (hemisferio sur)"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.orient ? sth : n), TRUE);
    GtkWidget *hb = gtk_hbox_new(FALSE, 10);
    gtk_box_pack_start(GTK_BOX(hb), n, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), sth, FALSE, FALSE, 0);
    GtkWidget *obs = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(obs), A.observer);
    gtk_entry_set_activates_default(GTK_ENTRY(obs), TRUE);
    GtkWidget *l1 = gtk_label_new(_("Botón de orientación:")), *l2 = gtk_label_new(_("Observador por defecto:"));
    gtk_misc_set_alignment(GTK_MISC(l1), 1, 0.5); gtk_misc_set_alignment(GTK_MISC(l2), 1, 0.5);
    gtk_table_attach(GTK_TABLE(t), l1, 0, 1, 0, 1, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(t), hb, 1, 2, 0, 1, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(t), l2, 0, 1, 1, 2, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(t), obs, 1, 2, 1, 2, GTK_FILL | GTK_EXPAND, 0, 0, 0);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), t, FALSE, FALSE, 0);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        A.orient = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(sth));
        A.no_splash = !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(spl));
        snprintf(A.observer, sizeof A.observer, "%s", gtk_entry_get_text(GTK_ENTRY(obs)));
        orient_label();
        save_settings();
        if (i18n_combo_apply(lang)) i18n_restart_notice(GTK_WINDOW(A.win));
    }
    gtk_widget_destroy(dlg);
}

/* La guía de uso: docs/ayuda/<idioma>.txt, metida en el programa por tools/make_help.sh. */
#include "help_text.h"
static void act_guide(GtkAction *a, gpointer d) { (void)a; (void)d; help_show(GTK_WINDOW(A.win), HELP_DOCS); }

static void act_about(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    const AboutText t = { "uranographia", "Uranographia", APP_VERSION,
        "Star charts and a sky viewer, with tools for observing",
        _("Mapas estelares en la tradición de los atlas clásicos, y el cielo como lo ve una cámara.\n"
                 "\n"
                 "Datos: AT-HYG v3.2 y HYG v4.1 (CC BY-SA 4.0), OpenNGC (CC BY-SA 4.0), d3-celestial (BSD), Gaia DR3, "
                 "ESA/Gaia/DPAC (CC BY-SA 3.0 IGO). Los estilos emulan las convenciones gráficas de atlas clásicos, "
                 "sin afiliación con sus autores ni editoriales.") };
    about_show(GTK_WINDOW(A.win), &t, NULL, NULL, NULL);
}

/* Layers and mirror belong to the map; night vision to the application. */
typedef struct { const char *name; size_t off; } MapFlag;
static const MapFlag MAP_FLAGS[] = {
    { "Mirror", offsetof(MapRecipe, mirror) }, { "Figures", offsetof(MapRecipe, figures) },
    { "MilkyWay", offsetof(MapRecipe, milky_way) }, { "Boundaries", offsetof(MapRecipe, boundaries) },
    { "Grid", offsetof(MapRecipe, grid) }, { "Edge", offsetof(MapRecipe, edge_labels) },
    { "Ecliptic", offsetof(MapRecipe, ecliptic) }, { "GalEq", offsetof(MapRecipe, gal_eq) },
};

static void on_map_flag(GtkToggleAction *t, gpointer d) {
    if (A.updating) return;
    MapRecipe *r = cur_map();
    if (!r) return;
    const MapFlag *f = d;
    if (is_locked()) { sync_actions(); return; }
    *(int *)((char *)r + f->off) = gtk_toggle_action_get_active(t) ? 1 : 0;
    map_changed();
}

static void on_night(GtkToggleAction *t, gpointer d) {
    (void)d;
    if (A.updating) return;
    A.night = gtk_toggle_action_get_active(t);
    apply_theme();
    fill_cards();
    if (A.dial) gtk_widget_queue_draw(A.dial);
    queue_render();
}

static void on_lock(GtkToggleAction *t, gpointer d) {
    (void)d;
    if (A.updating) return;
    MapRecipe *r = cur_map();
    if (!r) return;
    r->locked = gtk_toggle_action_get_active(t);
    say(r->locked ? _(" Mapa bloqueado: se puede mover y acercar, pero no rotar, espejar ni cambiar su estilo o tamaños (L).")
                  : _(" Mapa desbloqueado."));
    map_changed();
}

static void on_full(GtkToggleAction *t, gpointer d) {
    (void)d;
    if (A.updating) return;
    set_full(gtk_toggle_action_get_active(t));
}

static void act_keys(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    const char *text =
        _("Con el foco en el mapa (o en pantalla completa):\n\n"
        "  Flechas        mover la hoja\n"
        "  +  −           acercar / alejar\n"
        "  H  o  0        hoja completa\n"
        "  [  ]           rotar 15°\n"
        "  r  R           rotar 5° (Mayús: al otro lado)\n"
        "  N  S           norte o sur arriba\n"
        "  M              espejo E-O (diagonal)\n"
        "  F              Field / volver a Desk o Color\n"
        "  D  C           Desk, Color\n"
        "  t  T           estrellas más chicas / más grandes\n"
        "  e  E           menos / más estrellas (densidad)\n"
        "  L              candado: congelar el mapa\n"
        "  V  o  F12      visión nocturna\n"
        "  P  o  F11      pantalla completa (Esc para salir)\n"
        "  U              nuevo submapa\n"
        "  I              propiedades del mapa\n"
        "  A X O          texto, marca, círculo de ocular\n"
        "  K              campo de CCD (ancho × alto, ángulo)\n"
        "  J  W           recta (2 clics) / camino con flecha\n"
        "  F2             cambiar entre Mapas y SkyView\n"
        "  B              SkyView: imagen del cielo donde está el puntero\n"
        "  ?              esta ayuda\n\n"
        "Con Ctrl:\n\n"
        "  Ctrl+N         nuevo mapa\n"
        "  Ctrl+O / S     importar / exportar ficha\n"
        "  Ctrl+P         exportar PDF (en SkyView: el campo, para imprimir)\n"
        "  Ctrl+Q         salir\n\n"
        "Ratón: arrastrar mueve, la rueda acerca, Mayús+arrastrar rota,\n"
        "doble clic abre un submapa o vuelve a la hoja completa (SkyView: centra),\n"
        "botón derecho: anotaciones, submapas (SkyView: imágenes del cielo).");
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Teclas"), GTK_WINDOW(A.win), GTK_DIALOG_DESTROY_WITH_PARENT,
                                                 _("_Cerrar"), GTK_RESPONSE_CLOSE, NULL);
    GtkWidget *lab = gtk_label_new(text);
    PangoFontDescription *fd = pango_font_description_from_string("Monospace 9");
    gtk_widget_modify_font(lab, fd); pango_font_description_free(fd);
    gtk_misc_set_padding(GTK_MISC(lab), 14, 12);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), lab, TRUE, TRUE, 0);
    gtk_widget_show_all(dlg);
    gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
}

static void set_version(int v) {
    MapRecipe *r = cur_map();
    if (!r || recipe_version(r) == v) return;
    if (is_locked()) { sync_actions(); return; }
    if (v != 1) A.last_desk = v;
    recipe_set_version(r, v);
    map_changed();
}

/* The Field button on the toolbar: on = Field, off = back to Desk or Color. */
static void on_field_toggle(GtkToggleAction *t, gpointer d) {
    (void)d;
    if (A.updating) return;
    set_version(gtk_toggle_action_get_active(t) ? 1 : A.last_desk);
}

static void on_version_radio(GtkRadioAction *a, GtkRadioAction *cur, gpointer d) {
    (void)a; (void)d;
    if (A.updating) return;
    set_version(gtk_radio_action_get_current_value(cur));
}

static void on_style_radio(GtkRadioAction *a, GtkRadioAction *cur, gpointer d) {
    (void)a; (void)d;
    if (A.updating) return;
    MapRecipe *r = cur_map();
    if (!r) return;
    const Style *st = &A.styles[gtk_radio_action_get_current_value(cur)];
    if (!strcmp(r->style, st->id)) return;
    if (is_locked()) { sync_actions(); return; }
    snprintf(r->style, sizeof r->style, "%s", st->id);
    /* the layers follow the new style's conventions */
    r->figures = st->figures; r->milky_way = strcmp(st->milkyway, "none") != 0;
    r->ecliptic = st->ecliptic; r->gal_eq = st->gal_eq;
    map_changed();
}

static void on_theme_radio(GtkRadioAction *a, GtkRadioAction *cur, gpointer d) {
    (void)a; (void)d;
    if (A.updating) return;
    A.theme = gtk_radio_action_get_current_value(cur);
    apply_theme();
    save_settings();
}

/* Star size: the whole magnitude scale at once (0.6 – 1.8, as on Android). */
static void size_text(double v) { char t[32]; snprintf(t, sizeof t, "×%.2f", v); gtk_label_set_text(GTK_LABEL(A.size_lab), t); }

static void on_size(GtkRange *s, gpointer d) {
    (void)d;
    if (A.updating) return;
    MapRecipe *r = cur_map();
    if (!r) return;
    if (r->locked) { is_locked(); sync_actions(); return; }
    r->size_factor = round(gtk_range_get_value(s) * 100) / 100;
    size_text(r->size_factor);
    queue_render();
}

/* Star density in stars per cm², logarithmic from 0.5 to 6; it snaps to the style's own (the printed atlas). */
#define DLO log(0.5)
#define DHI log(6.0)
static void density_text(const MapRecipe *r) {
    const Style *st = style_by_id(r->style);
    double d = st->density * r->density;
    char t[64];
    if (fabs(r->density - 1) < 0.02) snprintf(t, sizeof t, "%.1f/cm² (%s)", d, st->sigla); else snprintf(t, sizeof t, "%.1f/cm²", d);
    gtk_label_set_text(GTK_LABEL(A.density_lab), t);
}
static double density_pos(const MapRecipe *r) {
    double d = style_by_id(r->style)->density * (r->density > 0 ? r->density : 1);
    return fmin(fmax((log(d) - DLO) / (DHI - DLO), 0), 1);
}

/* The three sliders hang together: the density says how deep the printed plate goes, and the magnitude limit of
   the map is that depth; moving the magnitude moves the density to match (and the other way round). */
static double atlas_mag(const MapRecipe *r) {
    return linked_mag(&A.sky, style_by_id(r->style), r->fov, r->ra, r->dec, 1.0, 30);
}
static double mag_top(const MapRecipe *r) { return fmax(sky_reach(&A.sky), r->mlim); }
static double density_for_mag(const MapRecipe *r, double m) {
    const Style *st = style_by_id(r->style);
    double lo = log(0.5 / st->density), hi = log(6.0 / st->density);
    for (int i = 0; i < 40; i++) {
        double mid = (lo + hi) / 2;
        if (linked_mag(&A.sky, st, r->fov, r->ra, r->dec, exp(mid), 30) < m) lo = mid; else hi = mid;
    }
    return exp(hi);
}
static void mag_text(const MapRecipe *r) {
    char t[64]; snprintf(t, sizeof t, "%.1f (atlas %.1f)", r->mlim, atlas_mag(r));
    gtk_label_set_text(GTK_LABEL(A.mag_lab), t);
}
static void set_mag_range(const MapRecipe *r) {
    A.updating++;
    gtk_range_set_range(GTK_RANGE(A.mag_scale), 3, mag_top(r));
    gtk_scale_clear_marks(GTK_SCALE(A.mag_scale));
    gtk_scale_add_mark(GTK_SCALE(A.mag_scale), fmin(atlas_mag(r), mag_top(r)), GTK_POS_BOTTOM, NULL);
    gtk_range_set_value(GTK_RANGE(A.mag_scale), r->mlim);
    mag_text(r);
    A.updating--;
}

static void on_mag(GtkRange *s, gpointer d) {
    (void)d;
    if (A.updating) return;
    MapRecipe *r = cur_map();
    if (!r) return;
    if (r->locked) { is_locked(); sync_actions(); return; }
    double m = round(gtk_range_get_value(s) * 10) / 10;
    /* snaps to the atlas's own depth */
    if (fabs(m - atlas_mag(r)) < 0.15) m = atlas_mag(r);
    r->mlim = m;
    r->density = density_for_mag(r, m);
    if (fabs(r->density - 1) < 0.03) r->density = 1;
    A.updating++;
    gtk_range_set_value(GTK_RANGE(A.density_scale), density_pos(r));
    A.updating--;
    density_text(r); mag_text(r);
    update_depth_bar();
    queue_render();
}

static void on_density(GtkRange *s, gpointer d) {
    (void)d;
    if (A.updating) return;
    MapRecipe *r = cur_map();
    if (!r) return;
    if (r->locked) { is_locked(); sync_actions(); return; }
    const Style *st = style_by_id(r->style);
    double v = round(exp(DLO + gtk_range_get_value(s) * (DHI - DLO)) * 10) / 10;
    if (fabs(v - st->density) < 0.15) v = st->density;
    r->density = v / st->density;
    r->mlim = linked_mag(&A.sky, st, r->fov, r->ra, r->dec, r->density, mag_top(r));
    density_text(r);
    A.updating++;
    gtk_range_set_value(GTK_RANGE(A.mag_scale), r->mlim);
    A.updating--;
    mag_text(r);
    update_depth_bar();
    queue_render();
}

/* Saved when the slider is let go. */
static gboolean on_slider_release(GtkWidget *w, GdkEventButton *ev, gpointer d) {
    (void)w; (void)ev; (void)d;
    save_maps();
    fill_cards();
    return FALSE;
}

static void step_size(double dv) {
    MapRecipe *r = cur_map();
    if (!r || is_locked()) return;
    r->size_factor = fmin(fmax((r->size_factor > 0 ? r->size_factor : 1) + dv, 0.6), 1.8);
    save_maps(); sync_actions(); queue_render();
}
static void step_density(double dt) {
    MapRecipe *r = cur_map();
    if (!r || is_locked()) return;
    const Style *st = style_by_id(r->style);
    double t = fmin(fmax(density_pos(r) + dt, 0), 1);
    double v = round(exp(DLO + t * (DHI - DLO)) * 10) / 10;
    if (fabs(v - st->density) < 0.15) v = st->density;
    r->density = v / st->density;
    r->mlim = linked_mag(&A.sky, st, r->fov, r->ra, r->dec, r->density, mag_top(r));
    save_maps(); sync_actions(); fill_cards(); queue_render();
}
static void step_mag(double dm) {
    MapRecipe *r = cur_map();
    if (!r || is_locked()) return;
    r->mlim = fmin(fmax(round((r->mlim + dm) * 10) / 10, 3), mag_top(r));
    r->density = density_for_mag(r, r->mlim);
    save_maps(); sync_actions(); fill_cards(); update_depth_bar(); queue_render();
}

/* ---------- the rotation dial ---------- */

static gboolean dial_expose(GtkWidget *w, GdkEventExpose *ev, gpointer d) {
    (void)ev; (void)d;
    GtkAllocation al; gtk_widget_get_allocation(w, &al);
    cairo_t *cr = gdk_cairo_create(gtk_widget_get_window(w));
    GtkStyle *gs = gtk_widget_get_style(w);
    int sens = gtk_widget_is_sensitive(w);
    GdkColor fg = gs->fg[sens ? GTK_STATE_NORMAL : GTK_STATE_INSENSITIVE], base = gs->base[GTK_STATE_NORMAL], dark = gs->dark[GTK_STATE_NORMAL];
    double cx = al.width / 2.0, cy = al.height / 2.0, R = fmin(cx, cy) - 2;
    cairo_arc(cr, cx, cy, R, 0, 2 * M_PI);
    gdk_cairo_set_source_color(cr, &base); cairo_fill_preserve(cr);
    gdk_cairo_set_source_color(cr, &dark); cairo_set_line_width(cr, 1); cairo_stroke(cr);
    gdk_cairo_set_source_color(cr, &fg);
    for (int k = 0; k < 12; k++) {
        double a = k * M_PI / 6, l = k % 3 == 0 ? 0.25 : 0.12;
        cairo_move_to(cr, cx + R * sin(a), cy - R * cos(a));
        cairo_line_to(cr, cx + R * (1 - l) * sin(a), cy - R * (1 - l) * cos(a));
    }
    cairo_set_line_width(cr, 1); cairo_stroke(cr);
    double a = cur_rot() * D2R;
    cairo_set_source_rgb(cr, 0.75, 0.1, 0.1);
    if (A.night) cairo_set_source_rgb(cr, 0.7, 0, 0);
    cairo_set_line_width(cr, 2);
    cairo_move_to(cr, cx, cy); cairo_line_to(cr, cx + R * 0.8 * sin(a), cy - R * 0.8 * cos(a)); cairo_stroke(cr);
    cairo_arc(cr, cx, cy, 2, 0, 2 * M_PI); cairo_fill(cr);
    /* N at the needle's tip */
    PangoLayout *ly = gtk_widget_create_pango_layout(w, "N");
    int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
    double nx = cx + R * 0.45 * sin(a + M_PI / 2.4), ny = cy - R * 0.45 * cos(a + M_PI / 2.4);
    gdk_cairo_set_source_color(cr, &fg);
    cairo_move_to(cr, nx - tw / 2.0, ny - th / 2.0);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);
    cairo_destroy(cr);
    return TRUE;
}

static void dial_set(GtkWidget *w, double x, double y) {
    GtkAllocation al; gtk_widget_get_allocation(w, &al);
    double a = atan2(x - al.width / 2.0, -(y - al.height / 2.0)) / D2R;
    /* 5° steps, so north and south are easy to hit */
    set_rot(round(a / 5) * 5, 0);
}
static gboolean dial_press(GtkWidget *w, GdkEventButton *ev, gpointer d) {
    (void)d;
    if (is_locked()) return TRUE;
    if (ev->type == GDK_2BUTTON_PRESS) { set_rot(0, 1); return TRUE; }
    if (ev->button == 1) dial_set(w, ev->x, ev->y);
    return TRUE;
}
static gboolean dial_motion(GtkWidget *w, GdkEventMotion *ev, gpointer d) {
    (void)d;
    if ((ev->state & GDK_BUTTON1_MASK) && cur_map() && !cur_map()->locked) dial_set(w, ev->x, ev->y);
    return TRUE;
}
static gboolean dial_release(GtkWidget *w, GdkEventButton *ev, gpointer d) { (void)w; (void)ev; (void)d; save_maps(); return TRUE; }
static gboolean dial_scroll(GtkWidget *w, GdkEventScroll *ev, gpointer d) {
    (void)w; (void)d;
    if (is_locked()) return TRUE;
    set_rot(cur_rot() + (ev->direction == GDK_SCROLL_UP ? 5 : -5), 1);
    return TRUE;
}

static void sync_actions(void) {
    A.updating++;
    MapRecipe *r = cur_map();
    const char *need_map[] = { "SaveAs", "ExportPdf", "ExportPng", "ExportCard", "Delete", "Rename", "Props", "NewSub",
                               "ZoomIn", "ZoomOut", "Fit", "RotL", "RotR", "North", "South", "Desk", "Field", "Color",
                               "FieldTog", "StyleMenu", "LayersMenu", "Mirror", "Lock" };
    for (size_t i = 0; i < G_N_ELEMENTS(need_map); i++) {
        GtkAction *a = gtk_action_group_get_action(A.actions, need_map[i]);
        if (a) gtk_action_set_sensitive(a, r != NULL);
    }
    if (A.mode == 1) {   /* SkyView: what belongs to the atlas maps */
        const char *maps_only[] = { "SaveAs", "ExportCard", "Delete", "Rename", "Props", "NewSub" };
        for (size_t i = 0; i < G_N_ELEMENTS(maps_only); i++) {
            GtkAction *a = gtk_action_group_get_action(A.actions, maps_only[i]);
            if (a) gtk_action_set_sensitive(a, FALSE);
        }
    }
    int lk = r && r->locked;
    /* frozen: no rotation, sliders, mirror, style, version or layers; moving and zooming stay */
    const char *frozen[] = { "RotL", "RotR", "North", "South", "Orient", "Desk", "Field", "Color", "FieldTog", "StyleMenu", "LayersMenu", "Mirror", "Props" };
    for (size_t i = 0; i < G_N_ELEMENTS(frozen); i++) {
        GtkAction *a = gtk_action_group_get_action(A.actions, frozen[i]);
        if (a && r) gtk_action_set_sensitive(a, !lk);
    }
    gtk_widget_set_sensitive(A.size_scale, r && !lk);
    gtk_widget_set_sensitive(A.density_scale, r && !lk);
    gtk_widget_set_sensitive(A.mag_scale, r && !lk);
    gtk_widget_set_sensitive(A.dial, r && !lk);
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(gtk_action_group_get_action(A.actions, "Lock")), lk);
    if (r) {
        for (size_t i = 0; i < G_N_ELEMENTS(MAP_FLAGS); i++)
            gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(gtk_action_group_get_action(A.actions, MAP_FLAGS[i].name)),
                                         *(int *)((char *)r + MAP_FLAGS[i].off));
        gtk_radio_action_set_current_value(GTK_RADIO_ACTION(gtk_action_group_get_action(A.actions, "Style0")), style_index(r->style));
        const Style *st = style_by_id(r->style);
        int color = 0;
        for (int i = 0; i < st->npal; i++) if (!strcmp(st->pal[i].id, "deluxe") || !strcmp(st->pal[i].id, "desk")) color = 1;
        gtk_action_set_sensitive(gtk_action_group_get_action(A.actions, "Color"), color);
        gtk_radio_action_set_current_value(GTK_RADIO_ACTION(gtk_action_group_get_action(A.actions, "Desk")), recipe_version(r));
        gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(gtk_action_group_get_action(A.actions, "FieldTog")), recipe_version(r) == 1);
        double sf = r->size_factor > 0 ? r->size_factor : 1;
        gtk_range_set_value(GTK_RANGE(A.size_scale), sf); size_text(sf);
        gtk_range_set_value(GTK_RANGE(A.density_scale), density_pos(r)); density_text(r);
        set_mag_range(r);
        char t[16]; snprintf(t, sizeof t, "%.0f°", r->rot); gtk_label_set_text(GTK_LABEL(A.dial_lab), t);
        if (lk) gtk_action_set_sensitive(gtk_action_group_get_action(A.actions, "Color"), FALSE);
    }
    if (A.mode == 1) sv_checks_sync();
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(gtk_action_group_get_action(A.actions, "Night")), A.night);
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(gtk_action_group_get_action(A.actions, "Full")), A.full);
    if (A.dial) gtk_widget_queue_draw(A.dial);
    gtk_radio_action_set_current_value(GTK_RADIO_ACTION(gtk_action_group_get_action(A.actions, "ThemeSystem")), A.theme);
    A.updating--;
}

static const GtkActionEntry ENTRIES[] = {
    { "FileMenu", NULL, N_("_Archivo"), NULL, NULL, NULL },
    { "New", GTK_STOCK_NEW, N_("_Nuevo mapa…"), "<control>N", N_("Generar un mapa nuevo para una región del cielo (Ctrl+N)"), G_CALLBACK(act_new) },
    { "NewSub", GTK_STOCK_ADD, N_("Nuevo _submapa…"), "<control><shift>N", N_("Mapa más profundo de una parte de este (U)"), G_CALLBACK(act_new_sub) },
    { "Import", GTK_STOCK_OPEN, N_("_Importar fichas…"), "<control>O", N_("Abrir fichas exportadas (también de Android)"), G_CALLBACK(act_import) },
    { "ExportCard", GTK_STOCK_SAVE_AS, N_("Exportar _ficha…"), "<control>S", N_("Guardar el mapa y sus submapas en un archivo para compartir"), G_CALLBACK(act_export_card) },
    { "ExportPdf", GTK_STOCK_PRINT, N_("Exportar _PDF…"), "<control>P", N_("Lámina con referencias (Ctrl+P)"), G_CALLBACK(act_pdf) },
    { "ExportPng", NULL, N_("Exportar _imagen PNG…"), NULL, NULL, G_CALLBACK(act_png) },
    { "Quit", GTK_STOCK_QUIT, N_("_Salir"), "<control>Q", NULL, G_CALLBACK(act_quit) },
    { "MapMenu", NULL, N_("_Mapa"), NULL, NULL, NULL },
    { "Props", GTK_STOCK_PROPERTIES, N_("_Propiedades…"), "<alt>Return", N_("Campo, magnitud, hoja, estilo y capas del mapa"), G_CALLBACK(act_props) },
    { "Rename", NULL, N_("_Renombrar…"), "<shift>F2", NULL, G_CALLBACK(act_rename) },
    { "Delete", GTK_STOCK_DELETE, N_("_Borrar mapa"), "<shift>Delete", NULL, G_CALLBACK(act_delete) },
    { "ClearNotes", GTK_STOCK_CLEAR, N_("Borrar las _anotaciones"), NULL, N_("Borrar todas las anotaciones de este mapa"), G_CALLBACK(act_clear_notes) },
    { "AddMenu", GTK_STOCK_ADD, N_("_Agregar"), NULL, NULL, NULL },
    { "AddText", "ura-add-text", N_("_Texto  (A)"), NULL, N_("Un texto en el centro del mapa (con la tecla A, donde está el puntero)"), G_CALLBACK(act_add_note) },
    { "AddMark", "ura-add-mark", N_("_Marca  (X)"), NULL, N_("Una marca con su texto"), G_CALLBACK(act_add_note) },
    { "AddOcular", "ura-add-ocular", N_("Círculo de _ocular  (O)"), NULL, N_("El campo de un ocular"), G_CALLBACK(act_add_note) },
    { "AddCcd", "ura-add-ccd", N_("Campo de _CCD  (K)"), NULL, N_("El campo de una cámara"), G_CALLBACK(act_add_note) },
    { "AddLine", "ura-add-line", N_("_Recta  (J)"), NULL, N_("Una recta: clic en el otro extremo"), G_CALLBACK(act_add_note) },
    { "AddPath", "ura-add-path", N_("Ca_mino  (W)"), NULL, N_("Un camino de varios tramos: clic en cada punto, Enter para terminar"), G_CALLBACK(act_add_note) },
    { "AddImage", "ura-add-image", N_("_Imagen del cielo  (B)"), NULL, N_("Una imagen del cielo del tamaño de la vista (SkyView)"), G_CALLBACK(act_add_note) },
    { "AddField", "ura-add-field", N_("_Nuevo campo de trabajo"), NULL, N_("Un campo de trabajo con lo que se ve (SkyView)"), G_CALLBACK(act_add_note) },
    { "AddSub", "ura-add-sub", N_("_Submapa  (U)"), NULL, N_("Un mapa más profundo del centro de este"), G_CALLBACK(act_add_note) },
    { "ViewMenu", NULL, N_("_Ver"), NULL, NULL, NULL },
    { "StyleMenu", NULL, N_("_Estilo"), NULL, NULL, NULL },
    { "LayersMenu", NULL, N_("_Capas"), NULL, NULL, NULL },
    { "ThemeMenu", NULL, N_("_Aspecto de la ventana"), NULL, NULL, NULL },
    { "ZoomIn", GTK_STOCK_ZOOM_IN, N_("_Acercar"), "<control>plus", N_("Acercar (+)"), G_CALLBACK(act_zoom_in) },
    { "ZoomOut", GTK_STOCK_ZOOM_OUT, N_("A_lejar"), "<control>minus", N_("Alejar (−)"), G_CALLBACK(act_zoom_out) },
    { "Fit", GTK_STOCK_ZOOM_FIT, N_("_Hoja completa"), "<control>0", N_("Ver la hoja entera (H)"), G_CALLBACK(act_fit) },
    { "RotL", "ura-rot-l", N_("Rotar en sentido _antihorario"), "<control>bracketleft", N_("Rotar 15° en sentido antihorario ([)"), G_CALLBACK(act_rot_l) },
    { "RotR", "ura-rot-r", N_("Rotar en sentido _horario"), "<control>bracketright", N_("Rotar 15° en sentido horario (])"), G_CALLBACK(act_rot_r) },
    { "North", GTK_STOCK_GOTO_TOP, N_("_Norte arriba"), NULL, N_("Norte arriba"), G_CALLBACK(act_north) },
    { "South", GTK_STOCK_GOTO_BOTTOM, N_("_Sur arriba"), NULL, N_("Sur arriba"), G_CALLBACK(act_south) },
    { "Orient", "ura-orient", N_("_Orientar (norte o sur arriba)"), "Home", N_("Norte o sur arriba, según Preferencias (Inicio)"), G_CALLBACK(act_orient) },
    { "Prefs", GTK_STOCK_PREFERENCES, N_("Pre_ferencias…"), NULL, N_("Orientación, observador"), G_CALLBACK(act_prefs) },
    { "CatMenu", NULL, N_("_Catálogos"), NULL, NULL, NULL },
    { "Packs", GTK_STOCK_HARDDISK, N_("_Repositorio de estrellas…"), "<control>R", N_("Bajar o borrar paquetes de estrellas débiles (Gaia DR3)"), G_CALLBACK(act_packs) },
    { "HelpMenu", NULL, N_("Ay_uda"), NULL, NULL, NULL },
    { "Guide", GTK_STOCK_HELP, N_("_Guía de uso"), NULL, NULL, G_CALLBACK(act_guide) },
    { "Keys", NULL, N_("_Teclas…"), "F1", N_("Todas las teclas"), G_CALLBACK(act_keys) },
    { "About", GTK_STOCK_ABOUT, N_("_Acerca de…"), NULL, NULL, G_CALLBACK(act_about) },
};

static const GtkToggleActionEntry TOGGLES[] = {
    { "Mirror", "ura-mirror", N_("_Espejo E-O (diagonal)"), "<control>m", N_("Imagen especular, como con un espejo diagonal (M)"), NULL, FALSE },
    { "Night", "ura-night", N_("Visión _nocturna"), "F12", N_("Rojo sobre negro en toda la aplicación (V o F12)"), NULL, FALSE },
    { "FieldTog", "ura-field", "Field", NULL, N_("Versión Field (blanco sobre negro); otra vez para volver (F)"), NULL, FALSE },
    { "Lock", "ura-lock", N_("_Candado"), "<control>l", N_("Congelar el mapa: se puede mover y acercar, pero no rotar, espejar ni cambiar (L)"), NULL, FALSE },
    { "Full", GTK_STOCK_FULLSCREEN, N_("_Pantalla completa"), "F11", N_("Solo el mapa, con controles mínimos (P o F11; Esc para salir)"), NULL, FALSE },
    { "Figures", NULL, N_("_Figuras de las constelaciones"), NULL, NULL, NULL, FALSE },
    { "MilkyWay", NULL, N_("_Vía Láctea"), NULL, NULL, NULL, TRUE },
    { "Boundaries", NULL, N_("_Límites de constelaciones"), NULL, NULL, NULL, TRUE },
    { "Grid", NULL, N_("_Grilla de coordenadas"), NULL, NULL, NULL, TRUE },
    { "Edge", NULL, N_("_Coordenadas en el borde"), NULL, NULL, NULL, TRUE },
    { "Ecliptic", NULL, N_("_Eclíptica"), NULL, NULL, NULL, FALSE },
    { "GalEq", NULL, N_("Ecuador _galáctico"), NULL, NULL, NULL, FALSE },
};

static const GtkRadioActionEntry VERSIONS[] = {
    { "Desk", NULL, N_("_Desk (negro sobre blanco)"), "<control>d", N_("Versión de escritorio"), 0 },
    { "Field", NULL, N_("_Field (blanco sobre negro)"), "<control>e", N_("Versión de campo"), 1 },
    { "Color", NULL, N_("_Color (edición en colores)"), "<control>k", N_("Edición en colores del atlas, si la tiene"), 2 },
};
static const GtkRadioActionEntry THEMES[] = {
    { "ThemeSystem", NULL, N_("Tema del _sistema"), NULL, NULL, 0 },
    { "ThemeClassic", NULL, N_("_Clásico Unix (Motif / NeXT)"), NULL, NULL, 1 },
};

static const char *UI =
    "<ui>"
    " <menubar name='Menu'>"
    "  <menu action='FileMenu'><menuitem action='New'/><menuitem action='NewSub'/><separator/>"
    "   <menuitem action='Import'/><menuitem action='ExportCard'/><separator/>"
    "   <menuitem action='ExportPdf'/><menuitem action='ExportPng'/><separator/><menuitem action='Quit'/></menu>"
    "  <menu action='MapMenu'><menu action='AddMenu'><menuitem action='AddText'/><menuitem action='AddMark'/><menuitem action='AddOcular'/><menuitem action='AddCcd'/><menuitem action='AddLine'/><menuitem action='AddPath'/><separator/><menuitem action='AddImage'/><menuitem action='AddField'/><menuitem action='AddSub'/></menu><separator/><menuitem action='Props'/><menuitem action='Rename'/><separator/><menuitem action='ClearNotes'/><separator/><menuitem action='Delete'/></menu>"
    "  <menu action='ViewMenu'><menu action='StyleMenu'><placeholder name='Styles'/></menu>"
    "   <separator/><menuitem action='Desk'/><menuitem action='Field'/><menuitem action='Color'/><menuitem action='Night'/><separator/>"
    "   <menu action='LayersMenu'><menuitem action='Figures'/><menuitem action='MilkyWay'/><menuitem action='Boundaries'/>"
    "    <menuitem action='Grid'/><menuitem action='Edge'/><menuitem action='Ecliptic'/><menuitem action='GalEq'/></menu>"
    "   <menuitem action='Mirror'/><menuitem action='Lock'/><menuitem action='Full'/><separator/>"
    "   <menuitem action='ZoomIn'/><menuitem action='ZoomOut'/><menuitem action='Fit'/><separator/>"
    "   <menuitem action='RotL'/><menuitem action='RotR'/><menuitem action='Orient'/><menuitem action='North'/><menuitem action='South'/><separator/>"
    "   <menu action='ThemeMenu'><menuitem action='ThemeSystem'/><menuitem action='ThemeClassic'/></menu><separator/>"
    "   <menuitem action='Prefs'/></menu>"
    "  <menu action='CatMenu'><menuitem action='Packs'/></menu>"
    "  <menu action='HelpMenu'><menuitem action='Guide'/><menuitem action='Keys'/><menuitem action='About'/></menu>"
    " </menubar>"
    " <toolbar name='Tools'>"
    "  <toolitem action='New'/><toolitem action='NewSub'/><toolitem action='ExportPdf'/><separator/>"
    "  <toolitem action='ZoomIn'/><toolitem action='ZoomOut'/><toolitem action='Fit'/><separator/>"
    "  <toolitem action='RotL'/><toolitem action='RotR'/><toolitem action='Orient'/><separator/>"
    "  <toolitem action='Mirror'/><toolitem action='FieldTog'/><toolitem action='Lock'/><toolitem action='Night'/><toolitem action='Full'/>"
    " </toolbar>"
    " <popup name='CardMenu'><menuitem action='Props'/><menuitem action='Rename'/><menuitem action='NewSub'/><separator/>"
    "  <menuitem action='ExportPdf'/><menuitem action='ExportCard'/><separator/><menuitem action='Delete'/></popup>"
    "</ui>";

/* ---------- icons, drawn with Cairo so the app needs no icon theme ---------- */

/* What can be added to a map, for the menus: annotations (orange: to measure and mark), pictures and fields. */
static void ink(cairo_t *cr) { cairo_set_source_rgb(cr, 0.1, 0.1, 0.15); }
static void orange(cairo_t *cr) { cairo_set_source_rgb(cr, 0.95, 0.5, 0.1); }
static void icon_add_text(cairo_t *cr) {
    orange(cr); cairo_set_line_width(cr, 2.2); cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, 5, 20); cairo_line_to(cr, 12, 3.5); cairo_line_to(cr, 19, 20); cairo_stroke(cr);
    cairo_move_to(cr, 7.8, 14); cairo_line_to(cr, 16.2, 14); cairo_stroke(cr);
}
static void icon_add_mark(cairo_t *cr) {
    orange(cr); cairo_set_line_width(cr, 2.4); cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, 6, 6); cairo_line_to(cr, 18, 18); cairo_move_to(cr, 18, 6); cairo_line_to(cr, 6, 18); cairo_stroke(cr);
}
static void icon_add_ocular(cairo_t *cr) {
    orange(cr); cairo_set_line_width(cr, 1.6); cairo_arc(cr, 12, 12, 8.5, 0, 2 * M_PI); cairo_stroke(cr);
    ink(cr); cairo_arc(cr, 10, 10, 1.4, 0, 2 * M_PI); cairo_fill(cr); cairo_arc(cr, 15, 14, 0.9, 0, 2 * M_PI); cairo_fill(cr);
}
static void icon_add_ccd(cairo_t *cr) {
    orange(cr); cairo_set_line_width(cr, 1.6); cairo_rectangle(cr, 3.5, 6.5, 17, 11); cairo_stroke(cr);
    ink(cr); cairo_arc(cr, 9, 11, 1.3, 0, 2 * M_PI); cairo_fill(cr); cairo_arc(cr, 15.5, 13.5, 0.9, 0, 2 * M_PI); cairo_fill(cr);
}
static void icon_add_line(cairo_t *cr) {
    orange(cr); cairo_set_line_width(cr, 1.6); cairo_move_to(cr, 4.5, 19.5); cairo_line_to(cr, 19.5, 4.5); cairo_stroke(cr);
    ink(cr); cairo_arc(cr, 4.5, 19.5, 2, 0, 2 * M_PI); cairo_fill(cr); cairo_arc(cr, 19.5, 4.5, 2, 0, 2 * M_PI); cairo_fill(cr);
}
static void icon_add_path(cairo_t *cr) {
    orange(cr); cairo_set_line_width(cr, 1.6); cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, 3.5, 18); cairo_line_to(cr, 9, 8); cairo_line_to(cr, 14.5, 15); cairo_line_to(cr, 20.5, 5); cairo_stroke(cr);
    ink(cr); double p[4][2] = { {3.5, 18}, {9, 8}, {14.5, 15}, {20.5, 5} };
    for (int i = 0; i < 4; i++) { cairo_new_path(cr); cairo_arc(cr, p[i][0], p[i][1], 1.5, 0, 2 * M_PI); cairo_fill(cr); }
}
static void icon_add_image(cairo_t *cr) {
    cairo_set_source_rgb(cr, 0.12, 0.16, 0.3); cairo_rectangle(cr, 2.5, 4.5, 19, 15); cairo_fill_preserve(cr);
    ink(cr); cairo_set_line_width(cr, 1); cairo_stroke(cr);
    cairo_set_source_rgba(cr, 0.6, 0.45, 0.75, 0.8); cairo_arc(cr, 14, 12, 4.5, 0, 2 * M_PI); cairo_fill(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    double st[][3] = { {6, 8, 1.1}, {17, 7, 0.8}, {14, 12, 1.4}, {7, 16, 0.8} };
    for (int i = 0; i < 4; i++) { cairo_new_path(cr); cairo_arc(cr, st[i][0], st[i][1], st[i][2], 0, 2 * M_PI); cairo_fill(cr); }
}
static void icon_add_sub(cairo_t *cr) {
    ink(cr); cairo_set_line_width(cr, 1.2); cairo_rectangle(cr, 2.5, 3.5, 19, 17); cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.2, 0.4, 0.9); cairo_set_line_width(cr, 1.6); cairo_rectangle(cr, 11.5, 11.5, 7, 6); cairo_stroke(cr);
    ink(cr); cairo_arc(cr, 7, 8, 1.2, 0, 2 * M_PI); cairo_fill(cr);
}
static void icon_add_field(cairo_t *cr) {
    ink(cr); cairo_set_line_width(cr, 1.2); cairo_rectangle(cr, 2.5, 5.5, 14, 11); cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.1, 0.55, 0.2); cairo_set_line_width(cr, 2.2);
    cairo_move_to(cr, 18, 12); cairo_line_to(cr, 18, 22); cairo_move_to(cr, 13, 17); cairo_line_to(cr, 23, 17); cairo_stroke(cr);
}

static void icon_mirror(cairo_t *cr) {
    cairo_set_line_width(cr, 1.2);
    cairo_set_source_rgb(cr, 0.15, 0.15, 0.2);
    cairo_move_to(cr, 10.5, 4); cairo_line_to(cr, 3, 18); cairo_line_to(cr, 10.5, 18); cairo_close_path(cr); cairo_fill(cr);
    cairo_move_to(cr, 13.5, 4); cairo_line_to(cr, 21, 18); cairo_line_to(cr, 13.5, 18); cairo_close_path(cr); cairo_stroke(cr);
    double d[2] = { 2, 1.5 }; cairo_set_dash(cr, d, 2, 0);
    cairo_move_to(cr, 12, 1); cairo_line_to(cr, 12, 22); cairo_stroke(cr);
}
static void icon_field(cairo_t *cr) {
    cairo_set_source_rgb(cr, 0.05, 0.05, 0.08); cairo_rectangle(cr, 2.5, 3.5, 19, 17); cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5); cairo_set_line_width(cr, 1); cairo_stroke(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    double st[][3] = { {7, 8, 1.8}, {15, 7, 1.1}, {11, 13, 2.4}, {18, 15, 1.3}, {6, 16, 0.9}, {16, 11, 0.7} };
    for (int i = 0; i < 6; i++) { cairo_new_path(cr); cairo_arc(cr, st[i][0], st[i][1], st[i][2], 0, 2 * M_PI); cairo_fill(cr); }
}
static void icon_night(cairo_t *cr) {
    cairo_set_source_rgb(cr, 0.75, 0.05, 0.05);
    cairo_arc(cr, 12, 12, 8.5, 0, 2 * M_PI);
    cairo_new_sub_path(cr); cairo_arc_negative(cr, 16, 9, 7.5, 2 * M_PI, 0);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD); cairo_fill(cr);
}

/* A circular arrow: dir 1 clockwise, −1 anticlockwise. */
static void icon_rot(cairo_t *cr, int dir) {
    cairo_set_source_rgb(cr, 0.2, 0.3, 0.5);
    cairo_set_line_width(cr, 2.2);
    double a0 = -M_PI / 2 + dir * 0.5, a1 = a0 + dir * 4.6;
    cairo_new_path(cr);
    if (dir > 0) cairo_arc(cr, 12, 12, 7.5, a0, a1); else cairo_arc_negative(cr, 12, 12, 7.5, a0, a1);
    cairo_stroke(cr);
    /* arrow head at the end, pointing along the turn */
    double ex = 12 + 7.5 * cos(a1), ey = 12 + 7.5 * sin(a1);
    double tx = -sin(a1) * dir, ty = cos(a1) * dir;     /* tangent in the direction of motion */
    double nx = cos(a1), ny = sin(a1);
    cairo_move_to(cr, ex + tx * 4.5, ey + ty * 4.5);
    cairo_line_to(cr, ex + nx * 3.2 - tx * 0.5, ey + ny * 3.2 - ty * 0.5);
    cairo_line_to(cr, ex - nx * 3.2 - tx * 0.5, ey - ny * 3.2 - ty * 0.5);
    cairo_close_path(cr); cairo_fill(cr);
}
static void icon_rot_l(cairo_t *cr) { icon_rot(cr, -1); }
static void icon_rot_r(cairo_t *cr) { icon_rot(cr, 1); }

static void icon_lock(cairo_t *cr) {
    cairo_set_source_rgb(cr, 0.2, 0.2, 0.25);
    cairo_set_line_width(cr, 2.4);
    cairo_arc(cr, 12, 10, 5, M_PI, 2 * M_PI); cairo_line_to(cr, 17, 12); cairo_move_to(cr, 7, 12); cairo_line_to(cr, 7, 10);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.78, 0.6, 0.15);
    cairo_rectangle(cr, 4.5, 11.5, 15, 10); cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.35, 0.25, 0.05); cairo_set_line_width(cr, 1); cairo_stroke(cr);
    cairo_arc(cr, 12, 15.5, 1.6, 0, 2 * M_PI); cairo_fill(cr);
    cairo_rectangle(cr, 11.3, 15.5, 1.4, 3.5); cairo_fill(cr);
}

/* A compass needle: red half up. */
static void icon_orient(cairo_t *cr) {
    cairo_set_source_rgb(cr, 0.3, 0.3, 0.35);
    cairo_set_line_width(cr, 1.2);
    cairo_arc(cr, 12, 12, 9.5, 0, 2 * M_PI); cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.8, 0.12, 0.1);
    cairo_move_to(cr, 12, 3.5); cairo_line_to(cr, 15, 12); cairo_line_to(cr, 9, 12); cairo_close_path(cr); cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.35, 0.35, 0.4);
    cairo_move_to(cr, 12, 20.5); cairo_line_to(cr, 15, 12); cairo_line_to(cr, 9, 12); cairo_close_path(cr); cairo_fill(cr);
}

static void register_icons(void) {
    static const SculptorIcon I[] = { { "ura-mirror", icon_mirror }, { "ura-field", icon_field }, { "ura-night", icon_night }, { "ura-lock", icon_lock },
                                      { "ura-rot-l", icon_rot_l }, { "ura-rot-r", icon_rot_r }, { "ura-orient", icon_orient },
                                      { "ura-add-text", icon_add_text }, { "ura-add-mark", icon_add_mark }, { "ura-add-ocular", icon_add_ocular },
                                      { "ura-add-ccd", icon_add_ccd }, { "ura-add-line", icon_add_line }, { "ura-add-path", icon_add_path },
                                      { "ura-add-image", icon_add_image }, { "ura-add-sub", icon_add_sub }, { "ura-add-field", icon_add_field } };
    sculptor_icons_add(I, (int)G_N_ELEMENTS(I));
}

/* ---------- window ---------- */

static GtkWidget *scrolled(GtkWidget *child) {
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sw), child);
    return sw;
}

static GtkWidget *framed(const char *title, GtkWidget *child) {
    GtkWidget *f = gtk_frame_new(title);
    gtk_frame_set_shadow_type(GTK_FRAME(f), GTK_SHADOW_ETCHED_IN);
    if (GTK_IS_CONTAINER(child)) gtk_container_set_border_width(GTK_CONTAINER(child), 2);
    gtk_container_add(GTK_CONTAINER(f), child);
    return f;
}

/* ---------- SkyView ---------- */

static const char *SV_HELP =
    N_("<b>SkyView</b>: todo el cielo, en la proyección de una cámara (gnomónica). Arrastrar mueve el cielo · rueda cambia el "
    "campo · doble clic centra · Mayús+arrastrar rota.\n"
    "Botón derecho: imagen del cielo (DSS) del campo, ocular (O), CCD (K), recta (J), camino (W), texto (A) · "
    "B baja la imagen donde está el puntero · F2 vuelve a Mapas");

static void sv_defaults(MapRecipe *r) {
    memset(r, 0, sizeof *r);
    r->id = r->created = 1;
    snprintf(r->name, sizeof r->name, "SkyView");
    snprintf(r->style, sizeof r->style, "sa2k");
    r->ra = 83.82; r->dec = -5.39; r->fov = 3; r->field = 1;   /* the Orion Nebula, white stars on black */
    r->mlim = 30;   /* as deep as the catalogues go (cut to them at start); the density keeps wide fields readable */
    r->density = 1; r->size_factor = 1; r->bright_soft = 0.25;
    r->grid = r->boundaries = r->milky_way = r->edge_labels = r->ecliptic = 1;
    r->aspect = ASPECT_LANDSCAPE;
}

/* "2.5" or "2.5°" degrees, "30'" or "30′" arcmin. */
static double parse_fov(const char *s) {
    char *e; double v = g_ascii_strtod(s, &e);
    if (e == s || v <= 0) return 0;
    while (*e == ' ') e++;
    if (*e == '\'' || !strncmp(e, "′", strlen("′"))) v /= 60;
    return v;
}

static void fov_text(double fov, char *o, size_t n) {
    if (fov >= 1) snprintf(o, n, "%.2f°", fov); else snprintf(o, n, "%.1f′", fov * 60);
}

static void cat_status(void);

static void on_catalog_arrived(void) { cat_status(); queue_render(); }

/* The circle of sky the window shows. */
static void sv_circle(double *ra, double *dec, double *r) {
    *ra = A.sv.ra; *dec = A.sv.dec;
    double cra, cdec; proj_inv(&A.proj, 0, 0, &cra, &cdec);
    *r = ang_sep(A.sv.ra, A.sv.dec, cra, cdec);
}

static gboolean sv_settle(gpointer d) {
    (void)d;
    A.sv_timer = 0;
    if (A.img_w > 0) { double ra, dec, r; sv_circle(&ra, &dec, &r); vizier_update(ra, dec, r, on_catalog_arrived); }
    sv_refine_image();
    cat_status();
    save_sv();
    return FALSE;
}

/* The view moved: draw now; the object list and the saved state follow when it stops. */
static void sv_moved(void) {
    MapRecipe *r = &A.sv;
    r->ra = norm360(r->ra);
    if (r->dec > 90) r->dec = 90; if (r->dec < -90) r->dec = -90;
    if (A.sv_fov && !A.updating) {
        GtkWidget *f = gtk_window_get_focus(GTK_WINDOW(A.win));
        if (f != A.sv_fov) { char t[32]; fov_text(r->fov, t, sizeof t); gtk_entry_set_text(GTK_ENTRY(A.sv_fov), t); }
    }
    queue_render();
    if (A.sv_timer) g_source_remove(A.sv_timer);
    A.sv_timer = g_timeout_add(350, sv_settle, NULL);
}

static void sv_goto(void) {
    const char *q = gtk_entry_get_text(GTK_ENTRY(A.sv_entry));
    double fov = parse_fov(gtk_entry_get_text(GTK_ENTRY(A.sv_fov)));
    double ra, dec;
    if (q[0]) {
        if (!parse_coords(q, &ra, &dec)) {
            Target t[1];
            if (sky_search(&A.sky, q, t, 1) < 1) {
                char m[200]; snprintf(m, sizeof m, _(" No encontré «%s». Probá un nombre (M42, alfa Cen) o coordenadas: 05 35 17 -05 23"), q);
                say(m); return;
            }
            ra = t[0].ra; dec = t[0].dec;
        }
        A.sv.ra = ra; A.sv.dec = dec;
    }
    if (fov > 0) A.sv.fov = fmin(fmax(fov, 0.05), 100);
    A.has_sel = 0;
    sv_moved();
    gtk_widget_grab_focus(A.area);
}
static void on_sv_go(GtkWidget *w, gpointer d) { (void)w; (void)d; sv_goto(); }

/* ----- work fields ----- */

enum { FC_TEXT, FC_ID, FC_N };

static void fill_fields(void) {
    if (!A.fields_store) return;
    A.updating++;
    gtk_list_store_clear(A.fields_store);
    GtkTreeIter sel; int have = 0;
    for (int i = A.fields.n - 1; i >= 0; i--) {   /* the newest first */
        const MapRecipe *f = &A.fields.items[i];
        char ra[32], de[32], fv[32]; fmt_ra(f->ra, ra, sizeof ra); fmt_dec(f->dec, de, sizeof de); fov_text(f->fov, fv, sizeof fv);
        int nn = f->notes ? f->notes->n : 0;
        char *ne = g_markup_escape_text(f->name, -1);
        char nnote[48]; snprintf(nnote, sizeof nnote, ngettext("%d anotación", "%d anotaciones", nn), nn);
        char *t = g_strdup_printf("<b>%s</b>\n<small>%s  %s · %s%s%s</small>", ne, ra, de, fv,
                                  nn ? " · " : "", nn ? nnote : "");
        GtkTreeIter it; gtk_list_store_append(A.fields_store, &it);
        gtk_list_store_set(A.fields_store, &it, FC_TEXT, t, FC_ID, (gint64)f->id, -1);
        if (f->id == A.cur_field) { sel = it; have = 1; }
        g_free(t); g_free(ne);
    }
    GtkTreeSelection *s = gtk_tree_view_get_selection(GTK_TREE_VIEW(A.fields_view));
    if (have) gtk_tree_selection_select_iter(s, &sel); else gtk_tree_selection_unselect_all(s);
    A.updating--;
}

static void open_field(long long id) {
    MapRecipe *f = maps_get(&A.fields, id);
    if (!f) return;
    A.sv = *f;   /* the notes are shared: what is added on the screen goes to the field */
    A.cur_field = id;
    A.has_sel = 0; A.drawing = 0;
    sync_actions();
    sv_moved();
    save_settings();
}

static void on_field_selected(GtkTreeSelection *sel, gpointer d) {
    (void)d;
    if (A.updating) return;
    GtkTreeModel *m; GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &m, &it)) return;
    gint64 id; gtk_tree_model_get(m, &it, FC_ID, &id, -1);
    if (id != A.cur_field) open_field(id);
}

/* Saves what is on the screen: into the open field, or as a new one. */
static void save_field(int as_new) {
    MapRecipe *f = A.cur_field ? maps_get(&A.fields, A.cur_field) : NULL;
    if (f && !as_new) {
        long long id = f->id, created = f->created; char name[96]; snprintf(name, sizeof name, "%s", f->name);
        *f = A.sv; f->id = id; f->created = created; snprintf(f->name, sizeof f->name, "%s", name);
    } else {
        char def[96];
        const char *con = sky_constellation_at(&A.sky, A.sv.ra, A.sv.dec);
        snprintf(def, sizeof def, _("Campo %d%s%s"), A.fields.n + 1, con[0] ? " · " : "", con);
        char *t = ask_text(_("Guardar campo de trabajo"), _("Nombre:"), def);
        if (!t || !*t) { g_free(t); return; }
        A.sv.id = A.sv.created = now_ms();
        snprintf(A.sv.name, sizeof A.sv.name, "%s", t); g_free(t);
        if (as_new && A.sv.notes) {   /* the new field keeps a copy of the annotations, the old one its own */
            NoteList *c = calloc(1, sizeof(NoteList));
            for (int i = 0; i < A.sv.notes->n; i++) {
                Note n = A.sv.notes->items[i];
                if (n.npts) { n.pts = malloc(sizeof(double) * 2 * (size_t)n.npts); memcpy(n.pts, A.sv.notes->items[i].pts, sizeof(double) * 2 * (size_t)n.npts); }
                notes_add(c, &n);
            }
            A.sv.notes = c;
        }
        if (as_new && A.sv.images) {   /* the pictures too: the same files, a list of its own */
            ImageList *c = NULL;
            for (int i = 0; i < A.sv.images->n; i++) {
                SkyImage im = A.sv.images->items[i]; im.surf = NULL;
                if (!im.pending) skyimg_list_add(&c, &im);
            }
            A.sv.images = c;
        }
        maps_put(&A.fields, &A.sv);
        A.cur_field = A.sv.id;
    }
    char *dir = g_path_get_dirname(A.fields_path); mkdirs(dir); g_free(dir);
    maps_save(&A.fields, A.fields_path);
    save_sv(); save_settings();
    fill_fields();
    say(_(" Campo guardado."));
    update_status(0, 0, 0);
}
static void on_field_save(GtkWidget *w, gpointer d) { (void)w; save_field(GPOINTER_TO_INT(d)); }

static void on_field_delete(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    GtkTreeModel *m; GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(A.fields_view)), &m, &it)) return;
    gint64 id; gtk_tree_model_get(m, &it, FC_ID, &id, -1);
    MapRecipe *f = maps_get(&A.fields, id);
    if (!f) return;
    GtkWidget *q = gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                                          _("¿Borrar el campo de trabajo «%s»?"), f->name);
    gtk_dialog_add_buttons(GTK_DIALOG(q), _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Borrar"), GTK_RESPONSE_OK, NULL);
    int ok = gtk_dialog_run(GTK_DIALOG(q)) == GTK_RESPONSE_OK;
    gtk_widget_destroy(q);
    if (!ok) return;
    maps_delete(&A.fields, id);
    if (id == A.cur_field) {   /* its annotations go with it; the view stays where it is */
        A.cur_field = 0; A.sv.notes = NULL; A.sv.images = NULL; snprintf(A.sv.name, sizeof A.sv.name, "SkyView");
    }
    maps_save(&A.fields, A.fields_path);
    save_sv(); save_settings();
    fill_fields(); queue_render(); update_status(0, 0, 0);
}

/* A blank work field where the view is. */
static void sv_new_field(void) {
    A.cur_field = 0; A.sv.notes = NULL; A.sv.images = NULL; A.has_sel = 0;
    snprintf(A.sv.name, sizeof A.sv.name, "SkyView");
    fill_fields(); save_sv(); save_settings(); queue_render(); update_status(0, 0, 0);
}

static void on_mode_page(GtkNotebook *nb, gpointer page, guint num, gpointer d) {
    (void)nb; (void)page; (void)d;
    int m = num == 1;
    if (m == A.mode) return;
    A.mode = m;
    A.has_sel = 0; A.drawing = 0; A.dragging = A.rotating = 0;
    info_set(A.mode == 1 ? _(SV_HELP) : (cur_map() ? _(INFO_HELP) : ""));
    side_for_mode();
    sync_actions();
    if (A.mode == 1) sv_moved(); else { fill_objects(); queue_render(); }
    update_status(0, 0, 0);
    save_settings();
}

static GtkWidget *build_sv_pane(void) {
    GtkWidget *box = gtk_vbox_new(FALSE, 4);
    gtk_container_set_border_width(GTK_CONTAINER(box), 4);
    GtkWidget *t = gtk_table_new(2, 3, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4); gtk_table_set_row_spacings(GTK_TABLE(t), 3);
    A.sv_entry = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(A.sv_entry), 8);
    gtk_widget_set_tooltip_text(A.sv_entry, _("Un objeto o coordenadas: M42, NGC 3372, alfa Cen, 05 35 17 -05 23, 83.82 -5.39"));
    g_signal_connect(A.sv_entry, "activate", G_CALLBACK(on_sv_go), NULL);
    A.sv_fov = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(A.sv_fov), 6);
    gtk_widget_set_tooltip_text(A.sv_fov, _("Ancho del campo: 2.5 (grados) o 30' (minutos de arco)"));
    g_signal_connect(A.sv_fov, "activate", G_CALLBACK(on_sv_go), NULL);
    GtkWidget *go = gtk_button_new_with_mnemonic(_("_Ir"));
    g_signal_connect(go, "clicked", G_CALLBACK(on_sv_go), NULL);
    GtkWidget *la = gtk_label_new(_("Ir a:")), *lb = gtk_label_new(_("Campo:"));
    gtk_misc_set_alignment(GTK_MISC(la), 1, 0.5); gtk_misc_set_alignment(GTK_MISC(lb), 1, 0.5);
    gtk_table_attach(GTK_TABLE(t), la, 0, 1, 0, 1, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(t), A.sv_entry, 1, 3, 0, 1, GTK_FILL | GTK_EXPAND, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(t), lb, 0, 1, 1, 2, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(t), A.sv_fov, 1, 2, 1, 2, GTK_FILL | GTK_EXPAND, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(t), go, 2, 3, 1, 2, GTK_FILL, 0, 0, 0);
    gtk_box_pack_start(GTK_BOX(box), t, FALSE, FALSE, 0);

    GtkWidget *lf = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(lf), _("<b>Campos de trabajo</b>"));
    gtk_misc_set_alignment(GTK_MISC(lf), 0, 0.5);
    gtk_box_pack_start(GTK_BOX(box), lf, FALSE, FALSE, 4);
    A.fields_store = gtk_list_store_new(FC_N, G_TYPE_STRING, G_TYPE_INT64);
    A.fields_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(A.fields_store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(A.fields_view), FALSE);
    gtk_tree_view_set_rules_hint(GTK_TREE_VIEW(A.fields_view), TRUE);
    GtkCellRenderer *tr = gtk_cell_renderer_text_new();
    g_object_set(tr, "ellipsize", PANGO_ELLIPSIZE_END, "ypad", 2, NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(A.fields_view), gtk_tree_view_column_new_with_attributes("", tr, "markup", FC_TEXT, NULL));
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(A.fields_view)), "changed", G_CALLBACK(on_field_selected), NULL);
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(A.fields_view), FALSE);
    gtk_box_pack_start(GTK_BOX(box), scrolled(A.fields_view), TRUE, TRUE, 0);
    GtkWidget *bb = gtk_hbox_new(TRUE, 4);
    GtkWidget *b1 = gtk_button_new_with_mnemonic(C_("campo de trabajo", "_Guardar")), *b2 = gtk_button_new_with_mnemonic(C_("campo de trabajo", "_Nuevo…")), *b3 = gtk_button_new_with_mnemonic(C_("campo de trabajo", "_Borrar"));
    gtk_widget_set_tooltip_text(b1, _("Guardar lo que se ve en el campo abierto (o en uno nuevo si no hay ninguno)"));
    gtk_widget_set_tooltip_text(b2, _("Guardar lo que se ve como un campo de trabajo nuevo"));
    g_signal_connect(b1, "clicked", G_CALLBACK(on_field_save), GINT_TO_POINTER(0));
    g_signal_connect(b2, "clicked", G_CALLBACK(on_field_save), GINT_TO_POINTER(1));
    g_signal_connect(b3, "clicked", G_CALLBACK(on_field_delete), NULL);
    gtk_box_pack_start(GTK_BOX(bb), b1, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bb), b2, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bb), b3, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), bb, FALSE, FALSE, 0);
    return box;
}

/* ----- the sky photographs (DSS) ----- */

static void sv_backdrop(cairo_t *cr, const Proj *p, double w, double h, void *ud) {
    (void)ud;
    skyimg_draw(cr, p, w, h, A.sv.images, A.img_variant);
}

static void sv_backdrop_opts(ChartOpts *o) {
    if (A.img_variant != SKYIMG_PRINT) A.img_variant = A.night ? SKYIMG_NIGHT : SKYIMG_NORMAL;
    if (A.sv.images && A.sv.images->n) { o->backdrop = sv_backdrop; o->backdrop_ud = NULL; }
}

/* A picture has arrived (or not): in whatever field it was asked for. */
static void on_image_done(const char *file, int ok, void *ud) {
    (void)ud;
    ImageList *lists[1 + 4096]; int nl = 0;
    if (A.sv.images) lists[nl++] = A.sv.images;
    for (int i = 0; i < A.fields.n && nl < 4096; i++) if (A.fields.items[i].images && A.fields.items[i].images != A.sv.images) lists[nl++] = A.fields.items[i].images;
    for (int k = 0; k < nl; k++) for (int i = 0; i < lists[k]->n; i++) {
        SkyImage *im = &lists[k]->items[i];
        if (!im->pending || strcmp(im->file, file)) continue;
        if (ok) im->pending = 0; else skyimg_list_remove(lists[k], i);
        break;
    }
    say(ok ? _(" Imagen del cielo lista.") : _(" No pude bajar la imagen (¿sin conexión, o fuera del relevamiento?)."));
    save_sv();
    queue_render();
}

/* A picture of the sky centred on ra, dec, the size of the view: several of them make a mosaic. */
static void sv_image_from(double ra, double dec, const char *sid, int quiet);
static void sv_image_at(double ra, double dec) { sv_image_from(ra, dec, skyimg_survey_id(A.survey), 0); }
static void sv_image_from(double ra, double dec, const char *sid, int quiet) {
    if (A.img_w <= 0) return;
    MapRecipe *r = &A.sv;
    int w = A.img_w, h = A.img_h;
    double fov = r->fov;
    if (fabs(fmod(r->rot, 90)) > 0.01) {   /* turned: a square that covers the screen */
        int d = (int)ceil(hypot(w, h));
        fov = r->fov * d / (double)w; w = h = d;
    }
    double k = fmin(1.0, 2000.0 / fmax(w, h));   /* at most 2000 px a side (a few MB each) */
    w = (int)(w * k); h = (int)(h * k);
    SkyImage im;
    if (skyimg_request(&im, sid, ra, dec, fov, w, h, on_image_done, NULL) < 0) {
        if (!quiet) say(_(" Para bajar imágenes hace falta curl o wget."));
        return;
    }
    skyimg_list_add(&r->images, &im);
    char m[160];
    snprintf(m, sizeof m, quiet ? _(" Bajando la imagen %s más nítida para este acercamiento (%d × %d px)…") : _(" Bajando la imagen %s (%d × %d px)…"),
             skyimg_survey_name(skyimg_survey_index(sid)), w, h);
    say(m);
    queue_render();
}

/*
 * Zoomed in on a picture until its pixels are more than twice those of the screen (about three turns of the wheel):
 * a sharper one of the same survey for the view, on top of it. Not finer than about 1″ a pixel, the surveys' own.
 */
static void sv_refine_image(void) {
    if (A.mode != 1 || !A.sv_show[4] || !A.sv.images || !A.sv.images->n || A.img_w <= 0) return;
    double scr = A.sv.fov * 3600 / A.img_w;
    double ra = A.sv.ra, dec = A.sv.dec, best = 1e30;
    const SkyImage *top = NULL;
    for (int i = 0; i < A.sv.images->n; i++) {
        const SkyImage *im = &A.sv.images->items[i];
        if (!skyimg_contains(im, ra, dec)) continue;
        double res = im->fov * 3600 / im->w;
        if (im->pending && res <= 2 * scr) return;   /* one is already on its way */
        if (!im->pending && res < best) { best = res; top = im; }
    }
    if (!top || best <= 2 * scr || best <= 1.2) return;
    sv_image_from(ra, dec, top->survey, 1);
}

static void sv_image_key(void) {
    if (A.mode != 1) return;
    double ra = A.sv.ra, dec = A.sv.dec;
    if (A.mouse_x > 0 && A.mouse_y > 0 && A.mouse_x < A.img_w && A.mouse_y < A.img_h) proj_inv(&A.proj, A.mouse_x, A.mouse_y, &ra, &dec);
    sv_image_at(ra, dec);
}

static void sv_export(int pdf);
static void on_sv_export_pdf(GtkMenuItem *i, gpointer d) { (void)i; (void)d; sv_export(1); }
static int img_menu = -1;
static void on_img_here(GtkMenuItem *i, gpointer d) { (void)i; (void)d; sv_image_at(menu_ra, menu_dec); }
static void on_img_survey(GtkCheckMenuItem *i, gpointer d) {
    if (!gtk_check_menu_item_get_active(i)) return;
    A.survey = GPOINTER_TO_INT(d); save_settings();
}
static void on_img_remove(GtkMenuItem *i, gpointer d) {
    (void)i; (void)d;
    if (!A.sv.images || img_menu < 0) return;
    skyimg_list_remove(A.sv.images, img_menu);
    save_sv(); queue_render();
}
static void on_img_clear(GtkMenuItem *i, gpointer d) {
    (void)i; (void)d;
    if (!A.sv.images) return;
    while (A.sv.images->n) skyimg_list_remove(A.sv.images, 0);
    save_sv(); queue_render();
}

/* ----- the field on paper: white, black stars, the pictures as a light negative ----- */

static const Palette *print_palette(const Style *st) {
    for (int i = 0; i < st->npal; i++) if (!strcmp(st->pal[i].id, "desk")) return &st->pal[i];
    return style_desk(st);
}

/* The field as on the screen (same centre, width and turn), w × h user units, mm units per millimetre. */
static void sv_draw_print(cairo_t *cr, double w, double h, double mm) {
    MapRecipe *r = &A.sv;
    const Style *st = style_by_id(r->style);
    const Palette *pal = print_palette(st);
    Proj p; proj_init(&p, r->ra, r->dec, proj_scale_for(1, r->fov, w), w / 2.0, h / 2.0, r->rot, r->mirror, 0);
    p.gnomonic = 1;
    ChartOpts o; sheet_opts(r, st, &o);
    o.adaptive_size = 1; o.edge_labels = r->edge_labels;
    o.dso_per_cm2 = st->density * (r->density > 0 ? r->density : 1) / st->dso_ratio;
    int keep = A.img_variant; A.img_variant = SKYIMG_PRINT;
    o.stars = A.sv_show[0]; o.dso = A.sv_show[1]; o.labels = A.sv_show[2];
    if (A.sv_show[4] && A.sv.images && A.sv.images->n) o.backdrop = sv_backdrop;
    render_chart(cr, w, h, &p, &A.sky, st, pal, &o, mm, A.mlim, NULL);
    vizier_draw(cr, &p, w, h, mm, A.sv_show[2], 0, A.mlim);
    if (A.sv_show[3] && r->notes && r->notes->n) draw_notes(cr, r, &p, pal, mm);
    A.img_variant = keep;
    /* north and east, bottom right */
    double cx = w - 9 * mm, cy = h - 9 * mm, L = 5 * mm, vra, vdec;
    proj_inv(&p, w / 2.0, h / 2.0, &vra, &vdec);
    double na = proj_north_angle(&p, vra, vdec), ea = na - proj_east_sign(&p, vra, vdec) * M_PI / 2;
    cairo_set_source_rgb(cr, 0, 0, 0); cairo_set_line_width(cr, 0.3 * mm);
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("Sans Bold");
    pango_font_description_set_absolute_size(fd, 2.6 * mm * PANGO_SCALE);
    pango_layout_set_font_description(ly, fd);
    const char *lt[2] = { "N", "E" }; double an[2] = { na, ea }, ln[2] = { L, L * 0.7 };
    for (int k = 0; k < 2; k++) {
        cairo_move_to(cr, cx, cy); cairo_line_to(cr, cx + ln[k] * cos(an[k]), cy + ln[k] * sin(an[k])); cairo_stroke(cr);
        pango_layout_set_text(ly, lt[k], -1);
        int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
        cairo_move_to(cr, cx + (ln[k] + 1.8 * mm) * cos(an[k]) - tw / 2.0, cy + (ln[k] + 1.8 * mm) * sin(an[k]) - th / 2.0);
        pango_cairo_show_layout(cr, ly);
    }
    pango_font_description_free(fd); g_object_unref(ly);
}

static void sv_caption(char *head, size_t hn, char *foot, size_t fn) {
    MapRecipe *r = &A.sv;
    char ra[32], de[32], fw[32], fh[32];
    fmt_ra(r->ra, ra, sizeof ra); fmt_dec(r->dec, de, sizeof de); fov_text(r->fov, fw, sizeof fw);
    fov_text(2 * atan(A.img_h / 2.0 / proj_scale_for(1, r->fov, A.img_w)) / D2R, fh, sizeof fh);
    GDateTime *now = g_date_time_new_now_local(); char *date = g_date_time_format(now, "%d/%m/%Y"); g_date_time_unref(now);
    snprintf(head, hn, _("%s   ·   AR %s  Dec %s   ·   %s × %s%s%s   ·   %s   ·   %s"), A.cur_field ? r->name : _("Campo"),
             ra, de, fw, fh, fabs(r->rot) > 0.01 ? "   ·   rot " : "", fabs(r->rot) > 0.01 ? g_strdup_printf("%.0f°", r->rot) : "",
             sky_constellation_at(&A.sky, r->ra, r->dec), date);
    g_free(date);
    char surveys[160] = "";
    if (A.sv.images) for (int i = 0; i < A.sv.images->n; i++) {
        const char *nm = skyimg_survey_name(skyimg_survey_index(A.sv.images->items[i].survey));
        if (!strstr(surveys, nm)) { if (surveys[0]) strncat(surveys, ", ", sizeof surveys - strlen(surveys) - 1); strncat(surveys, nm, sizeof surveys - strlen(surveys) - 1); }
    }
    snprintf(foot, fn, _("Uranographia · SkyView (gnomónica)  —  estrellas hasta mag %.1f%s%s%s"), A.mlim,
             surveys[0] ? _("  —  imagen: ") : "", surveys, surveys[0] ? _(" (STScI/AURA y otros, vía CDS hips2fits)") : "");
}

static void sv_export(int pdf) {
    if (A.img_w <= 0) return;
    GtkWidget *dlg = gtk_file_chooser_dialog_new(pdf ? _("Exportar el campo (PDF para imprimir)") : _("Exportar el campo (PNG para imprimir)"),
        GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_SAVE, _("Cancelar"), GTK_RESPONSE_CANCEL, _("_Guardar"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    char *fn = safe_name(A.cur_field ? A.sv.name : _("campo"), pdf ? ".pdf" : ".png");
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), fn); g_free(fn);
    char *file = NULL;
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
    gtk_widget_destroy(dlg);
    if (!file) return;
    char head[400], foot[400]; sv_caption(head, sizeof head, foot, sizeof foot);
    double ratio = (double)A.img_h / A.img_w;
    int ok = 1;
    if (pdf) {   /* A4 landscape: the field as large as it fits, a line above and one below */
        const double W = 842, H = 595, M = 28, PT = 72 / 25.4;
        cairo_surface_t *s = cairo_pdf_surface_create(file, W, H);
        cairo_t *cr = cairo_create(s);
        double fw = W - 2 * M, fh = fw * ratio;
        if (fh > H - 2 * M - 40) { fh = H - 2 * M - 40; fw = fh / ratio; }
        double x0 = (W - fw) / 2, y0 = M + 20;
        PangoLayout *ly = pango_cairo_create_layout(cr);
        PangoFontDescription *fd = pango_font_description_from_string("Sans");
        pango_font_description_set_absolute_size(fd, 9 * PANGO_SCALE);
        pango_layout_set_font_description(ly, fd);
        cairo_set_source_rgb(cr, 0, 0, 0);
        pango_layout_set_text(ly, head, -1); cairo_move_to(cr, x0, M); pango_cairo_show_layout(cr, ly);
        pango_font_description_set_absolute_size(fd, 7 * PANGO_SCALE); pango_layout_set_font_description(ly, fd);
        pango_layout_set_text(ly, foot, -1); cairo_move_to(cr, x0, y0 + fh + 6); pango_cairo_show_layout(cr, ly);
        pango_font_description_free(fd); g_object_unref(ly);
        cairo_save(cr); cairo_translate(cr, x0, y0);
        cairo_rectangle(cr, 0, 0, fw, fh); cairo_clip(cr);
        sv_draw_print(cr, fw, fh, PT * fw / (A.img_w / A.mm * PT));   /* the stars keep their size relative to the field */
        cairo_restore(cr);
        cairo_set_source_rgb(cr, 0, 0, 0); cairo_set_line_width(cr, 0.8);
        cairo_rectangle(cr, x0, y0, fw, fh); cairo_stroke(cr);
        cairo_destroy(cr);
        ok = cairo_surface_status(s) == CAIRO_STATUS_SUCCESS;
        cairo_surface_finish(s); cairo_surface_destroy(s);
    } else {     /* twice the screen, for a sharp print */
        int w = 2 * A.img_w, h = 2 * A.img_h;
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
        cairo_t *cr = cairo_create(s);
        sv_draw_print(cr, w, h, 2 * A.mm);
        cairo_destroy(cr);
        ok = cairo_surface_write_to_png(s, file) == CAIRO_STATUS_SUCCESS;
        cairo_surface_destroy(s);
    }
    char m[700]; snprintf(m, sizeof m, ok ? _(" Campo exportado: %s") : _(" No pude escribir %s"), file);
    say(m);
    g_free(file);
}

static void sv_menu_items(GtkWidget *m, double ra, double dec) {
    menu_add_icon(m, _("_Imagen del cielo aquí  (B)"), "ura-add-image", G_CALLBACK(on_img_here), NULL);
    GtkWidget *sm = gtk_menu_new(), *si = gtk_image_menu_item_new_with_mnemonic(_("_Relevamiento"));
    gtk_image_menu_item_set_image(GTK_IMAGE_MENU_ITEM(si), gtk_image_new_from_stock(GTK_STOCK_SELECT_COLOR, GTK_ICON_SIZE_MENU));
    gtk_image_menu_item_set_always_show_image(GTK_IMAGE_MENU_ITEM(si), TRUE);
    GSList *grp = NULL;
    for (int i = 0; i < SKYIMG_NSURVEYS; i++) {
        GtkWidget *it = gtk_radio_menu_item_new_with_label(grp, skyimg_survey_name(i));
        grp = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(it));
        if (i == A.survey) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(it), TRUE);
        g_signal_connect(it, "toggled", G_CALLBACK(on_img_survey), GINT_TO_POINTER(i));
        gtk_menu_shell_append(GTK_MENU_SHELL(sm), it);
    }
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(si), sm);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), si);
    img_menu = -1;
    if (A.sv.images) for (int i = A.sv.images->n - 1; i >= 0; i--)
        if (!A.sv.images->items[i].pending && skyimg_contains(&A.sv.images->items[i], ra, dec)) { img_menu = i; break; }
    if (img_menu >= 0) menu_add_icon(m, _("_Quitar esta imagen"), GTK_STOCK_REMOVE, G_CALLBACK(on_img_remove), NULL);
    if (A.sv.images && A.sv.images->n) menu_add_icon(m, _("Quitar _todas las imágenes"), GTK_STOCK_CLEAR, G_CALLBACK(on_img_clear), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    menu_add_icon(m, _("_Nuevo campo de trabajo aquí"), "ura-add-field", G_CALLBACK(sv_new_field), NULL);
    menu_add_icon(m, _("_Guardar el campo"), GTK_STOCK_SAVE, G_CALLBACK(on_field_save), GINT_TO_POINTER(0));
    menu_add_icon(m, _("_Exportar el campo para imprimir (PDF)…"), GTK_STOCK_PRINT, G_CALLBACK(on_sv_export_pdf), NULL);
}

/* ----- the right-hand panel in SkyView: what is shown, and the online catalogues ----- */

enum { CT_ON, CT_NAME, CT_STATUS, CT_IDX, CT_TOGGLE, CT_ICON, CT_TIP, CT_N };
static const char *SHOW_NAMES[8] = { N_("Estrellas"), N_("Objetos"), N_("Etiquetas"), N_("Anotaciones"), N_("Imágenes de fondo"), N_("Grilla"), N_("Límites"), N_("Vía Láctea") };
static const char *SHOW_TIPS[8] = {
    N_("Las estrellas del atlas (catálogo propio y paquetes Gaia instalados)"), N_("Nebulosas, cúmulos y galaxias del atlas"),
    N_("Nombres de estrellas, objetos y catálogos"), N_("Oculares, campos de CCD, rectas, caminos y textos"),
    N_("Las imágenes del cielo bajadas (DSS y otras)"), N_("Grilla de coordenadas"), N_("Límites de las constelaciones"), N_("Vía Láctea") };

static int *layer_flag(int i) {
    MapRecipe *r = &A.sv;
    return i == 5 ? &r->grid : i == 6 ? &r->boundaries : i == 7 ? &r->milky_way : &A.sv_show[i];
}

static void sv_checks_sync(void) {
    if (!A.sv_checks[0]) return;
    A.updating++;
    for (int i = 0; i < 8; i++) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.sv_checks[i]), *layer_flag(i));
    A.updating--;
}

static void on_show_check(GtkToggleButton *b, gpointer d) {
    if (A.updating) return;
    int i = GPOINTER_TO_INT(d);
    *layer_flag(i) = gtk_toggle_button_get_active(b);
    if (i >= 5) { sync_actions(); save_sv(); } else save_settings();
    queue_render();
}

static void cat_status(void) {
    if (!A.cat_store) return;
    double ra, dec, r = 0;
    if (A.img_w > 0) sv_circle(&ra, &dec, &r);
    GtkTreeIter g, it;
    GtkTreeModel *m = GTK_TREE_MODEL(A.cat_store);
    if (!gtk_tree_model_get_iter_first(m, &g)) return;
    do {
        if (!gtk_tree_model_iter_children(m, &it, &g)) continue;
        do {
            int k; gtk_tree_model_get(m, &it, CT_IDX, &k, -1);
            const CatDef *d = vizier_def(k); CatData *c = vizier_data(k);
            char t[64] = "", tip[400] = "";
            const char *icon = NULL;
            if (c->saving) snprintf(t, sizeof t, "%.1f MB…", c->saving_bytes / 1e6);
            else if (c->on) {
                if (c->pending) snprintf(t, sizeof t, _("bajando…"));
                else if (!c->saved && 2 * r > d->max_fov * 1.42) snprintf(t, sizeof t, _("acercá a < %g°"), d->max_fov);
                else if (c->failed) snprintf(t, sizeof t, _("sin respuesta"));
                else if (c->qr > 0) snprintf(t, sizeof t, "%d", c->shown);
            }
            if (d->whole) {
                long long b = c->saving ? 0 : vizier_whole_bytes(k);
                if (b > 0) {
                    icon = GTK_STOCK_HARDDISK;
                    snprintf(tip, sizeof tip, _("Guardado entero en esta computadora (%.1f MB): no necesita la red. "
                                                "Clic en el disco para borrar la copia."), b / 1e6);
                } else if (c->saving) {
                    icon = GTK_STOCK_GO_DOWN;
                    snprintf(tip, sizeof tip, _("Guardándolo entero (%s)…"), c->asking ? c->asking : "VizieR");
                } else if (d->whole == 2) {
                    icon = GTK_STOCK_GO_DOWN;
                    snprintf(tip, sizeof tip, _("Se baja por campo. Clic en la flecha para guardarlo entero en esta computadora "
                                                "(unos %d MB) y no depender de la red."), d->whole_mb);
                } else snprintf(tip, sizeof tip, _("Es chico: se guarda entero solo, la primera vez que se marca."));
                if (c->save_failed) { char e[160]; snprintf(e, sizeof e, _(" No se pudo guardar: ningún servidor lo dio entero.")); g_strlcat(tip, e, sizeof tip); }
            } else snprintf(tip, sizeof tip, _("Demasiado grande para guardarlo entero: se baja por campo, al acercarse."));
            if (c->pending && c->asking) { char e[120]; snprintf(e, sizeof e, _(" Preguntando a %s…"), c->asking); g_strlcat(tip, e, sizeof tip); }
            else if (c->on && !c->saved && c->via && *c->via && !c->failed) { char e[120]; snprintf(e, sizeof e, _(" Lo último vino de %s."), c->via); g_strlcat(tip, e, sizeof tip); }
            gtk_tree_store_set(A.cat_store, &it, CT_ON, c->on, CT_STATUS, t, CT_ICON, icon, CT_TIP, tip, -1);
        } while (gtk_tree_model_iter_next(m, &it));
    } while (gtk_tree_model_iter_next(m, &g));
}

static void on_cat_toggled(GtkCellRendererToggle *cell, gchar *path, gpointer d) {
    (void)cell; (void)d;
    GtkTreeIter it;
    if (!gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(A.cat_store), &it, path)) return;
    int k; gtk_tree_model_get(GTK_TREE_MODEL(A.cat_store), &it, CT_IDX, &k, -1);
    if (k < 0) return;
    CatData *c = vizier_data(k);
    c->on = !c->on;
    if (c->on && A.img_w > 0) { double ra, dec, r; sv_circle(&ra, &dec, &r); vizier_update(ra, dec, r, on_catalog_arrived); }
    save_settings();
    cat_status();
    queue_render();
}

/* The icon at the right of a catalogue: the arrow keeps it whole on this computer, the disk deletes that copy. */
static gboolean cat_saving_tick(gpointer d) {
    (void)d;
    int any = 0;
    for (int k = 0; k < vizier_count(); k++) any |= vizier_data(k)->saving;
    cat_status();
    if (!any) { A.cat_timer = 0; queue_render(); }
    return any;
}

static gboolean on_cat_click(GtkWidget *tv, GdkEventButton *ev, gpointer d) {
    (void)d;
    if (ev->button != 1 || ev->type != GDK_BUTTON_PRESS) return FALSE;
    GtkTreePath *path; GtkTreeViewColumn *col;
    if (!gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(tv), (int)ev->x, (int)ev->y, &path, &col, NULL, NULL)) return FALSE;
    GtkTreeIter it; int k = -1;
    if (gtk_tree_model_get_iter(GTK_TREE_MODEL(A.cat_store), &it, path)) gtk_tree_model_get(GTK_TREE_MODEL(A.cat_store), &it, CT_IDX, &k, -1);
    gtk_tree_path_free(path);
    if (col != A.cat_icon_col || k < 0 || !vizier_def(k)->whole) return FALSE;
    const CatDef *cd = vizier_def(k); CatData *c = vizier_data(k);
    if (c->saving) return TRUE;
    long long b = vizier_whole_bytes(k);
    GtkWidget *dlg;
    if (b > 0) {
        dlg = gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_OK_CANCEL,
                                     _("¿Borrar la copia de %s (%.1f MB)?"), _(cd->name), b / 1e6);
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), _("Se vuelve a bajar por campo, con la red."));
    } else {
        if (cd->whole != 2) return TRUE;
        dlg = gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_OK_CANCEL,
                                     _("¿Guardar %s entero en esta computadora?"), _(cd->name));
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg),
            _("Son unos %d MB, que se bajan una sola vez de VizieR; después no hace falta la red para este catálogo."), cd->whole_mb);
    }
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    int ok = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK;
    gtk_widget_destroy(dlg);
    if (!ok) return TRUE;
    if (b > 0) vizier_forget_whole(k);
    else {
        vizier_save_whole(k, on_catalog_arrived);
        if (!A.cat_timer) A.cat_timer = g_timeout_add(1000, cat_saving_tick, NULL);
    }
    if (A.img_w > 0) { double ra, dec, r; sv_circle(&ra, &dec, &r); vizier_update(ra, dec, r, on_catalog_arrived); }
    cat_status(); queue_render();
    return TRUE;
}

static GtkWidget *build_sv_side(void) {
    GtkWidget *box = gtk_vbox_new(FALSE, 0);
    /* what is shown */
    GtkWidget *t = gtk_table_new(4, 2, TRUE);
    gtk_container_set_border_width(GTK_CONTAINER(t), 2);
    for (int i = 0; i < 8; i++) {
        A.sv_checks[i] = gtk_check_button_new_with_label(_(SHOW_NAMES[i]));
        gtk_widget_set_tooltip_text(A.sv_checks[i], _(SHOW_TIPS[i]));
        g_signal_connect(A.sv_checks[i], "toggled", G_CALLBACK(on_show_check), GINT_TO_POINTER(i));
        gtk_table_attach(GTK_TABLE(t), A.sv_checks[i], i % 2, i % 2 + 1, i / 2, i / 2 + 1, GTK_FILL, 0, 0, 0);
    }
    gtk_box_pack_start(GTK_BOX(box), framed(_(" Mostrar "), t), FALSE, FALSE, 0);
    /* the online catalogues, by subject */
    A.cat_store = gtk_tree_store_new(CT_N, G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT, G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_STRING);
    GtkTreeIter g, it; const char *group = NULL;
    for (int k = 0; k < vizier_count(); k++) {
        const CatDef *d = vizier_def(k);
        if (!group || strcmp(group, d->group)) {
            group = d->group;
            char *e = g_markup_printf_escaped("<b>%s</b>", _(group));
            gtk_tree_store_append(A.cat_store, &g, NULL);
            gtk_tree_store_set(A.cat_store, &g, CT_ON, FALSE, CT_NAME, e, CT_STATUS, "", CT_IDX, -1, CT_TOGGLE, FALSE, -1);
            g_free(e);
        }
        char *e = g_markup_escape_text(_(d->name), -1);
        gtk_tree_store_append(A.cat_store, &it, &g);
        gtk_tree_store_set(A.cat_store, &it, CT_ON, vizier_data(k)->on, CT_NAME, e, CT_STATUS, "", CT_IDX, k, CT_TOGGLE, TRUE, -1);
        g_free(e);
    }
    GtkWidget *tv = gtk_tree_view_new_with_model(GTK_TREE_MODEL(A.cat_store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(tv), FALSE);
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(tv), FALSE);
    gtk_tree_view_set_level_indentation(GTK_TREE_VIEW(tv), 0);
    gtk_tree_view_set_show_expanders(GTK_TREE_VIEW(tv), FALSE);   /* the groups are headings, always open */
    GtkCellRenderer *tg = gtk_cell_renderer_toggle_new();
    g_signal_connect(tg, "toggled", G_CALLBACK(on_cat_toggled), NULL);
    GtkTreeViewColumn *c0 = gtk_tree_view_column_new_with_attributes("", tg, "active", CT_ON, "visible", CT_TOGGLE, NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(tv), c0);
    GtkCellRenderer *tn = gtk_cell_renderer_text_new();
    g_object_set(tn, "ellipsize", PANGO_ELLIPSIZE_END, "ypad", 1, NULL);
    GtkTreeViewColumn *c1 = gtk_tree_view_column_new_with_attributes("", tn, "markup", CT_NAME, NULL);
    gtk_tree_view_column_set_expand(c1, TRUE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(tv), c1);
    GtkCellRenderer *ts = gtk_cell_renderer_text_new();
    g_object_set(ts, "xalign", 1.0, "foreground", "#777777", "scale", 0.85, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    GtkTreeViewColumn *cs = gtk_tree_view_column_new_with_attributes("", ts, "text", CT_STATUS, NULL);
    gtk_tree_view_column_set_sizing(cs, GTK_TREE_VIEW_COLUMN_FIXED);   /* a long status must not take the names' room */
    gtk_tree_view_column_set_fixed_width(cs, 62);
    gtk_tree_view_append_column(GTK_TREE_VIEW(tv), cs);
    GtkCellRenderer *ti = gtk_cell_renderer_pixbuf_new();
    g_object_set(ti, "stock-size", GTK_ICON_SIZE_MENU, "xpad", 2, NULL);
    A.cat_icon_col = gtk_tree_view_column_new_with_attributes("", ti, "stock-id", CT_ICON, NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(tv), A.cat_icon_col);
    gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(tv), CT_TIP);
    g_signal_connect(tv, "button-press-event", G_CALLBACK(on_cat_click), NULL);
    gtk_tree_view_expand_all(GTK_TREE_VIEW(tv));
    GtkWidget *sc = scrolled(tv);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_box_pack_start(GTK_BOX(box), framed(_(" Catálogos en línea "), sc), TRUE, TRUE, 0);
    return box;
}

/* SkyView puts its panel where Mapas has the object list. */
static void side_for_mode(void) {
    if (A.actions) {   /* Mapa → Agregar: what each mode can take */
        gtk_action_set_visible(gtk_action_group_get_action(A.actions, "AddImage"), A.mode == 1);
        gtk_action_set_visible(gtk_action_group_get_action(A.actions, "AddField"), A.mode == 1);
        gtk_action_set_visible(gtk_action_group_get_action(A.actions, "AddSub"), A.mode == 0);
    }
    if (!A.sv_panel) return;
    if (A.mode == 1) { gtk_widget_hide(A.objlist_frame); gtk_widget_show(A.sv_panel); sv_checks_sync(); cat_status(); }
    else { gtk_widget_hide(A.sv_panel); gtk_widget_show(A.objlist_frame); }
}

/*
 * An object of an online catalogue. The columns we know get a name and a unit, in a sensible order (for a double:
 * separation and position angle from the first to the last measure); the rest follow under "más", as VizieR names them.
 */
typedef struct { const char *cat, *col, *label, *unit; int how; } CatField;
enum { F_PLAIN, F_LOG01ARCMIN, F_LOGRATIO, F_PARALLAX };
static const CatField CAT_FIELDS[] = {
    { "gaia",  "Gmag",   N_("G"), "", F_PLAIN },
    { "gaia",  "BP-RP",  N_("BP−RP"), "", F_PLAIN },
    { "gaia",  "Plx",    N_("Paralaje"), " mas", F_PARALLAX },
    { "gaia",  "pmRA",   N_("Mov. propio AR"), " mas/año", F_PLAIN },
    { "gaia",  "pmDE",   N_("Mov. propio Dec"), " mas/año", F_PLAIN },
    { "gaia",  "Source", N_("Gaia DR3"), "", F_PLAIN },
    { "ucac4", "f.mag",  N_("Mag. UCAC"), "", F_PLAIN },
    { "ucac4", "Vmag",   N_("V (APASS)"), "", F_PLAIN },
    { "ucac4", "Bmag",   N_("B (APASS)"), "", F_PLAIN },
    { "ucac4", "pmRA",   N_("Mov. propio AR"), " mas/año", F_PLAIN },
    { "ucac4", "pmDE",   N_("Mov. propio Dec"), " mas/año", F_PLAIN },
    { "tyc2",  "VTmag",  N_("VT"), "", F_PLAIN },
    { "tyc2",  "BTmag",  N_("BT"), "", F_PLAIN },
    { "tyc2",  "HIP",    N_("HIP"), "", F_PLAIN },
    { "tyc2",  "pmRA",   N_("Mov. propio AR"), " mas/año", F_PLAIN },
    { "tyc2",  "pmDE",   N_("Mov. propio Dec"), " mas/año", F_PLAIN },
    { "wds",   "Comp",   N_("Componentes"), "", F_PLAIN },
    { "wds",   "SpType", N_("Espectro"), "", F_PLAIN },
    { "wds",   "WDS",    N_("WDS"), "", F_PLAIN },
    { "vsx",   "Type",   N_("Tipo"), "", F_PLAIN },
    { "vsx",   "Period", N_("Período"), " d", F_PLAIN },
    { "vsx",   "Epoch",  N_("Época"), " JD", F_PLAIN },
    { "pgc",   "MType",  N_("Tipo"), "", F_PLAIN },
    { "pgc",   "logD25", N_("Diámetro"), "′", F_LOG01ARCMIN },
    { "pgc",   "logR25", N_("Ejes"), "", F_LOGRATIO },
    { "pgc",   "PA",     N_("AP"), "°", F_PLAIN },
    { "pgc",   "ANames", N_("Otros nombres"), "", F_PLAIN },
    { "sh2",   "Diam",   N_("Diámetro"), "′", F_PLAIN },
    { "sh2",   "Form",   N_("Forma"), "", F_PLAIN },
    { "sh2",   "Bright", N_("Brillo (1–3)"), "", F_PLAIN },
    { "barn",  "Diam",   N_("Diámetro"), "′", F_PLAIN },
    { "pn",    "PNG",    N_("PN G"), "", F_PLAIN },
    { "pn",    "Name",   N_("Nombre"), "", F_PLAIN },
    { "ocl",   "Diam",   N_("Diámetro"), "′", F_PLAIN },
    { "ocl",   "Dist",   N_("Distancia"), " pc", F_PLAIN },
    { "ocl",   "E(B-V)", N_("E(B−V)"), "", F_PLAIN },
    { "ocl",   "Age",    N_("Edad (log años)"), "", F_PLAIN },
};

/* Columns that say nothing new: the coordinates (already above) and VizieR's own. */
static int cat_col_hidden(const char *c) {
    static const char *const H[] = { "RAJ2000", "DEJ2000", "RA_ICRS", "DE_ICRS", "RAdeg", "DEdeg", "RA1950", "DE1950",
                                     "GLON", "GLAT", "Simbad", "_RA", "_DE", "recno", NULL };
    if (c[0] == '_') return 1;
    for (int i = 0; H[i]; i++) if (!strcmp(c, H[i])) return 1;
    return 0;
}

static void info_pair(GString *g, int *n, const char *label, const char *value) {
    char *l = g_markup_escape_text(label, -1), *v = g_markup_escape_text(value, -1);
    if (*n >= 7) { g_string_append_c(g, '\n'); *n = 0; } else g_string_append(g, "   ");
    g_string_append_printf(g, "<span foreground=\"#777777\">%s</span> %s", l, v);
    g_free(l); g_free(v); (*n)++;
}

static void show_cat_info(int k, int row) {
    const CatDef *d = vizier_def(k); CatData *c = vizier_data(k);
    const CatRow *r = &c->rows[row];
    GString *g = g_string_new(NULL);
    char *lab = g_markup_escape_text(r->label[0] ? r->label : _(d->name), -1), *cn = g_markup_escape_text(_(d->name), -1);
    const char *from = c->saved ? _("copia guardada") : c->via && !strcmp(c->via, "ESA Gaia") ? "ESA Gaia archive" : "VizieR";
    char via[64] = "";
    if (!c->saved && c->via && *c->via && strcmp(c->via, "ESA Gaia")) snprintf(via, sizeof via, " %s", c->via);
    g_string_append_printf(g, "<big><b>%s</b></big>   <span foreground=\"#777777\">%s · %s%s · %s</span>\n", lab, cn, from, via, d->source);
    g_free(lab); g_free(cn);
    char ra[32], de[32]; fmt_ra(r->ra, ra, sizeof ra); fmt_dec(r->dec, de, sizeof de);
    g_string_append_printf(g, _("<span foreground=\"#777777\">AR</span> %s   <span foreground=\"#777777\">Dec</span> %s"), ra, de);

    gchar **f = g_strsplit(r->row, "\t", -1);
    int nf = (int)g_strv_length(f);
    for (int i = 0; i < nf; i++) g_strstrip(f[i]);
    char used[256] = { 0 };
#define V(name) ({ int _i = -1; for (int _q = 0; _q < c->ncols && _q < nf; _q++) if (!strcmp(c->cols[_q], name)) { _i = _q; break; } \
                   if (_i >= 0) used[_i] = 1; _i >= 0 && f[_i][0] ? f[_i] : NULL; })
    int n = 2;   /* the first pairs go on the line of the coordinates */
    char buf[160];
    if (!strcmp(d->id, "wds")) {   /* a double: the first and the last measure side by side */
        const char *s1 = V("sep1"), *s2 = V("sep2"), *p1 = V("pa1"), *p2 = V("pa2"), *o1 = V("Obs1"), *o2 = V("Obs2"), *no = V("Nobs");
        const char *m1 = V("mag1"), *m2 = V("mag2"), *disc = V("Disc");
        if (disc && strcmp(disc, r->label)) info_pair(g, &n, _("Descubridor"), disc);
        if (m1 || m2) { snprintf(buf, sizeof buf, "%s  %s", m1 ? m1 : "–", m2 ? m2 : "–"); info_pair(g, &n, _("Mag. A  B"), buf); }
        if (s1 || s2) { snprintf(buf, sizeof buf, "%s″ → %s″", s1 ? s1 : "–", s2 ? s2 : "–"); info_pair(g, &n, _("Separación"), buf); }
        if (p1 || p2) { snprintf(buf, sizeof buf, "%s° → %s°", p1 ? p1 : "–", p2 ? p2 : "–"); info_pair(g, &n, _("Ángulo de posición"), buf); }
        if (o1 || o2) {
            if (no) snprintf(buf, sizeof buf, _("%s → %s (%s medidas)"), o1 ? o1 : "–", o2 ? o2 : "–", no);
            else snprintf(buf, sizeof buf, "%s → %s", o1 ? o1 : "–", o2 ? o2 : "–");
            info_pair(g, &n, _("Años"), buf);
        }
    } else if (!strcmp(d->id, "vsx")) {   /* a variable: its range of brightness */
        const char *mx = V("max"), *mn = V("min"), *band = V("n_max"), *fmin = V("f_min");
        V("l_max"); V("l_min"); V("u_max"); V("u_min"); V("n_min"); V("OID"); V("n_OID"); V("V"); V("l_Period"); V("u_Period"); V("u_Epoch");
        if (mx || mn) {
            char b2[24] = "";
            if (band) snprintf(b2, sizeof b2, " (%s)", band);
            if (fmin && *fmin == '(') snprintf(buf, sizeof buf, _("%s, amplitud %s%s"), mx ? mx : "–", mn ? mn : "–", b2);
            else snprintf(buf, sizeof buf, "%s – %s%s", mx ? mx : "–", mn ? mn : "–", b2);
            info_pair(g, &n, _("Brillo"), buf);
        }
    }
    for (size_t q = 0; q < G_N_ELEMENTS(CAT_FIELDS); q++) {
        const CatField *cf = &CAT_FIELDS[q];
        if (strcmp(cf->cat, d->id)) continue;
        const char *v = V(cf->col);
        if (!v) continue;
        double x = g_ascii_strtod(v, NULL);
        if (cf->how == F_LOG01ARCMIN) snprintf(buf, sizeof buf, "%.2f%s", 0.1 * pow(10, x), cf->unit);
        else if (cf->how == F_LOGRATIO) snprintf(buf, sizeof buf, "%.2f", pow(10, x));
        else if (cf->how == F_PARALLAX && x > 0.05) snprintf(buf, sizeof buf, _("%s%s (≈ %.0f pc)"), v, cf->unit, 1000 / x);
        else snprintf(buf, sizeof buf, "%s%s", v, cf->unit);
        info_pair(g, &n, _(cf->label), buf);
    }
    /* the rest, with VizieR's names, smaller */
    GString *more = g_string_new(NULL); int nm = 0;
    for (int i = 0; i < c->ncols && i < nf && i < 256; i++) {
        if (used[i] || cat_col_hidden(c->cols[i]) || !f[i][0]) continue;
        if (d->label && !strcmp(c->cols[i], d->label)) continue;   /* already the title */
        if (nm >= 10) break;
        char *kk = g_markup_escape_text(c->cols[i], -1), *vv = g_markup_escape_text(f[i], -1);
        g_string_append_printf(more, "%s%s %s", nm ? " · " : "", kk, vv);
        g_free(kk); g_free(vv); nm++;
    }
#undef V
    if (nm) g_string_append_printf(g, "\n<span foreground=\"#888888\" size=\"small\">%s %s</span>", _("más:"), more->str);
    g_string_free(more, TRUE);
    g_strfreev(f);
    info_set(g->str);
    g_string_free(g, TRUE);
    A.has_sel = 1; A.sel_ra = r->ra; A.sel_dec = r->dec;
    queue_render();
}

static void build_window(void) {
    A.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(A.win), "Sculptor " APP_NAME);
    gtk_window_set_default_size(GTK_WINDOW(A.win), 1240, 780);
    gtk_window_set_wmclass(GTK_WINDOW(A.win), "uranographia", "Uranographia");
    g_signal_connect(A.win, "delete-event", G_CALLBACK(act_quit), NULL);
    g_signal_connect(A.win, "key-press-event", G_CALLBACK(on_win_key), NULL);

    A.actions = gtk_action_group_new("main");
    gtk_action_group_set_translation_domain(A.actions, GETTEXT_PACKAGE);
    gtk_action_group_add_actions(A.actions, ENTRIES, G_N_ELEMENTS(ENTRIES), NULL);
    gtk_action_group_add_toggle_actions(A.actions, TOGGLES, G_N_ELEMENTS(TOGGLES), NULL);
    for (size_t i = 0; i < G_N_ELEMENTS(MAP_FLAGS); i++)
        g_signal_connect(gtk_action_group_get_action(A.actions, MAP_FLAGS[i].name), "toggled", G_CALLBACK(on_map_flag), (gpointer)&MAP_FLAGS[i]);
    g_signal_connect(gtk_action_group_get_action(A.actions, "Night"), "toggled", G_CALLBACK(on_night), NULL);
    g_signal_connect(gtk_action_group_get_action(A.actions, "FieldTog"), "toggled", G_CALLBACK(on_field_toggle), NULL);
    g_signal_connect(gtk_action_group_get_action(A.actions, "Lock"), "toggled", G_CALLBACK(on_lock), NULL);
    g_signal_connect(gtk_action_group_get_action(A.actions, "Full"), "toggled", G_CALLBACK(on_full), NULL);
    gtk_action_group_add_radio_actions(A.actions, VERSIONS, G_N_ELEMENTS(VERSIONS), 0, G_CALLBACK(on_version_radio), NULL);
    gtk_action_group_add_radio_actions(A.actions, THEMES, G_N_ELEMENTS(THEMES), A.theme, G_CALLBACK(on_theme_radio), NULL);
    GtkRadioActionEntry styles[NSTYLES]; char names[NSTYLES][16], labels[NSTYLES][96], accel[NSTYLES][16];
    for (int i = 0; i < A.nstyles; i++) {
        snprintf(names[i], 16, "Style%d", i);
        snprintf(labels[i], 96, "%s  —  %s", A.styles[i].sigla, A.styles[i].name);
        snprintf(accel[i], 16, "<alt>%d", i + 1);
        styles[i].name = names[i]; styles[i].stock_id = NULL; styles[i].label = labels[i];
        styles[i].accelerator = accel[i]; styles[i].tooltip = A.styles[i].ref; styles[i].value = i;
    }
    gtk_action_group_add_radio_actions(A.actions, styles, A.nstyles, 0, G_CALLBACK(on_style_radio), NULL);
    struct { const char *a, *s; } shorts[] = {
        { "New", _("Nuevo") }, { "NewSub", _("Submapa") }, { "ExportPdf", "PDF" }, { "Fit", _("Hoja") }, { "RotL", _("Antihor.") },
        { "RotR", _("Horario") }, { "North", _("Norte") }, { "Mirror", _("Espejo") }, { "Night", _("Noche") }, { "Full", _("Pantalla") }, { "Lock", _("Candado") },
    };
    for (size_t i = 0; i < G_N_ELEMENTS(shorts); i++) gtk_action_set_short_label(gtk_action_group_get_action(A.actions, shorts[i].a), shorts[i].s);

    A.ui = gtk_ui_manager_new();
    gtk_ui_manager_insert_action_group(A.ui, A.actions, 0);
    gtk_ui_manager_add_ui_from_string(A.ui, UI, -1, NULL);
    guint merge = gtk_ui_manager_new_merge_id(A.ui);
    for (int i = 0; i < A.nstyles; i++)
        gtk_ui_manager_add_ui(A.ui, merge, "/Menu/ViewMenu/StyleMenu/Styles", names[i], names[i], GTK_UI_MANAGER_MENUITEM, FALSE);
    gtk_window_add_accel_group(GTK_WINDOW(A.win), gtk_ui_manager_get_accel_group(A.ui));

    GtkWidget *vbox = gtk_vbox_new(FALSE, 0);
    gtk_container_add(GTK_CONTAINER(A.win), vbox);
    A.menubar = gtk_ui_manager_get_widget(A.ui, "/Menu");
    {   /* Mapa → Agregar shows its drawings even where the theme hides menu icons */
        static const char *const ADD[] = { "AddMenu", "AddMenu/AddText", "AddMenu/AddMark", "AddMenu/AddOcular", "AddMenu/AddCcd",
                                           "AddMenu/AddLine", "AddMenu/AddPath", "AddMenu/AddImage", "AddMenu/AddField", "AddMenu/AddSub" };
        for (size_t i = 0; i < G_N_ELEMENTS(ADD); i++) {
            char p[80]; snprintf(p, sizeof p, "/Menu/MapMenu/%s", ADD[i]);
            GtkWidget *w = gtk_ui_manager_get_widget(A.ui, p);
            if (GTK_IS_IMAGE_MENU_ITEM(w)) gtk_image_menu_item_set_always_show_image(GTK_IMAGE_MENU_ITEM(w), TRUE);
        }
    }
    gtk_box_pack_start(GTK_BOX(vbox), A.menubar, FALSE, FALSE, 0);

    GtkWidget *tb = gtk_ui_manager_get_widget(A.ui, "/Tools");
    A.toolbar = tb;
    sculptor_toolbar_apply(tb, A.night);   /* 20 px, solo íconos: criterio de la familia */
    gtk_toolbar_set_show_arrow(GTK_TOOLBAR(tb), FALSE);
    /* the rotation dial, before the mirror */
    {
        GtkWidget *box = gtk_vbox_new(FALSE, 0);
        A.dial = gtk_drawing_area_new();
        gtk_widget_set_size_request(A.dial, 38, 38);
        gtk_widget_add_events(A.dial, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK | GDK_SCROLL_MASK);
        g_signal_connect(A.dial, "expose-event", G_CALLBACK(dial_expose), NULL);
        g_signal_connect(A.dial, "button-press-event", G_CALLBACK(dial_press), NULL);
        g_signal_connect(A.dial, "button-release-event", G_CALLBACK(dial_release), NULL);
        g_signal_connect(A.dial, "motion-notify-event", G_CALLBACK(dial_motion), NULL);
        g_signal_connect(A.dial, "scroll-event", G_CALLBACK(dial_scroll), NULL);
        gtk_widget_set_tooltip_text(A.dial, _("Rotación: arrastrar la aguja (norte), rueda de a 5°, doble clic norte arriba (r / R, [ ], N, S)"));
        A.dial_lab = gtk_label_new("0°");
        GtkWidget *al = gtk_alignment_new(0.5, 0.5, 0, 0);
        gtk_container_add(GTK_CONTAINER(al), A.dial);
        gtk_box_pack_start(GTK_BOX(box), al, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), A.dial_lab, FALSE, FALSE, 0);
        GtkToolItem *ti = gtk_tool_item_new();
        gtk_container_set_border_width(GTK_CONTAINER(ti), 2);
        gtk_container_add(GTK_CONTAINER(ti), box);
        /* between the anticlockwise and clockwise buttons */
        int at = gtk_toolbar_get_item_index(GTK_TOOLBAR(tb), GTK_TOOL_ITEM(gtk_ui_manager_get_widget(A.ui, "/Tools/RotR")));
        gtk_toolbar_insert(GTK_TOOLBAR(tb), ti, at);
    }
    gtk_box_pack_start(GTK_BOX(vbox), tb, FALSE, FALSE, 0);

    /* star size, density and magnitude: at the top of the right pane, so they take no height from the chart */
    {
        GtkWidget *box = gtk_vbox_new(FALSE, 0);
        gtk_container_set_border_width(GTK_CONTAINER(box), 4);
        A.size_scale = gtk_hscale_new_with_range(0.6, 1.8, 0.05);
        A.density_scale = gtk_hscale_new_with_range(0, 1, 0.01);
        A.mag_scale = gtk_hscale_new_with_range(3, 16, 0.1);
        GtkWidget *sc[3] = { A.size_scale, A.density_scale, A.mag_scale };
        const char *lab[3] = { _("Tamaño"), _("Densidad"), _("Magnitud límite") };
        const char *tip[3] = { _("Tamaño de todas las estrellas a la vez: cielo urbano o rural, gusto del observador (t / T)"),
                               _("Estrellas por cm² en la lámina; la magnitud límite la sigue. Se engancha en la del atlas (e / E)"),
                               _("Magnitud límite del mapa; la densidad la sigue. La marca es la del atlas para este campo (g / G)") };
        A.size_lab = gtk_label_new("×1.00"); A.density_lab = gtk_label_new(""); A.mag_lab = gtk_label_new("");
        GtkWidget *vl[3] = { A.size_lab, A.density_lab, A.mag_lab };
        for (int i = 0; i < 3; i++) {
            GtkWidget *l = gtk_label_new(lab[i]);
            gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
            gtk_scale_set_draw_value(GTK_SCALE(sc[i]), FALSE);
            gtk_widget_set_tooltip_text(sc[i], tip[i]);
            gtk_widget_set_can_focus(sc[i], FALSE);
            g_signal_connect(sc[i], "button-release-event", G_CALLBACK(on_slider_release), NULL);
            gtk_misc_set_alignment(GTK_MISC(vl[i]), 1, 0.5);
            gtk_label_set_ellipsize(GTK_LABEL(vl[i]), PANGO_ELLIPSIZE_END);
            GtkWidget *row = gtk_hbox_new(FALSE, 6);   /* name on the left, value on the right, the bar below */
            gtk_box_pack_start(GTK_BOX(row), l, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(row), vl[i], TRUE, TRUE, 0);
            gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, i ? 2 : 0);
            gtk_box_pack_start(GTK_BOX(box), sc[i], FALSE, FALSE, 0);
        }
        g_signal_connect(A.size_scale, "value-changed", G_CALLBACK(on_size), NULL);
        g_signal_connect(A.density_scale, "value-changed", G_CALLBACK(on_density), NULL);
        g_signal_connect(A.mag_scale, "value-changed", G_CALLBACK(on_mag), NULL);
        A.sliders = framed(_(" Estrellas "), box);
    }

    /* three panes: cards | chart and its objects | object information */
    GtkWidget *outer = gtk_hpaned_new();
    gtk_box_pack_start(GTK_BOX(vbox), outer, TRUE, TRUE, 0);

    A.cards = gtk_tree_store_new(CC_N, GDK_TYPE_PIXBUF, G_TYPE_STRING, G_TYPE_INT64);
    A.cards_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(A.cards));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(A.cards_view), FALSE);
    gtk_tree_view_set_rules_hint(GTK_TREE_VIEW(A.cards_view), TRUE);
    gtk_tree_view_set_level_indentation(GTK_TREE_VIEW(A.cards_view), 4);
    GtkTreeViewColumn *col = gtk_tree_view_column_new();
    GtkCellRenderer *pr = gtk_cell_renderer_pixbuf_new();
    g_object_set(pr, "xpad", 2, "ypad", 2, "yalign", 0.5, NULL);
    gtk_tree_view_column_pack_start(col, pr, FALSE);
    gtk_tree_view_column_add_attribute(col, pr, "pixbuf", CC_THUMB);
    GtkCellRenderer *tr = gtk_cell_renderer_text_new();
    g_object_set(tr, "yalign", 0.5, "ypad", 2, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    gtk_tree_view_column_pack_start(col, tr, TRUE);
    gtk_tree_view_column_add_attribute(col, tr, "markup", CC_TEXT);
    gtk_tree_view_append_column(GTK_TREE_VIEW(A.cards_view), col);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(A.cards_view)), "changed", G_CALLBACK(on_card_selected), NULL);
    gtk_tree_selection_set_select_function(gtk_tree_view_get_selection(GTK_TREE_VIEW(A.cards_view)), card_selectable, NULL, NULL);
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(A.cards_view), FALSE);
    g_signal_connect(A.cards_view, "button-press-event", G_CALLBACK(on_cards_button), NULL);
    GtkWidget *left = gtk_vbox_new(FALSE, 4);
    GtkWidget *tl = gtk_table_new(2, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(tl), 4);
    gtk_table_set_row_spacings(GTK_TABLE(tl), 3);
    A.entry = gtk_entry_new();
    gtk_widget_set_tooltip_text(A.entry, _("Escribí una constelación, estrella u objeto y Enter para generar un mapa nuevo: "
                                         "Cruz del Sur, alfa Cen, M42, NGC 3372, 12h53m -60°20′"));
    g_signal_connect(A.entry, "activate", G_CALLBACK(on_entry), NULL);
    gtk_entry_set_width_chars(GTK_ENTRY(A.entry), 8);
    A.group_combo = gtk_combo_box_new_text();
    const char *groups[] = { _("Fecha"), _("Estilo"), _("Versión"), _("Magnitud"), _("Campo"), _("Constelación") };
    for (int i = 0; i < 6; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(A.group_combo), groups[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(A.group_combo), A.group);
    g_signal_connect(A.group_combo, "changed", G_CALLBACK(on_group), NULL);
    GtkWidget *la = gtk_label_new(_("Nuevo:")), *lb = gtk_label_new(_("Agrupar por:"));
    gtk_misc_set_alignment(GTK_MISC(la), 1, 0.5); gtk_misc_set_alignment(GTK_MISC(lb), 1, 0.5);
    gtk_table_attach(GTK_TABLE(tl), la, 0, 1, 0, 1, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(tl), A.entry, 1, 2, 0, 1, GTK_FILL | GTK_EXPAND, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(tl), lb, 0, 1, 1, 2, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(tl), A.group_combo, 1, 2, 1, 2, GTK_FILL | GTK_EXPAND, 0, 0, 0);
    gtk_box_pack_start(GTK_BOX(left), tl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(left), scrolled(A.cards_view), TRUE, TRUE, 0);
    /* the two halves of the program: the atlas maps and the free sky */
    gtk_container_set_border_width(GTK_CONTAINER(left), 4);
    A.notebook = gtk_notebook_new();
    gtk_notebook_append_page(GTK_NOTEBOOK(A.notebook), left, gtk_label_new(_("Mapas")));
    gtk_notebook_append_page(GTK_NOTEBOOK(A.notebook), build_sv_pane(), gtk_label_new("SkyView"));
    gtk_widget_set_tooltip_text(A.notebook, _("F2 cambia entre Mapas y SkyView"));
    A.cards_frame = A.notebook;
    gtk_widget_set_size_request(A.cards_frame, 236, -1);
    gtk_paned_pack1(GTK_PANED(outer), A.cards_frame, FALSE, FALSE);

    GtkWidget *inner = gtk_hpaned_new();
    gtk_paned_pack2(GTK_PANED(outer), inner, TRUE, TRUE);

    GtkWidget *center = gtk_vpaned_new();
    A.area = gtk_drawing_area_new();
    gtk_widget_set_can_focus(A.area, TRUE);
    gtk_widget_set_double_buffered(A.area, FALSE);
    gtk_widget_add_events(A.area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK |
                                  GDK_POINTER_MOTION_HINT_MASK | GDK_SCROLL_MASK | GDK_KEY_PRESS_MASK);
    g_signal_connect(A.area, "expose-event", G_CALLBACK(on_expose), NULL);
    g_signal_connect(A.area, "button-press-event", G_CALLBACK(on_button), NULL);
    g_signal_connect(A.area, "button-release-event", G_CALLBACK(on_release), NULL);
    g_signal_connect(A.area, "motion-notify-event", G_CALLBACK(on_motion), NULL);
    g_signal_connect(A.area, "scroll-event", G_CALLBACK(on_scroll), NULL);
    GtkWidget *af = gtk_frame_new(NULL);
    gtk_frame_set_shadow_type(GTK_FRAME(af), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(af), A.area);
    gtk_widget_set_size_request(af, 400, 300);
    GtkWidget *cbox = gtk_vbox_new(FALSE, 0);
    depth_bar = gtk_info_bar_new_with_buttons(_("_Repositorio de estrellas…"), GTK_RESPONSE_ACCEPT, _("_Ocultar"), GTK_RESPONSE_CLOSE, NULL);
    gtk_info_bar_set_message_type(GTK_INFO_BAR(depth_bar), GTK_MESSAGE_INFO);
    depth_lab = gtk_label_new("");
    gtk_label_set_line_wrap(GTK_LABEL(depth_lab), TRUE);
    gtk_container_add(GTK_CONTAINER(gtk_info_bar_get_content_area(GTK_INFO_BAR(depth_bar))), depth_lab);
    g_signal_connect(depth_bar, "response", G_CALLBACK(on_depth_response), NULL);
    gtk_widget_set_no_show_all(depth_bar, TRUE);
    gtk_widget_show(depth_lab);
    gtk_box_pack_start(GTK_BOX(cbox), depth_bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(cbox), af, TRUE, TRUE, 0);
    gtk_paned_pack1(GTK_PANED(center), cbox, TRUE, FALSE);

    A.objects = gtk_list_store_new(OC_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    A.objects_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(A.objects));
    gtk_tree_view_set_rules_hint(GTK_TREE_VIEW(A.objects_view), TRUE);
    const char *ot[] = { _("Objeto"), _("Tipo"), _("Mag.") }; int oc[] = { OC_NAME, OC_TYPE, OC_MAG };
    for (int i = 0; i < 3; i++) {
        GtkCellRenderer *r = gtk_cell_renderer_text_new();
        g_object_set(r, "ypad", 0, NULL);
        if (i == 0) g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
        GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(ot[i], r, "text", oc[i], NULL);
        if (i == 2) gtk_tree_view_column_set_cell_data_func(c, r, mag_cell, NULL, NULL);
        gtk_tree_view_column_set_resizable(c, TRUE);
        gtk_tree_view_column_set_sort_column_id(c, oc[i]);
        if (i == 0) gtk_tree_view_column_set_expand(c, TRUE);
        gtk_tree_view_append_column(GTK_TREE_VIEW(A.objects_view), c);
    }
    gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(A.objects), OC_MAG, GTK_SORT_ASCENDING);
    g_signal_connect(A.objects_view, "row-activated", G_CALLBACK(on_object_activated), NULL);
    GtkWidget *objs = scrolled(A.objects_view);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(objs), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_tooltip_text(A.objects_view, _("Doble clic: marcar el objeto en el mapa y ver su información"));
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(A.objects_view), FALSE);
    A.objects_frame = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(A.objects_frame), A.sliders, FALSE, FALSE, 0);
    A.objlist_frame = framed(_(" Objetos en el mapa "), objs);
    gtk_box_pack_start(GTK_BOX(A.objects_frame), A.objlist_frame, TRUE, TRUE, 0);
    A.sv_panel = build_sv_side();
    gtk_box_pack_start(GTK_BOX(A.objects_frame), A.sv_panel, TRUE, TRUE, 0);
    gtk_widget_show_all(A.sv_panel);
    gtk_widget_set_no_show_all(A.sv_panel, TRUE);   /* SkyView shows it in place of the object list */
    gtk_widget_set_size_request(A.objects_frame, 250, -1);

    /* the information of the chosen object, in a few lines under the chart */
    A.info_view = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(A.info_view), FALSE);
    gtk_label_set_ellipsize(GTK_LABEL(A.info_view), PANGO_ELLIPSIZE_END);   /* each line, never wider than the panel */
    gtk_label_set_selectable(GTK_LABEL(A.info_view), TRUE);
    gtk_misc_set_alignment(GTK_MISC(A.info_view), 0, 0);
    gtk_misc_set_padding(GTK_MISC(A.info_view), 6, 3);
    A.info_frame = framed(_(" Objeto "), A.info_view);
    gtk_widget_set_size_request(A.info_frame, -1, 86);
    gtk_paned_pack2(GTK_PANED(center), A.info_frame, FALSE, FALSE);
    gtk_paned_pack1(GTK_PANED(inner), center, TRUE, TRUE);
    gtk_paned_pack2(GTK_PANED(inner), A.objects_frame, FALSE, TRUE);

    A.status = gtk_statusbar_new();
    gtk_box_pack_start(GTK_BOX(vbox), A.status, FALSE, FALSE, 0);
}

/* ---------- data directory ---------- */

static int has_data(const char *dir) {
    char p[1024]; snprintf(p, sizeof p, "%s/sky/stars.csv", dir);
    return access(p, R_OK) == 0;
}

static void find_datadir(void) {
    const char *env = getenv("URANOGRAPHIA_DATA");
    if (env && has_data(env)) { snprintf(A.datadir, sizeof A.datadir, "%s", env); return; }
    char exe[1024];
#ifdef _WIN32
    ssize_t n = -1;   /* Windows: share\uranographia next to bin\, below */
#else
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) n = readlink("/proc/curproc/exe", exe, sizeof exe - 1);
#endif
    if (n > 0) {
        exe[n] = 0;
        char *dir = g_path_get_dirname(exe);
        const char *rel[] = { "data", "../data", "../share/uranographia" };
        for (int i = 0; i < 3; i++) {
            char *c = g_build_filename(dir, rel[i], NULL);
            if (has_data(c)) {
                char *r = realpath(c, NULL);
                snprintf(A.datadir, sizeof A.datadir, "%s", r ? r : c);
                free(r); g_free(c); g_free(dir);
                return;
            }
            g_free(c);
        }
        g_free(dir);
    }
    char top[400];   /* Windows: share\uranographia, next to bin\ */
    if (sas_prog_dir(top, sizeof top)) { snprintf(A.datadir, sizeof A.datadir, "%s\\share\\uranographia", top); return; }
    snprintf(A.datadir, sizeof A.datadir, "%s", DATADIR);
}

/* ---------- command line ---------- */

static void usage(void) {
    printf(_("Uso: uranographia [opciones]\n\n"
           "Sin opciones abre la ventana. Para generar mapas sin ventana (no hace falta DISPLAY):\n\n"
           "  --goto TEXTO       región del mapa: constelación, objeto o coordenadas (\"Cruz del Sur\", M42, \"12h53m -60 20\")\n"
           "  --map ID|NOMBRE    un mapa guardado (ver --list-maps)\n"
           "  --fov GRADOS       ancho del mapa\n"
           "  --aspect A         sheet (lámina, por defecto), portrait, landscape o square\n"
           "  --style ID         sa2k, csa, cdsa, u2k, nsa, sp, psa, vsa (ver --list-styles)\n"
           "  --desk | --field | --color   versión del estilo\n"
           "  --mirror           espejo E-O (diagonal)\n"
           "  --mag MAG          magnitud límite (por defecto, la de la densidad del atlas)\n"
           "  --observer NOMBRE\n"
           "  --pdf ARCHIVO      exportar a PDF con referencias\n"
           "  --page NOMBRE      a4, a3, a5, letter (lámina apaisada, referencias al costado)\n"
           "  --no-refs          PDF solo con el mapa\n"
           "  --png ARCHIVO      exportar a PNG; --size ANCHOxALTO (1600x1100)\n"
           "  --save             guardar el mapa generado entre las fichas\n"
           "  --import ARCHIVO   agregar las fichas de un archivo .uranographia.json (también de Android)\n"
           "  --list-maps | --list-styles | --version\n"
           "  --no-splash        abrir la ventana sin la presentación\n"));
}

static int run_cli(int argc, char **argv, int *handled) {
    *handled = 0;
    if (argc < 2) return 0;
    *handled = 1;
    const char *go = NULL, *map = NULL, *pdf = NULL, *png = NULL, *page = NULL, *style = NULL, *aspect = NULL, *obs = NULL;
    double fov = 0, mag = 0; int version = -1, mirror = 0, refs = 1, save = 0, pw = 1600, ph = 1100;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--version")) { printf("%s %s\n", APP_NAME, APP_VERSION); return 0; }
        else if (!strcmp(a, "--list-styles")) {
            for (int k = 0; k < A.nstyles; k++) printf("%-5s %-5s %s — %s\n", A.styles[k].id, A.styles[k].sigla, A.styles[k].name, A.styles[k].ref);
            return 0;
        }
        else if (!strcmp(a, "--list-maps")) {
            for (int k = 0; k < A.maps.n; k++) {
                MapRecipe *r = &A.maps.items[k];
                printf("%lld  %-5s %5.1f°  mag %4.1f  %s%s\n", r->id, style_by_id(r->style)->sigla, r->fov, r->mlim, r->parent_id ? "  └ " : "", r->name);
            }
            return 0;
        }
        else if (!strcmp(a, "--import") && v) {
            long long first = 0;
            int n = maps_import(&A.maps, v, &first);
            if (n < 0) { fprintf(stderr, _("uranographia: %s no es una ficha de Uranographia\n"), v); return 1; }
            save_maps();
            printf(ngettext("%d mapa importado de %s\n", "%d mapas importados de %s\n", n), n, v);
            i++;
            if (i + 1 >= argc) return 0;
        }
        else if (!strcmp(a, "--goto") && v) { go = v; i++; }
        else if (!strcmp(a, "--map") && v) { map = v; i++; }
        else if (!strcmp(a, "--fov") && v) { fov = atof(v); i++; }
        else if (!strcmp(a, "--aspect") && v) { aspect = v; i++; }
        else if (!strcmp(a, "--mag") && v) { mag = atof(v); i++; }
        else if (!strcmp(a, "--style") && v) { style = v; i++; }
        else if (!strcmp(a, "--observer") && v) { obs = v; i++; }
        else if (!strcmp(a, "--desk")) version = 0;
        else if (!strcmp(a, "--field")) version = 1;
        else if (!strcmp(a, "--color")) version = 2;
        else if (!strcmp(a, "--mirror")) mirror = 1;
        else if (!strcmp(a, "--no-refs")) refs = 0;
        else if (!strcmp(a, "--save")) save = 1;
        else if (!strcmp(a, "--pdf") && v) { pdf = v; i++; }
        else if (!strcmp(a, "--png") && v) { png = v; i++; }
        else if (!strcmp(a, "--page") && v) { page = v; i++; }
        else if (!strcmp(a, "--size") && v) { sscanf(v, "%dx%d", &pw, &ph); i++; }
        else { fprintf(stderr, _("uranographia: opción desconocida: %s\n"), a); usage(); return 2; }
    }
    MapRecipe r; memset(&r, 0, sizeof r);
    if (map) {
        MapRecipe *m = NULL;
        for (int k = 0; k < A.maps.n && !m; k++)
            if (A.maps.items[k].id == g_ascii_strtoll(map, NULL, 10) || !g_ascii_strcasecmp(A.maps.items[k].name, map)) m = &A.maps.items[k];
        if (!m) { fprintf(stderr, _("uranographia: no hay un mapa «%s» (ver --list-maps)\n"), map); return 1; }
        r = *m;
    } else if (go) {
        Target t[4];
        if (!sky_search(&A.sky, go, t, 4)) { fprintf(stderr, _("uranographia: no encuentro «%s»\n"), go); return 1; }
        r.id = now_ms(); r.created = r.id;
        snprintf(r.name, sizeof r.name, "%s", t[0].label);
        snprintf(r.kind, sizeof r.kind, "%s", t[0].kind);
        r.ra = t[0].ra; r.dec = t[0].dec;
        r.aspect = ASPECT_SHEET;
        if (aspect) r.aspect = (!strncmp(aspect, "sh", 2) || !strncmp(aspect, "lam", 3)) ? ASPECT_SHEET :
            (!strcmp(aspect, "landscape") || aspect[0] == 'a') ? ASPECT_LANDSCAPE : (aspect[0] == 's' || aspect[0] == 'c') ? ASPECT_SQUARE :
            (aspect[0] == 'p' || aspect[0] == 'v') ? ASPECT_PORTRAIT : ASPECT_SHEET;
        const Style *st = style ? NULL : &A.styles[0];
        if (style) for (int k = 0; k < A.nstyles; k++) if (!g_ascii_strcasecmp(A.styles[k].id, style) || !g_ascii_strcasecmp(A.styles[k].sigla, style)) st = &A.styles[k];
        if (!st) { fprintf(stderr, _("uranographia: estilo desconocido: %s (ver --list-styles)\n"), style); return 2; }
        snprintf(r.style, sizeof r.style, "%s", st->id);
        r.fov = fov > 0 ? fov : 20;
        if (fov <= 0 && !strcmp(t[0].kind, "con")) {
            double a, d, f; const char *id = strrchr(t[0].detail, ' ');
            if (sky_constellation_frame(&A.sky, id ? id + 1 : t[0].detail, aspect_ratio(r.aspect), &a, &d, &f)) r.fov = f;
        } else if (fov <= 0) r.fov = fmin(fmax(t[0].fov, 2), 30);
        r.density = 1; r.overlap = 0.05; r.size_factor = 1; r.bright_soft = 0.25;
        r.figures = st->figures; r.milky_way = strcmp(st->milkyway, "none") != 0; r.boundaries = 1; r.grid = 1;
        r.edge_labels = 1; r.ecliptic = st->ecliptic; r.gal_eq = st->gal_eq;
        r.mlim = linked_mag(&A.sky, st, r.fov, r.ra, r.dec, 1, sky_reach(&A.sky));
        snprintf(r.con, sizeof r.con, "%s", sky_constellation_at(&A.sky, r.ra, r.dec));
        snprintf(r.observer, sizeof r.observer, "%s", A.observer);
    } else { fprintf(stderr, _("uranographia: falta --goto o --map\n")); usage(); return 2; }
    if (style && map) { for (int k = 0; k < A.nstyles; k++) if (!g_ascii_strcasecmp(A.styles[k].id, style) || !g_ascii_strcasecmp(A.styles[k].sigla, style)) snprintf(r.style, sizeof r.style, "%s", A.styles[k].id); }
    if (fov > 0 && map) r.fov = fov;
    if (mag > 0) r.mlim = mag;
    if (version >= 0) recipe_set_version(&r, version);
    if (mirror) r.mirror = 1;
    if (obs) snprintf(r.observer, sizeof r.observer, "%s", obs);
    if (save) { maps_put(&A.maps, &r); save_maps(); printf("%lld  %s\n", r.id, r.name); }
    if (pdf) {
        int pg = default_page(&r);
        for (int k = 0; page && k < NPAGE_SIZES; k++) if (!g_ascii_strcasecmp(page, PAGE_SIZES[k].id)) pg = k;
        PdfJob j; MapRecipe subs[64]; int ns;
        fill_job(&j, &r, subs, &ns, recipe_version(&r), refs, pg);
        char err[256];
        if (pdf_write(pdf, &j, err, sizeof err)) { fprintf(stderr, "uranographia: %s: %s\n", pdf, err); return 1; }
    }
    if (png) {
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, pw, ph);
        cairo_t *cr = cairo_create(s);
        const Style *st = style_by_id(r.style);
        Proj p; proj_init(&p, r.ra, r.dec, fit_scale(&r, pw, ph), pw / 2.0, ph / 2.0, 0, r.mirror, 0);
        cairo_set_source_rgb(cr, 1, 1, 1); cairo_paint(cr);
        ChartOpts o; sheet_opts(&r, st, &o);
        Palette nb; const Palette *pal = sheet_palette(st, recipe_version(&r), 0, &nb);
        MapRecipe subs[64]; int ns = collect_subs(r.id, subs, 64);
        draw_sheet(cr, pw, ph, &r, &p, &A.sky, st, pal, &o, A.mm, r.mlim, pal->frame, subs, ns, NULL);
        cairo_destroy(cr);
        int bad = cairo_surface_write_to_png(s, png) != CAIRO_STATUS_SUCCESS;
        cairo_surface_destroy(s);
        if (bad) { fprintf(stderr, _("uranographia: no pude escribir %s\n"), png); return 1; }
    }
    if (!pdf && !png && !save) { fprintf(stderr, _("uranographia: indicá --pdf, --png o --save\n")); return 2; }
    return 0;
}

int main(int argc, char **argv) {
    sas_crash_handler("uranographia");   /* Windows: if it falls, it says where */
    sas_args_utf8(&argc, &argv);         /* Windows: file names with accents, in UTF-8 */
    i18n_init(LOCALEDIR);
    int have_display = gtk_init_check(&argc, &argv);
    if (have_display) app_icon_init();
    find_datadir();
    { char base[400]; snprintf(A.confdir, sizeof A.confdir, "%s/uranographia", sas_user_config_dir(base, sizeof base)); }
    for (int i = 0; i < 5; i++) A.sv_show[i] = 1;   /* SkyView shows everything until told otherwise */
    load_settings();
    int splash = have_display && !A.no_splash;
    if (argc > 1) splash = 0;   /* only plain starts show it */
    { int j = 1; for (int i = 1; i < argc; i++) if (strcmp(argv[i], "--no-splash")) argv[j++] = argv[i]; argc = j; argv[argc] = NULL; }
    if (splash) {
        const SplashText st = { "Uranographia", "Star charts and a sky viewer, with tools for observing", APP_VERSION };
        splash_show(splash_png, sizeof splash_png, &st);
        splash_step(0.1, _("Cargando las estrellas y el cielo profundo…"));
    }
    if (sky_load(&A.sky, A.datadir) < 0) {
        fprintf(stderr, _("uranographia: no encuentro los datos del cielo en %s (definí URANOGRAPHIA_DATA)\n"), A.datadir);
        if (!have_display) return 1;
        GtkWidget *m = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE,
            _("No encuentro los datos del cielo en %s.\nDefiní URANOGRAPHIA_DATA con la carpeta de datos."), A.datadir);
        gtk_dialog_run(GTK_DIALOG(m));
        return 1;
    }
    for (int i = 0; i < NSTYLES; i++) {
        char p[1024]; snprintf(p, sizeof p, "%s/styles/%s.json", A.datadir, STYLE_ORDER[i]);
        if (style_load(&A.styles[A.nstyles], p) == 0) A.nstyles++;
    }
    if (!A.nstyles) { fprintf(stderr, _("uranographia: no hay estilos en %s/styles\n"), A.datadir); return 1; }
    if (splash) {
        char m[160]; snprintf(m, sizeof m, _("%d estilos de atlas · estrellas hasta magnitud %.0f"), A.nstyles, sky_reach(&A.sky));
        splash_step(0.45, m);
    }

    { char *d = g_path_get_dirname(A.sky.packdir); snprintf(A.maps_path, sizeof A.maps_path, "%s/maps.json", d); g_free(d); }
    maps_load(&A.maps, A.maps_path);
    {   /* SkyView: the work fields and the field left on the screen */
        char *d = g_path_get_dirname(A.maps_path);
        snprintf(A.fields_path, sizeof A.fields_path, "%s/fields.json", d);
        snprintf(A.sv_path, sizeof A.sv_path, "%s/skyview.json", d);
        g_free(d);
        maps_load(&A.fields, A.fields_path);
        MapList one = { 0 };
        if (maps_load(&one, A.sv_path) > 0 && one.n) A.sv = one.items[0]; else sv_defaults(&A.sv);
        MapRecipe *f = A.cur_field ? maps_get(&A.fields, A.cur_field) : NULL;
        if (f) { A.sv.notes = f->notes; A.sv.images = f->images; } else A.cur_field = 0;
        char *idir = g_path_get_dirname(A.sky.packdir), *ip = g_build_filename(idir, "images", NULL);
        skyimg_set_dir(ip); g_free(ip);
        char *cp = g_build_filename(idir, "catalogs", NULL); vizier_set_dir(cp); g_free(cp); g_free(idir);
        if (A.sv.mlim > sky_reach(&A.sky) || A.sv.mlim <= 0) A.sv.mlim = sky_reach(&A.sky);
        if (A.ccd_um <= 0) {   /* a first CCD: 1/2.8" sensor of 3864 × 2192 px of 1.45 µm at 1200 mm */
            A.ccd_px_w = 3864; A.ccd_px_h = 2192; A.ccd_um = 1.45; A.ccd_focal = 1200;
            A.ccd_w = 3864 * 1.45e-3 / 1200 * 180 / M_PI * 60; A.ccd_h = 2192 * 1.45e-3 / 1200 * 180 / M_PI * 60;
        }
    }
    if (splash) { char m[96]; snprintf(m, sizeof m, _("Leyendo los mapas guardados (%d)…"), A.maps.n); splash_step(0.6, m); }
    double dpi = have_display ? gdk_screen_get_resolution(gdk_screen_get_default()) : 96;
    A.mm = (dpi > 0 ? dpi : 96) / 25.4;

    int handled, mode = A.mode;
    A.mode = 0;   /* the command line works on the maps */
    int rc = run_cli(argc, argv, &handled);
    if (handled) return rc;
    A.mode = mode;
    if (!have_display) { fprintf(stderr, _("uranographia: no hay pantalla (DISPLAY). Para generar mapas sin ventana: --pdf o --png.\n")); return 1; }

    A.thumbs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    A.rc_default = g_strdupv(gtk_rc_get_default_files());
    if (A.theme) apply_theme();
    if (splash) splash_step(0.75, _("Armando la ventana…"));
    register_icons();
    build_window();
    orient_label();
    if (!maps_get(&A.maps, A.cur)) A.cur = 0;
    if (!A.cur && A.maps.n) {
        long long best = 0;
        for (int i = 0; i < A.maps.n; i++) if (A.maps.items[i].created > best) { best = A.maps.items[i].created; A.cur = A.maps.items[i].id; }
    }
    if (splash) splash_step(0.9, _("Dibujando las miniaturas…"));
    fill_cards();
    fill_fields();
    open_map(A.cur);
    if (splash) splash_close();
    gtk_widget_show_all(A.win);   /* (showing the notebook "switches" it to its first page: not a choice of mode) */
    side_for_mode();
    if (A.mode == 1) {   /* a GTK2 notebook only turns to pages already shown */
        gtk_notebook_set_current_page(GTK_NOTEBOOK(A.notebook), 1);
        info_set(_(SV_HELP));
        char t[32]; fov_text(A.sv.fov, t, sizeof t); gtk_entry_set_text(GTK_ENTRY(A.sv_fov), t);
        sync_actions();
        sv_moved();
    }
    g_signal_connect(A.notebook, "switch-page", G_CALLBACK(on_mode_page), NULL);
    gtk_widget_grab_focus(A.area);
    gtk_main();
    return 0;
}
