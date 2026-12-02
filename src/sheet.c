#include "sheet.h"
#include "i18n.h"
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int recipe_version(const MapRecipe *r) { return r->field ? 1 : (!strcmp(r->palette, "color") ? 2 : 0); }
void recipe_set_version(MapRecipe *r, int v) {
    r->field = v == 1;
    snprintf(r->palette, sizeof r->palette, "%s", v == 2 ? "color" : "");
}

/* 0 Desk (black on white when the atlas has it), 1 Field, 2 the colour edition (Deluxe). */
/* Desk is the style's first paper palette, as on Android: the coloured one when the atlas is printed in colour
   (SA2K Deluxe), so a map looks the same in both apps. */
const Palette *version_palette(const Style *st, int ver) {
    if (ver == 1) return style_field(st);
    if (ver == 2) for (int i = 0; i < st->npal; i++)
        if (!strcmp(st->pal[i].id, "deluxe") || !strcmp(st->pal[i].id, "color")) return &st->pal[i];
    return style_desk(st);
}

const Palette *sheet_palette(const Style *st, int ver, int night, Palette *buf) {
    if (night) { palette_night(style_field(st), buf); return buf; }
    return version_palette(st, ver);
}

void sheet_opts(const MapRecipe *r, const Style *st, ChartOpts *o) {
    chart_opts_default(o);
    o->figures = r->figures; o->milkyway = r->milky_way; o->boundaries = r->boundaries;
    o->ecliptic = r->ecliptic; o->gal_eq = r->gal_eq; o->grid = r->grid;
    o->grid_dec = r->grid_dec > 0 ? r->grid_dec : auto_dec_step(st, r->fov);
    o->size_factor = r->size_factor > 0 ? r->size_factor : 1;
    o->bright_soft = r->bright_soft;
    o->edge_labels = 0;   /* the sheet writes its own, along its edges */
}

void sheet_corners(const MapRecipe *r, const Proj *p, double *xy) {
    double hw = map_outer_w(r) * p->scale, hh = map_outer_h(r) * p->scale;
    double c = cos(p->rot * D2R), s = sin(p->rot * D2R);
    double u[4][2] = { { -hw, -hh }, { hw, -hh }, { hw, hh }, { -hw, hh } };
    for (int k = 0; k < 4; k++) { xy[2 * k] = p->cx + u[k][0] * c - u[k][1] * s; xy[2 * k + 1] = p->cy + u[k][0] * s + u[k][1] * c; }
}

static void rect_path(cairo_t *cr, const Proj *p, double hw, double hh) {
    double c = cos(p->rot * D2R), s = sin(p->rot * D2R);
    double u[4][2] = { { -hw, -hh }, { hw, -hh }, { hw, hh }, { -hw, hh } };
    cairo_new_path(cr);
    for (int k = 0; k < 4; k++) {
        double x = p->cx + u[k][0] * c - u[k][1] * s, y = p->cy + u[k][0] * s + u[k][1] * c;
        if (k == 0) cairo_move_to(cr, x, y); else cairo_line_to(cr, x, y);
    }
    cairo_close_path(cr);
}

/* ---------- edge labels ---------- */

static void ra_text(double ra, double step, char *o, size_t n) {
    double total = fmod((ra / 15.0) * 60.0 + 360000, 1440);
    int h = (int)(total / 60); double m = total - h * 60;
    if (fmod(step, 15.0) == 0) snprintf(o, n, "%dh", h);
    else if (fmod(step * 4, 1.0) < 1e-6) snprintf(o, n, "%dh%02dm", h, (int)lround(m) % 60);
    else snprintf(o, n, "%dh%04.1fm", h, m);
}
static void dec_text(double dec, double step, char *o, size_t n) {
    const char *sg = dec < 0 ? "−" : (dec > 0 ? "+" : "");
    double a = fabs(dec); int d = (int)a; int m = (int)lround((a - d) * 60);
    if (m == 60) { d++; m = 0; }
    (void)step;
    if (m == 0) snprintf(o, n, "%s%d°", sg, d); else snprintf(o, n, "%s%d°%02d′", sg, d, m);
}

typedef struct {
    cairo_t *cr; const Proj *p; double ow, oh, c, s, mm, inset, corner;
    int outside;                /* on the margin, outside the frame, with a tick */
    PangoLayout *ly; Col ink, paper;
    double placed[256][3]; int np; double fs;
} Edge;

static int local_pt(Edge *e, double ra, double dec, double *u, double *v) {
    double x, y;
    double cosc = proj_xy(e->p, ra, dec, &x, &y);
    double dx = x - e->p->cx, dy = y - e->p->cy;
    *u = dx * e->c + dy * e->s; *v = -dx * e->s + dy * e->c;
    return cosc > 0;
}

