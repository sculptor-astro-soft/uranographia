/*
 * Online catalogues for SkyView, from VizieR (CDS, vizier.cds.unistra.fr).
 *
 * Each catalogue that is on is asked for the circle of the field on the screen (a little wider, so small moves need
 * nothing new), in the tab-separated ASU format, with the positions worked out by VizieR itself in J2000 degrees
 * (_RAJ2000, _DEJ2000) whatever the catalogue keeps. The columns are then taken by name from the header: a catalogue
 * without the expected magnitude or size column is still drawn, only without them. The answers are kept as files, so
 * a field visited again is drawn without the network.
 *
 * Wide fields would bring millions of stars: each catalogue has a widest field (Gaia 1°, Tycho-2 20°), and a row
 * limit, brightest first.
 */
#include "vizier.h"
#include "i18n.h"
#include <glib.h>
#include <glib/gstdio.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

static const CatDef DEFS[] = {
    /* stars */
    { "gaia",  "Gaia DR3",            N_("Estrellas"), "I/355/gaiadr3", "Gmag",  "Source",    NULL, 0, 1.0, 20000, CAT_STAR, 0.98, 0.78, 0.25 },
    { "ucac4", "UCAC4",               N_("Estrellas"), "I/322A/out",    "f.mag", "UCAC4",     NULL, 0, 3.0, 20000, CAT_STAR, 0.40, 0.80, 1.00 },
    { "apass", "APASS DR9",           N_("Estrellas"), "II/336/apass9", "Vmag",  NULL,        NULL, 0, 3.0, 20000, CAT_STAR, 0.55, 1.00, 0.55 },
    { "tmass", N_("2MASS infrarrojo"),  N_("Estrellas"), "II/246/out",    "Jmag",  "2MASS",     NULL, 0, 1.5, 20000, CAT_STAR, 1.00, 0.45, 0.45 },
    { "tyc2",  "Tycho-2",             N_("Estrellas"), "I/259/tyc2",    "VTmag", NULL,        NULL, 0, 20,  20000, CAT_STAR, 0.95, 0.95, 0.55 },
    { "usnob", "USNO-B1.0",           N_("Estrellas"), "I/284/out",     "R1mag", "USNO-B1.0", NULL, 0, 1.0, 20000, CAT_STAR, 0.80, 0.60, 1.00 },
    /* doubles and variables */
    { "wds",   N_("WDS dobles"),        N_("Dobles y variables"), "B/wds/wds", "mag1", "Disc",  NULL, 0, 20, 10000, CAT_DOUBLE, 0.35, 0.95, 0.95 },
    { "vsx",   N_("VSX variables"),     N_("Dobles y variables"), "B/vsx/vsx", "max",  "Name",  NULL, 0, 10, 10000, CAT_VARIABLE, 1.00, 0.55, 0.90 },
    /* galaxies */
    { "pgc",   "PGC HyperLEDA",     N_("Galaxias"), "VII/237/pgc",     NULL, "PGC", "logD25", 1, 10, 10000, CAT_GALAXY, 1.00, 0.55, 0.40 },
    { "ugc",   "UGC",                 N_("Galaxias"), "VII/26D/catalog", NULL, "UGC", "MajAxis", 0, 30, 5000, CAT_GALAXY, 1.00, 0.70, 0.50 },
    /* nebulae and clusters */
    { "sh2",   N_("Sharpless HII"),    N_("Nebulosas y cúmulos"), "VII/20/catalog",   NULL, "Sh2",  "Diam",  0, 60, 2000, CAT_NEBULA, 0.45, 1.00, 0.55 },
    { "lbn",   N_("LBN brillantes"),  N_("Nebulosas y cúmulos"), "VII/9/catalog",    NULL, NULL,   "Diam1", 0, 60, 2000, CAT_NEBULA, 0.60, 0.95, 0.70 },
    { "vdb",   N_("vdB reflexión"),   N_("Nebulosas y cúmulos"), "VII/21/catalog",   NULL, "VdB",  NULL,    0, 60, 2000, CAT_NEBULA, 0.55, 0.75, 1.00 },
    { "ldn",   N_("LDN oscuras"),     N_("Nebulosas y cúmulos"), "VII/7A/ldn",       NULL, "LDN",  "Area",  2, 60, 2000, CAT_DARK, 0.65, 0.65, 0.75 },
    { "barn",  N_("Barnard oscuras"),           N_("Nebulosas y cúmulos"), "VII/220A/barnard", NULL, "Barn", "Diam",  0, 60, 2000, CAT_DARK, 0.75, 0.70, 0.60 },
    { "pn",    N_("Planetarias (Strasbourg-ESO)"),       N_("Nebulosas y cúmulos"), "V/84/main",        NULL, "Name", NULL,    0, 60, 2000, CAT_PN, 0.40, 1.00, 0.85 },
    { "ocl",   N_("Cúmulos abiertos (Dias)"),     N_("Nebulosas y cúmulos"), "B/ocl/clusters",   NULL, "Cluster", "Diam", 0, 60, 2000, CAT_CLUSTER, 1.00, 0.90, 0.35 },
};
#define NDEFS ((int)(sizeof DEFS / sizeof DEFS[0]))

