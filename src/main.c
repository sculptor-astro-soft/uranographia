/*
 * Uranographia Desktop — classic star charts for the Unix desktop (GTK2 + Cairo).
 * Sculptor Astro Soft.
 */
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <cairo-pdf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "render.h"
#include "search.h"

#define APP_NAME "Uranographia Desktop"
#define APP_VERSION "0.1"

#ifndef DATADIR
#define DATADIR "/usr/local/share/uranographia"
#endif

typedef struct {
    Sky sky;
    Style styles[NSTYLES]; int nstyles;
    int style;              /* index in styles */
    int field;              /* Field version (white stars on black) */
    int night;
    int theme;              /* 0 system, 1 classic */
    double ra, dec, fov, rot;
    int mirror, flipv;
    double max_mag, size_factor;
    ChartOpts opt;

    /* the window */
    GtkWidget *win, *area, *status, *entry, *mag_spin, *size_spin;
    GtkWidget *results_view, *objects_view, *maps_view, *info_view;
    GtkListStore *results, *objects, *maps;
    GtkUIManager *ui;
    GtkActionGroup *actions;
    int updating;           /* while syncing toggles from code */

    /* the chart image and what was drawn on it */
    cairo_surface_t *img; int img_w, img_h; int dirty;
    Proj proj; double mlim, mm;
    DrawnList drawn;
    guint idle;

    /* dragging */
    int dragging, rotating; double px0, py0; Proj p0; double rot0;
    /* selection */
    int has_sel; double sel_ra, sel_dec;

    char **rc_default;      /* the system's gtkrc files */
    char datadir[512];
    char confdir[512], mapsdir[512];
    Target hits[64]; int nhits;
} App;

static App A;

/* ---------- small helpers ---------- */

static const Palette *version_palette(const Style *st, int ver);

static const Palette *current_palette(Palette *night_buf) {
    const Style *st = &A.styles[A.style];
    if (A.night) { palette_night(style_field(st), night_buf); return night_buf; }
    return version_palette(st, A.field);
}

/* Version 0 Desk (black on white), 1 Field (white on black), 2 Color (the style's colour edition). */
static const Palette *version_palette(const Style *st, int ver) {
    if (ver == 1) return style_field(st);
    for (int i = 0; i < st->npal; i++) if (!strcmp(st->pal[i].id, ver == 2 ? "deluxe" : "desk")) return &st->pal[i];
    for (int i = 0; i < st->npal; i++) if (ver == 2 && !strcmp(st->pal[i].id, "color")) return &st->pal[i];
    return style_desk(st);
}

static double scale_for(double fov, int w) { return w / 2.0 / (2 * tan(fov * D2R / 4)); }

static void fmt_ra(double ra, char *o, size_t n) {
    double h = ra / 15; int hh = (int)h; double m = (h - hh) * 60; int mm = (int)m; double s = (m - mm) * 60;
    if (s >= 59.95) { s = 0; mm++; } if (mm >= 60) { mm = 0; hh = (hh + 1) % 24; }
    snprintf(o, n, "%02dh %02dm %04.1fs", hh, mm, s);
}
static void fmt_dec(double dec, char *o, size_t n) {
    double a = fabs(dec); int d = (int)a; double m = (a - d) * 60; int mm = (int)m; double s = (m - mm) * 60;
    if (s >= 59.5) { s = 0; mm++; } if (mm >= 60) { mm = 0; d++; }
    snprintf(o, n, "%s%02d° %02d′ %02.0f″", dec < 0 ? "−" : "+", d, mm, s);
}

static void mkdirs(const char *path) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
    mkdir(tmp, 0755);
}

static void queue_render(void);
static void update_status(double mx, double my, int has_mouse);
static void fill_objects(void);
static void show_info_point(double ra, double dec, double x, double y);

/* ---------- themes ---------- */

static GtkWidget *TOOLBAR;