static void edge_put(Edge *e, double u, double v, const char *text) {
    if (fabs(u) > e->ow - e->corner && fabs(v) > e->oh - e->corner) return;
    if (e->outside) pango_layout_set_markup(e->ly, text, -1); else pango_layout_set_text(e->ly, text, -1);
    int tw, th; pango_layout_get_pixel_size(e->ly, &tw, &th);
    double PW = tw, PH = th;
    { PangoRectangle lr; pango_layout_get_extents(e->ly, NULL, &lr); PW = lr.width / (double)PANGO_SCALE; PH = lr.height / (double)PANGO_SCALE; }
    double iu = u, iv = v;
    int side = fabs(fabs(u) - e->ow) < 1;   /* on the left or right edge */
    if (e->outside) {
        /* the printed atlas: a short tick out of the frame and the number beyond it */
        double tk = 1.0 * e->mm, gap = 1.5 * e->mm;
        if (side) iu = u + (u > 0 ? 1 : -1) * (gap + PW / 2); else iv = v + (v > 0 ? 1 : -1) * (gap + PH / 2);
        double tu = side ? u + (u > 0 ? 1 : -1) * tk : u, tv = side ? v : v + (v > 0 ? 1 : -1) * tk;
        cairo_move_to(e->cr, e->p->cx + u * e->c - v * e->s, e->p->cy + u * e->s + v * e->c);
        cairo_line_to(e->cr, e->p->cx + tu * e->c - tv * e->s, e->p->cy + tu * e->s + tv * e->c);
        cairo_set_source_rgb(e->cr, e->ink.r, e->ink.g, e->ink.b);
        cairo_set_line_width(e->cr, fmax(0.5, 0.12 * e->mm));
        cairo_stroke(e->cr);
    } else if (side) iu = u - (u > 0 ? 1 : -1) * (e->inset + PW / 2);
    else iv = v - (v > 0 ? 1 : -1) * e->inset;
    double sx = e->p->cx + iu * e->c - iv * e->s, sy = e->p->cy + iu * e->s + iv * e->c;
    /* keep clear of labels already written: boxes apart, with a little room */
    for (int i = 0; i < e->np; i++)
        if (fabs(e->placed[i][0] - sx) < (e->placed[i][2] + PW) / 2 + e->fs && fabs(e->placed[i][1] - sy) < PH + e->fs * 0.5) return;
    if (e->np < 256) { e->placed[e->np][0] = sx; e->placed[e->np][1] = sy; e->placed[e->np][2] = PW; e->np++; }
    cairo_move_to(e->cr, sx - PW / 2, sy - PH / 2);
    if (e->outside) {   /* on clean paper: no halo needed */
        cairo_set_source_rgb(e->cr, e->ink.r, e->ink.g, e->ink.b);
        pango_cairo_show_layout(e->cr, e->ly);
        return;
    }
    pango_cairo_layout_path(e->cr, e->ly);
    cairo_set_source_rgb(e->cr, e->paper.r, e->paper.g, e->paper.b);
    cairo_set_line_width(e->cr, 0.5 * e->mm);
    cairo_set_line_join(e->cr, CAIRO_LINE_JOIN_ROUND);
    cairo_stroke_preserve(e->cr);
    cairo_set_source_rgb(e->cr, e->ink.r, e->ink.g, e->ink.b);
    cairo_fill(e->cr);
}

typedef void (*At)(int k, int n, double *ra, double *dec, const double *par);
static void at_ra(int k, int n, double *ra, double *dec, const double *a) { *ra = a[0]; *dec = a[1] + (a[2] - a[1]) * k / n; }
static void at_dec(int k, int n, double *ra, double *dec, const double *a) { *dec = a[0]; *ra = a[1] - a[2] + 2 * a[2] * k / n; }

/* Follows one grid line in small steps and labels it where it leaves the sheet. */
static void follow(Edge *e, int n, At at, const double *par, const char *text) {
    double a[2] = { 0, 0 }, b[2];
    int prev_in = 0, have = 0;
    for (int k = 0; k <= n; k++) {
        double ra, dec; at(k, n, &ra, &dec, par);
        int front = local_pt(e, ra, dec, &b[0], &b[1]);
        int in = front && fabs(b[0]) <= e->ow && fabs(b[1]) <= e->oh;
        if (have && front && in != prev_in) {
            double *iu = in ? b : a, *ou = in ? a : b;
            double t = 1;
            if (fabs(ou[0]) > e->ow) t = fmin(t, (e->ow * (ou[0] > 0 ? 1 : -1) - iu[0]) / (ou[0] - iu[0]));
            if (fabs(ou[1]) > e->oh) t = fmin(t, (e->oh * (ou[1] > 0 ? 1 : -1) - iu[1]) / (ou[1] - iu[1]));
            double u = iu[0] + (ou[0] - iu[0]) * t, v = iu[1] + (ou[1] - iu[1]) * t;
            edge_put(e, fmin(fmax(u, -e->ow), e->ow), fmin(fmax(v, -e->oh), e->oh), text);
        }
        a[0] = b[0]; a[1] = b[1]; prev_in = in; have = front;
    }
}