static CatData data[NDEFS];
static char dir[600];

int vizier_count(void) { return NDEFS; }
const CatDef *vizier_def(int i) { return &DEFS[i]; }
CatData *vizier_data(int i) { return &data[i]; }
void vizier_set_dir(const char *d) { snprintf(dir, sizeof dir, "%s", d); }

/* ---------- reading an ASU table ---------- */

static void clear(CatData *c) {
    for (int i = 0; i < c->n; i++) g_free(c->rows[i].row);
    free(c->rows); c->rows = NULL; c->n = 0;
    g_strfreev(c->cols); c->cols = NULL; c->ncols = 0;
}

static int col_of(const CatData *c, const char *name) {
    if (!name) return -1;
    for (int i = 0; i < c->ncols; i++) if (!strcmp(c->cols[i], name)) return i;
    return -1;
}

static double num(const char *s) {
    while (*s == ' ') s++;
    if (!*s) return NAN;
    char *e; double v = g_ascii_strtod(s, &e);
    return e == s ? NAN : v;
}

/* Header line, a line of units, a line of dashes, then the data; "#" lines are comments. */
static int load_table(int k, const char *path) {
    const CatDef *d = &DEFS[k]; CatData *c = &data[k];
    gchar *text; gsize len;
    if (!g_file_get_contents(path, &text, &len, NULL)) return 0;
    clear(c);
    gchar **lines = g_strsplit(text, "\n", -1);
    g_free(text);
    int stage = 0, ira = -1, idec = -1, imag = -1, ilab = -1, isize = -1, cap = 0;
    for (int i = 0; lines[i]; i++) {
        char *l = lines[i];
        size_t n = strlen(l); if (n && l[n - 1] == '\r') l[n - 1] = 0;
        if (!l[0] || l[0] == '#') { if (stage == 3) stage = 0; continue; }   /* a new table starts after comments */
        if (stage == 0) {
            if (c->cols) continue;   /* only the first table */
            c->cols = g_strsplit(l, "\t", -1);
            c->ncols = (int)g_strv_length(c->cols);
            for (int q = 0; q < c->ncols; q++) g_strstrip(c->cols[q]);
            ira = col_of(c, "_RAJ2000"); idec = col_of(c, "_DEJ2000");
            imag = col_of(c, d->mag); isize = col_of(c, d->size);
            ilab = col_of(c, d->label);
            if (ilab < 0) for (int q = 0; q < c->ncols; q++) if (q != ira && q != idec) { ilab = q; break; }
            stage = 1; continue;
        }
        if (stage == 1) { stage = 2; continue; }   /* units */
        if (stage == 2) { stage = 3; continue; }   /* dashes */
        if (ira < 0 || idec < 0) break;
        gchar **f = g_strsplit(l, "\t", -1);
        int nf = (int)g_strv_length(f);
        if (nf > ira && nf > idec) {
            CatRow r; memset(&r, 0, sizeof r);
            r.ra = num(f[ira]); r.dec = num(f[idec]);
            r.mag = imag >= 0 && imag < nf ? num(f[imag]) : NAN;
            double s = isize >= 0 && isize < nf ? num(f[isize]) : NAN;
            if (d->size_kind == 1 && !isnan(s)) s = 0.1 * pow(10, s);                   /* log D25 in 0.1′ */
            else if (d->size_kind == 2 && !isnan(s)) s = 2 * sqrt(s / M_PI) * 60;        /* area in deg² */
            r.size = s;
            if (ilab >= 0 && ilab < nf) { snprintf(r.label, sizeof r.label, "%s", f[ilab]); g_strstrip(r.label); }
            if (!isnan(r.ra) && !isnan(r.dec)) {
                r.row = g_strdup(l);
                if (c->n == cap) { cap = cap ? 2 * cap : 256; c->rows = realloc(c->rows, sizeof(CatRow) * (size_t)cap); }
                c->rows[c->n++] = r;
            }
        }
        g_strfreev(f);
    }
    g_strfreev(lines);
    return c->cols != NULL && ira >= 0;
}

/* ---------- asking VizieR ---------- */

typedef struct { int k; double ra, dec, r; char path[800], tmp[820]; void (*changed)(void); } Job;