static void apply_theme(void) {
    /* the stock icons are in colour: at night the toolbar shows only words */
    if (TOOLBAR) gtk_toolbar_set_style(GTK_TOOLBAR(TOOLBAR), A.night ? GTK_TOOLBAR_TEXT : GTK_TOOLBAR_BOTH);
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

static void settings_path(char *o, size_t n) { snprintf(o, n, "%s/desktop.ini", A.confdir); }

static void load_settings(void) {
    char path[1024]; settings_path(path, sizeof path);
    GKeyFile *k = g_key_file_new();
    if (g_key_file_load_from_file(k, path, 0, NULL)) {
        GError *e = NULL; double v;
#define DBL(key, dst) do { e = NULL; v = g_key_file_get_double(k, "view", key, &e); if (!e) dst = v; else g_error_free(e); } while (0)
#define INT(key, dst) do { e = NULL; int i = g_key_file_get_integer(k, "view", key, &e); if (!e) dst = i; else g_error_free(e); } while (0)
        DBL("ra", A.ra); DBL("dec", A.dec); DBL("fov", A.fov); DBL("rot", A.rot);
        DBL("max_mag", A.max_mag); DBL("size", A.size_factor);
        INT("mirror", A.mirror); INT("flipv", A.flipv); INT("field", A.field); INT("theme", A.theme);
        INT("figures", A.opt.figures); INT("milkyway", A.opt.milkyway); INT("boundaries", A.opt.boundaries);
        INT("grid", A.opt.grid); INT("ecliptic", A.opt.ecliptic); INT("gal_eq", A.opt.gal_eq); INT("labels", A.opt.labels);
        char *s = g_key_file_get_string(k, "view", "style", NULL);
        if (s) { for (int i = 0; i < A.nstyles; i++) if (!strcmp(A.styles[i].id, s)) A.style = i; g_free(s); }
#undef DBL
#undef INT
    }
    g_key_file_free(k);
}

static void save_settings(void) {
    mkdirs(A.confdir);
    GKeyFile *k = g_key_file_new();
    g_key_file_set_double(k, "view", "ra", A.ra); g_key_file_set_double(k, "view", "dec", A.dec);
    g_key_file_set_double(k, "view", "fov", A.fov); g_key_file_set_double(k, "view", "rot", A.rot);
    g_key_file_set_double(k, "view", "max_mag", A.max_mag); g_key_file_set_double(k, "view", "size", A.size_factor);
    g_key_file_set_integer(k, "view", "mirror", A.mirror); g_key_file_set_integer(k, "view", "flipv", A.flipv);
    g_key_file_set_integer(k, "view", "field", A.field); g_key_file_set_integer(k, "view", "theme", A.theme);
    g_key_file_set_integer(k, "view", "figures", A.opt.figures); g_key_file_set_integer(k, "view", "milkyway", A.opt.milkyway);
    g_key_file_set_integer(k, "view", "boundaries", A.opt.boundaries); g_key_file_set_integer(k, "view", "grid", A.opt.grid);
    g_key_file_set_integer(k, "view", "ecliptic", A.opt.ecliptic); g_key_file_set_integer(k, "view", "gal_eq", A.opt.gal_eq);
    g_key_file_set_integer(k, "view", "labels", A.opt.labels);
    g_key_file_set_string(k, "view", "style", A.styles[A.style].id);
    char path[1024]; settings_path(path, sizeof path);
    gsize len; char *data = g_key_file_to_data(k, &len, NULL);
    g_file_set_contents(path, data, (gssize)len, NULL);
    g_free(data); g_key_file_free(k);
}

/* ---------- rendering ---------- */

static double chart_mlim(const Proj *p, double mm) {
    const Style *st = &A.styles[A.style];
    double mm_per_deg = p->scale * D2R / mm;
    double local = sky_local_density(&A.sky, p->ra0, p->dec0, fmax(5.0, fmin(A.fov, 60)));
    double m = mag_for_density(st->density, mm_per_deg, local);
    double top = fmin(A.max_mag, sky_reach(&A.sky));
    if (m > top) m = top;
    if (m < fmin(top, 5.0)) m = fmin(top, 5.0);
    return m;
}

static void make_proj(Proj *p, int w, int h) {
    proj_init(p, A.ra, A.dec, scale_for(A.fov, w), w / 2.0, h / 2.0, A.rot, A.mirror, A.flipv);
}

static void render_now(void) {
    GtkAllocation al; gtk_widget_get_allocation(A.area, &al);
    int w = al.width, h = al.height;
    if (w < 8 || h < 8) return;
    if (!A.img || A.img_w != w || A.img_h != h) {
        if (A.img) cairo_surface_destroy(A.img);
        A.img = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
        A.img_w = w; A.img_h = h;
    }
    make_proj(&A.proj, w, h);
    A.mlim = chart_mlim(&A.proj, A.mm);
    Palette nb; const Palette *pal = current_palette(&nb);
    const Style *st = &A.styles[A.style];
    ChartOpts o = A.opt;
    o.size_factor = A.size_factor; o.adaptive_size = 1;
    o.dso_per_cm2 = st->density / st->dso_ratio * 1.6;
    o.grid_dec = auto_dec_step(st, A.fov);
    cairo_t *cr = cairo_create(A.img);
    render_chart(cr, w, h, &A.proj, &A.sky, st, pal, &o, A.mm, A.mlim, &A.drawn);
    /* selection ring */
    if (A.has_sel) {
        double x, y;
        if (proj_xy(&A.proj, A.sel_ra, A.sel_dec, &x, &y) > 0) {
            cairo_set_source_rgb(cr, A.night ? 0.8 : 0.85, A.night ? 0 : 0.1, A.night ? 0 : 0.1);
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
    /* orientation rose: N and E arrows in the lower right corner */
    {
        double cx = w - 9 * A.mm, cy = h - 9 * A.mm, L = 6 * A.mm;
        double na = proj_north_angle(&A.proj, A.ra, A.dec);
        double ea = na - proj_east_sign(&A.proj, A.ra, A.dec) * M_PI / 2;
        cairo_set_source_rgb(cr, pal->text.r, pal->text.g, pal->text.b);
        cairo_set_line_width(cr, 1.2);
        cairo_new_path(cr);
        PangoLayout *ly = pango_cairo_create_layout(cr);
        PangoFontDescription *fd = pango_font_description_from_string("Sans Bold 8");
        pango_layout_set_font_description(ly, fd);
        const char *lt[2] = { "N", "E" }; double an[2] = { na, ea }; double ln[2] = { L, L * 0.7 };
        for (int k = 0; k < 2; k++) {
            double ex = cx + ln[k] * cos(an[k]), ey = cy + ln[k] * sin(an[k]);
            cairo_move_to(cr, cx, cy); cairo_line_to(cr, ex, ey); cairo_stroke(cr);
            pango_layout_set_text(ly, lt[k], -1);
            int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
            cairo_move_to(cr, cx + (ln[k] + 2 * A.mm) * cos(an[k]) - tw / 2.0, cy + (ln[k] + 2 * A.mm) * sin(an[k]) - th / 2.0);
            pango_cairo_show_layout(cr, ly);
        }
        pango_font_description_free(fd); g_object_unref(ly);
    }
    cairo_destroy(cr);
    A.dirty = 0;
    fill_objects();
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
    A.dirty = 1;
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
    cairo_destroy(cr);
    return TRUE;
}

/* ---------- status bar ---------- */

static void update_status(double mx, double my, int has_mouse) {
    char buf[512], ra[32], de[32];
    const Style *st = &A.styles[A.style];
    const char *ver = A.night ? "Noche" : (A.field == 1 ? "Field" : (A.field == 2 ? "Color" : "Desk"));
    size_t l = 0;
    if (has_mouse) {
        double r, d; proj_inv(&A.proj, mx, my, &r, &d);
        fmt_ra(r, ra, sizeof ra); fmt_dec(d, de, sizeof de);
        l += (size_t)snprintf(buf + l, sizeof buf - l, " AR %s   Dec %s   %s   │", ra, de, sky_constellation_at(&A.sky, r, d));
    } else {
        fmt_ra(A.ra, ra, sizeof ra); fmt_dec(A.dec, de, sizeof de);
        l += (size_t)snprintf(buf + l, sizeof buf - l, " Centro %s  %s   │", ra, de);
    }
    double fh = A.img_w > 0 ? A.fov * A.img_h / A.img_w : A.fov;
    l += (size_t)snprintf(buf + l, sizeof buf - l, "  Campo %.1f°×%.1f°  │  mag %.1f  │  %s %s", A.fov, fh, A.mlim, st->sigla, ver);
    if (A.rot != 0) l += (size_t)snprintf(buf + l, sizeof buf - l, "  │  rot %.0f°", A.rot);
    if (A.mirror || A.flipv) l += (size_t)snprintf(buf + l, sizeof buf - l, "  │  %s", A.mirror && A.flipv ? "INVERTIDO 180°" : (A.mirror ? "ESPEJADO E-O" : "ESPEJADO N-S"));
    if (A.drawn.faint) snprintf(buf + l, sizeof buf - l, "  │  %ld estrellas débiles", A.drawn.faint);
    gtk_statusbar_pop(GTK_STATUSBAR(A.status), 1);
    gtk_statusbar_push(GTK_STATUSBAR(A.status), 1, buf);
}

/* ---------- object list and info ---------- */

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
    for (int i = 0; i < A.drawn.n; i++) {
        Drawn *d = &A.drawn.items[i];
        Target t; const char *type = "";
        if (d->kind == 0) {
            const Star *s = &A.sky.stars[d->index];
            if (!s->proper[0] && !s->bayer[0] && !s->flam[0]) continue;
            star_target(&A.sky, s, &t); type = "Estrella";
        } else if (d->kind == 1) {
            dso_target(&A.sky.dso[d->index], &t); type = dso_type_name(A.sky.dso[d->index].type);
        } else {
            const Variable *v = &A.sky.vars[d->index];
            memset(&t, 0, sizeof t);
            snprintf(t.label, sizeof t.label, "%s %s", v->name, sky_constellation_at(&A.sky, v->ra, v->dec));
            t.ra = v->ra; t.dec = v->dec; t.mag = v->vmax; type = "Variable";
        }
        GtkTreeIter it;
        double mag = (d->kind == 1 && isnan(A.sky.dso[d->index].mag)) ? 99 : t.mag;
        gtk_list_store_append(A.objects, &it);
        gtk_list_store_set(A.objects, &it, OC_NAME, t.label, OC_TYPE, type, OC_MAG, mag, OC_RA, t.ra, OC_DEC, t.dec, -1);
    }
}

static void info_set(const char *text) {
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(A.info_view));
    gtk_text_buffer_set_text(b, text, -1);
}

/* A line "Key: value" */
static size_t kv(char *o, size_t n, size_t l, const char *k, const char *v) {
    if (l >= n) return l;
    return l + (size_t)snprintf(o + l, n - l, "%-11s %s\n", k, v);
}

typedef struct { double ra, dec, tol, best, m, bra, bdec; } FaintHit;
static void faint_hit(double ra, double dec, double m, void *ud) {
    FaintHit *h = ud;
    double d = ang_sep(ra, dec, h->ra, h->dec);
    if (d < h->tol && d < h->best) { h->best = d; h->m = m; h->bra = ra; h->bdec = dec; }
}

/* What is under the screen point (x, y): the nearest star or object drawn, else a faint star, else the sky. */
static void show_info_point(double ra_click, double dec_click, double x, double y) {
    double tol = 2.5 * A.mm; int bi = -1; double bd = 1e9;
    for (int i = 0; i < A.drawn.n; i++) {
        Drawn *d = &A.drawn.items[i];
        double dd = hypot(d->x - x, d->y - y);
        double lim = fmax(tol, d->kind == 1 ? d->r : d->r + 1.5 * A.mm);
        if (dd < lim && dd / lim < bd) { bd = dd / lim; bi = i; }
    }
    char buf[2048]; size_t l = 0; char a[64], b[64], c[160];
    if (bi >= 0) {
        Drawn *d = &A.drawn.items[bi];
        if (d->kind == 0) {
            const Star *s = &A.sky.stars[d->index];
            Target t; star_target(&A.sky, s, &t);
            l += (size_t)snprintf(buf + l, sizeof buf - l, "%s\n\n", t.label);
            char g[16];
            if (s->bayer[0] && bayer_greek(s->bayer, g, sizeof g)) { snprintf(c, sizeof c, "%s %s", g, s->con); l = kv(buf, sizeof buf, l, "Bayer", c); }
            if (s->flam[0]) { snprintf(c, sizeof c, "%s %s", s->flam, s->con); l = kv(buf, sizeof buf, l, "Flamsteed", c); }
            snprintf(c, sizeof c, "%.2f", s->mag); l = kv(buf, sizeof buf, l, "Mag. V", c);
            A.sel_ra = s->ra; A.sel_dec = s->dec;
        } else if (d->kind == 1) {
            const Dso *o = &A.sky.dso[d->index];
            Target t; dso_target(o, &t);
            l += (size_t)snprintf(buf + l, sizeof buf - l, "%s\n\n", t.label);
            l = kv(buf, sizeof buf, l, "Tipo", dso_type_name(o->type));
            snprintf(c, sizeof c, "%s %s", o->cat, o->num); l = kv(buf, sizeof buf, l, "Catálogo", c);
            if (o->messier[0]) { snprintf(c, sizeof c, "M %d", atoi(o->messier)); l = kv(buf, sizeof buf, l, "Messier", c); }
            if (o->caldwell[0]) { snprintf(c, sizeof c, "C %d", atoi(o->caldwell)); l = kv(buf, sizeof buf, l, "Caldwell", c); }
            if (o->common[0]) l = kv(buf, sizeof buf, l, "Nombre", o->common);
            if (!isnan(o->mag)) { snprintf(c, sizeof c, "%.1f", o->mag); l = kv(buf, sizeof buf, l, "Magnitud", c); }
            if (!isnan(o->maj)) {
                if (!isnan(o->min)) snprintf(c, sizeof c, "%.1f′ × %.1f′", o->maj, o->min); else snprintf(c, sizeof c, "%.1f′", o->maj);
                l = kv(buf, sizeof buf, l, "Tamaño", c);
            }
            if (!isnan(o->pa)) { snprintf(c, sizeof c, "%.0f°", o->pa); l = kv(buf, sizeof buf, l, "Áng. pos.", c); }
            A.sel_ra = o->ra; A.sel_dec = o->dec;
        } else {
            const Variable *v = &A.sky.vars[d->index];
            l += (size_t)snprintf(buf + l, sizeof buf - l, "%s %s\n\n", v->name, sky_constellation_at(&A.sky, v->ra, v->dec));
            l = kv(buf, sizeof buf, l, "Tipo", "Estrella variable");
            snprintf(c, sizeof c, "%.2f – %.2f", v->vmax, v->vmin); l = kv(buf, sizeof buf, l, "Rango V", c);
            A.sel_ra = v->ra; A.sel_dec = v->dec;
        }
    } else {
        FaintHit h = { ra_click, dec_click, tol / A.proj.scale / D2R, 1e9, 0, 0, 0 };
        if (A.sky.has_deep) starfile_each(&A.sky.deep, ra_click, dec_click, h.tol, A.mlim, faint_hit, &h);
        for (int i = 0; i < A.sky.npacks; i++) starfile_each(&A.sky.packs[i], ra_click, dec_click, h.tol, A.mlim, faint_hit, &h);
        if (h.best < 1e8) {
            l += (size_t)snprintf(buf + l, sizeof buf - l, "Estrella de magnitud %.1f\n\n", h.m);
            snprintf(c, sizeof c, "%.2f", h.m); l = kv(buf, sizeof buf, l, "Mag. V", c);
            l = kv(buf, sizeof buf, l, "Fuente", h.m <= 11.0 ? "AT-HYG v3.2" : "Gaia DR3 (paquete)");
            A.sel_ra = h.bra; A.sel_dec = h.bdec;
        } else {
            l += (size_t)snprintf(buf + l, sizeof buf - l, "Punto del cielo\n\n");
            A.sel_ra = ra_click; A.sel_dec = dec_click;
        }
    }
    fmt_ra(A.sel_ra, a, sizeof a); fmt_dec(A.sel_dec, b, sizeof b);
    l = kv(buf, sizeof buf, l, "AR J2000", a);
    l = kv(buf, sizeof buf, l, "Dec J2000", b);
    const char *con = sky_constellation_at(&A.sky, A.sel_ra, A.sel_dec);
    if (con[0]) {
        const char *es = con_name_es(con);
        snprintf(c, sizeof c, "%s%s%s", sky_con_name(&A.sky, con), es ? " · " : "", es ? es : "");
        l = kv(buf, sizeof buf, l, "Constelación", c);
    }
    snprintf(c, sizeof c, "%.2f°", ang_sep(A.sel_ra, A.sel_dec, A.ra, A.dec));
    kv(buf, sizeof buf, l, "Al centro", c);
    A.has_sel = 1;
    info_set(buf);
    queue_render();
}

/* ---------- navigation ---------- */

static void go_to(double ra, double dec, double fov) {
    A.ra = norm360(ra); A.dec = fmax(-90, fmin(90, dec));
    if (fov > 0) A.fov = fov;
    queue_render();
}

static void zoom_by(double f, double x, double y) {
    double nf = fmax(0.2, fmin(160, A.fov * f));
    if (x >= 0) {
        /* keep the sky under the pointer where it is */
        double ra, dec; proj_inv(&A.proj, x, y, &ra, &dec);
        Proj np; proj_init(&np, A.ra, A.dec, scale_for(nf, A.img_w), A.img_w / 2.0, A.img_h / 2.0, A.rot, A.mirror, A.flipv);
        double ra2, dec2; proj_inv(&np, x, y, &ra2, &dec2);
        double cr, cd;
        /* move the centre by the difference, through a projection centred at the old centre */
        double nx, ny; proj_xy(&np, ra, dec, &nx, &ny);
        proj_inv(&np, A.img_w / 2.0 + (nx - x), A.img_h / 2.0 + (ny - y), &cr, &cd);
        A.ra = cr; A.dec = cd;
        (void)ra2; (void)dec2;
    }
    A.fov = nf;
    queue_render();
}

static gboolean on_button(GtkWidget *w, GdkEventButton *ev, gpointer d) {
    (void)d;
    gtk_widget_grab_focus(w);
    if (ev->type == GDK_2BUTTON_PRESS && ev->button == 1) {
        double ra, dec; proj_inv(&A.proj, ev->x, ev->y, &ra, &dec);
        go_to(ra, dec, -1);
        return TRUE;
    }
    if (ev->type != GDK_BUTTON_PRESS) return TRUE;
    if (ev->button == 1 || ev->button == 2 || ev->button == 3) {
        A.dragging = ev->button == 1 || ev->button == 2;
        A.rotating = ev->button == 3 || (ev->state & GDK_SHIFT_MASK);
        if (A.rotating) A.dragging = 0;
        A.px0 = ev->x; A.py0 = ev->y; A.p0 = A.proj; A.rot0 = A.rot;
    }
    return TRUE;
}

static gboolean on_release(GtkWidget *w, GdkEventButton *ev, gpointer d) {
    (void)w; (void)d;
    int moved = hypot(ev->x - A.px0, ev->y - A.py0) > 3;
    if (ev->button == 1 && !moved) {
        double ra, dec; proj_inv(&A.proj, ev->x, ev->y, &ra, &dec);
        show_info_point(ra, dec, ev->x, ev->y);
    }
    A.dragging = A.rotating = 0;
    return TRUE;
}

static gboolean on_motion(GtkWidget *w, GdkEventMotion *ev, gpointer d) {
    (void)w; (void)d;
    if (A.dragging) {
        double ra, dec;
        proj_inv(&A.p0, A.p0.cx - (ev->x - A.px0), A.p0.cy - (ev->y - A.py0), &ra, &dec);
        A.ra = ra; A.dec = dec;
        queue_render();
    } else if (A.rotating) {
        double a0 = atan2(A.py0 - A.p0.cy, A.px0 - A.p0.cx), a1 = atan2(ev->y - A.p0.cy, ev->x - A.p0.cx);
        A.rot = fmod(A.rot0 + (a1 - a0) / D2R + 720, 360);
        queue_render();
    }
    update_status(ev->x, ev->y, 1);
    if (ev->is_hint) gdk_window_get_pointer(ev->window, NULL, NULL, NULL);
    return TRUE;
}

static gboolean on_scroll(GtkWidget *w, GdkEventScroll *ev, gpointer d) {
    (void)w; (void)d;
    if (ev->direction == GDK_SCROLL_UP) zoom_by(1 / 1.25, ev->x, ev->y);
    else if (ev->direction == GDK_SCROLL_DOWN) zoom_by(1.25, ev->x, ev->y);
    return TRUE;
}

static void activate(const char *name) {
    GtkAction *a = gtk_action_group_get_action(A.actions, name);
    if (a && gtk_action_is_sensitive(a)) gtk_action_activate(a);
}

static gboolean on_key(GtkWidget *w, GdkEventKey *ev, gpointer d) {
    if (ev->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return FALSE;
    (void)w; (void)d;
    double step = A.fov / 8;
    double dx = 0, dy = 0;
    switch (ev->keyval) {
    case GDK_KEY_Left: dx = -1; break;
    case GDK_KEY_Right: dx = 1; break;
    case GDK_KEY_Up: dy = -1; break;
    case GDK_KEY_Down: dy = 1; break;
    case GDK_KEY_plus: case GDK_KEY_KP_Add: case GDK_KEY_equal: zoom_by(1 / 1.25, -1, -1); return TRUE;
    case GDK_KEY_minus: case GDK_KEY_KP_Subtract: zoom_by(1.25, -1, -1); return TRUE;
    /* one-letter keys work on the chart only, so they never steal letters from the search box */
    case GDK_KEY_m: activate("Mirror"); return TRUE;
    case GDK_KEY_M: activate("FlipV"); return TRUE;
    case GDK_KEY_f: activate("Field"); return TRUE;
    case GDK_KEY_d: activate("Desk"); return TRUE;
    case GDK_KEY_c: activate("Color"); return TRUE;
    case GDK_KEY_n: activate("North"); return TRUE;
    case GDK_KEY_s: activate("South"); return TRUE;
    case GDK_KEY_bracketleft: activate("RotL"); return TRUE;
    case GDK_KEY_bracketright: activate("RotR"); return TRUE;
    case GDK_KEY_slash: gtk_widget_grab_focus(A.entry); return TRUE;
    default: return FALSE;
    }
    double ra, dec, s = step * D2R * A.proj.scale / 2;
    proj_inv(&A.proj, A.proj.cx + dx * s, A.proj.cy + dy * s, &ra, &dec);
    go_to(ra, dec, -1);
    return TRUE;
}

/* ---------- search ---------- */

enum { RC_LABEL, RC_DETAIL, RC_INDEX, RC_N };

static void on_search(GtkEntry *e, gpointer d) {
    (void)d;
    const char *q = gtk_entry_get_text(e);
    A.nhits = sky_search(&A.sky, q, A.hits, 64);
    gtk_list_store_clear(A.results);
    for (int i = 0; i < A.nhits; i++) {
        GtkTreeIter it;
        gtk_list_store_append(A.results, &it);
        gtk_list_store_set(A.results, &it, RC_LABEL, A.hits[i].label, RC_DETAIL, A.hits[i].detail, RC_INDEX, i, -1);
    }
    if (A.nhits > 0) {
        Target *t = &A.hits[0];
        go_to(t->ra, t->dec, strcmp(t->kind, "coord") ? t->fov : -1);
        if (strcmp(t->kind, "con")) { A.sel_ra = t->ra; A.sel_dec = t->dec; A.has_sel = 1; }
        GtkTreePath *p = gtk_tree_path_new_first();
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(A.results_view)), p);
        gtk_tree_path_free(p);
        gtk_widget_grab_focus(A.area);
    } else {
        gtk_statusbar_push(GTK_STATUSBAR(A.status), 1, " Nada encontrado.");
    }
}