/* The whole coordinate, as superscripts: 12ʰ, 12ʰ45ᵐ, 12ʰ07.5ᵐ. */
static void ra_markup(double ra, char *o, size_t n) {
    double total = fmod((ra / 15.0) * 60.0 + 360000, 1440);
    int h = (int)(total / 60); double m = total - h * 60;
    if (m > 59.99) { h = (h + 1) % 24; m = 0; }
    if (m < 0.01) snprintf(o, n, "%d<sup>h</sup>", h);
    else if (fabs(m - lround(m)) < 0.01) snprintf(o, n, "%d<sup>h</sup>%02ld<sup>m</sup>", h, lround(m));
    else snprintf(o, n, "%d<sup>h</sup>%04.1f<sup>m</sup>", h, m);
}

static void edge_labels(cairo_t *cr, const MapRecipe *r, const Style *st, const Palette *pal, const Proj *p, double mm, double grid_dec) {
    Edge e; memset(&e, 0, sizeof e);
    e.cr = cr; e.p = p; e.mm = mm;
    e.outside = st->edge_outside;
    e.ow = map_outer_w(r) * p->scale; e.oh = map_outer_h(r) * p->scale;
    e.c = cos(p->rot * D2R); e.s = sin(p->rot * D2R);
    e.inset = 2.2 * mm; e.corner = 6 * mm; e.ink = pal->text2; e.paper = pal->bg;
    e.fs = 2.3 * mm;
    e.ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_new();
    pango_font_description_set_family(fd, "Sans");
    pango_font_description_set_absolute_size(fd, e.fs * PANGO_SCALE);
    pango_layout_set_font_description(e.ly, fd);
    pango_font_description_free(fd);

    double dec_step = grid_dec, ra_step = grid_ra_step(st, dec_step, r->dec);
    if (e.outside) {   /* numbers between the lines too: every 20ᵐ and 5° on SA2K */
        ra_step *= st->label_ra / st->ra_step;
        dec_step *= st->label_dec / st->dec_step;
    }
    double reach = hypot(r->fov, map_fov_h(r)) / 2 * (1 + 2 * r->overlap) + 1;
    double d0 = fmax(r->dec - reach, -89.9), d1 = fmin(r->dec + reach, 89.9);
    double win = ra_window(r->dec, reach);
    double seg = fmax(reach / 150.0, 0.01);
    int nd = (int)((d1 - d0) / seg); if (nd < 20) nd = 20; if (nd > 1500) nd = 1500;
    double ra = win >= 180 ? 0 : floor((r->ra - win) / ra_step) * ra_step;
    double ra_end = win >= 180 ? 360 - 1e-6 : r->ra + win;
    char t[80];
    for (; ra <= ra_end; ra += ra_step) {
        double rr = norm360(ra);
        double par[3] = { rr, d0, d1 };
        if (e.outside) ra_markup(rr, t, sizeof t); else ra_text(rr, ra_step, t, sizeof t);
        follow(&e, nd, at_ra, par, t);
    }
    for (double dec = ceil((d0 + 1e-9) / dec_step) * dec_step; dec <= d1; dec += dec_step) {
        if (dec <= -90 || dec >= 90) continue;
        double span = win >= 180 ? 180.0 : fmin(180.0, reach / fmax(cos(dec * D2R), 0.02) * 1.3 + 1);
        int nr = (int)(2 * span * cos(dec * D2R) / seg); if (nr < 20) nr = 20; if (nr > 2000) nr = 2000;
        double par[3] = { dec, r->ra, span };
        dec_text(dec, dec_step, t, sizeof t);
        follow(&e, nr, at_dec, par, t);
    }
    g_object_unref(e.ly);
}

/* ---------- annotations ---------- */

static Col note_ink(const Palette *pal) {
    Col c;
    if (!strcmp(pal->id, "night")) { c.r = 0.9; c.g = 0; c.b = 0; }
    else if (0.3 * pal->bg.r + 0.59 * pal->bg.g + 0.11 * pal->bg.b < 0.5) { c.r = 1.0; c.g = 0.55; c.b = 0.25; }
    else { c.r = 0.78; c.g = 0.16; c.b = 0.10; }
    c.ok = 1;
    return c;
}

