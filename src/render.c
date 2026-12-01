#include "render.h"
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void chart_opts_default(ChartOpts *o) {
    o->figures = o->milkyway = o->ecliptic = o->gal_eq = -1;
    o->boundaries = o->grid = o->labels = 1;
    o->edge_labels = 1;
    o->grid_dec = NAN; o->dso_max_mag = NAN; o->dso_per_cm2 = NAN;
    o->size_factor = 1.0; o->adaptive_size = 0; o->bright_soft = 0; o->notes = 1;
    o->backdrop = NULL; o->backdrop_ud = NULL;
    o->stars = o->dso = 1;
}

void drawn_clear(DrawnList *d) { d->n = 0; d->faint = 0; }
static void drawn_add(DrawnList *d, int kind, int index, double x, double y, double r) {
    if (!d) return;
    if (d->n == d->cap) { d->cap = d->cap ? d->cap * 2 : 512; d->items = realloc(d->items, sizeof(Drawn) * (size_t)d->cap); }
    Drawn *e = &d->items[d->n++];
    e->kind = kind; e->index = index; e->x = x; e->y = y; e->r = r;
}

/* ---------- magnitudes and sizes ---------- */

static double table_diam(const Style *st, double m) {
    const double (*t)[2] = st->table; int n = st->ntable;
    if (m <= t[0][0]) return t[0][1];
    if (m >= t[n - 1][0]) return t[n - 1][1];
    for (int i = 1; i < n; i++) if (m <= t[i][0])
        return t[i - 1][1] + (t[i][1] - t[i - 1][1]) * (m - t[i - 1][0]) / (t[i][0] - t[i - 1][0]);
    return t[n - 1][1];
}

/* Star diameter in mm: stepped by the style's magnitude step; Field boosts the faint stars. */
#define KNEE 1.5

/* Smaller stars on scales smaller than the printed atlas: gently (to the 0.3 power), never below half. */
double chart_star_scale(const ChartOpts *o, const Style *st, double mm_per_deg) {
    return o->size_factor * (o->adaptive_size ? fmin(fmax(pow(mm_per_deg / st->native_scale, 0.3), 0.5), 1.0) : 1.0);
}

double star_diam(double m, double mlim, const Style *st, const Palette *pal, double soft) {
    double step = st->mag_step;
    double mq = fmin(ceil(m / step - 1e-9) * step, mlim);
    double d;
    if (st->ntable >= 2) {
        /* The atlas legend spans its brightest class to its own limit; a chart reaching another limit
           stretches or squeezes the magnitudes onto that span. */
        double b = st->table[0][0], f = st->table[st->ntable - 1][0];
        double mm = mlim > b + 0.5 ? b + (mq - b) * (f - b) / (mlim - b) : f;
        d = table_diam(st, mm);
    } else d = st->d_faint * pow(st->ratio, mlim - mq);
    d += pal->faint_boost * fmax(0.0, 1 - (mlim - mq) / 4.0);
    double top = fmax(st->d_max, st->ntable ? st->table[0][1] : 0);
    d = fmin(fmax(d, pal->d_min), top);
    if (soft > 0 && d > KNEE) d = KNEE * pow(d / KNEE, 1 - fmin(soft, 0.9));
    return d;
}

static const double ALL_SKY[][2] = {
    {0, 4}, {1, 15}, {2, 49}, {3, 177}, {4, 518}, {5, 1630}, {6, 5048}, {7, 15608}, {8, 44983}, {9, 123934},
    {10, 329734}, {11, 869693}, {12, 2265524}, {13, 5508308}, {14, 12643937}, {15, 27637645}, {16, 6.3e7},
    {17, 1.33e8}, {18, 2.7e8},
};

static double mag_for_count(double n) {
    double ln = log(fmax(n, 1.0));
    int k = sizeof ALL_SKY / sizeof ALL_SKY[0];
    for (int i = 1; i < k; i++) {
        double l0 = log(ALL_SKY[i - 1][1]), l1 = log(ALL_SKY[i][1]);
        if (ln <= l1) return ALL_SKY[i - 1][0] + (ALL_SKY[i][0] - ALL_SKY[i - 1][0]) * fmax(0.0, (ln - l0) / (l1 - l0));
    }
    return ALL_SKY[k - 1][0];
}

/* Faintest magnitude that keeps `density` stars per cm² at mm_per_deg, where the sky is `local` times as crowded. */
double mag_for_density(double density, double mm_per_deg, double local) {
    if (local < 0.2) local = 0.2; if (local > 6) local = 6;
    double per_deg2 = density * (mm_per_deg / 10.0) * (mm_per_deg / 10.0) / local;
    return mag_for_count(per_deg2 * 41253.0);
}

double mag_limit_for(double fov, double max_mag) {
    double m = 8.5 + 2.4 * log10(50.0 / fmax(fov, 0.5));
    return m < 3 ? 3 : (m > max_mag ? max_mag : m);
}

static const double NICE_DEC[] = { 0.25, 0.5, 1, 2, 5, 10, 15, 20, 30 };
static const double NICE_RA[] = { 0.25, 0.5, 1, 1.25, 1.5, 2, 2.5, 3, 3.75, 5, 7.5, 10, 15, 30 };

double auto_dec_step(const Style *st, double fov) {
    double best = NICE_DEC[0];
    for (size_t i = 0; i < sizeof NICE_DEC / sizeof NICE_DEC[0]; i++) if (NICE_DEC[i] <= fov / 4.0) best = NICE_DEC[i];
    return fmin(best, st->dec_step);
}

/* The RA step that goes with a Dec step: cells about square, opened up towards the poles where the hour circles
   close in. The grid follows the field, finer on small charts, rather than the printed atlas. */
double grid_ra_step(const Style *st, double dec_step, double dec0) {
    (void)st;
    double target = dec_step / fmax(cos(dec0 * D2R), 0.05);
    for (size_t i = 0; i < sizeof NICE_RA / sizeof NICE_RA[0]; i++) if (NICE_RA[i] >= target * 0.9) return NICE_RA[i];
    return 30;
}

static void grid_steps(const Style *st, double grid_dec, double dec0, double *ra_step, double *dec_step) {
    *dec_step = isnan(grid_dec) ? st->dec_step : grid_dec;
    *ra_step = isnan(grid_dec) ? st->ra_step : grid_ra_step(st, *dec_step, dec0);
    if (st->ra_adaptive && isnan(grid_dec)) *ra_step = grid_ra_step(st, *dec_step, dec0);
}

/* ---------- drawing helpers ---------- */

typedef struct { double l, t, r, b; } Box;

typedef struct {
    cairo_t *cr;
    cairo_t *lk;              /* colour under each point (Milky Way, filled objects), for the stars' rings */
    cairo_surface_t *lks;
    unsigned char *lkdata; int lkstride, lkw, lkh;
    cairo_t *om; cairo_surface_t *oms;   /* where the filled objects are, so the constellation names keep off them */
    int in_dso;
    double w, h, mm;
    const Proj *p;
    const Style *st;
    const Palette *pal;
    Box *boxes; int nbox, capbox;
    PangoLayout *layout;
    PangoFontDescription *font;
    DrawnList *drawn;
    double sf, halo_px, mlim, soft;
} R;