static void on_result_activated(GtkTreeView *tv, GtkTreePath *path, GtkTreeViewColumn *col, gpointer d) {
    (void)col; (void)d;
    GtkTreeIter it; int idx;
    GtkTreeModel *m = gtk_tree_view_get_model(tv);
    if (!gtk_tree_model_get_iter(m, &it, path)) return;
    gtk_tree_model_get(m, &it, RC_INDEX, &idx, -1);
    if (idx < 0 || idx >= A.nhits) return;
    Target *t = &A.hits[idx];
    go_to(t->ra, t->dec, strcmp(t->kind, "coord") ? t->fov : -1);
    if (strcmp(t->kind, "con")) { A.sel_ra = t->ra; A.sel_dec = t->dec; A.has_sel = 1; }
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

/* ---------- saved maps ---------- */

enum { MC_NAME, MC_DETAIL, MC_PATH, MC_N };

static void fill_maps(void) {
    gtk_list_store_clear(A.maps);
    GDir *d = g_dir_open(A.mapsdir, 0, NULL);
    if (!d) return;
    const char *name;
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    while ((name = g_dir_read_name(d))) if (g_str_has_suffix(name, ".map")) g_ptr_array_add(files, g_strdup(name));
    g_dir_close(d);
    g_ptr_array_sort(files, (GCompareFunc)(void *)strcmp);
    for (guint i = 0; i < files->len; i++) {
        char *path = g_build_filename(A.mapsdir, (char *)g_ptr_array_index(files, i), NULL);
        GKeyFile *k = g_key_file_new();
        if (g_key_file_load_from_file(k, path, 0, NULL)) {
            char *n = g_key_file_get_string(k, "map", "name", NULL);
            char *st = g_key_file_get_string(k, "map", "style", NULL);
            double fov = g_key_file_get_double(k, "map", "fov", NULL);
            char det[96]; snprintf(det, sizeof det, "%s · %.0f°", st ? st : "", fov);
            GtkTreeIter it;
            gtk_list_store_append(A.maps, &it);
            gtk_list_store_set(A.maps, &it, MC_NAME, n ? n : "?", MC_DETAIL, det, MC_PATH, path, -1);
            g_free(n); g_free(st);
        }
        g_key_file_free(k); g_free(path);
    }
    g_ptr_array_free(files, TRUE);
}

static void act_save_map(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    GtkWidget *dlg = gtk_dialog_new_with_buttons("Guardar mapa", GTK_WINDOW(A.win), GTK_DIALOG_MODAL,
        GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_SAVE, GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget *hb = gtk_hbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(hb), 8);
    gtk_box_pack_start(GTK_BOX(hb), gtk_label_new("Nombre:"), FALSE, FALSE, 0);
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
    const char *con = sky_constellation_at(&A.sky, A.ra, A.dec);
    gtk_entry_set_text(GTK_ENTRY(e), con[0] ? sky_con_name(&A.sky, con) : "Mapa");
    gtk_entry_set_width_chars(GTK_ENTRY(e), 32);
    gtk_box_pack_start(GTK_BOX(hb), e, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), hb, FALSE, FALSE, 0);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        mkdirs(A.mapsdir);
        GKeyFile *k = g_key_file_new();
        g_key_file_set_string(k, "map", "name", gtk_entry_get_text(GTK_ENTRY(e)));
        g_key_file_set_string(k, "map", "style", A.styles[A.style].sigla);
        g_key_file_set_string(k, "map", "style_id", A.styles[A.style].id);
        g_key_file_set_integer(k, "map", "field", A.field);
        g_key_file_set_double(k, "map", "ra", A.ra); g_key_file_set_double(k, "map", "dec", A.dec);
        g_key_file_set_double(k, "map", "fov", A.fov); g_key_file_set_double(k, "map", "rot", A.rot);
        g_key_file_set_integer(k, "map", "mirror", A.mirror); g_key_file_set_integer(k, "map", "flipv", A.flipv);
        g_key_file_set_double(k, "map", "max_mag", A.max_mag);
        GDateTime *now = g_date_time_new_now_local();
        char *stamp = g_date_time_format(now, "%Y%m%d-%H%M%S");
        char *iso = g_date_time_format(now, "%Y-%m-%d %H:%M");
        g_key_file_set_string(k, "map", "created", iso);
        char file[64]; snprintf(file, sizeof file, "%s.map", stamp);
        char *path = g_build_filename(A.mapsdir, file, NULL);
        gsize len; char *data = g_key_file_to_data(k, &len, NULL);
        g_file_set_contents(path, data, (gssize)len, NULL);
        g_free(data); g_free(path); g_free(stamp); g_free(iso); g_date_time_unref(now); g_key_file_free(k);
        fill_maps();
    }
    gtk_widget_destroy(dlg);
}