/* A text the right way round, with a ring of paper so it reads over stars and lines. */
static void note_text(cairo_t *cr, PangoLayout *ly, const char *t, double x, double y, Col ink, Col paper, double mm) {
    pango_layout_set_text(ly, t, -1);
    cairo_move_to(cr, x, y);
    pango_cairo_layout_path(cr, ly);
    cairo_set_source_rgb(cr, paper.r, paper.g, paper.b);
    cairo_set_line_width(cr, 0.6 * mm); cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_stroke_preserve(cr);
    cairo_set_source_rgb(cr, ink.r, ink.g, ink.b);
    cairo_fill(cr);
}

static double circle_px(const Proj *p, double ra, double dec, double arcmin) {
    double x0, y0, x1, y1;
    proj_xy(p, ra, dec, &x0, &y0);
    proj_xy(p, ra, dec + (dec < 80 ? arcmin / 60 : -arcmin / 60), &x1, &y1);
    return hypot(x1 - x0, y1 - y0);
}

/* The corners of a CCD field on the sky, 4·n points (ra, dec pairs) along its sides: laid out on the tangent plane
   at its centre, so it is the field the sensor sees, whatever projection draws it. */
void note_rect_outline(const Note *n, int per_side, double *out) {
    Proj t; proj_init(&t, n->ra, n->dec, 1.0, 0, 0, 0, 0, 0); t.gnomonic = 1;
    double pa = n->pa * D2R, hw = n->w / 120.0 * D2R, hh = n->h / 120.0 * D2R;
    double eh[2] = { cos(pa), -sin(pa) }, nh[2] = { sin(pa), cos(pa) };   /* (east, north) of the width and height */
    double c[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    int k = 0;
    for (int i = 0; i < 4; i++) for (int j = 0; j < per_side; j++) {
        double f = (double)j / per_side;
        double u = c[i][0] + (c[(i + 1) % 4][0] - c[i][0]) * f, v = c[i][1] + (c[(i + 1) % 4][1] - c[i][1]) * f;
        double e = u * hw * eh[0] + v * hh * nh[0], nn = u * hw * eh[1] + v * hh * nh[1];
        proj_inv(&t, -e, -nn, &out[2 * k], &out[2 * k + 1]);   /* east is −x and north −y on the plane */
        k++;
    }
}

void draw_notes(cairo_t *cr, const MapRecipe *r, const Proj *p, const Palette *pal, double mm) {
    Col ink = note_ink(pal), paper = pal->bg;
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_new();
    pango_font_description_set_family(fd, "Sans");
    pango_font_description_set_weight(fd, PANGO_WEIGHT_BOLD);
    pango_font_description_set_absolute_size(fd, 2.9 * mm * PANGO_SCALE);
    pango_layout_set_font_description(ly, fd);
    for (int i = 0; i < r->notes->n; i++) {
        const Note *n = &r->notes->items[i];
        double x, y;
        cairo_set_source_rgb(cr, ink.r, ink.g, ink.b);
        cairo_new_path(cr);
        switch (n->type) {
        case NOTE_TEXT: {
            if (proj_xy(p, n->ra, n->dec, &x, &y) < 0) break;
            int tw, th; pango_layout_set_text(ly, n->text, -1); pango_layout_get_pixel_size(ly, &tw, &th);
            note_text(cr, ly, n->text, x - tw / 2.0, y - th / 2.0, ink, paper, mm);
            break;
        }
        case NOTE_MARK: {
            if (proj_xy(p, n->ra, n->dec, &x, &y) < 0) break;
            double rr = 1.8 * mm;
            cairo_set_line_width(cr, 0.35 * mm);
            cairo_arc(cr, x, y, rr, 0, 2 * M_PI); cairo_stroke(cr);
            for (int k = 0; k < 4; k++) {
                double a = k * M_PI / 2;
                cairo_move_to(cr, x + rr * 1.3 * cos(a), y + rr * 1.3 * sin(a));
                cairo_line_to(cr, x + rr * 2.1 * cos(a), y + rr * 2.1 * sin(a));
            }
            cairo_stroke(cr);
            if (n->text[0]) {
                int tw, th; pango_layout_set_text(ly, n->text, -1); pango_layout_get_pixel_size(ly, &tw, &th);
                note_text(cr, ly, n->text, x + rr * 2.4, y - th / 2.0, ink, paper, mm);
            }
            break;
        }
        case NOTE_CIRCLE: {
            if (proj_xy(p, n->ra, n->dec, &x, &y) < 0) break;
            double rr = circle_px(p, n->ra, n->dec, n->radius);
            cairo_set_line_width(cr, 0.35 * mm);
            cairo_arc(cr, x, y, rr, 0, 2 * M_PI); cairo_stroke(cr);
            cairo_set_line_width(cr, 0.25 * mm);
            cairo_move_to(cr, x - 1 * mm, y); cairo_line_to(cr, x + 1 * mm, y);
            cairo_move_to(cr, x, y - 1 * mm); cairo_line_to(cr, x, y + 1 * mm); cairo_stroke(cr);
            if (n->text[0]) {
                int tw, th; pango_layout_set_text(ly, n->text, -1); pango_layout_get_pixel_size(ly, &tw, &th);
                note_text(cr, ly, n->text, x + rr * 0.72 + 0.8 * mm, y - rr * 0.72 - th, ink, paper, mm);
            }
            break;
        }
        case NOTE_RECT: {
            if (proj_xy(p, n->ra, n->dec, &x, &y) < 0) break;
            double pts[4 * 8 * 2]; note_rect_outline(n, 8, pts);
            cairo_set_line_width(cr, 0.35 * mm);
            for (int k = 0; k < 32; k++) {
                double qx, qy; proj_xy(p, pts[2 * k], pts[2 * k + 1], &qx, &qy);
                if (k == 0) cairo_move_to(cr, qx, qy); else cairo_line_to(cr, qx, qy);
            }
            cairo_close_path(cr); cairo_stroke(cr);
            /* which side is the top of the sensor: a small tick on it */
            double tx, ty, bx, by;
            proj_xy(p, pts[2 * 20], pts[2 * 20 + 1], &tx, &ty);   /* middle of the third side (v = +1) */
            proj_xy(p, n->ra, n->dec, &bx, &by);
            double a = atan2(ty - by, tx - bx);
            cairo_move_to(cr, tx, ty); cairo_line_to(cr, tx + 1.6 * mm * cos(a), ty + 1.6 * mm * sin(a)); cairo_stroke(cr);
            cairo_set_line_width(cr, 0.25 * mm);
            cairo_move_to(cr, x - 1 * mm, y); cairo_line_to(cr, x + 1 * mm, y);
            cairo_move_to(cr, x, y - 1 * mm); cairo_line_to(cr, x, y + 1 * mm); cairo_stroke(cr);
            if (n->text[0]) {
                double lx, ly2; proj_xy(p, pts[2 * 24], pts[2 * 24 + 1], &lx, &ly2);   /* a corner */
                int tw, th; pango_layout_set_text(ly, n->text, -1); pango_layout_get_pixel_size(ly, &tw, &th);
                note_text(cr, ly, n->text, lx + 0.8 * mm, ly2 - th - 0.4 * mm, ink, paper, mm);
            }
            break;
        }
        case NOTE_SEGMENT: {
            cairo_set_line_width(cr, 0.4 * mm);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            for (int k = 0; k < n->npts; k++) {
                proj_xy(p, n->pts[2 * k], n->pts[2 * k + 1], &x, &y);
                if (k == 0) cairo_move_to(cr, x, y); else cairo_line_to(cr, x, y);
            }
            cairo_stroke(cr);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
            if (n->text[0] && n->npts >= 2) {
                double ax, ay, bx2, by2;
                proj_xy(p, n->pts[0], n->pts[1], &ax, &ay); proj_xy(p, n->pts[2], n->pts[3], &bx2, &by2);
                int tw, th; pango_layout_set_text(ly, n->text, -1); pango_layout_get_pixel_size(ly, &tw, &th);
                note_text(cr, ly, n->text, (ax + bx2) / 2 + 1.0 * mm, (ay + by2) / 2 - th - 0.5 * mm, ink, paper, mm);
            }
            break;
        }
        case NOTE_LINE: {
            cairo_set_line_width(cr, 0.4 * mm);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND); cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
            for (int k = 0; k < n->npts; k++) {
                proj_xy(p, n->pts[2 * k], n->pts[2 * k + 1], &x, &y);
                if (k == 0) cairo_move_to(cr, x, y); else cairo_line_to(cr, x, y);
            }
            cairo_stroke(cr);
            /* an arrow head at the end: lines are usually star-hopping paths */
            if (n->npts >= 2) {
                double x0, y0, x1, y1;
                proj_xy(p, n->pts[2 * n->npts - 4], n->pts[2 * n->npts - 3], &x0, &y0);
                proj_xy(p, n->pts[2 * n->npts - 2], n->pts[2 * n->npts - 1], &x1, &y1);
                double a = atan2(y1 - y0, x1 - x0), L = 2.2 * mm;
                cairo_move_to(cr, x1, y1); cairo_line_to(cr, x1 - L * cos(a - 0.4), y1 - L * sin(a - 0.4));
                cairo_move_to(cr, x1, y1); cairo_line_to(cr, x1 - L * cos(a + 0.4), y1 - L * sin(a + 0.4));
                cairo_stroke(cr);
                if (n->text[0]) {
                    proj_xy(p, n->pts[0], n->pts[1], &x, &y);
                    int tw, th; pango_layout_set_text(ly, n->text, -1); pango_layout_get_pixel_size(ly, &tw, &th);
                    note_text(cr, ly, n->text, x + 1.2 * mm, y + 1.2 * mm, ink, paper, mm);
                }
            }
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
            break;
        }
        }
    }
    pango_font_description_free(fd); g_object_unref(ly);
}