static void rgb(cairo_t *cr, Col c) { cairo_set_source_rgb(cr, c.r, c.g, c.b); }
static Col lerp(Col a, Col b, double t) { Col c = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1 }; return c; }

static void block(R *r, double l, double t, double rr, double b) {
    if (r->nbox == r->capbox) { r->capbox = r->capbox ? r->capbox * 2 : 1024; r->boxes = realloc(r->boxes, sizeof(Box) * (size_t)r->capbox); }
    Box *x = &r->boxes[r->nbox++]; x->l = l; x->t = t; x->r = rr; x->b = b;
}
/* Whether a point of the sky is inside a constellation: its boundaries run along RA and Dec, so the test is done
   in those coordinates, with RA taken around the point. */
static int in_rings(const RingSet *rs, double ra, double dec) {
    int c = 0;
    for (int k = 0; k < rs->nrings; k++) {
        const Ring *g = &rs->rings[k];
        for (int i = 0, j = g->n - 1; i < g->n; j = i++) {
            double x1 = fmod(g->xy[2 * i] - ra + 540, 360) - 180, y1 = g->xy[2 * i + 1];
            double x2 = fmod(g->xy[2 * j] - ra + 540, 360) - 180, y2 = g->xy[2 * j + 1];
            if ((y1 > dec) != (y2 > dec) && 0 < (x2 - x1) * (dec - y1) / (y2 - y1) + x1) c = !c;
        }
    }
    return c;
}

static int box_free(R *r, Box b) {
    if (b.l < 2 || b.t < 2 || b.r > r->w - 2 || b.b > r->h - 2) return 0;
    for (int i = 0; i < r->nbox; i++) {
        Box *o = &r->boxes[i];
        if (o->l < b.r && b.l < o->r && o->t < b.b && b.t < o->b) return 0;
    }
    return 1;
}

/* Fills the current path on the chart and in the colour map under it. */
static void fill_both(R *r, Col c, cairo_fill_rule_t rule) {
    cairo_path_t *path = cairo_copy_path(r->cr);
    rgb(r->cr, c); cairo_set_fill_rule(r->cr, rule); cairo_fill(r->cr);
    cairo_set_fill_rule(r->cr, CAIRO_FILL_RULE_WINDING);
    if (r->lk) {
        cairo_new_path(r->lk); cairo_append_path(r->lk, path);
        cairo_set_source_rgb(r->lk, c.r, c.g, c.b); cairo_set_fill_rule(r->lk, rule); cairo_fill(r->lk);
    }
    if (r->om && r->in_dso) {
        cairo_new_path(r->om); cairo_append_path(r->om, path);
        cairo_set_fill_rule(r->om, rule); cairo_fill(r->om);
    }
    cairo_path_destroy(path);
}