static void sync_toggles(void);

static void on_map_activated(GtkTreeView *tv, GtkTreePath *path, GtkTreeViewColumn *col, gpointer d) {
    (void)col; (void)d;
    GtkTreeIter it; char *file;
    GtkTreeModel *m = gtk_tree_view_get_model(tv);
    if (!gtk_tree_model_get_iter(m, &it, path)) return;
    gtk_tree_model_get(m, &it, MC_PATH, &file, -1);
    GKeyFile *k = g_key_file_new();
    if (g_key_file_load_from_file(k, file, 0, NULL)) {
        A.ra = g_key_file_get_double(k, "map", "ra", NULL);
        A.dec = g_key_file_get_double(k, "map", "dec", NULL);
        A.fov = g_key_file_get_double(k, "map", "fov", NULL);
        A.rot = g_key_file_get_double(k, "map", "rot", NULL);
        A.mirror = g_key_file_get_integer(k, "map", "mirror", NULL);
        A.flipv = g_key_file_get_integer(k, "map", "flipv", NULL);
        A.field = g_key_file_get_integer(k, "map", "field", NULL);
        double mm = g_key_file_get_double(k, "map", "max_mag", NULL);
        if (mm > 0) A.max_mag = mm;
        char *sid = g_key_file_get_string(k, "map", "style_id", NULL);
        if (sid) { for (int i = 0; i < A.nstyles; i++) if (!strcmp(A.styles[i].id, sid)) A.style = i; g_free(sid); }
        A.has_sel = 0;
        sync_toggles();
        queue_render();
    }
    g_key_file_free(k); g_free(file);
}

static void act_delete_map(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    GtkTreeIter it; GtkTreeModel *m; char *file, *name;
    if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(A.maps_view)), &m, &it)) return;
    gtk_tree_model_get(m, &it, MC_PATH, &file, MC_NAME, &name, -1);
    GtkWidget *q = gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_YES_NO,
                                          "¿Borrar el mapa «%s»?", name);
    if (gtk_dialog_run(GTK_DIALOG(q)) == GTK_RESPONSE_YES) { unlink(file); fill_maps(); }
    gtk_widget_destroy(q);
    g_free(file); g_free(name);
}

/* ---------- export ---------- */

static const struct { const char *name; double w, h; } PAGES[] = {
    { "A4 apaisada", 297, 210 }, { "A4 vertical", 210, 297 }, { "A3 apaisada", 420, 297 }, { "A3 vertical", 297, 420 },
    { "A5 apaisada", 210, 148 }, { "Carta apaisada", 279.4, 215.9 },
};

static void draw_page(cairo_t *cr, double pw, double ph, int with_frame) {
    const double PT = 72.0 / 25.4;              /* points per mm */
    double margin = 12 * PT, foot = with_frame ? 9 * PT : 0;
    double cw = pw - 2 * margin, ch = ph - 2 * margin - foot;
    Palette nb; const Palette *pal = current_palette(&nb);
    const Style *st = &A.styles[A.style];
    /* same field across the chart as on the screen */
    Proj p; proj_init(&p, A.ra, A.dec, scale_for(A.fov, (int)cw), cw / 2, ch / 2, A.rot, A.mirror, A.flipv);
    p.cx = cw / 2; p.cy = ch / 2;
    double mlim = chart_mlim(&p, PT);
    ChartOpts o = A.opt;
    o.size_factor = A.size_factor; o.adaptive_size = 0; o.dso_per_cm2 = NAN;
    o.grid_dec = auto_dec_step(st, A.fov);
    if (A.field == 1 || A.night) { cairo_set_source_rgb(cr, pal->bg.r, pal->bg.g, pal->bg.b); cairo_paint(cr); }
    cairo_save(cr);
    cairo_translate(cr, margin, margin);
    render_chart(cr, cw, ch, &p, &A.sky, st, pal, &o, PT, mlim, NULL);
    cairo_restore(cr);
    if (!with_frame) return;
    Col fc = pal->text;
    cairo_set_source_rgb(cr, fc.r, fc.g, fc.b);
    cairo_set_line_width(cr, 0.35 * PT);
    cairo_rectangle(cr, margin, margin, cw, ch); cairo_stroke(cr);
    /* footer: what the map is, its scale and limit, the style by its abbreviation */
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_new();
    pango_font_description_set_family(fd, "Sans");
    pango_font_description_set_absolute_size(fd, 7.5 * PANGO_SCALE);
    pango_layout_set_font_description(ly, fd);
    char ra[32], de[32], left[256], right[256];
    fmt_ra(A.ra, ra, sizeof ra); fmt_dec(A.dec, de, sizeof de);
    const char *con = sky_constellation_at(&A.sky, A.ra, A.dec);
    snprintf(left, sizeof left, "%s  ·  centro %s  %s  ·  %.1f° × %.1f°  ·  mag %.1f  ·  %.1f mm/°%s",
             con[0] ? sky_con_name(&A.sky, con) : "", ra, de, A.fov, A.fov * ch / cw, mlim, p.scale * D2R / PT,
             A.mirror ? "  ·  espejado" : "");
    snprintf(right, sizeof right, "%s %s  ·  Uranographia Desktop", st->sigla, A.field == 1 ? "Field" : (A.field == 2 ? "Color" : "Desk"));
    pango_layout_set_text(ly, left, -1);
    cairo_move_to(cr, margin, ph - margin - foot + 3 * PT);
    pango_cairo_show_layout(cr, ly);
    pango_layout_set_text(ly, right, -1);
    int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
    cairo_move_to(cr, pw - margin - tw, ph - margin - foot + 3 * PT);
    pango_cairo_show_layout(cr, ly);
    pango_font_description_free(fd); g_object_unref(ly);
}

static void act_export_pdf(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    GtkWidget *dlg = gtk_file_chooser_dialog_new("Exportar PDF", GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_SAVE,
        GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    const char *con = sky_constellation_at(&A.sky, A.ra, A.dec);
    char name[96]; snprintf(name, sizeof name, "%s-%s.pdf", con[0] ? con : "mapa", A.styles[A.style].id);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), name);
    GtkWidget *hb = gtk_hbox_new(FALSE, 6);
    gtk_box_pack_start(GTK_BOX(hb), gtk_label_new("Página:"), FALSE, FALSE, 0);
    GtkWidget *combo = gtk_combo_box_new_text();
    for (size_t i = 0; i < sizeof PAGES / sizeof PAGES[0]; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(combo), PAGES[i].name);
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
    gtk_box_pack_start(GTK_BOX(hb), combo, FALSE, FALSE, 0);
    gtk_widget_show_all(hb);
    gtk_file_chooser_set_extra_widget(GTK_FILE_CHOOSER(dlg), hb);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        int pg = gtk_combo_box_get_active(GTK_COMBO_BOX(combo)); if (pg < 0) pg = 0;
        double pw = PAGES[pg].w * 72 / 25.4, ph = PAGES[pg].h * 72 / 25.4;
        cairo_surface_t *s = cairo_pdf_surface_create(file, pw, ph);
        cairo_t *cr = cairo_create(s);
        draw_page(cr, pw, ph, 1);
        cairo_show_page(cr);
        cairo_destroy(cr); cairo_surface_destroy(s);
        char msg[1200]; snprintf(msg, sizeof msg, " PDF guardado: %s", file);
        gtk_statusbar_push(GTK_STATUSBAR(A.status), 1, msg);
        g_free(file);
    }
    gtk_widget_destroy(dlg);
}

static void act_export_png(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    if (!A.img) return;
    GtkWidget *dlg = gtk_file_chooser_dialog_new("Exportar imagen PNG", GTK_WINDOW(A.win), GTK_FILE_CHOOSER_ACTION_SAVE,
        GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), TRUE);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), "mapa.png");
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        char *file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        cairo_surface_write_to_png(A.img, file);
        g_free(file);
    }
    gtk_widget_destroy(dlg);
}