static void on_table(GPid pid, gint status, gpointer ud) {
    Job *j = ud;
    g_spawn_close_pid(pid);
    CatData *c = &data[j->k];
    c->pending = 0;
    int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0 && g_rename(j->tmp, j->path) == 0;
    if (!ok) g_unlink(j->tmp);
    if (ok && load_table(j->k, j->path)) { c->qra = j->ra; c->qdec = j->dec; c->qr = j->r; c->failed = 0; }
    else { c->failed = 1; if (ok) g_unlink(j->path); }
    if (j->changed) j->changed();
    g_free(j);
}

static void ask(int k, double ra, double dec, double r, void (*changed)(void)) {
    const CatDef *d = &DEFS[k]; CatData *c = &data[k];
    /* centres and radii on a coarse grid, so a field visited again finds its file */
    double step = fmax(r / 4, 0.005);
    ra = round(ra / step) * step; dec = round(dec / step) * step;
    Job *j = g_new0(Job, 1);
    j->k = k; j->ra = ra; j->dec = dec; j->r = r; j->changed = changed;
    char *sub = g_build_filename(dir, d->id, NULL);
    g_mkdir_with_parents(sub, 0755);
    snprintf(j->path, sizeof j->path, "%s/%09.4f_%+08.4f_%.4f.tsv", sub, ra, dec, r);
    snprintf(j->tmp, sizeof j->tmp, "%s.part", j->path);
    g_free(sub);
    if (g_file_test(j->path, G_FILE_TEST_EXISTS) && load_table(k, j->path)) {
        c->qra = ra; c->qdec = dec; c->qr = r; c->failed = 0;
        g_free(j);
        if (changed) changed();
        return;
    }
    const char *base = getenv("URANOGRAPHIA_VIZIER");   /* another server, for tests */
    if (!base || !*base) base = "https://vizier.cds.unistra.fr/viz-bin/asu-tsv";
    char *src = g_uri_escape_string(d->source, "/", FALSE);
    char url[1400], sort[64] = "";
    if (d->mag) { char *m = g_uri_escape_string(d->mag, NULL, FALSE); snprintf(sort, sizeof sort, "&-sort=%s", m); g_free(m); }
    snprintf(url, sizeof url, "%s?-source=%s&-c=%.6f%%20%+.6f&-c.rd=%.5f&-out.max=%d&-out.add=_RAJ2000,_DEJ2000&-oc.form=dec%s",
             base, src, ra, dec, r, d->max_rows, sort);
    g_free(src);
    char *curl = g_find_program_in_path("curl"), *wget = curl ? NULL : g_find_program_in_path("wget");
    gchar *argv[16]; int a = 0;
    if (curl) {
        argv[a++] = curl; argv[a++] = "-fsL"; argv[a++] = "--connect-timeout"; argv[a++] = "20"; argv[a++] = "--max-time"; argv[a++] = "120";
        argv[a++] = "-o"; argv[a++] = j->tmp; argv[a++] = url;
    } else if (wget) {
        argv[a++] = wget; argv[a++] = "-q"; argv[a++] = "-T"; argv[a++] = "60"; argv[a++] = "-O"; argv[a++] = j->tmp; argv[a++] = url;
    } else { c->failed = 1; g_free(j); return; }
    argv[a] = NULL;
    GPid pid;
    if (!g_spawn_async(NULL, argv, NULL, G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                       NULL, NULL, &pid, NULL)) { c->failed = 1; g_free(j); }
    else { c->pending = 1; g_child_watch_add(pid, on_table, j); }
    g_free(curl); g_free(wget);
}

static double ang(double ra1, double de1, double ra2, double de2) {
    double a = sin(de1 * M_PI / 180) * sin(de2 * M_PI / 180) + cos(de1 * M_PI / 180) * cos(de2 * M_PI / 180) * cos((ra1 - ra2) * M_PI / 180);
    return acos(fmax(-1, fmin(1, a))) * 180 / M_PI;
}

void vizier_update(double ra, double dec, double radius, void (*changed)(void)) {
    for (int k = 0; k < NDEFS; k++) {
        CatData *c = &data[k];
        if (!c->on || c->pending) continue;
        if (2 * radius > DEFS[k].max_fov * 1.42) continue;   /* too wide for this one: the panel says so */
        if (c->qr > 0 && ang(ra, dec, c->qra, c->qdec) + radius <= c->qr) continue;   /* already covered */
        double r = fmin(radius * 1.5, DEFS[k].max_fov * 0.75);
        if (r < radius) r = radius;
        ask(k, ra, dec, r, changed);
    }
}

/* ---------- drawing ---------- */