static Col halo_at(R *r, double x, double y) {
    if (r->lkdata) {
        int ix = (int)x, iy = (int)y;
        if (ix >= 0 && iy >= 0 && ix < r->lkw && iy < r->lkh) {
            unsigned v = *(unsigned *)(r->lkdata + iy * r->lkstride + 4 * ix);
            if (v >> 24) { Col c = { ((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0, (v & 255) / 255.0, 1 }; return c; }
        }
    }
    return r->pal->halo;
}

static void set_font(R *r, double size_pt, int italic, double spacing) {
    double pt = r->mm * 25.4 / 72.0;
    pango_font_description_set_family(r->font, "Sans");
    pango_font_description_set_style(r->font, italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
    pango_font_description_set_absolute_size(r->font, size_pt * pt * PANGO_SCALE);
    pango_layout_set_font_description(r->layout, r->font);
    PangoAttrList *al = pango_attr_list_new();
    if (spacing > 0) pango_attr_list_insert(al, pango_attr_letter_spacing_new((int)(spacing * size_pt * pt * PANGO_SCALE)));
    pango_layout_set_attributes(r->layout, al);
    pango_attr_list_unref(al);
}

/* Width, height (ink of a capital) and baseline offset of a text. */
static void measure(R *r, const char *text, double *tw, double *th, double *base) {
    pango_layout_set_text(r->layout, text, -1);
    PangoRectangle ink, log;
    pango_layout_get_extents(r->layout, &ink, &log);
    *tw = log.width / (double)PANGO_SCALE;
    *base = pango_layout_get_baseline(r->layout) / (double)PANGO_SCALE;
    *th = pango_font_description_get_size(r->font) / (double)PANGO_SCALE * 0.72;
}

static void text_at(R *r, const char *text, double x, double baseline, Col c) {
    double tw, th, base;
    measure(r, text, &tw, &th, &base);
    rgb(r->cr, c);
    cairo_move_to(r->cr, x, baseline - base);
    pango_cairo_show_layout(r->cr, r->layout);
}

/* Places a label around a mark of radius rad, if there is room. */
static void label(R *r, double x, double y, double rad, const char *text, Col c) {
    double tw, th, base;
    measure(r, text, &tw, &th, &base);
    double g = 0.5 * r->mm;
    double cand[8][2] = {
        { x + rad + g, y + th * 0.5 }, { x + rad * 0.7 + g, y - rad * 0.5 },
        { x - rad - g - tw, y + th * 0.5 }, { x - rad * 0.7 - g - tw, y - rad * 0.5 },
        { x + rad * 0.7 + g, y + rad * 0.6 + th }, { x - rad * 0.7 - g - tw, y + rad * 0.6 + th },
        { x - tw / 2, y - rad - g }, { x - tw / 2, y + rad + g + th },
    };
    for (int i = 0; i < 8; i++) {
        Box b = { cand[i][0], cand[i][1] - th, cand[i][0] + tw, cand[i][1] };
        if (box_free(r, b)) {
            block(r, b.l, b.t, b.r, b.b);
            rgb(r->cr, c);
            cairo_move_to(r->cr, b.l, b.b - base);
            pango_cairo_show_layout(r->cr, r->layout);
            return;
        }
    }
}

typedef void (*AtFn)(int i, int n, double *ra, double *dec, void *ud);

static void polyline(R *r, AtFn at, int n, void *ud) {
    double ra, dec, x, y; int first = 1;
    cairo_new_path(r->cr);
    for (int i = 0; i <= n; i++) {
        at(i, n, &ra, &dec, ud);
        double cosc = proj_xy(r->p, ra, dec, &x, &y);
        if (cosc < -0.5) { first = 1; continue; }
        if (first) { cairo_move_to(r->cr, x, y); first = 0; } else cairo_line_to(r->cr, x, y);
    }
    cairo_stroke(r->cr);
}

/* ---------- Milky Way, far side ---------- */

static double dot3(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross3(const double *a, const double *b, double *o) {
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}
static void unit(double ra, double dec, double *v) {
    v[0] = cos(dec * D2R) * cos(ra * D2R); v[1] = cos(dec * D2R) * sin(ra * D2R); v[2] = sin(dec * D2R);
}

/* Whether the great-circle arc a→b (normal na) crosses the edge u→v. */
static int arcs_cross(const double *a, const double *b, const double *na, const double *u, const double *v) {
    double su = dot3(na, u), sv = dot3(na, v);
    if ((su > 0) == (sv > 0)) return 0;
    double nb[3], t[3], p[3], c[3];
    cross3(u, v, nb); cross3(na, nb, t);
    double l = sqrt(dot3(t, t));
    if (l < 1e-15) return 0;
    for (int sg = 1; sg >= -1; sg -= 2) {
        for (int k = 0; k < 3; k++) p[k] = sg * t[k] / l;
        cross3(a, p, c); if (dot3(c, na) < 0) continue;
        cross3(p, b, c); if (dot3(c, na) < 0) continue;
        cross3(u, p, c); if (dot3(c, nb) < 0) continue;
        cross3(p, v, c); if (dot3(c, nb) < 0) continue;
        return 1;
    }
    return 0;
}

/* Whether the point opposite (ra0, dec0) lies inside Milky Way level `lvl` (it goes to infinity in the projection). */
static int far_side_inside(const Feature *f, double ra0, double dec0) {
    double x[3] = { -cos(dec0 * D2R) * cos(ra0 * D2R), -cos(dec0 * D2R) * sin(ra0 * D2R), -sin(dec0 * D2R) };
    double q[3]; unit(192.85948, 27.12825, q);
    if (dot3(q, x) < -0.99) for (int k = 0; k < 3; k++) q[k] = -q[k];
    double nq[3]; cross3(q, x, nq);
    int c = 0;
    for (int r = 0; r < f->parts.nrings; r++) {
        const Ring *g = &f->parts.rings[r];
        for (int i = 0; i < g->n; i++) {
            int j = (i + 1) % g->n;
            double u[3], v[3];
            unit(g->xy[2 * i], g->xy[2 * i + 1], u); unit(g->xy[2 * j], g->xy[2 * j + 1], v);
            if (arcs_cross(q, x, nq, u, v)) c++;
        }
    }
    return c % 2;
}

/* ---------- grid ---------- */

typedef struct { double a, b, c; } Line3;
static void at_ra(int i, int n, double *ra, double *dec, void *ud) { Line3 *l = ud; *ra = l->a; *dec = l->b + (l->c - l->b) * i / n; }
static void at_dec(int i, int n, double *ra, double *dec, void *ud) { Line3 *l = ud; *dec = l->a; *ra = l->b + 2 * l->c * i / n; }
static void at_gal(int i, int n, double *ra, double *dec, void *ud) { (void)ud; gal_equator(i * 360.0 / n, ra, dec); }
static void at_ecl(int i, int n, double *ra, double *dec, void *ud) { (void)ud; ecliptic_pt(i * 360.0 / n, ra, dec); }

/* Edge labels: where a grid line enters the view (left and bottom edges first). */
typedef struct { double x, y; int edge; char text[24]; } EdgeLabel;

static void edge_cross(R *r, AtFn at, int n, void *ud, const char *text, EdgeLabel *out, int *nout, int max) {
    double ra, dec, x0 = 0, y0 = 0, x, y; int have = 0;
    for (int i = 0; i <= n && *nout < max; i++) {
        at(i, n, &ra, &dec, ud);
        if (proj_xy(r->p, ra, dec, &x, &y) < -0.5) { have = 0; continue; }
        if (have) {
            /* crossing of the bottom (0) or left (1) edge */
            if ((y0 - r->h) * (y - r->h) < 0) {
                double t = (r->h - y0) / (y - y0), xc = x0 + (x - x0) * t;
                if (xc > 0 && xc < r->w) { EdgeLabel *e = &out[(*nout)++]; e->x = xc; e->y = r->h; e->edge = 0; snprintf(e->text, sizeof e->text, "%s", text); }
            }
            if (x0 * x < 0 && *nout < max) {
                double t = -x0 / (x - x0), yc = y0 + (y - y0) * t;
                if (yc > 0 && yc < r->h) { EdgeLabel *e = &out[(*nout)++]; e->x = 0; e->y = yc; e->edge = 1; snprintf(e->text, sizeof e->text, "%s", text); }
            }
        }
        x0 = x; y0 = y; have = 1;
    }
}

static void ra_text(double ra, int degrees, char *o, size_t n) {
    if (degrees) { snprintf(o, n, "%g°", ra); return; }
    double h = ra / 15.0; int hh = (int)floor(h + 1e-9); double m = (h - hh) * 60;
    if (m < 0.01) snprintf(o, n, "%dh", hh);
    else if (fabs(m - round(m)) < 0.01) snprintf(o, n, "%dh%02dm", hh, (int)round(m));
    else snprintf(o, n, "%dh%04.1fm", hh, m);
}
static void dec_text(double dec, char *o, size_t n) {
    double a = fabs(dec); int d = (int)floor(a + 1e-9); int m = (int)round((a - d) * 60);
    if (m == 60) { d++; m = 0; }
    if (m) snprintf(o, n, "%s%d°%02d′", dec < 0 ? "−" : "+", d, m);
    else snprintf(o, n, "%s%d°", dec < 0 ? "−" : (dec > 0 ? "+" : ""), d);
}

/* ---------- deep sky ---------- */

static int is_neb(const char *t) {
    return !strcmp(t, "Neb") || !strcmp(t, "HII") || !strcmp(t, "EmN") || !strcmp(t, "RfN") || !strcmp(t, "SNR");
}

static void dash(cairo_t *cr, double a, double b) { double d[2] = { a, b }; cairo_set_dash(cr, d, 2, 0); }
static void nodash(cairo_t *cr) { cairo_set_dash(cr, NULL, 0, 0); }

/* Draws a deep-sky symbol; returns its radius. */
static double draw_dso(R *r, const Dso *o, double x, double y, double mm_per_deg) {
    cairo_t *cr = r->cr; const Style *st = r->st; const Palette *pal = r->pal; double mm = r->mm;
    double maj = isnan(o->maj) ? 0 : o->maj;
    double size_mm = maj / 60 * mm_per_deg;
    int to_scale = maj >= st->scale_arcmin;
    cairo_set_line_width(cr, 0.16 * mm);
    /* real outlines of nebulae, faint outer level first */
    if (st->noutline && (is_neb(o->type) || !strcmp(o->type, "Cl+N"))) {
        int lv[4]; int n = st->noutline; memcpy(lv, st->outline_levels, sizeof lv);
        for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (lv[j] < lv[i]) { int t = lv[i]; lv[i] = lv[j]; lv[j] = t; }
        /* none of the style's levels for this object: its brightest outline, rather than a square symbol */
        int any = 0;
        for (int i = 0; i < n; i++) if (lv[i] >= 1 && lv[i] < MAX_OUTLINE_LV && o->outline[lv[i]]) any = 1;
        if (!any) for (int l = MAX_OUTLINE_LV - 1; l >= 1; l--) if (o->outline[l]) { lv[0] = l; n = 1; break; }
        int drew = 0; double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
        for (int i = 0; i < n; i++) {
            if (lv[i] < 1 || lv[i] >= MAX_OUTLINE_LV) continue;
            const RingSet *rs = o->outline[lv[i]];
            if (!rs) continue;
            cairo_new_path(cr);
            for (int k = 0; k < rs->nrings; k++) {
                const Ring *g = &rs->rings[k];
                for (int q = 0; q < g->n; q++) {
                    double px, py;
                    proj_xy(r->p, g->xy[2 * q], g->xy[2 * q + 1], &px, &py);
                    if (q == 0) cairo_move_to(cr, px, py); else cairo_line_to(cr, px, py);
                    if (px < x0) x0 = px; if (px > x1) x1 = px; if (py < y0) y0 = py; if (py > y1) y1 = py;
                }
                cairo_close_path(cr);
            }
            cairo_path_t *path = cairo_copy_path(cr);
            if (pal->nneb) fill_both(r, pal->neb_fill[i < pal->nneb ? i : pal->nneb - 1], CAIRO_FILL_RULE_WINDING);
            cairo_new_path(cr); cairo_append_path(cr, path); cairo_path_destroy(path);
            rgb(cr, pal->neb_line); cairo_set_line_width(cr, 0.12 * mm); cairo_stroke(cr);
            drew = 1;
        }
        if (drew) return fmax(1 * mm, 0.25 * ((x1 - x0) + (y1 - y0)) / 2);
    }
    if (!strcmp(o->type, "G")) {
        double a = fmax((to_scale ? size_mm : fmin(fmax(size_mm, 1.2), 2.2)) / 2 * mm, 0.6 * mm);
        double ratio = (!isnan(o->min) && maj > 0) ? o->min / maj : 0.55;
        double b = fmax(a * ratio, 0.35 * mm);
        double ang = proj_north_angle(r->p, o->ra, o->dec) - proj_east_sign(r->p, o->ra, o->dec) * (isnan(o->pa) ? 0 : o->pa) * D2R;
        double ca = cos(ang), sa = sin(ang);
        cairo_new_path(cr);
        for (int k = 0; k <= 40; k++) {
            double t = k * 2 * M_PI / 40, u = a * cos(t), v = b * sin(t);
            double px = x + u * ca - v * sa, py = y + u * sa + v * ca;
            if (k == 0) cairo_move_to(cr, px, py); else cairo_line_to(cr, px, py);
        }
        cairo_close_path(cr);
        if (!strcmp(st->gal_mode, "filled") && pal->gal_fill.ok) {
            cairo_path_t *path = cairo_copy_path(cr);
            fill_both(r, pal->gal_fill, CAIRO_FILL_RULE_WINDING);
            cairo_append_path(cr, path); cairo_path_destroy(path);
        }
        rgb(cr, pal->gal_line.ok ? pal->gal_line : pal->dso_line); cairo_stroke(cr);
        return a;
    }
    if (!strcmp(o->type, "OCl")) {
        double rad = (to_scale ? fmax(size_mm, 2) : 1.9) / 2 * mm;
        Col line = pal->ocl_line.ok ? pal->ocl_line : pal->dso_line;
        if (pal->ocl_fill.ok) { cairo_new_path(cr); cairo_arc(cr, x, y, rad, 0, 2 * M_PI); fill_both(r, pal->ocl_fill, CAIRO_FILL_RULE_WINDING); }
        cairo_new_path(cr);
        cairo_arc(cr, x, y, rad, 0, 2 * M_PI);
        rgb(cr, line);
        if (!strcmp(st->ocl_mode, "filled") && pal->ocl_fill.ok) { cairo_set_line_width(cr, 0.1 * mm); cairo_stroke(cr); }
        else {
            cairo_set_line_width(cr, 0.25 * mm);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            if (!strcmp(st->ocl_mode, "dotted")) dash(cr, 0.01, 0.45 * mm); else dash(cr, 0.3 * mm, 0.25 * mm);
            cairo_stroke(cr); nodash(cr);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
        }
        return rad;
    }
    if (!strcmp(o->type, "GCl")) {
        double rad = (to_scale ? fmax(size_mm, 2.2) : 2) / 2 * mm;
        if (pal->gcl_fill.ok) { cairo_new_path(cr); cairo_arc(cr, x, y, rad, 0, 2 * M_PI); fill_both(r, pal->gcl_fill, CAIRO_FILL_RULE_WINDING); }
        Col lc = pal->gcl_fill.ok ? (pal->ocl_line.ok ? pal->ocl_line : pal->dso_line) : pal->dso_line;
        rgb(cr, lc);
        cairo_new_path(cr); cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr);
        cairo_set_line_width(cr, 0.12 * mm);
        cairo_move_to(cr, x - rad, y); cairo_line_to(cr, x + rad, y);
        cairo_move_to(cr, x, y - rad); cairo_line_to(cr, x, y + rad); cairo_stroke(cr);
        return rad;
    }
    if (!strcmp(o->type, "PN")) {
        double rad = 0.8 * mm;
        rgb(cr, pal->pn);
        cairo_new_path(cr); cairo_arc(cr, x, y, rad * 0.6, 0, 2 * M_PI);
        if (!strcmp(st->pn_mode, "filled")) { cairo_path_t *pp = cairo_copy_path(cr); fill_both(r, pal->pn, CAIRO_FILL_RULE_WINDING); cairo_append_path(cr, pp); cairo_path_destroy(pp); rgb(cr, pal->pn); }
        cairo_stroke(cr);
        for (int k = 0; k < 4; k++) {
            double a = k * M_PI / 2;
            cairo_move_to(cr, x + rad * 0.6 * cos(a), y + rad * 0.6 * sin(a));
            cairo_line_to(cr, x + rad * 1.15 * cos(a), y + rad * 1.15 * sin(a));
        }
        cairo_stroke(cr);
        return rad;
    }
    /* nebulae and cluster + nebula */
    double hh = (to_scale ? fmax(size_mm, 2) : 1.8) / 2 * mm;
    if (pal->nneb) { cairo_new_path(cr); cairo_rectangle(cr, x - hh, y - hh, 2 * hh, 2 * hh); fill_both(r, pal->neb_fill[0], CAIRO_FILL_RULE_WINDING); }
    rgb(cr, pal->neb_line);
    cairo_new_path(cr); cairo_rectangle(cr, x - hh, y - hh, 2 * hh, 2 * hh); cairo_stroke(cr);
    if (!strcmp(o->type, "Cl+N")) {
        dash(cr, 0.3 * mm, 0.2 * mm);
        cairo_new_path(cr); cairo_arc(cr, x, y, hh * 0.7, 0, 2 * M_PI); cairo_stroke(cr);
        nodash(cr);
    }
    return hh * 1.2;
}

typedef struct { double x, y; int i; int rank; double mag; } Cand;

/* How far an object reaches from its centre, degrees: half its size or its farthest outline point. */
static double dso_extent(const Dso *o) {
    double e = isnan(o->maj) ? 0 : o->maj / 120.0;
    for (int lv = 1; lv < MAX_OUTLINE_LV; lv++) {
        const RingSet *rs = o->outline[lv];
        if (!rs) continue;
        for (int k = 0; k < rs->nrings; k++) for (int q = 0; q < rs->rings[k].n; q++) {
            double d = ang_sep(o->ra, o->dec, rs->rings[k].xy[2 * q], rs->rings[k].xy[2 * q + 1]);
            if (d > e) e = d;
        }
    }
    return e;
}
static int cmp_cand(const void *a, const void *b) {
    const Cand *x = a, *y = b;
    if (x->rank != y->rank) return x->rank - y->rank;
    return x->mag < y->mag ? -1 : x->mag > y->mag;
}

/* ---------- stars ---------- */

static void disc(R *r, double x, double y, double rad) {
    Col h = halo_at(r, x, y);
    cairo_new_path(r->cr);
    cairo_arc(r->cr, x, y, rad + r->halo_px, 0, 2 * M_PI); rgb(r->cr, h); cairo_fill(r->cr);
    cairo_arc(r->cr, x, y, rad, 0, 2 * M_PI); rgb(r->cr, r->pal->star); cairo_fill(r->cr);
}

typedef struct { R *r; } FaintCtx;
static void faint_star(double ra, double dec, double m, void *ud) {
    R *r = ((FaintCtx *)ud)->r;
    double x, y;
    if (proj_xy(r->p, ra, dec, &x, &y) < 0) return;
    if (x < -10 || y < -10 || x > r->w + 10 || y > r->h + 10) return;
    disc(r, x, y, star_diam(m, r->mlim, r->st, r->pal, r->soft) * r->sf / 2 * r->mm);
    if (r->drawn) r->drawn->faint++;
}

static int on_object(R *r, Box b) {
    if (!r->oms) return 0;
    unsigned char *d = cairo_image_surface_get_data(r->oms); int st = cairo_image_surface_get_stride(r->oms);
    for (int y = (int)fmax(b.t, 0); y < (int)fmin(b.b, r->lkh); y += 2)
        for (int x = (int)fmax(b.l, 0); x < (int)fmin(b.r, r->lkw); x += 2) if (d[y * st + x]) return 1;
    return 0;
}

/* Tirion writes each name inside its constellation, close to a boundary and clear of stars: the free place of the
   view nearest to the boundary, with the whole name inside the constellation. */
static int con_along_boundary(R *r, const Sky *sky, const char *id, double tw, double th, Box *out) {
    const Feature *f = NULL;
    for (int i = 0; i < sky->nbounds; i++) if (!g_ascii_strcasecmp(sky->bounds[i].id, id)) { f = &sky->bounds[i]; break; }
    if (!f) return 0;
    /* the boundary on the screen, in small steps */
    int cap = 4096, np = 0; double *pt = malloc(sizeof(double) * 2 * (size_t)cap);
    for (int k = 0; k < f->parts.nrings; k++) {
        const Ring *g = &f->parts.rings[k];
        for (int q = 0; q < g->n; q++) {
            int q2 = (q + 1) % g->n;
            double r1 = g->xy[2 * q], d1 = g->xy[2 * q + 1], dr = fmod(g->xy[2 * q2] - r1 + 540, 360) - 180, dd = g->xy[2 * q2 + 1] - d1;
            int n = (int)(fmax(fabs(dr) * cos(d1 * D2R), fabs(dd)) / 0.5) + 1;
            for (int s = 0; s < n; s++) {
                double x, y;
                if (proj_xy(r->p, r1 + dr * s / n, d1 + dd * s / n, &x, &y) <= 0) continue;
                if (x < -r->w || y < -r->h || x > 2 * r->w || y > 2 * r->h) continue;
                if (np == cap) { cap *= 2; pt = realloc(pt, sizeof(double) * 2 * (size_t)cap); }
                pt[2 * np] = x; pt[2 * np + 1] = y; np++;
            }
        }
    }
    double g = fmax(th, 3.0 * r->mm), best = 1e30, pad = 0.6 * r->mm;
    Box bb = { 0, 0, 0, 0 };
    for (double cy = g / 2; cy < r->h && np; cy += g * 0.5) for (double cx = g / 2; cx < r->w; cx += g * 0.5) {
        Box b = { cx - tw / 2 - pad, cy - th / 2, cx + tw / 2 + pad, cy + th / 2 };
        if (!cairo_in_clip(r->cr, b.l, b.t) || !cairo_in_clip(r->cr, b.r, b.b) || !cairo_in_clip(r->cr, b.l, b.b) || !cairo_in_clip(r->cr, b.r, b.t)) continue;
        double d2 = 1e30; int cross = 0;
        double m = 0.7 * r->mm;   /* the line runs beside the name, never through it */
        for (int i = 0; i < np && !cross; i++) {
            double dx = pt[2 * i] - cx, dy = pt[2 * i + 1] - cy; double e = dx * dx + dy * dy; if (e < d2) d2 = e;
            cross = pt[2 * i] > b.l - m && pt[2 * i] < b.r + m && pt[2 * i + 1] > b.t - m && pt[2 * i + 1] < b.b + m;
        }
        if (cross || d2 >= best) continue;
        int in = 1;
        double cs[5][2] = { { cx, cy }, { b.l, b.t }, { b.r, b.t }, { b.l, b.b }, { b.r, b.b } };
        for (int k = 0; k < 5 && in; k++) { double ra, dec; proj_inv(r->p, cs[k][0], cs[k][1], &ra, &dec); in = in_rings(&f->parts, ra, dec); }
        if (!in || !box_free(r, b) || on_object(r, b)) continue;
        best = d2; bb = b;
    }
    free(pt);
    if (best >= 1e30) return 0;
    bb.l += pad; bb.r -= pad;
    *out = bb;
    return 1;
}

/* ---------- the chart ---------- */

void render_chart(cairo_t *cr, double w, double h, const Proj *p, const Sky *sky, const Style *st, const Palette *pal,
                  const ChartOpts *opt, double mm, double mlim, DrawnList *drawn) {
    R r; memset(&r, 0, sizeof r);
    r.cr = cr; r.w = w; r.h = h; r.mm = mm; r.p = p; r.st = st; r.pal = pal; r.drawn = drawn; r.mlim = mlim;
    if (drawn) drawn_clear(drawn);
    r.lkw = (int)ceil(w); r.lkh = (int)ceil(h);
    r.lks = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, r.lkw, r.lkh);
    r.lk = cairo_create(r.lks);
    if (st->con_boundary) { r.oms = cairo_image_surface_create(CAIRO_FORMAT_A8, r.lkw, r.lkh); r.om = cairo_create(r.oms); }
    cairo_set_antialias(r.lk, CAIRO_ANTIALIAS_NONE);
    r.layout = pango_cairo_create_layout(cr);
    r.font = pango_font_description_new();

    double cra, cdec, ira, idec;
    proj_inv(p, w / 2, h / 2, &cra, &cdec);
    proj_inv(p, 0, 0, &ira, &idec);
    double radius = ang_sep(cra, cdec, ira, idec) + 2;
    double x, y;

    cairo_save(cr);
    cairo_rectangle(cr, 0, 0, w, h); cairo_clip(cr);
    rgb(cr, pal->bg); cairo_paint(cr);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

    /* Milky Way */
    int mw_on = opt->milkyway >= 0 ? opt->milkyway : strcmp(st->milkyway, "none") != 0;
    if (mw_on && pal->nmw) {
        int nf = !strcmp(st->milkyway, "flat") ? 1 : sky->nmw;
        for (int lvl = 0; lvl < nf; lvl++) {
            const Feature *f = &sky->mw[lvl];
            int far = far_side_inside(f, p->ra0, p->dec0);
            cairo_new_path(cr);
            /* the antipode inside this level: even-odd filling needs a frame around the screen */
            if (far) cairo_rectangle(cr, -w, -h, 3 * w, 3 * h);
            for (int k = 0; k < f->parts.nrings; k++) {
                const Ring *g = &f->parts.rings[k];
                for (int q = 0; q < g->n; q++) {
                    proj_xy(p, g->xy[2 * q], g->xy[2 * q + 1], &x, &y);
                    if (q == 0) cairo_move_to(cr, x, y); else cairo_line_to(cr, x, y);
                }
                cairo_close_path(cr);
            }
            Col c = pal->mw[lvl < pal->nmw ? lvl : pal->nmw - 1];
            cairo_path_t *path = cairo_copy_path(cr);
            fill_both(&r, c, CAIRO_FILL_RULE_EVEN_ODD);
            if (st->mw_outline && pal->mw_line.ok) {
                cairo_append_path(cr, path); rgb(cr, pal->mw_line); cairo_set_line_width(cr, 0.1 * mm); cairo_stroke(cr);
            }
            cairo_path_destroy(path);
        }
    }

    /* the photographs of the sky, in front of the Milky Way and behind everything else */
    if (opt->backdrop) { cairo_save(cr); opt->backdrop(cr, p, w, h, opt->backdrop_ud); cairo_restore(cr); cairo_new_path(cr); }

    /* grid */
    double ra_step, dec_step;
    EdgeLabel edges[160]; int nedge = 0;
    grid_steps(st, opt->grid_dec, p->dec0, &ra_step, &dec_step);
    if (opt->grid) {
        rgb(cr, pal->grid); cairo_set_line_width(cr, fmax(1.0, 0.08 * mm));
        double dlo = fmax(-89.9, cdec - radius), dhi = fmin(89.9, cdec + radius);
        double win = ra_window(cdec, radius);
        double seg = fmax(radius / 90.0, 0.02);
        int nm = (int)((dhi - dlo) / seg); if (nm < 16) nm = 16; if (nm > 900) nm = 900;
        double ra = win >= 180 ? 0 : floor((cra - win) / ra_step) * ra_step;
        double ra_end = win >= 180 ? 360 - 1e-6 : cra + win;
        for (; ra <= ra_end; ra += ra_step) {
            Line3 l = { ra, dlo, dhi };
            polyline(&r, at_ra, nm, &l);
            char t[24]; ra_text(norm360(ra), st->ra_degrees, t, sizeof t);
            if (opt->edge_labels) edge_cross(&r, at_ra, nm, &l, t, edges, &nedge, 160);
        }
        for (double dec = ceil((dlo + 1e-9) / dec_step) * dec_step; dec <= dhi; dec += dec_step) {
            if (dec <= -90 || dec >= 90) continue;
            double span = win >= 180 ? 180.0 : fmin(180.0, radius / fmax(cos(dec * D2R), 0.02) * 1.3 + 1);
            int np = (int)(2 * span * cos(dec * D2R) / seg); if (np < 16) np = 16; if (np > 1800) np = 1800;
            Line3 l = { dec, cra - span, span };
            polyline(&r, at_dec, np, &l);
            char t[24]; dec_text(dec, t, sizeof t);
            if (opt->edge_labels) edge_cross(&r, at_dec, np, &l, t, edges, &nedge, 160);
        }
    }

    /* constellation boundaries */
    if (opt->boundaries) {
        rgb(cr, pal->bound);
        if (st->bound_dash) { cairo_set_line_width(cr, fmax(1.0, 0.14 * mm)); dash(cr, 0.75 * mm, 0.5 * mm); }
        else cairo_set_line_width(cr, fmax(0.8, 0.1 * mm));
        for (int i = 0; i < sky->nbounds; i++) for (int k = 0; k < sky->bounds[i].parts.nrings; k++) {
            const Ring *g = &sky->bounds[i].parts.rings[k];
            int first = 1;
            cairo_new_path(cr);
            for (int q = 0; q < g->n - 1; q++) {
                double r1 = g->xy[2 * q], d1 = g->xy[2 * q + 1], r2 = g->xy[2 * q + 2], d2 = g->xy[2 * q + 3];
                if (ang_sep(r1, d1, cra, cdec) > radius + 30) { first = 1; continue; }
                double dr = fmod(r2 - r1 + 540, 360) - 180;
                int n = (int)(fmax(fabs(dr) * cos(d1 * D2R), fabs(d2 - d1)) / 1.0); if (n < 1) n = 1;
                for (int s = 0; s <= n; s++) {
                    double t = (double)s / n;
                    proj_xy(p, r1 + dr * t, d1 + (d2 - d1) * t, &x, &y);
                    if (first) { cairo_move_to(cr, x, y); first = 0; } else cairo_line_to(cr, x, y);
                }
            }
            cairo_stroke(cr);
        }
        nodash(cr);
    }

    /* constellation figures */
    if (opt->figures >= 0 ? opt->figures : st->figures) {
        Col fc = pal->fig.ok ? pal->fig : lerp(pal->con_name, pal->bg, 0.35);
        rgb(cr, fc); cairo_set_line_width(cr, 0.35 * mm); cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        for (int i = 0; i < sky->nlines; i++) for (int k = 0; k < sky->lines[i].parts.nrings; k++) {
            const Ring *g = &sky->lines[i].parts.rings[k];
            if (g->n && ang_sep(g->xy[0], g->xy[1], cra, cdec) > radius + 40) continue;
            cairo_new_path(cr);
            for (int q = 0; q < g->n; q++) {
                proj_xy(p, g->xy[2 * q], g->xy[2 * q + 1], &x, &y);
                if (q == 0) cairo_move_to(cr, x, y); else cairo_line_to(cr, x, y);
            }
            cairo_stroke(cr);
        }
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    }

    /* reference lines */
    if (opt->gal_eq >= 0 ? opt->gal_eq : st->gal_eq) {
        double d[4] = { 1 * mm, 0.4 * mm, 0.2 * mm, 0.4 * mm };
        rgb(cr, pal->lines); cairo_set_line_width(cr, 0.15 * mm); cairo_set_dash(cr, d, 4, 0);
        polyline(&r, at_gal, 360, NULL); nodash(cr);
    }
    if (opt->ecliptic >= 0 ? opt->ecliptic : st->ecliptic) {
        rgb(cr, pal->lines); cairo_set_line_width(cr, 0.15 * mm); dash(cr, 0.2 * mm, 0.5 * mm);
        polyline(&r, at_ecl, 360, NULL); nodash(cr);
    }

    /* deep sky */
    r.in_dso = 1;
    double mm_per_deg = (p->scale * D2R) / mm;
    double dso_lim = fmin(mlim + 4.5, 12.0);
    Cand *cands = malloc(sizeof(Cand) * (size_t)(sky->ndso ? sky->ndso : 1)); int nc = 0;
    for (int i = 0; opt->dso && i < sky->ndso; i++) {
        const Dso *o = &sky->dso[i];
        int famous = o->messier[0] || o->caldwell[0];
        double m = isnan(o->mag) ? 99 : o->mag;
        if (!isnan(o->mag) && o->mag > dso_lim && !famous) continue;
        if (!isnan(opt->dso_max_mag) && !famous && m > opt->dso_max_mag) continue;
        if (!isnan(opt->dso_max_mag) && opt->dso_max_mag < 6 && !o->messier[0] && m > opt->dso_max_mag + 1) continue;
        /* an object counts while any part of it is on the screen, not only its centre: big nebulae and their
           outlines stay when the view is close to them */
        double ext = dso_extent(o);
        if (ang_sep(o->ra, o->dec, cra, cdec) > radius + ext) continue;
        proj_xy(p, o->ra, o->dec, &x, &y);
        double ep = ext * D2R * p->scale + 50;
        if (x < -ep || y < -ep || x > w + ep || y > h + ep) continue;
        Cand *c = &cands[nc++];
        c->x = x; c->y = y; c->i = i; c->rank = o->messier[0] ? 0 : (o->caldwell[0] ? 1 : 2); c->mag = isnan(o->mag) ? 13 : o->mag;
    }
    int keep = nc;
    if (!isnan(opt->dso_per_cm2)) {
        double cm2 = (w / mm / 10.0) * (h / mm / 10.0);
        keep = (int)(opt->dso_per_cm2 * cm2); if (keep < 6) keep = 6;
    }
    if (nc > keep) { qsort(cands, (size_t)nc, sizeof(Cand), cmp_cand); nc = keep; }
    Drawn *dso_marks = malloc(sizeof(Drawn) * (size_t)(nc ? nc : 1));
    for (int i = 0; i < nc; i++) {
        double rad = draw_dso(&r, &sky->dso[cands[i].i], cands[i].x, cands[i].y, mm_per_deg);
        block(&r, cands[i].x - rad, cands[i].y - rad, cands[i].x + rad, cands[i].y + rad);
        Drawn d = { 1, cands[i].i, cands[i].x, cands[i].y, rad };
        dso_marks[i] = d;
        drawn_add(drawn, 1, cands[i].i, cands[i].x, cands[i].y, rad);
    }

    /* the colour map is complete: read it for the rings of the stars */
    cairo_surface_flush(r.lks);
    r.lkdata = cairo_image_surface_get_data(r.lks);
    r.lkstride = cairo_image_surface_get_stride(r.lks);

    r.sf = chart_star_scale(opt, st, mm_per_deg);
    r.halo_px = st->halo * mm;
    r.soft = opt->bright_soft;

    /* named stars: bright first, faint ones on top with a ring of background (Uranometria) */
    int *dots = malloc(sizeof(int) * (size_t)(sky->nstars ? sky->nstars : 1)); int nd = 0;
    double *dx = malloc(sizeof(double) * 3 * (size_t)(sky->nstars ? sky->nstars : 1));
    for (int i = 0; opt->stars && i < sky->nstars; i++) {
        const Star *s = &sky->stars[i];
        if (s->mag > mlim) break;
        if (ang_sep(s->ra, s->dec, cra, cdec) > radius + 5) continue;
        proj_xy(p, s->ra, s->dec, &x, &y);
        if (x < -10 || y < -10 || x > w + 10 || y > h + 10) continue;
        double rad = star_diam(s->mag, mlim, st, pal, r.soft) * r.sf / 2 * mm;
        disc(&r, x, y, rad);
        if (!isnan(st->rays_mag) && s->mag < st->rays_mag) {
            rgb(cr, pal->star); cairo_set_line_width(cr, 0.2 * mm);
            for (int k = 0; k < 8; k++) {
                double a = k * M_PI / 4, l2 = rad * (k % 2 == 0 ? 1.75 : 1.45);
                cairo_move_to(cr, x + rad * cos(a), y + rad * sin(a));
                cairo_line_to(cr, x + l2 * cos(a), y + l2 * sin(a));
            }
            cairo_stroke(cr);
        }
        block(&r, x - rad, y - rad, x + rad, y + rad);
        dots[nd] = i; dx[3 * nd] = x; dx[3 * nd + 1] = y; dx[3 * nd + 2] = rad; nd++;
        drawn_add(drawn, 0, i, x, y, rad);
    }

    /* faint stars: built-in to V 11, then the installed packs */
    FaintCtx fc = { &r };
    if (opt->stars && sky->has_deep && mlim > 7.0) starfile_each(&sky->deep, cra, cdec, radius + 2, mlim, faint_star, &fc);
    for (int i = 0; opt->stars && i < sky->npacks; i++) starfile_each(&sky->packs[i], cra, cdec, radius + 2, mlim, faint_star, &fc);

    /* variables */
    int *vl = malloc(sizeof(int) * (size_t)(sky->nvars ? sky->nvars : 1)); double *vx = malloc(sizeof(double) * 3 * (size_t)(sky->nvars ? sky->nvars : 1)); int nv = 0;
    if (st->var_symbol[0] && opt->stars) for (int i = 0; i < sky->nvars; i++) {
        const Variable *v = &sky->vars[i];
        if (v->vmax > mlim) continue;
        if (proj_xy(p, v->ra, v->dec, &x, &y) < 0) continue;
        if (x < 0 || y < 0 || x > w || y > h) continue;
        double rad;
        if (!strcmp(st->var_symbol, "aavso")) {
            rad = 0.75 * mm;
            cairo_new_path(cr); cairo_arc(cr, x, y, rad + 0.25 * mm, 0, 2 * M_PI); rgb(cr, pal->bg); cairo_fill(cr);
            cairo_arc(cr, x, y, rad, 0, 2 * M_PI); rgb(cr, pal->star); cairo_set_line_width(cr, 0.2 * mm); cairo_stroke(cr);
        } else {
            rad = star_diam(v->vmax, mlim, st, pal, r.soft) * r.sf / 2 * mm + 0.35 * mm;
            double rmin = star_diam(fmin(v->vmin, mlim), mlim, st, pal, r.soft) * r.sf / 2 * mm;
            cairo_new_path(cr); cairo_arc(cr, x, y, rad + 0.25 * mm, 0, 2 * M_PI); rgb(cr, pal->bg); cairo_fill(cr);
            cairo_arc(cr, x, y, rad, 0, 2 * M_PI); rgb(cr, pal->star); cairo_set_line_width(cr, 0.18 * mm); cairo_stroke(cr);
            cairo_arc(cr, x, y, rmin, 0, 2 * M_PI); cairo_fill(cr);
        }
        block(&r, x - rad, y - rad, x + rad, y + rad);
        vl[nv] = i; vx[3 * nv] = x; vx[3 * nv + 1] = y; vx[3 * nv + 2] = rad; nv++;
        drawn_add(drawn, 2, i, x, y, rad);
    }

    r.in_dso = 0;
    if (r.oms) cairo_surface_flush(r.oms);
    /* labels: grid at the edges, constellation names, variables, stars, then objects */
    if (opt->labels) {
        set_font(&r, 6.0, 0, 0);
        for (int i = 0; i < nedge; i++) {
            double tw, th, base;
            measure(&r, edges[i].text, &tw, &th, &base);
            Box b;
            if (edges[i].edge == 0) { b.l = edges[i].x - tw / 2; b.r = b.l + tw; b.b = h - 3; b.t = b.b - th; }
            else { b.l = 3; b.r = 3 + tw; b.t = edges[i].y - th / 2; b.b = b.t + th; }
            if (b.l < 2 || b.r > w - 2) continue;
            int ok = 1;
            for (int k = 0; k < r.nbox; k++) { Box *o = &r.boxes[k]; if (o->l < b.r && b.l < o->r && o->t < b.b && b.t < o->b) { ok = 0; break; } }
            if (!ok) continue;
            block(&r, b.l - 2, b.t - 2, b.r + 2, b.b + 2);
            /* small background patch so the label reads over the grid */
            rgb(cr, pal->bg); cairo_rectangle(cr, b.l - 1, b.t - 1, tw + 2, th + 2); cairo_fill(cr);
            text_at(&r, edges[i].text, b.l, b.b, pal->text2);
        }

        set_font(&r, st->con_size, 0, st->con_spacing);
        for (int i = 0; i < sky->ncons; i++) {
            const ConLabel *c = &sky->cons[i];
            /* along the boundary, a constellation can be on the chart with its centre far away (Eridanus) */
            int vis = ang_sep(c->ra, c->dec, cra, cdec) <= radius && proj_xy(p, c->ra, c->dec, &x, &y) >= 0
                      && x >= 0 && y >= 0 && x <= w && y <= h;
            if (!vis && !(st->con_boundary && ang_sep(c->ra, c->dec, cra, cdec) <= radius + 40)) continue;
            char name[48]; const char *src = st->con_abbrev ? c->id : c->name;
            size_t j = 0;
            for (const char *s = src; *s && j < sizeof name - 1; s++) name[j++] = (char)((*s >= 'a' && *s <= 'z') ? *s - 32 : *s);
            name[j] = 0;
            double tw, th, base;
            measure(&r, name, &tw, &th, &base);
            Box b = { x - tw / 2, y - th / 2, x + tw / 2, y + th / 2 };
            if (st->con_boundary && con_along_boundary(&r, sky, c->id, tw, th, &b)) {
                block(&r, b.l, b.t, b.r, b.b); text_at(&r, name, b.l, b.b, pal->con_name);
            } else if (vis && box_free(&r, b) && cairo_in_clip(cr, b.l, b.t) && cairo_in_clip(cr, b.r, b.b)) {
                block(&r, b.l, b.t, b.r, b.b); text_at(&r, name, b.l, b.b, pal->con_name);
            }
        }

        set_font(&r, st->star_size * 0.9, 1, 0);
        for (int i = 0; i < nv; i++) label(&r, vx[3 * i], vx[3 * i + 1], vx[3 * i + 2], sky->vars[vl[i]].name, pal->greek);

        set_font(&r, st->star_size, st->star_italic, 0);
        int cmp = 0;
        for (int i = 0; i < nd; i++) {
            const Star *s = &sky->stars[dots[i]];
            char g[16], text[32]; int hg = s->bayer[0] && bayer_greek(s->bayer, g, sizeof g);
            text[0] = 0;
            Col c = pal->greek;
            if (!strcmp(st->star_fmt, "flam_space_bayer") || !strcmp(st->star_fmt, "flam_dash_bayer")) {
                const char *sep = st->star_fmt[5] == 's' ? " " : "-";
                if (hg) { if (s->flam[0]) snprintf(text, sizeof text, "%s%s%s", s->flam, sep, g); else snprintf(text, sizeof text, "%s", g); }
                else if (s->flam[0] && s->mag < 5.5) snprintf(text, sizeof text, "%s", s->flam);
            } else if (!strcmp(st->star_fmt, "aavso")) {
                if (hg) snprintf(text, sizeof text, "%s", g);
                else if (s->mag >= 4.0 && cmp < 140) { cmp++; snprintf(text, sizeof text, "%d", (int)round(s->mag * 10)); c = pal->text2; }
            } else {
                if (hg) snprintf(text, sizeof text, "%s", g);
                else if (s->flam[0] && s->mag < 5.0) snprintf(text, sizeof text, "%s", s->flam);
            }
            if (text[0]) label(&r, dx[3 * i], dx[3 * i + 1], dx[3 * i + 2], text, c);
            if (st->proper && s->proper[0] && s->mag <= st->proper_mag) label(&r, dx[3 * i], dx[3 * i + 1], dx[3 * i + 2], s->proper, pal->greek);
        }

        if (st->dso_labels) {
            set_font(&r, st->dso_size, st->dso_italic, 0);
            /* brightest first */
            for (int i = 0; i < nc; i++) for (int j = i + 1; j < nc; j++) {
                double mi = isnan(sky->dso[dso_marks[i].index].mag) ? 99 : sky->dso[dso_marks[i].index].mag;
                double mj = isnan(sky->dso[dso_marks[j].index].mag) ? 99 : sky->dso[dso_marks[j].index].mag;
                if (mj < mi) { Drawn t = dso_marks[i]; dso_marks[i] = dso_marks[j]; dso_marks[j] = t; }
            }
            for (int i = 0; i < nc; i++) {
                const Dso *o = &sky->dso[dso_marks[i].index];
                char t[96];
                if (st->messier_labels && o->messier[0]) snprintf(t, sizeof t, "M%d", atoi(o->messier));
                else if (!strcmp(o->cat, "NGC")) snprintf(t, sizeof t, "%s", o->num);
                else if (!strcmp(o->cat, "IC")) snprintf(t, sizeof t, "%s%s", st->ic_prefix, o->num);
                else snprintf(t, sizeof t, "%s-%s", o->cat, o->num);   /* Sh2-276 */
                /* the name too for the bright ones, and for the big nebulae that have none (Barnard's Loop) */
                int big = isnan(o->mag) && (o->outline[1] || o->outline[2]) && o->maj >= 120;
                if (st->common_names && o->common[0] && ((isnan(o->mag) ? 99 : o->mag) < 7.5 || big)) {
                    size_t l = strlen(t); snprintf(t + l, sizeof t - l, "%s%s", st->common_sep, o->common);
                }
                label(&r, dso_marks[i].x, dso_marks[i].y, dso_marks[i].r, t, pal->label);
            }
        }
    }

    cairo_restore(cr);
    free(cands); free(dso_marks); free(dots); free(dx); free(vl); free(vx); free(r.boxes);
    g_object_unref(r.layout);
    pango_font_description_free(r.font);
    cairo_destroy(r.lk);
    if (r.om) { cairo_destroy(r.om); cairo_surface_destroy(r.oms); }
    cairo_surface_destroy(r.lks);
}

void render_symbol(cairo_t *cr, const char *type, double x, double y, double mm, const Style *st, const Palette *pal) {
    R r; memset(&r, 0, sizeof r);
    Proj p; proj_init(&p, 0, 0, 1000, x, y, 0, 0, 0);
    r.cr = cr; r.mm = mm; r.st = st; r.pal = pal; r.p = &p;
    Dso o; memset(&o, 0, sizeof o);
    snprintf(o.type, sizeof o.type, "%s", type);
    o.ra = 0; o.dec = 0; o.mag = 8; o.maj = NAN; o.min = NAN; o.pa = 60;
    cairo_save(cr);
    draw_dso(&r, &o, x, y, 1.0);
    cairo_restore(cr);
}

void render_star(cairo_t *cr, double x, double y, double m, double mlim, double mm, const Style *st, const Palette *pal, double soft) {
    double rad = star_diam(m, mlim, st, pal, soft) / 2 * mm;
    cairo_new_path(cr);
    cairo_arc(cr, x, y, rad + st->halo * mm, 0, 2 * M_PI); rgb(cr, pal->halo); cairo_fill(cr);
    cairo_arc(cr, x, y, rad, 0, 2 * M_PI); rgb(cr, pal->star); cairo_fill(cr);
}