/* ---------- star packs ---------- */

static void act_packs(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    sky_load_packs(&A.sky);
    GString *s = g_string_new(NULL);
    g_string_append_printf(s, "Estrellas incluidas: %d con nombre (hasta V 7) y %ld débiles (V 7–11, AT-HYG).\n\n",
                           A.sky.nstars, A.sky.has_deep ? starfile_count(&A.sky.deep) : 0L);
    if (A.sky.npacks == 0) g_string_append(s, "No hay paquetes de Gaia DR3 instalados.\n");
    for (int i = 0; i < A.sky.npacks; i++)
        g_string_append_printf(s, "  %-24s V %.1f – %.1f   %ld estrellas\n", A.sky.packs[i].name, A.sky.packs[i].lo,
                               A.sky.packs[i].hi, starfile_count(&A.sky.packs[i]));
    g_string_append_printf(s, "\nMagnitud alcanzable: %.1f\n\nCarpeta de paquetes:\n%s\n\n"
        "Los paquetes (.uast) son los mismos de Uranographia para Android, publicados en\n"
        "github.com/sculptor-astro-soft/uranographia-data (release packs-v1).\n"
        "Copialos a esa carpeta y apretá «Recargar».", sky_reach(&A.sky), A.sky.packdir);
    GtkWidget *dlg = gtk_dialog_new_with_buttons("Paquetes de estrellas", GTK_WINDOW(A.win), GTK_DIALOG_MODAL,
        GTK_STOCK_REFRESH, 1, GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE, NULL);
    GtkWidget *lab = gtk_label_new(s->str);
    gtk_label_set_selectable(GTK_LABEL(lab), TRUE);
    gtk_misc_set_alignment(GTK_MISC(lab), 0, 0);
    gtk_misc_set_padding(GTK_MISC(lab), 12, 12);
    PangoFontDescription *fd = pango_font_description_from_string("Monospace 9");
    gtk_widget_modify_font(lab, fd); pango_font_description_free(fd);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), lab, TRUE, TRUE, 0);
    gtk_widget_show_all(dlg);
    int r = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    g_string_free(s, TRUE);
    if (r == 1) { mkdirs(A.sky.packdir); sky_load_packs(&A.sky); queue_render(); act_packs(NULL, NULL); }
}

/* ---------- actions ---------- */

static void act_quit(GtkAction *a, gpointer d) { (void)a; (void)d; save_settings(); gtk_main_quit(); }
static void act_zoom_in(GtkAction *a, gpointer d) { (void)a; (void)d; zoom_by(1 / 1.25, -1, -1); }
static void act_zoom_out(GtkAction *a, gpointer d) { (void)a; (void)d; zoom_by(1.25, -1, -1); }
static void act_rot_l(GtkAction *a, gpointer d) { (void)a; (void)d; A.rot = fmod(A.rot + 345, 360); queue_render(); }
static void act_rot_r(GtkAction *a, gpointer d) { (void)a; (void)d; A.rot = fmod(A.rot + 15, 360); queue_render(); }
static void act_north(GtkAction *a, gpointer d) { (void)a; (void)d; A.rot = 0; queue_render(); }
static void act_south(GtkAction *a, gpointer d) { (void)a; (void)d; A.rot = 180; queue_render(); }
static void act_search_focus(GtkAction *a, gpointer d) { (void)a; (void)d; gtk_widget_grab_focus(A.entry); }
static void act_whole(GtkAction *a, gpointer d) { (void)a; (void)d; A.fov = 100; queue_render(); }

static void act_about(GtkAction *a, gpointer d) {
    (void)a; (void)d;
    const char *authors[] = { "Sculptor Astro Soft", NULL };
    gtk_show_about_dialog(GTK_WINDOW(A.win), "program-name", APP_NAME, "version", APP_VERSION,
        "comments", "Mapas estelares en la tradición de los atlas clásicos.\nEpoch Atlas · Classic star charts",
        "copyright", "© 2026 Sculptor Astro Soft",
        "license", "GNU General Public License, versión 3 o posterior.\n\n"
                   "Datos: AT-HYG v3.2 y HYG v4.1 (CC BY-SA 4.0), OpenNGC (CC BY-SA 4.0), d3-celestial (BSD),\n"
                   "Gaia DR3, ESA/Gaia/DPAC (CC BY-SA 3.0 IGO).\n\n"
                   "Los estilos emulan las convenciones gráficas de atlas clásicos, sin afiliación con sus autores ni editoriales.",
        "website", "https://github.com/sculptor-astro-soft/uranographia-desktop",
        "authors", authors, NULL);
}

/* Toggles that map onto flags. */
typedef struct { const char *name; int *flag; int style_default; } Flag;
static Flag FLAGS[] = {
    { "Mirror", &A.mirror, 0 }, { "FlipV", &A.flipv, 0 }, { "Night", &A.night, 0 },
    { "Figures", &A.opt.figures, 1 }, { "MilkyWay", &A.opt.milkyway, 1 }, { "Boundaries", &A.opt.boundaries, 0 },
    { "Grid", &A.opt.grid, 0 }, { "Ecliptic", &A.opt.ecliptic, 1 }, { "GalEq", &A.opt.gal_eq, 1 }, { "Labels", &A.opt.labels, 0 },
};

static int flag_value(Flag *f) {
    if (*f->flag >= 0) return *f->flag;
    const Style *st = &A.styles[A.style];
    if (f->flag == &A.opt.figures) return st->figures;
    if (f->flag == &A.opt.milkyway) return strcmp(st->milkyway, "none") != 0;
    if (f->flag == &A.opt.ecliptic) return st->ecliptic;
    if (f->flag == &A.opt.gal_eq) return st->gal_eq;
    return 0;
}

static void on_toggle(GtkToggleAction *t, gpointer d) {
    if (A.updating) return;
    Flag *f = d;
    int was_night = A.night;
    *f->flag = gtk_toggle_action_get_active(t) ? 1 : 0;
    if (A.night != was_night) apply_theme();
    if (f->flag == &A.mirror || f->flag == &A.flipv) A.has_sel = A.has_sel;
    queue_render();
}

static void on_style_radio(GtkRadioAction *a, GtkRadioAction *cur, gpointer d) {
    (void)a; (void)d;
    if (A.updating) return;
    A.style = gtk_radio_action_get_current_value(cur);
    /* the style decides these again */
    A.opt.figures = A.opt.milkyway = A.opt.ecliptic = A.opt.gal_eq = -1;
    sync_toggles();
    queue_render();
}
static void on_version_radio(GtkRadioAction *a, GtkRadioAction *cur, gpointer d) {
    (void)a; (void)d;
    if (A.updating) return;
    A.field = gtk_radio_action_get_current_value(cur);
    queue_render();
}
static void on_theme_radio(GtkRadioAction *a, GtkRadioAction *cur, gpointer d) {
    (void)a; (void)d;
    if (A.updating) return;
    A.theme = gtk_radio_action_get_current_value(cur);
    apply_theme();
}

static void sync_toggles(void) {
    A.updating = 1;
    for (size_t i = 0; i < sizeof FLAGS / sizeof FLAGS[0]; i++) {
        GtkAction *a = gtk_action_group_get_action(A.actions, FLAGS[i].name);
        if (a) gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(a), flag_value(&FLAGS[i]));
    }
    GtkAction *s = gtk_action_group_get_action(A.actions, "Style0");
    if (s) gtk_radio_action_set_current_value(GTK_RADIO_ACTION(s), A.style);
    GtkAction *v = gtk_action_group_get_action(A.actions, "Desk");
    if (v) gtk_radio_action_set_current_value(GTK_RADIO_ACTION(v), A.field);
    {
        const Style *st = &A.styles[A.style];
        int has = 0;
        for (int i = 0; i < st->npal; i++) if (!strcmp(st->pal[i].id, "deluxe")) has = 1;
        int desk = 0;
        for (int i = 0; i < st->npal; i++) if (!strcmp(st->pal[i].id, "desk")) desk = 1;
        /* with no black-on-white edition, Desk is the colour one */
        gtk_action_set_sensitive(gtk_action_group_get_action(A.actions, "Color"), has || desk);
        if (!(has || desk) && A.field == 2) A.field = 0;
        if (v) gtk_radio_action_set_current_value(GTK_RADIO_ACTION(v), A.field);
    }
    GtkAction *t = gtk_action_group_get_action(A.actions, "ThemeSystem");
    if (t) gtk_radio_action_set_current_value(GTK_RADIO_ACTION(t), A.theme);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(A.mag_spin), A.max_mag);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(A.size_spin), A.size_factor);
    A.updating = 0;
}

static void on_mag_spin(GtkSpinButton *s, gpointer d) { (void)d; if (A.updating) return; A.max_mag = gtk_spin_button_get_value(s); queue_render(); }
static void on_size_spin(GtkSpinButton *s, gpointer d) { (void)d; if (A.updating) return; A.size_factor = gtk_spin_button_get_value(s); queue_render(); }