static double seg_dist(double px, double py, double ax, double ay, double bx, double by) {
    double dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy;
    double t = l > 0 ? fmin(fmax(((px - ax) * dx + (py - ay) * dy) / l, 0), 1) : 0;
    return hypot(px - (ax + t * dx), py - (ay + t * dy));
}

int note_at(const MapRecipe *r, const Proj *p, double x, double y, double tol) {
    if (!r->notes) return -1;
    int best = -1; double bd = tol;
    for (int i = 0; i < r->notes->n; i++) {
        const Note *n = &r->notes->items[i];
        double d = 1e9, nx, ny;
        if (n->type == NOTE_RECT) {
            double pts[4 * 8 * 2]; note_rect_outline(n, 8, pts);
            for (int k = 0; k < 32; k++) {
                double ax, ay, bx, by;
                proj_xy(p, pts[2 * k], pts[2 * k + 1], &ax, &ay);
                proj_xy(p, pts[2 * ((k + 1) % 32)], pts[2 * ((k + 1) % 32) + 1], &bx, &by);
                d = fmin(d, seg_dist(x, y, ax, ay, bx, by));
            }
            proj_xy(p, n->ra, n->dec, &nx, &ny);
            d = fmin(d, hypot(x - nx, y - ny));
        } else if (n->type == NOTE_LINE || n->type == NOTE_SEGMENT) {
            for (int k = 0; k + 1 < n->npts; k++) {
                double ax, ay, bx, by;
                proj_xy(p, n->pts[2 * k], n->pts[2 * k + 1], &ax, &ay);
                proj_xy(p, n->pts[2 * k + 2], n->pts[2 * k + 3], &bx, &by);
                d = fmin(d, seg_dist(x, y, ax, ay, bx, by));
            }
        } else {
            proj_xy(p, n->ra, n->dec, &nx, &ny);
            d = hypot(x - nx, y - ny);
            if (n->type == NOTE_CIRCLE) d = fmin(d, fabs(d - circle_px(p, n->ra, n->dec, n->radius)));
        }
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

/* ---------- the sheet ---------- */

static void submap_mark(cairo_t *cr, const MapRecipe *sub, const Proj *p, Col c, double mm) {
    double pts[64]; map_outline(sub, 8, pts);
    cairo_new_path(cr);
    for (int i = 0; i < 32; i++) {
        double x, y; proj_xy(p, pts[2 * i], pts[2 * i + 1], &x, &y);
        if (i == 0) cairo_move_to(cr, x, y); else cairo_line_to(cr, x, y);
    }
    cairo_close_path(cr);
    double d[2] = { 1.6 * mm, 0.8 * mm };
    cairo_set_dash(cr, d, 2, 0);
    cairo_set_source_rgb(cr, c.r, c.g, c.b);
    cairo_set_line_width(cr, 0.35 * mm);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    double x, y; proj_xy(p, pts[0], pts[1], &x, &y);
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_new();
    pango_font_description_set_family(fd, "Sans");
    pango_font_description_set_absolute_size(fd, 2.6 * mm * PANGO_SCALE);
    pango_layout_set_font_description(ly, fd);
    pango_layout_set_text(ly, sub->name, -1);
    int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
    cairo_move_to(cr, x + 0.8 * mm, y - 0.8 * mm - th);
    pango_cairo_show_layout(cr, ly);
    pango_font_description_free(fd); g_object_unref(ly);
}

double sheet_margin(const MapRecipe *r, const Style *st, double mm) {
    return st->edge_outside && r->edge_labels && r->grid ? 7.5 * mm : 0;
}

void draw_sheet(cairo_t *cr, double w, double h, const MapRecipe *r, const Proj *p, const Sky *sky, const Style *st,
                const Palette *pal, const ChartOpts *o, double mm, double mlim, Col frame,
                const MapRecipe *subs, int nsubs, DrawnList *drawn) {
    double ow = map_outer_w(r) * p->scale, oh = map_outer_h(r) * p->scale;
    double margin = sheet_margin(r, st, mm);
    if (margin > 0) {   /* the paper around the frame, where the numbers go */
        rect_path(cr, p, ow + margin, oh + margin);
        cairo_set_source_rgb(cr, pal->bg.r, pal->bg.g, pal->bg.b);
        cairo_fill(cr);
    }
    cairo_save(cr);
    rect_path(cr, p, ow, oh);
    cairo_clip(cr);
    render_chart(cr, w, h, p, sky, st, pal, o, mm, mlim, drawn);
    if (r->overlap > 0) {
        rect_path(cr, p, map_half_w(r) * p->scale, map_half_h(r) * p->scale);
        double d[2] = { 0.4 * mm, 1.0 * mm };
        cairo_set_dash(cr, d, 2, 0);
        cairo_set_source_rgba(cr, pal->text2.r, pal->text2.g, pal->text2.b, 0.7);
        cairo_set_line_width(cr, 0.25 * mm);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
    for (int i = 0; i < nsubs; i++) submap_mark(cr, &subs[i], p, pal->sub.ok ? pal->sub : pal->text2, mm);
    if (o->notes && r->notes && r->notes->n) draw_notes(cr, r, p, pal, mm);
    if (r->edge_labels && o->grid && !margin) edge_labels(cr, r, st, pal, p, mm, o->grid_dec);
    cairo_restore(cr);
    if (margin > 0) edge_labels(cr, r, st, pal, p, mm, o->grid_dec);
    rect_path(cr, p, ow, oh);
    cairo_set_source_rgb(cr, frame.r, frame.g, frame.b);
    cairo_set_line_width(cr, fmax(1.0, 0.3 * mm));
    cairo_stroke(cr);
}

cairo_surface_t *map_thumbnail(const MapRecipe *r, const Sky *sky, const Style *st, int version, int w) {
    int h = (int)lround(w * map_outer_h(r) / map_outer_w(r));
    if (h < 8) h = 8;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(s);
    const Palette *pal = version_palette(st, version);
    Proj p; proj_init(&p, r->ra, r->dec, (w / 2.0) / map_outer_w(r), w / 2.0, h / 2.0, 0, r->mirror, 0);
    ChartOpts o; sheet_opts(r, st, &o);
    o.labels = 0; o.grid = 0; o.size_factor = 1.1; o.boundaries = 0;
    MapRecipe rr = *r; rr.edge_labels = 0;
    double mm = w / 55.0;
    render_chart(cr, w, h, &p, sky, st, pal, &o, mm, fmin(r->mlim, 7.5), NULL);
    (void)rr;
    cairo_rectangle(cr, 0.5, 0.5, w - 1, h - 1);
    cairo_set_source_rgb(cr, 0.35, 0.35, 0.35); cairo_set_line_width(cr, 1); cairo_stroke(cr);
    cairo_destroy(cr);
    return s;
}

/* ---------- the sample patch of the cards ---------- */

static Feature *sample_band(Feature *f, double w, double tilt) {
    double pts[5][2] = { { -20, -w }, { 20, -w }, { 20, w }, { -20, w }, { -20, -w } };
    double c = cos(tilt * D2R), s = sin(tilt * D2R);
    f->parts.nrings = 1;
    f->parts.rings = calloc(1, sizeof(Ring));
    f->parts.rings[0].n = 5;
    f->parts.rings[0].xy = malloc(sizeof(double) * 10);
    for (int k = 0; k < 5; k++) {
        f->parts.rings[0].xy[2 * k] = 180 + pts[k][0] * c - pts[k][1] * s;
        f->parts.rings[0].xy[2 * k + 1] = pts[k][0] * s + pts[k][1] * c;
    }
    return f;
}

static RingSet *ringset(const double *xy, int n) {
    RingSet *rs = calloc(1, sizeof(RingSet));
    rs->nrings = 1; rs->rings = calloc(1, sizeof(Ring));
    rs->rings[0].n = n; rs->rings[0].xy = malloc(sizeof(double) * 2 * (size_t)n);
    memcpy(rs->rings[0].xy, xy, sizeof(double) * 2 * (size_t)n);
    return rs;
}

static int cmp_mag(const void *a, const void *b) {
    double x = ((const Star *)a)->mag, y = ((const Star *)b)->mag;
    return x < y ? -1 : x > y;
}

static const Sky *sample_sky(void) {
    static Sky s; static int done;
    if (done) return &s;
    done = 1;
    memset(&s, 0, sizeof s);
    /* the same pseudo-random patch as the Android app */
    unsigned long long seed = 7;
    s.stars = calloc(145, sizeof(Star));
    double bright[5][3] = { { 178.2, 3.1, 1.2 }, { 182.8, -1.4, 2.4 }, { 176.9, -3.6, 3.3 }, { 181.2, 3.9, 4.0 }, { 183.9, 2.6, 4.6 } };
    for (int i = 0; i < 5; i++) { s.stars[i].ra = bright[i][0]; s.stars[i].dec = bright[i][1]; s.stars[i].mag = bright[i][2]; }
    for (int i = 5; i < 145; i++) {
        double r[3];
        for (int k = 0; k < 3; k++) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            r[k] = (double)((seed >> 11) & 0xFFFFF) / 0xFFFFF;
        }
        s.stars[i].ra = 174.0 + 12 * r[0]; s.stars[i].dec = -6.0 + 12 * r[1]; s.stars[i].mag = 5.0 + 2.0 * r[2];
    }
    s.nstars = 145;
    qsort(s.stars, 145, sizeof(Star), cmp_mag);
    s.dso = calloc(5, sizeof(Dso)); s.ndso = 5;
    struct { const char *type; double ra, dec, mag, maj, min, pa; } d[5] = {
        { "OCl", 177.6, 1.4, 6.0, 45, NAN, NAN }, { "GCl", 182.6, 1.9, 6.5, 18, NAN, NAN },
        { "G", 183.0, -3.6, 9.0, 30, 12, 35 }, { "Neb", 179.3, -2.2, NAN, 50, NAN, NAN }, { "PN", 176.5, -1.0, 9.0, 1, NAN, NAN },
    };
    for (int i = 0; i < 5; i++) {
        snprintf(s.dso[i].id, sizeof s.dso[i].id, "S%d", i + 1);
        snprintf(s.dso[i].cat, sizeof s.dso[i].cat, "NGC");
        snprintf(s.dso[i].num, sizeof s.dso[i].num, "%d", i + 1);
        snprintf(s.dso[i].type, sizeof s.dso[i].type, "%s", d[i].type);
        s.dso[i].ra = d[i].ra; s.dso[i].dec = d[i].dec; s.dso[i].mag = d[i].mag;
        s.dso[i].maj = d[i].maj; s.dso[i].min = d[i].min; s.dso[i].pa = d[i].pa;
    }
    double o1[] = { 178.6, -2.9, 179.9, -3.1, 180.3, -2.0, 179.7, -1.2, 178.8, -1.5, 178.4, -2.2 };
    double o2[] = { 179.0, -2.5, 179.6, -2.6, 179.8, -2.0, 179.3, -1.7, 179.0, -2.0 };
    s.dso[3].outline[1] = ringset(o1, 6);
    s.dso[3].outline[2] = ringset(o2, 5);
    s.bounds = calloc(1, sizeof(Feature)); s.nbounds = 1;
    double b[] = { 185.3, -10.0, 185.3, 10.0, 186.0, 10.0, 186.0, -10.0, 185.3, -10.0 };
    s.bounds[0].parts = *ringset(b, 5);
    s.mw = calloc(5, sizeof(Feature)); s.nmw = 5;
    double w[5] = { 3.2, 2.2, 1.4, 0.8, 0.4 };
    for (int i = 0; i < 5; i++) sample_band(&s.mw[i], w[i], 28);
    return &s;
}

static void tag(cairo_t *cr, const char *text, double x, double y, int bottom, double px, int night) {
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("Sans Bold");
    pango_font_description_set_absolute_size(fd, px * 0.15 * PANGO_SCALE);
    pango_layout_set_font_description(ly, fd);
    pango_layout_set_text(ly, text, -1);
    int tw, th; pango_layout_get_pixel_size(ly, &tw, &th);
    double pad = px * 0.03;
    double bx = x, by = bottom ? y - th - 2 * pad : y;
    cairo_set_source_rgba(cr, 0, 0, 0, 0.62);
    cairo_rectangle(cr, bx, by, tw + 2 * pad, th + 2 * pad);
    cairo_fill(cr);
    if (night) cairo_set_source_rgb(cr, 0.9, 0, 0);   /* red like the rest of the night screen */
    else cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_move_to(cr, bx + pad, by + pad);
    pango_cairo_show_layout(cr, ly);
    pango_font_description_free(fd); g_object_unref(ly);
}

cairo_surface_t *style_thumbnail(const Style *st, int version, int night, int px) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
    cairo_t *cr = cairo_create(s);
    Palette nb; const Palette *pal = sheet_palette(st, version, night, &nb);
    Proj p; proj_init(&p, 180.0, 0.0, (px / 2.0) / (2 * tan(12.0 * D2R / 4)), px / 2.0, px / 2.0, 0, 0, 0);
    ChartOpts o; chart_opts_default(&o);
    o.milkyway = 1; o.labels = 0; o.size_factor = 1.2; o.grid = 0; o.edge_labels = 0;
    render_chart(cr, px, px, &p, sample_sky(), st, pal, &o, px / 55.0, 7.0, NULL);
    static const char *VER[] = { "Desk", "Field", "Color" };
    tag(cr, st->sigla, 0, 0, 0, px, night);
    tag(cr, night ? _("Noche") : VER[version], 0, px, 1, px, night);
    cairo_destroy(cr);
    return s;
}
