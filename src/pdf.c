#include "pdf.h"
#include "search.h"
#include <cairo-pdf.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const PageSize PAGE_SIZES[] = {
    { "A4 apaisada", "a4", 297, 210 }, { "A4 vertical", "a4v", 210, 297 },
    { "A3 apaisada", "a3", 420, 297 }, { "A3 vertical", "a3v", 297, 420 },
    { "A5 apaisada", "a5", 210, 148 }, { "Carta apaisada", "letter", 279.4, 215.9 },
    { "Carta vertical", "letterv", 215.9, 279.4 },
};
const int NPAGE_SIZES = sizeof PAGE_SIZES / sizeof PAGE_SIZES[0];

#define PT (72.0 / 25.4)   /* points per millimetre */

const char *dso_type_short(const char *t) {
    if (!strcmp(t, "G")) return "Gx";
    if (!strcmp(t, "OCl")) return "C.ab";
    if (!strcmp(t, "GCl")) return "C.gl";
    if (!strcmp(t, "PN")) return "N.pl";
    if (!strcmp(t, "Cl+N")) return "C+N";
    if (!strcmp(t, "HII")) return "HII";
    if (!strcmp(t, "SNR")) return "SNR";
    if (!strcmp(t, "RfN")) return "N.ref";
    if (!strcmp(t, "EmN")) return "N.em";
    return "Neb";
}

/* ---------- a column flow: blocks go down a column, then to the next, then to a new page ---------- */

typedef struct { double x, y, w, h; } Box;

typedef struct {
    cairo_t *cr;
    const PdfJob *job;
    const Palette *pal;
    Col ink, ink2, accent, paper;
    Box cols[4]; int ncols, col;
    double y;
    double pw, ph;          /* page in points */
    int page;
    PangoLayout *ly;
    PangoFontDescription *fd;
} Flow;