static const GtkActionEntry ENTRIES[] = {
    { "FileMenu", NULL, "_Archivo", NULL, NULL, NULL },
    { "SaveMap", GTK_STOCK_SAVE, "_Guardar mapa…", "<control>S", "Guardar esta vista en la lista de mapas", G_CALLBACK(act_save_map) },
    { "DeleteMap", GTK_STOCK_DELETE, "_Borrar mapa", NULL, "Borrar el mapa elegido en la lista", G_CALLBACK(act_delete_map) },
    { "ExportPdf", GTK_STOCK_PRINT, "Exportar _PDF…", "<control>P", "Exportar el mapa a PDF en tamaño de página", G_CALLBACK(act_export_pdf) },
    { "ExportPng", NULL, "Exportar _imagen PNG…", NULL, NULL, G_CALLBACK(act_export_png) },
    { "Quit", GTK_STOCK_QUIT, "_Salir", "<control>Q", NULL, G_CALLBACK(act_quit) },
    { "ViewMenu", NULL, "_Ver", NULL, NULL, NULL },
    { "StyleMenu", NULL, "_Estilo", NULL, NULL, NULL },
    { "LayersMenu", NULL, "_Capas", NULL, NULL, NULL },
    { "ThemeMenu", NULL, "_Aspecto de la ventana", NULL, NULL, NULL },
    { "GoMenu", NULL, "_Ir", NULL, NULL, NULL },
    { "Find", GTK_STOCK_FIND, "_Buscar…", "<control>F", "Buscar un objeto o unas coordenadas", G_CALLBACK(act_search_focus) },
    { "ZoomIn", GTK_STOCK_ZOOM_IN, "_Acercar", "<control>plus", "Acercar", G_CALLBACK(act_zoom_in) },
    { "ZoomOut", GTK_STOCK_ZOOM_OUT, "A_lejar", "<control>minus", "Alejar", G_CALLBACK(act_zoom_out) },
    { "Whole", GTK_STOCK_ZOOM_FIT, "Campo _amplio", "<control>0", "Campo de 100°", G_CALLBACK(act_whole) },
    { "RotL", GTK_STOCK_UNDO, "Rotar a la _izquierda", "<control>bracketleft", "Rotar 15°", G_CALLBACK(act_rot_l) },
    { "RotR", GTK_STOCK_REDO, "Rotar a la _derecha", "<control>bracketright", "Rotar 15°", G_CALLBACK(act_rot_r) },
    { "North", GTK_STOCK_GOTO_TOP, "_Norte arriba", "<control>n", "Norte arriba", G_CALLBACK(act_north) },
    { "South", GTK_STOCK_GOTO_BOTTOM, "_Sur arriba", "<control><shift>n", "Sur arriba", G_CALLBACK(act_south) },
    { "CatMenu", NULL, "_Catálogos", NULL, NULL, NULL },
    { "Packs", GTK_STOCK_HARDDISK, "_Paquetes de estrellas…", NULL, "Paquetes de estrellas débiles (Gaia DR3)", G_CALLBACK(act_packs) },
    { "HelpMenu", NULL, "Ay_uda", NULL, NULL, NULL },
    { "About", GTK_STOCK_ABOUT, "_Acerca de…", NULL, NULL, G_CALLBACK(act_about) },
};

static const GtkToggleActionEntry TOGGLES[] = {
    { "Mirror", "ura-mirror", "_Espejo E-O (diagonal)", "<control>m", "Imagen especular, como con un espejo diagonal", NULL, FALSE },
    { "FlipV", NULL, "Invertir _N-S", "<control><shift>m", "Invertir norte y sur", NULL, FALSE },
    { "Night", "ura-night", "Visión _nocturna", "F12", "Rojo sobre negro en toda la aplicación", NULL, FALSE },
    { "Figures", NULL, "_Figuras de las constelaciones", NULL, NULL, NULL, FALSE },
    { "MilkyWay", NULL, "_Vía Láctea", NULL, NULL, NULL, TRUE },
    { "Boundaries", NULL, "_Límites de constelaciones", NULL, NULL, NULL, TRUE },
    { "Grid", NULL, "_Grilla de coordenadas", NULL, NULL, NULL, TRUE },
    { "Ecliptic", NULL, "_Eclíptica", NULL, NULL, NULL, FALSE },
    { "GalEq", NULL, "Ecuador _galáctico", NULL, NULL, NULL, FALSE },
    { "Labels", NULL, "_Rótulos", NULL, NULL, NULL, TRUE },
};

static const GtkRadioActionEntry VERSIONS[] = {
    { "Desk", NULL, "_Desk (negro sobre blanco)", "<control>d", "Versión de escritorio", 0 },
    { "Field", "ura-field", "_Field (blanco sobre negro)", "<control>e", "Versión de campo", 1 },
    { "Color", NULL, "_Color (edición en colores)", "<control>k", "Edición en colores del atlas, si la tiene", 2 },
};
static const GtkRadioActionEntry THEMES[] = {
    { "ThemeSystem", NULL, "Tema del _sistema", NULL, NULL, 0 },
    { "ThemeClassic", NULL, "_Clásico Unix (Motif / NeXT)", NULL, NULL, 1 },
};

static const char *UI =
    "<ui>"
    " <menubar name='Menu'>"
    "  <menu action='FileMenu'><menuitem action='SaveMap'/><menuitem action='DeleteMap'/><separator/>"
    "   <menuitem action='ExportPdf'/><menuitem action='ExportPng'/><separator/><menuitem action='Quit'/></menu>"
    "  <menu action='ViewMenu'><menu action='StyleMenu'><placeholder name='Styles'/></menu>"
    "   <separator/><menuitem action='Desk'/><menuitem action='Field'/><menuitem action='Color'/><menuitem action='Night'/><separator/>"
    "   <menu action='LayersMenu'><menuitem action='Figures'/><menuitem action='MilkyWay'/><menuitem action='Boundaries'/>"
    "    <menuitem action='Grid'/><menuitem action='Ecliptic'/><menuitem action='GalEq'/><separator/><menuitem action='Labels'/></menu>"
    "   <separator/><menuitem action='Mirror'/><menuitem action='FlipV'/><separator/>"
    "   <menu action='ThemeMenu'><menuitem action='ThemeSystem'/><menuitem action='ThemeClassic'/></menu></menu>"
    "  <menu action='GoMenu'><menuitem action='Find'/><separator/><menuitem action='ZoomIn'/><menuitem action='ZoomOut'/>"
    "   <menuitem action='Whole'/><separator/><menuitem action='RotL'/><menuitem action='RotR'/><menuitem action='North'/>"
    "   <menuitem action='South'/></menu>"
    "  <menu action='CatMenu'><menuitem action='Packs'/></menu>"
    "  <menu action='HelpMenu'><menuitem action='About'/></menu>"
    " </menubar>"
    " <toolbar name='Tools'>"
    "  <toolitem action='SaveMap'/><toolitem action='ExportPdf'/><separator/>"
    "  <toolitem action='ZoomIn'/><toolitem action='ZoomOut'/><toolitem action='RotL'/><toolitem action='RotR'/>"
    "  <toolitem action='North'/><separator/>"
    "  <toolitem action='Mirror'/><toolitem action='Field'/><toolitem action='Night'/>"
    " </toolbar>"
    "</ui>";

/* ---------- icons, drawn with Cairo so the app needs no icon theme ---------- */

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
    for (int i = 0; i < 6; i++) { cairo_arc(cr, st[i][0], st[i][1], st[i][2], 0, 2 * M_PI); cairo_fill(cr); }
}
static void icon_night(cairo_t *cr) {
    cairo_set_source_rgb(cr, 0.75, 0.05, 0.05);
    cairo_arc(cr, 12, 12, 8.5, 0, 2 * M_PI);
    cairo_new_sub_path(cr); cairo_arc_negative(cr, 16, 9, 7.5, 2 * M_PI, 0);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD); cairo_fill(cr);
}

static void register_icons(void) {
    GtkIconFactory *f = gtk_icon_factory_new();
    struct { const char *id; void (*draw)(cairo_t *); } I[] = { { "ura-mirror", icon_mirror }, { "ura-field", icon_field }, { "ura-night", icon_night } };
    for (size_t i = 0; i < G_N_ELEMENTS(I); i++) {
        GtkIconSet *set = gtk_icon_set_new();
        int sizes[] = { 16, 24 };
        for (int k = 0; k < 2; k++) {
            cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, sizes[k], sizes[k]);
            cairo_t *cr = cairo_create(s);
            cairo_scale(cr, sizes[k] / 24.0, sizes[k] / 24.0);
            I[i].draw(cr);
            cairo_destroy(cr);
            GdkPixbuf *pb = to_pixbuf(s);
            GtkIconSource *src = gtk_icon_source_new();
            gtk_icon_source_set_pixbuf(src, pb);
            gtk_icon_source_set_size(src, sizes[k] == 16 ? GTK_ICON_SIZE_MENU : GTK_ICON_SIZE_SMALL_TOOLBAR);
            gtk_icon_source_set_size_wildcarded(src, sizes[k] == 24);
            gtk_icon_set_add_source(set, src);
            gtk_icon_source_free(src); g_object_unref(pb); cairo_surface_destroy(s);
        }
        gtk_icon_factory_add(f, I[i].id, set);
        gtk_icon_set_unref(set);
    }
    gtk_icon_factory_add_default(f);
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
    gtk_container_set_border_width(GTK_CONTAINER(child), 2);
    gtk_container_add(GTK_CONTAINER(f), child);
    return f;
}

static GtkWidget *list_view(GtkListStore *store, const char **titles, const int *cols, int n) {
    GtkWidget *tv = gtk_tree_view_new_with_model(GTK_TREE_MODEL(store));
    gtk_tree_view_set_rules_hint(GTK_TREE_VIEW(tv), TRUE);
    for (int i = 0; i < n; i++) {
        GtkCellRenderer *r = gtk_cell_renderer_text_new();
        g_object_set(r, "ypad", 0, NULL);
        GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(titles[i], r, "text", cols[i], NULL);
        gtk_tree_view_column_set_resizable(c, TRUE);
        gtk_tree_view_column_set_sort_column_id(c, cols[i]);
        gtk_tree_view_append_column(GTK_TREE_VIEW(tv), c);
    }
    return tv;
}