static void symbol(cairo_t *cr, int shape, double x, double y, double rad, double mm) {
    cairo_new_path(cr);
    switch (shape) {
    case CAT_STAR: cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr); break;
    case CAT_GALAXY: {
        cairo_save(cr); cairo_translate(cr, x, y); cairo_scale(cr, 1, 0.55);
        cairo_arc(cr, 0, 0, rad, 0, 2 * M_PI); cairo_restore(cr); cairo_stroke(cr); break;
    }
    case CAT_NEBULA: cairo_rectangle(cr, x - rad, y - rad, 2 * rad, 2 * rad); cairo_stroke(cr); break;
    case CAT_DARK: {
        double d[2] = { 0.8 * mm, 0.6 * mm }; cairo_set_dash(cr, d, 2, 0);
        cairo_rectangle(cr, x - rad, y - rad, 2 * rad, 2 * rad); cairo_stroke(cr); cairo_set_dash(cr, NULL, 0, 0); break;
    }
    case CAT_CLUSTER: {
        double d[2] = { 0.3 * mm, 0.5 * mm }; cairo_set_dash(cr, d, 2, 0);
        cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr); cairo_set_dash(cr, NULL, 0, 0); break;
    }
    case CAT_PN:
        cairo_arc(cr, x, y, rad * 0.6, 0, 2 * M_PI); cairo_stroke(cr);
        for (int k = 0; k < 4; k++) {
            double a = k * M_PI / 2;
            cairo_move_to(cr, x + rad * 0.6 * cos(a), y + rad * 0.6 * sin(a)); cairo_line_to(cr, x + rad * 1.2 * cos(a), y + rad * 1.2 * sin(a));
        }
        cairo_stroke(cr); break;
    case CAT_DOUBLE:
        cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr);
        cairo_move_to(cr, x - rad * 1.8, y); cairo_line_to(cr, x - rad, y);
        cairo_move_to(cr, x + rad, y); cairo_line_to(cr, x + rad * 1.8, y); cairo_stroke(cr); break;
    case CAT_VARIABLE:
        cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr);
        cairo_arc(cr, x, y, rad * 0.35, 0, 2 * M_PI); cairo_fill(cr); break;
    }
}

void vizier_draw(cairo_t *cr, const Proj *p, double w, double h, double mm, int labels, int night) {
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("Sans");
    pango_font_description_set_absolute_size(fd, 2.1 * mm * PANGO_SCALE);
    pango_layout_set_font_description(ly, fd);
    for (int k = 0; k < NDEFS; k++) {
        const CatDef *d = &DEFS[k]; CatData *c = &data[k];
        c->shown = 0;
        if (!c->on || !c->n) continue;
        if (night) cairo_set_source_rgb(cr, 0.55 + 0.3 * (k % 2), 0, 0); else cairo_set_source_rgb(cr, d->r, d->g, d->b);
        cairo_set_line_width(cr, fmax(0.8, 0.14 * mm));
        /* a scale of sizes from the brightest to the faintest of what came */
        double m0 = 99, m1 = -99;
        for (int i = 0; i < c->n; i++) if (!isnan(c->rows[i].mag)) { m0 = fmin(m0, c->rows[i].mag); m1 = fmax(m1, c->rows[i].mag); }
        int nlab = 0;
        for (int i = 0; i < c->n; i++) {
            const CatRow *r = &c->rows[i];
            double x, y;
            if (proj_xy(p, r->ra, r->dec, &x, &y) < 0.1 || x < -20 || y < -20 || x > w + 20 || y > h + 20) continue;
            double rad;
            if (!isnan(r->size) && r->size > 0) rad = fmax(0.6 * mm, r->size / 120.0 * D2R * p->scale);   /* its real size */
            else if (!isnan(r->mag) && m1 > m0) rad = (0.5 + 1.1 * (m1 - r->mag) / (m1 - m0)) * mm;
            else rad = 0.9 * mm;
            symbol(cr, d->shape, x, y, rad, mm);
            c->shown++;
            if (labels && r->label[0] && nlab < 300) {
                pango_layout_set_text(ly, r->label, -1);
                cairo_move_to(cr, x + rad + 0.6 * mm, y - 1.1 * mm);
                pango_cairo_show_layout(cr, ly);
                nlab++;
            }
        }
    }
    pango_font_description_free(fd); g_object_unref(ly);
}

int vizier_pick(const Proj *p, double x, double y, double tol, int *row) {
    int best = -1; double bd = tol;
    for (int k = 0; k < NDEFS; k++) {
        CatData *c = &data[k];
        if (!c->on) continue;
        for (int i = 0; i < c->n; i++) {
            double px, py;
            if (proj_xy(p, c->rows[i].ra, c->rows[i].dec, &px, &py) < 0.1) continue;
            double d = hypot(px - x, py - y);
            if (d < bd) { bd = d; best = k; *row = i; }
        }
    }
    return best;
}