static void font(Flow *f, double size_pt, int bold, int italic) {
    pango_font_description_set_family(f->fd, "Sans");
    pango_font_description_set_weight(f->fd, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_style(f->fd, italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
    pango_font_description_set_absolute_size(f->fd, size_pt * PANGO_SCALE);
    pango_layout_set_font_description(f->ly, f->fd);
    pango_layout_set_width(f->ly, -1);
    pango_layout_set_ellipsize(f->ly, PANGO_ELLIPSIZE_NONE);
}

static void set_rgb(cairo_t *cr, Col c) { cairo_set_source_rgb(cr, c.r, c.g, c.b); }

/* Text at (x, y top); max_w > 0 ellipsizes. Returns its width. */
static double text(Flow *f, double x, double y, const char *s, Col c, double max_w, int right) {
    pango_layout_set_text(f->ly, s, -1);
    if (max_w > 0) { pango_layout_set_width(f->ly, (int)(max_w * PANGO_SCALE)); pango_layout_set_ellipsize(f->ly, PANGO_ELLIPSIZE_END); }
    int tw, th; pango_layout_get_size(f->ly, &tw, &th);
    double w = tw / (double)PANGO_SCALE;
    if (max_w > 0 && w > max_w) w = max_w;
    set_rgb(f->cr, c);
    cairo_move_to(f->cr, right ? x - w : x, y);
    pango_cairo_show_layout(f->cr, f->ly);
    pango_layout_set_width(f->ly, -1); pango_layout_set_ellipsize(f->ly, PANGO_ELLIPSIZE_NONE);
    return w;
}

static void new_page_columns(Flow *f) {
    /* continuation pages: three columns over the whole page */
    double m = 12 * PT, gap = 8 * PT, cw = (f->pw - 2 * m - 2 * gap) / 3;
    f->ncols = 3;
    for (int i = 0; i < 3; i++) { f->cols[i].x = m + i * (cw + gap); f->cols[i].y = m; f->cols[i].w = cw; f->cols[i].h = f->ph - 2 * m - 6 * PT; }
}

static void paint_page(Flow *f) {
    if (f->job->version == 1) { set_rgb(f->cr, f->pal->bg); cairo_paint(f->cr); }
    else { cairo_set_source_rgb(f->cr, 1, 1, 1); cairo_paint(f->cr); }
}

static void page_footer(Flow *f) {
    font(f, 6, 0, 0);
    char s[160]; snprintf(s, sizeof s, "%s — página %d", f->job->map->name, f->page);
    text(f, f->pw - 12 * PT, f->ph - 12 * PT, s, f->ink2, 0, 1);
}

/* Room for a block of height h: moves to the next column or page when needed. */
static Box *need(Flow *f, double h) {
    Box *b = &f->cols[f->col];
    if (f->y + h <= b->y + b->h) return b;
    if (f->col + 1 < f->ncols) { f->col++; f->y = f->cols[f->col].y; return &f->cols[f->col]; }
    if (f->page > 1) page_footer(f);
    cairo_show_page(f->cr);
    f->page++;
    paint_page(f);
    new_page_columns(f);
    f->col = 0; f->y = f->cols[0].y;
    return &f->cols[0];
}

static void heading(Flow *f, const char *s) {
    Box *b = need(f, 10 * PT);
    f->y += 2.5 * PT;
    font(f, 7.5, 1, 0);
    text(f, b->x, f->y, s, f->ink, 0, 0);
    f->y += 4.5 * PT;
}

static void kv(Flow *f, const char *k, const char *v) {
    Box *b = need(f, 3.6 * PT);
    font(f, 7, 0, 0);
    text(f, b->x, f->y, k, f->ink2, 0, 0);
    text(f, b->x + 21 * PT, f->y, v, f->ink, b->w - 21 * PT, 0);
    f->y += 3.6 * PT;
}

/* ---------- the references ---------- */

static void fmt_ra(double ra, char *o, size_t n) { double h = ra / 15; int hh = (int)h; double m = (h - hh) * 60; if (m >= 59.95) { m = 0; hh = (hh + 1) % 24; } snprintf(o, n, "%dh %04.1fm", hh, m); }
static void fmt_dec(double d, char *o, size_t n) { double a = fabs(d); int dd = (int)a; int m = (int)lround((a - dd) * 60); if (m == 60) { dd++; m = 0; } snprintf(o, n, "%s%d° %02d′", d < 0 ? "−" : "+", dd, m); }

static void references(Flow *f, double mm_per_deg, double mlim) {
    const PdfJob *j = f->job; const MapRecipe *r = j->map; const Style *st = j->style; const Sky *sky = j->sky;
    static const char *VER[] = { "Desk", "Field", "Color" };
    char a[96], b[96], s[256];
    /* title */
    Box *bx = need(f, 9 * PT);
    font(f, 15, 1, 0);
    pango_layout_set_text(f->ly, r->name, -1);
    text(f, bx->x, f->y, r->name, f->ink, bx->w, 0);
    f->y += 7.5 * PT;
    font(f, 8, 0, 0);
    if (j->parent) snprintf(s, sizeof s, "Submapa %d de %s", j->sub_index, j->parent->name);
    else snprintf(s, sizeof s, "Estilo %s · %s", st->sigla, VER[j->version]);
    text(f, bx->x, f->y, s, f->accent, bx->w, 0);
    f->y += 5 * PT;

    fmt_ra(r->ra, a, sizeof a); fmt_dec(r->dec, b, sizeof b);
    snprintf(s, sizeof s, "%s  %s", a, b); kv(f, "Centro", s);
    snprintf(s, sizeof s, "%.1f° × %.1f°", r->fov, map_fov_h(r)); kv(f, "Campo", s);
    snprintf(s, sizeof s, "%.1f mm/°", mm_per_deg); kv(f, "Escala", s);
    snprintf(s, sizeof s, "%.1f", mlim); kv(f, "Magnitud límite", s);
    kv(f, "Proyección", "estereográfica");
    kv(f, "Época", "J2000.0");
    if (j->parent) { snprintf(s, sizeof s, "%s · %s", st->sigla, VER[j->version]); kv(f, "Estilo", s); }
    if (r->con[0] || sky_constellation_at(sky, r->ra, r->dec)[0]) {
        const char *con = r->con[0] ? r->con : sky_constellation_at(sky, r->ra, r->dec);
        const char *es = con_name_es(con);
        snprintf(s, sizeof s, "%s%s%s", sky_con_name(sky, con), es ? " · " : "", es ? es : "");
        kv(f, "Constelación", s);
    }
    if (r->mirror) kv(f, "Orientación", "espejada (diagonal)");
    kv(f, "Observador", r->observer[0] ? r->observer : "—");

    /* magnitudes: one dot per magnitude, as drawn on the map */
    heading(f, "MAGNITUDES");
    int first = st->ntable ? (int)floor(st->table[0][0]) : 0; if (first < -1) first = -1;
    int last = (int)floor(mlim);
    int n = last - first + 1; if (n < 1) n = 1;
    Box *mb = &f->cols[f->col];
    int per_row = (int)(mb->w / (6.5 * PT)); if (per_row < 4) per_row = 4;
    int rows = (n + per_row - 1) / per_row;
    double step = mb->w / (n < per_row ? n : per_row);
    double dmax = star_diam(first, mlim, st, f->pal) * PT;
    double row_h = fmax(dmax, 3 * PT) + 5 * PT;
    mb = need(f, rows * row_h);
    font(f, 6, 0, 0);
    for (int k = 0; k < n; k++) {
        int rr = k / per_row, cc = k % per_row;
        double x = mb->x + step * (cc + 0.5), cy = f->y + rr * row_h + fmax(dmax, 3 * PT) / 2;
        render_star(f->cr, x, cy, first + k, mlim, PT, st, f->pal);
        char t[16]; snprintf(t, sizeof t, "%d", first + k);
        pango_layout_set_text(f->ly, t, -1);
        int tw, th; pango_layout_get_size(f->ly, &tw, &th);
        text(f, x - tw / 2.0 / PANGO_SCALE, cy + fmax(dmax, 3 * PT) / 2 + 1 * PT, t, f->ink2, 0, 0);
    }
    f->y += rows * row_h;

    /* symbols, in two columns, drawn by the renderer itself */
    heading(f, "SÍMBOLOS");
    struct { const char *type, *name; } sym[] = {
        { "G", "Galaxia" }, { "OCl", "Cúmulo abierto" }, { "GCl", "Cúmulo globular" }, { "PN", "Nebulosa planetaria" },
        { "Neb", "Nebulosa difusa" }, { "Cl+N", "Cúmulo con nebulosa" }, { "var", "Estrella variable" }, { "sub", "Submapa" },
    };
    int ns = 0;
    for (int i = 0; i < 8; i++) {
        if (!strcmp(sym[i].type, "var") && !st->var_symbol[0]) continue;
        if (!strcmp(sym[i].type, "sub") && j->nsubs == 0) continue;
        ns++;
    }
    double sh = 5.2 * PT;
    Box *sb = need(f, ((ns + 1) / 2) * sh);
    font(f, 6.5, 0, 0);
    int k = 0;
    for (int i = 0; i < 8; i++) {
        if (!strcmp(sym[i].type, "var") && !st->var_symbol[0]) continue;
        if (!strcmp(sym[i].type, "sub") && j->nsubs == 0) continue;
        double x = sb->x + (k % 2) * sb->w / 2 + 3 * PT, y = f->y + (k / 2) * sh + sh / 2;
        if (!strcmp(sym[i].type, "var")) {
            double rad = st->var_symbol[0] == 'a' ? 0.75 * PT : 1.2 * PT;
            set_rgb(f->cr, f->pal->star); cairo_set_line_width(f->cr, 0.2 * PT);
            cairo_new_path(f->cr); cairo_arc(f->cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(f->cr);
            if (st->var_symbol[0] != 'a') { cairo_arc(f->cr, x, y, 0.5 * PT, 0, 2 * M_PI); cairo_fill(f->cr); }
        } else if (!strcmp(sym[i].type, "sub")) {
            double d[2] = { 1.2 * PT, 0.6 * PT };
            Col c = f->pal->sub.ok ? f->pal->sub : f->ink2;
            set_rgb(f->cr, c); cairo_set_dash(f->cr, d, 2, 0); cairo_set_line_width(f->cr, 0.3 * PT);
            cairo_rectangle(f->cr, x - 2 * PT, y - 1.5 * PT, 4 * PT, 3 * PT); cairo_stroke(f->cr);
            cairo_set_dash(f->cr, NULL, 0, 0);
        } else render_symbol(f->cr, sym[i].type, x, y, PT, st, f->pal);
        text(f, x + 4 * PT, y - 1.6 * PT, sym[i].name, f->ink2, sb->w / 2 - 8 * PT, 0);
        k++;
    }
    f->y += ((ns + 1) / 2) * sh;

    /* objects by brightness */
    MapObject *objs; int no = map_objects(r, sky, &objs);
    int nd = 0;
    for (int i = 0; i < no; i++) if (objs[i].kind == 1) nd++;
    if (nd) {
        heading(f, "OBJETOS (por brillo)");
        double rh = 3.3 * PT;
        int header = 1;
        for (int i = 0; i < no; i++) {
            if (objs[i].kind != 1) continue;
            int col0 = f->col, page0 = f->page;
            Box *tb = need(f, rh * (header ? 2 : 1));
            if (f->col != col0 || f->page != page0) header = 1;
            /* Objeto | Tipo | Mag (right) | Tam. (right) | Notas */
            double c1 = tb->x, c2 = c1 + 15 * PT, c3r = c1 + 30 * PT, c4r = c1 + 38 * PT, c5 = c1 + 40 * PT;
            if (header) {
                font(f, 6.2, 1, 0);
                text(f, c1, f->y, "Objeto", f->ink, 0, 0); text(f, c2, f->y, "Tipo", f->ink, 0, 0);
                text(f, c3r, f->y, "Mag", f->ink, 0, 1); text(f, c4r, f->y, "Tam.", f->ink, 0, 1);
                text(f, c5, f->y, "Notas", f->ink, 0, 0);
                f->y += rh;
                header = 0;
            }
            const Dso *o = &sky->dso[objs[i].index];
            char name[32], mag[12] = "", size[16] = "", note[96] = "";
            if (o->messier[0]) snprintf(name, sizeof name, "M %d", atoi(o->messier));
            else snprintf(name, sizeof name, "%s %s", o->cat, o->num);
            if (!isnan(o->mag)) snprintf(mag, sizeof mag, "%.1f", o->mag);
            if (!isnan(o->maj)) { if (o->maj >= 10) snprintf(size, sizeof size, "%.0f′", o->maj); else snprintf(size, sizeof size, "%.1f′", o->maj); }
            size_t l = 0;
            if (o->messier[0]) l += (size_t)snprintf(note + l, sizeof note - l, "%s %s", o->cat, o->num);
            if (o->caldwell[0]) l += (size_t)snprintf(note + l, sizeof note - l, "%sC%d", l ? " · " : "", atoi(o->caldwell));
            if (o->common[0]) snprintf(note + l, sizeof note - l, "%s%s", l ? " · " : "", o->common);
            font(f, 6.2, 0, 0);
            text(f, c1, f->y, name, f->ink, c2 - c1 - 2, 0);
            text(f, c2, f->y, dso_type_short(o->type), f->ink2, 0, 0);
            text(f, c3r, f->y, mag, f->ink, 0, 1);
            text(f, c4r, f->y, size, f->ink2, 0, 1);
            text(f, c5, f->y, note, f->ink2, tb->x + tb->w - c5, 0);
            f->y += rh;
        }
    }
    free(objs);

}

/* Data credits at the bottom of a column; returns the height they take. */
static double credits(Flow *f, Box *b, int draw) {
    const char *lines[3] = {
        "Datos: AT-HYG v3.2 y HYG v4.1 (CC BY-SA 4.0) · OpenNGC (CC BY-SA 4.0) · d3-celestial (BSD) · "
        "Gaia DR3, ESA/Gaia/DPAC (CC BY-SA 3.0 IGO)",
        "Uranographia Desktop · Sculptor Astro Soft · GPL v3",
    };
    font(f, 5.4, 0, 0);
    pango_layout_set_wrap(f->ly, PANGO_WRAP_WORD);
    pango_layout_set_width(f->ly, (int)(b->w * PANGO_SCALE));
    double h = 0, hs[2];
    for (int i = 0; i < 2; i++) {
        pango_layout_set_text(f->ly, lines[i], -1);
        int tw, th; pango_layout_get_size(f->ly, &tw, &th);
        hs[i] = th / (double)PANGO_SCALE; h += hs[i];
    }
    if (draw) {
        double y = b->y + b->h - h;
        for (int i = 0; i < 2; i++) {
            pango_layout_set_text(f->ly, lines[i], -1);
            set_rgb(f->cr, f->ink2); cairo_move_to(f->cr, b->x, y); pango_cairo_show_layout(f->cr, f->ly);
            y += hs[i];
        }
    }
    pango_layout_set_width(f->ly, -1);
    return h;
}

int pdf_write(const char *path, const PdfJob *job, char *err, size_t errn) {
    double pw = job->page_w * PT, ph = job->page_h * PT;
    cairo_surface_t *s = cairo_pdf_surface_create(path, pw, ph);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        snprintf(err, errn, "%s", cairo_status_to_string(cairo_surface_status(s)));
        cairo_surface_destroy(s);
        return -1;
    }
    cairo_pdf_surface_set_metadata(s, CAIRO_PDF_METADATA_TITLE, job->map->name);
    cairo_pdf_surface_set_metadata(s, CAIRO_PDF_METADATA_CREATOR, "Uranographia Desktop");
    cairo_t *cr = cairo_create(s);
    const MapRecipe *r = job->map; const Style *st = job->style;
    const Palette *pal = version_palette(st, job->version);
    Flow f; memset(&f, 0, sizeof f);
    f.cr = cr; f.job = job; f.pal = pal; f.pw = pw; f.ph = ph; f.page = 1;
    f.ink = pal->text; f.ink2 = pal->text2; f.paper = pal->bg;
    f.accent = pal->sub.ok ? pal->sub : pal->text2;
    if (job->version != 1) { Col w = { 1, 1, 1, 1 }; f.paper = w; }
    paint_page(&f);

    /* where the sheet goes, and the columns of the references */
    double m = 12 * PT, gap = 8 * PT;
    Box area = { m, m, pw - 2 * m, ph - 2 * m };
    int landscape = pw >= ph;
    if (job->references) {
        if (landscape) {
            double sw = fmax(68 * PT, (pw - 2 * m) * 0.27);
            area.w = pw - 2 * m - sw - gap;
            f.ncols = 1; f.cols[0].x = m + area.w + gap; f.cols[0].y = m; f.cols[0].w = sw; f.cols[0].h = ph - 2 * m;
        } else {
            double bh = fmax(70 * PT, (ph - 2 * m) * 0.30);
            area.h = ph - 2 * m - bh - gap;
            double cw = (pw - 2 * m - 2 * gap) / 3;
            f.ncols = 3;
            for (int i = 0; i < 3; i++) { f.cols[i].x = m + i * (cw + gap); f.cols[i].y = m + area.h + gap; f.cols[i].w = cw; f.cols[i].h = bh; }
        }
    }
    double scale = fmin(area.w / 2 / map_outer_w(r), area.h / 2 / map_outer_h(r));
    Proj p; proj_init(&p, r->ra, r->dec, scale, area.x + area.w / 2, area.y + area.h / 2, 0, r->mirror, 0);
    ChartOpts o; sheet_opts(r, st, &o);
    o.adaptive_size = 0; o.dso_per_cm2 = NAN;
    double mlim = r->mlim;
    draw_sheet(cr, pw, ph, r, &p, job->sky, st, pal, &o, PT, mlim, pal->frame, job->subs, job->nsubs, NULL);

    if (job->references) {
        f.ly = pango_cairo_create_layout(cr);
        f.fd = pango_font_description_new();
        f.col = 0; f.y = f.cols[0].y;
        Box *last = &f.cols[f.ncols - 1];
        credits(&f, last, 1);
        last->h -= credits(&f, last, 0) + 3 * PT;
        references(&f, scale * D2R / PT, mlim);
        if (f.page > 1) page_footer(&f);
        pango_font_description_free(f.fd);
        g_object_unref(f.ly);
    }
    cairo_show_page(cr);
    cairo_destroy(cr);
    cairo_surface_finish(s);
    cairo_status_t stt = cairo_surface_status(s);
    cairo_surface_destroy(s);
    if (stt != CAIRO_STATUS_SUCCESS) { snprintf(err, errn, "%s", cairo_status_to_string(stt)); return -1; }
    return 0;
}