static void build_window(void) {
    A.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(A.win), APP_NAME);
    gtk_window_set_default_size(GTK_WINDOW(A.win), 1180, 760);
    gtk_window_set_wmclass(GTK_WINDOW(A.win), "uranographia", "Uranographia");
    char *icon = g_build_filename(A.datadir, "icons", "uranographia.png", NULL);
    gtk_window_set_icon_from_file(GTK_WINDOW(A.win), icon, NULL);
    g_free(icon);
    g_signal_connect(A.win, "delete-event", G_CALLBACK(act_quit), NULL);

    A.actions = gtk_action_group_new("main");
    gtk_action_group_add_actions(A.actions, ENTRIES, G_N_ELEMENTS(ENTRIES), NULL);
    gtk_action_group_add_toggle_actions(A.actions, TOGGLES, G_N_ELEMENTS(TOGGLES), NULL);
    for (size_t i = 0; i < G_N_ELEMENTS(FLAGS); i++)
        g_signal_connect(gtk_action_group_get_action(A.actions, FLAGS[i].name), "toggled", G_CALLBACK(on_toggle), &FLAGS[i]);
    gtk_action_group_add_radio_actions(A.actions, VERSIONS, G_N_ELEMENTS(VERSIONS), A.field, G_CALLBACK(on_version_radio), NULL);
    gtk_action_group_add_radio_actions(A.actions, THEMES, G_N_ELEMENTS(THEMES), A.theme, G_CALLBACK(on_theme_radio), NULL);
    GtkRadioActionEntry styles[NSTYLES]; char names[NSTYLES][16], labels[NSTYLES][96], accel[NSTYLES][16];
    for (int i = 0; i < A.nstyles; i++) {
        snprintf(names[i], 16, "Style%d", i);
        snprintf(labels[i], 96, "%s  —  %s", A.styles[i].sigla, A.styles[i].name);
        snprintf(accel[i], 16, "<alt>%d", i + 1);
        styles[i].name = names[i]; styles[i].stock_id = NULL; styles[i].label = labels[i];
        styles[i].accelerator = accel[i]; styles[i].tooltip = A.styles[i].ref; styles[i].value = i;
    }
    gtk_action_group_add_radio_actions(A.actions, styles, A.nstyles, A.style, G_CALLBACK(on_style_radio), NULL);
    gtk_action_set_short_label(gtk_action_group_get_action(A.actions, "Field"), "Field");
    gtk_action_set_short_label(gtk_action_group_get_action(A.actions, "Mirror"), "Espejo");
    gtk_action_set_short_label(gtk_action_group_get_action(A.actions, "Night"), "Noche");
    gtk_action_set_short_label(gtk_action_group_get_action(A.actions, "North"), "Norte");
    gtk_action_set_short_label(gtk_action_group_get_action(A.actions, "SaveMap"), "Guardar");
    gtk_action_set_short_label(gtk_action_group_get_action(A.actions, "ExportPdf"), "PDF");
    gtk_action_set_short_label(gtk_action_group_get_action(A.actions, "RotL"), "Rotar");
    gtk_action_set_short_label(gtk_action_group_get_action(A.actions, "RotR"), "Rotar");
    g_object_set(gtk_action_group_get_action(A.actions, "Mirror"), "is-important", TRUE, NULL);

    A.ui = gtk_ui_manager_new();
    gtk_ui_manager_insert_action_group(A.ui, A.actions, 0);
    gtk_ui_manager_add_ui_from_string(A.ui, UI, -1, NULL);
    guint merge = gtk_ui_manager_new_merge_id(A.ui);
    for (int i = 0; i < A.nstyles; i++)
        gtk_ui_manager_add_ui(A.ui, merge, "/Menu/ViewMenu/StyleMenu/Styles", names[i], names[i], GTK_UI_MANAGER_MENUITEM, FALSE);
    gtk_window_add_accel_group(GTK_WINDOW(A.win), gtk_ui_manager_get_accel_group(A.ui));

    GtkWidget *vbox = gtk_vbox_new(FALSE, 0);
    gtk_container_add(GTK_CONTAINER(A.win), vbox);
    gtk_box_pack_start(GTK_BOX(vbox), gtk_ui_manager_get_widget(A.ui, "/Menu"), FALSE, FALSE, 0);

    /* toolbar with the search box and the magnitude and size controls */
    GtkWidget *tb = gtk_ui_manager_get_widget(A.ui, "/Tools");
    gtk_toolbar_set_style(GTK_TOOLBAR(tb), GTK_TOOLBAR_BOTH);
    TOOLBAR = tb;
    gtk_toolbar_set_icon_size(GTK_TOOLBAR(tb), GTK_ICON_SIZE_SMALL_TOOLBAR);
    GtkToolItem *sep = gtk_separator_tool_item_new();
    gtk_toolbar_insert(GTK_TOOLBAR(tb), sep, -1);
    GtkWidget *ctl = gtk_table_new(2, 3, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(ctl), 4);
    gtk_container_set_border_width(GTK_CONTAINER(ctl), 2);
    A.entry = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(A.entry), 22);
    gtk_widget_set_tooltip_text(A.entry, "Nombre, designación o coordenadas: Rigel, alfa Cen, M42, NGC 3372, Cruz del Sur, 12h53m -60°20′");
    g_signal_connect(A.entry, "activate", G_CALLBACK(on_search), NULL);
    GtkWidget *l1 = gtk_label_new("Buscar:"); gtk_misc_set_alignment(GTK_MISC(l1), 1, 0.5);
    gtk_table_attach(GTK_TABLE(ctl), l1, 0, 1, 0, 1, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(ctl), A.entry, 1, 3, 0, 1, GTK_FILL | GTK_EXPAND, 0, 0, 0);
    A.mag_spin = gtk_spin_button_new_with_range(5, 18, 0.5);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(A.mag_spin), 1);
    gtk_widget_set_tooltip_text(A.mag_spin, "Magnitud límite más débil (el mapa la alcanza al acercarse)");
    g_signal_connect(A.mag_spin, "value-changed", G_CALLBACK(on_mag_spin), NULL);
    A.size_spin = gtk_spin_button_new_with_range(0.5, 2.0, 0.05);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(A.size_spin), 2);
    gtk_widget_set_tooltip_text(A.size_spin, "Tamaño de todas las estrellas a la vez");
    g_signal_connect(A.size_spin, "value-changed", G_CALLBACK(on_size_spin), NULL);
    GtkWidget *row = gtk_hbox_new(FALSE, 4);
    GtkWidget *l2 = gtk_label_new("Mag. lím.:"); gtk_misc_set_alignment(GTK_MISC(l2), 1, 0.5);
    gtk_table_attach(GTK_TABLE(ctl), l2, 0, 1, 1, 2, GTK_FILL, 0, 0, 0);
    gtk_box_pack_start(GTK_BOX(row), A.mag_spin, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), gtk_label_new("  Tamaño:"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), A.size_spin, FALSE, FALSE, 0);
    gtk_table_attach(GTK_TABLE(ctl), row, 1, 3, 1, 2, GTK_FILL, 0, 0, 0);
    GtkToolItem *ti = gtk_tool_item_new();
    gtk_container_add(GTK_CONTAINER(ti), ctl);
    gtk_toolbar_insert(GTK_TOOLBAR(tb), ti, -1);
    gtk_box_pack_start(GTK_BOX(vbox), tb, FALSE, FALSE, 0);

    /* three panes, as in a mail reader: maps and search | chart and objects | information */
    GtkWidget *outer = gtk_hpaned_new();
    gtk_box_pack_start(GTK_BOX(vbox), outer, TRUE, TRUE, 0);

    GtkWidget *left = gtk_vpaned_new();
    A.maps = gtk_list_store_new(MC_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
    { const char *t[] = { "Mapa", "Estilo · campo" }; const int c[] = { MC_NAME, MC_DETAIL };
      A.maps_view = list_view(A.maps, t, c, 2); }
    g_signal_connect(A.maps_view, "row-activated", G_CALLBACK(on_map_activated), NULL);
    A.results = gtk_list_store_new(RC_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
    { const char *t[] = { "Resultado", "Detalle" }; const int c[] = { RC_LABEL, RC_DETAIL };
      A.results_view = list_view(A.results, t, c, 2); }
    g_signal_connect(A.results_view, "row-activated", G_CALLBACK(on_result_activated), NULL);
    gtk_paned_pack1(GTK_PANED(left), framed(" Mapas guardados ", scrolled(A.maps_view)), TRUE, FALSE);
    gtk_paned_pack2(GTK_PANED(left), framed(" Búsqueda ", scrolled(A.results_view)), TRUE, FALSE);
    gtk_widget_set_size_request(left, 230, -1);
    gtk_paned_pack1(GTK_PANED(outer), left, FALSE, TRUE);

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
    g_signal_connect(A.area, "key-press-event", G_CALLBACK(on_key), NULL);
    GtkWidget *af = gtk_frame_new(NULL);
    gtk_frame_set_shadow_type(GTK_FRAME(af), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(af), A.area);
    gtk_widget_set_size_request(af, 400, 300);
    gtk_paned_pack1(GTK_PANED(center), af, TRUE, FALSE);
    A.objects = gtk_list_store_new(OC_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    { const char *t[] = { "Objeto", "Tipo", "Mag." }; const int c[] = { OC_NAME, OC_TYPE, OC_MAG };
      A.objects_view = list_view(A.objects, t, c, 3); }
    g_signal_connect(A.objects_view, "row-activated", G_CALLBACK(on_object_activated), NULL);
    {
        GtkTreeViewColumn *mc = gtk_tree_view_get_column(GTK_TREE_VIEW(A.objects_view), 2);
        GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(mc));
        gtk_tree_view_column_set_cell_data_func(mc, cells->data, mag_cell, NULL, NULL);
        g_list_free(cells);
        gtk_tree_sortable_set_sort_column_id(GTK_TREE_SORTABLE(A.objects), OC_MAG, GTK_SORT_ASCENDING);
        gtk_tree_view_column_set_expand(gtk_tree_view_get_column(GTK_TREE_VIEW(A.objects_view), 0), TRUE);
    }
    GtkWidget *objs = scrolled(A.objects_view);
    gtk_widget_set_size_request(objs, -1, 120);
    gtk_paned_pack2(GTK_PANED(center), framed(" Objetos en el mapa ", objs), FALSE, TRUE);
    gtk_paned_set_position(GTK_PANED(center), 520);
    gtk_paned_pack1(GTK_PANED(inner), center, TRUE, TRUE);

    A.info_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(A.info_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(A.info_view), FALSE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(A.info_view), 6);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(A.info_view), GTK_WRAP_WORD);
    PangoFontDescription *fd = pango_font_description_from_string("Monospace 9");
    gtk_widget_modify_font(A.info_view, fd); pango_font_description_free(fd);
    GtkWidget *info = framed(" Ficha ", scrolled(A.info_view));
    gtk_widget_set_size_request(info, 250, -1);
    gtk_paned_pack2(GTK_PANED(inner), info, FALSE, TRUE);
    info_set("Hacé clic en una estrella o un objeto para ver su ficha.\n\n"
             "Arrastrar: mover\nRueda, + y −: acercar / alejar\nFlechas: desplazar\nBotón derecho o Mayús + arrastrar: rotar\n"
             "Doble clic: centrar\n\nSobre el mapa:\n  M  espejo E-O   Mayús+M  N-S\n  D / F / C  Desk, Field, Color\n"
             "  N / S  norte o sur arriba\n  [ ]  rotar 15°\n  /  buscar\n  F12  visión nocturna");

    A.status = gtk_statusbar_new();
    gtk_box_pack_start(GTK_BOX(vbox), A.status, FALSE, FALSE, 0);
}

/* ---------- data directory ---------- */

static int has_data(const char *dir) {
    char p[1024]; snprintf(p, sizeof p, "%s/sky/stars.csv", dir);
    return access(p, R_OK) == 0;
}

static void find_datadir(const char *argv0) {
    const char *env = getenv("URANOGRAPHIA_DATA");
    if (env && has_data(env)) { snprintf(A.datadir, sizeof A.datadir, "%s", env); return; }
    char exe[1024]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
        exe[n] = 0;
        char *dir = g_path_get_dirname(exe);
        const char *rel[] = { "data", "../data", "../share/uranographia" };
        for (int i = 0; i < 3; i++) {
            char *c = g_build_filename(dir, rel[i], NULL);
            if (has_data(c)) { char *r = realpath(c, NULL); snprintf(A.datadir, sizeof A.datadir, "%s", r ? r : c); free(r); g_free(c); g_free(dir); return; }
            g_free(c);
        }
        g_free(dir);
    }
    (void)argv0;
    snprintf(A.datadir, sizeof A.datadir, "%s", DATADIR);
}

static void usage(void) {
    printf("Uso: uranographia [opciones]\n\n"
           "  --goto TEXTO       centrar en un objeto o coordenadas (\"M42\", \"alfa Cen\", \"12h53m -60 20\")\n"
           "  --fov GRADOS       campo a lo ancho\n"
           "  --style ID         sa2k, csa, cdsa, u2k, nsa, sp, psa, vsa\n"
           "  --desk | --field | --color   versión del estilo\n"
           "  --mirror           espejo E-O (diagonal)   --flip  invertir N-S\n"
           "  --rot GRADOS       rotación\n"
           "  --mag MAG          magnitud límite más débil\n"
           "  --pdf ARCHIVO      exportar a PDF y salir (sin ventana)\n"
           "  --page NOMBRE      a4, a4v, a3, a3v, a5, letter (con --pdf)\n"
           "  --png ARCHIVO      exportar a PNG y salir; --size ANCHOxALTO (1600x1100)\n"
           "  --list-styles      mostrar los estilos\n"
           "  --version\n");
}

/* Exports without a window; returns the exit code. */
static int batch_export(const char *pdf, const char *png, const char *page, int pw_px, int ph_px) {
    if (pdf) {
        int pg = 0;
        const char *ids[] = { "a4", "a4v", "a3", "a3v", "a5", "letter" };
        for (int i = 0; page && i < 6; i++) if (!g_ascii_strcasecmp(page, ids[i])) pg = i;
        double pw = PAGES[pg].w * 72 / 25.4, ph = PAGES[pg].h * 72 / 25.4;
        cairo_surface_t *s = cairo_pdf_surface_create(pdf, pw, ph);
        cairo_t *cr = cairo_create(s);
        draw_page(cr, pw, ph, 1);
        cairo_show_page(cr);
        cairo_destroy(cr);
        cairo_status_t st = cairo_surface_status(s);
        cairo_surface_destroy(s);
        if (st != CAIRO_STATUS_SUCCESS) { fprintf(stderr, "uranographia: %s: %s\n", pdf, cairo_status_to_string(st)); return 1; }
    }
    if (png) {
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, pw_px, ph_px);
        cairo_t *cr = cairo_create(s);
        Proj p; proj_init(&p, A.ra, A.dec, scale_for(A.fov, pw_px), pw_px / 2.0, ph_px / 2.0, A.rot, A.mirror, A.flipv);
        Palette nb; const Palette *pal = current_palette(&nb);
        const Style *st = &A.styles[A.style];
        ChartOpts o = A.opt; o.size_factor = A.size_factor; o.adaptive_size = 1;
        o.dso_per_cm2 = st->density / st->dso_ratio * 1.6; o.grid_dec = auto_dec_step(st, A.fov);
        render_chart(cr, pw_px, ph_px, &p, &A.sky, st, pal, &o, A.mm, chart_mlim(&p, A.mm), NULL);
        cairo_destroy(cr);
        if (cairo_surface_write_to_png(s, png) != CAIRO_STATUS_SUCCESS) { fprintf(stderr, "uranographia: no pude escribir %s\n", png); return 1; }
        cairo_surface_destroy(s);
    }
    return 0;
}

int main(int argc, char **argv) {
    int have_display = gtk_init_check(&argc, &argv);
    find_datadir(argv[0]);
    if (sky_load(&A.sky, A.datadir) < 0) {
        fprintf(stderr, "uranographia: no encuentro los datos del cielo en %s (definí URANOGRAPHIA_DATA)\n", A.datadir);
        if (!have_display) return 1;
        GtkWidget *m = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE,
            "No encuentro los datos del cielo en %s.\nDefiní URANOGRAPHIA_DATA con la carpeta de datos.", A.datadir);
        gtk_dialog_run(GTK_DIALOG(m));
        return 1;
    }
    for (int i = 0; i < NSTYLES; i++) {
        char p[1024]; snprintf(p, sizeof p, "%s/styles/%s.json", A.datadir, STYLE_ORDER[i]);
        if (style_load(&A.styles[A.nstyles], p) == 0) A.nstyles++;
    }
    if (!A.nstyles) { fprintf(stderr, "uranographia: no styles in %s/styles\n", A.datadir); return 1; }

    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) snprintf(A.confdir, sizeof A.confdir, "%s/uranographia", xdg);
    else snprintf(A.confdir, sizeof A.confdir, "%s/.config/uranographia", getenv("HOME") ? getenv("HOME") : ".");
    { char *d = g_path_get_dirname(A.sky.packdir); snprintf(A.mapsdir, sizeof A.mapsdir, "%s/maps", d); g_free(d); }

    /* defaults: the Southern Cross, Sky Atlas 2000.0 style */
    A.ra = 187.0; A.dec = -60.0; A.fov = 40; A.rot = 0;
    A.max_mag = 11.0; A.size_factor = 1.0;
    chart_opts_default(&A.opt);
    load_settings();
    if (A.max_mag > sky_reach(&A.sky) && sky_reach(&A.sky) >= 11) A.max_mag = sky_reach(&A.sky);

    double dpi = have_display ? gdk_screen_get_resolution(gdk_screen_get_default()) : 96;
    if (dpi <= 0) dpi = 96;
    A.mm = dpi / 25.4;

    /* command line */
    const char *go = NULL, *pdf = NULL, *png = NULL, *page = NULL; int pw = 1600, ph = 1100;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i]; const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--version")) { printf("%s %s\n", APP_NAME, APP_VERSION); return 0; }
        else if (!strcmp(a, "--list-styles")) { for (int k = 0; k < A.nstyles; k++) printf("%-5s %-5s %s — %s\n", A.styles[k].id, A.styles[k].sigla, A.styles[k].name, A.styles[k].ref); return 0; }
        else if (!strcmp(a, "--goto") && v) { go = v; i++; }
        else if (!strcmp(a, "--fov") && v) { A.fov = atof(v); i++; }
        else if (!strcmp(a, "--rot") && v) { A.rot = atof(v); i++; }
        else if (!strcmp(a, "--mag") && v) { A.max_mag = atof(v); i++; }
        else if (!strcmp(a, "--style") && v) {
            int found = 0;
            for (int k = 0; k < A.nstyles; k++) if (!g_ascii_strcasecmp(A.styles[k].id, v) || !g_ascii_strcasecmp(A.styles[k].sigla, v)) { A.style = k; found = 1; }
            if (!found) { fprintf(stderr, "uranographia: estilo desconocido: %s (ver --list-styles)\n", v); return 2; }
            A.opt.figures = A.opt.milkyway = A.opt.ecliptic = A.opt.gal_eq = -1;
            i++;
        }
        else if (!strcmp(a, "--desk")) A.field = 0;
        else if (!strcmp(a, "--field")) A.field = 1;
        else if (!strcmp(a, "--color")) A.field = 2;
        else if (!strcmp(a, "--mirror")) A.mirror = 1;
        else if (!strcmp(a, "--flip")) A.flipv = 1;
        else if (!strcmp(a, "--pdf") && v) { pdf = v; i++; }
        else if (!strcmp(a, "--png") && v) { png = v; i++; }
        else if (!strcmp(a, "--page") && v) { page = v; i++; }
        else if (!strcmp(a, "--size") && v) { sscanf(v, "%dx%d", &pw, &ph); i++; }
        else { fprintf(stderr, "uranographia: opción desconocida: %s\n", a); usage(); return 2; }
    }
    if (go) {
        Target t[4];
        int n = sky_search(&A.sky, go, t, 4);
        if (!n) { fprintf(stderr, "uranographia: no encuentro «%s»\n", go); return 1; }
        A.ra = t[0].ra; A.dec = t[0].dec;
        int fov_given = 0;
        for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--fov")) fov_given = 1;
        if (!fov_given && strcmp(t[0].kind, "coord")) A.fov = t[0].fov;
    }
    if (pdf || png) return batch_export(pdf, png, page, pw, ph);
    if (!have_display) { fprintf(stderr, "uranographia: no hay pantalla (DISPLAY). Para exportar sin ventana: --pdf o --png.\n"); return 1; }

    A.rc_default = g_strdupv(gtk_rc_get_default_files());
    if (A.theme) apply_theme();
    register_icons();
    build_window();
    sync_toggles();
    fill_maps();
    gtk_widget_show_all(A.win);
    gtk_widget_grab_focus(A.area);
    gtk_main();
    return 0;
}
