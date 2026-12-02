#include "style.h"
#include "i18n.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

const char *STYLE_ORDER[NSTYLES] = { "sa2k", "csa", "cdsa", "u2k", "nsa", "sp", "psa", "vsa" };

static void cpy(char *d, const char *s, size_t n) { snprintf(d, n, "%s", s ? s : ""); }

static Col col(const JVal *p, const char *k) {
    Col c = {0, 0, 0, 0};
    JVal *a = json_get(p, k);
    if (!json_is(a, J_ARR) || json_len(a) < 3 || json_is(json_at(a, 0), J_ARR)) return c;
    c.r = json_num(json_at(a, 0), 0); c.g = json_num(json_at(a, 1), 0); c.b = json_num(json_at(a, 2), 0); c.ok = 1;
    return c;
}
static int cols(const JVal *p, const char *k, Col *out) {
    JVal *a = json_get(p, k); int n = 0;
    for (int i = 0; i < json_len(a) && n < MAX_LEVELS; i++) {
        JVal *e = json_at(a, i);
        if (!json_is(e, J_ARR)) continue;
        out[n].r = json_num(json_at(e, 0), 0); out[n].g = json_num(json_at(e, 1), 0); out[n].b = json_num(json_at(e, 2), 0);
        out[n].ok = 1; n++;
    }
    return n;
}
static Col orc(Col a, Col b) { return a.ok ? a : b; }

static void read_palette(Palette *P, const char *id, const JVal *p) {
    memset(P, 0, sizeof *P);
    cpy(P->id, id, sizeof P->id);
    cpy(P->name, json_str(json_get(p, "name"), id), sizeof P->name);
    Col black = {0, 0, 0, 1};
    P->bg = col(p, "bg"); P->star = col(p, "star"); P->halo = orc(col(p, "halo"), P->bg);
    P->nmw = cols(p, "mw", P->mw); P->mw_line = col(p, "mw_line");
    P->grid = col(p, "grid"); P->bound = col(p, "bound"); P->lines = orc(col(p, "lines"), P->grid); P->fig = col(p, "fig");
    P->con_name = col(p, "con_name"); P->greek = col(p, "greek"); P->label = col(p, "label");
    P->dso_line = orc(col(p, "dso_line"), black);
    P->gal_fill = col(p, "gal_fill"); P->gal_line = col(p, "gal_line");
    P->ocl_fill = col(p, "ocl_fill"); P->ocl_line = col(p, "ocl_line"); P->gcl_fill = col(p, "gcl_fill");
    P->pn = orc(col(p, "pn"), P->dso_line);
    P->nneb = cols(p, "neb_fill", P->neb_fill); P->neb_line = orc(col(p, "neb_line"), P->dso_line);
    P->text = col(p, "text"); P->text2 = col(p, "text2");
    P->frame = orc(col(p, "frame"), P->text); P->sub = orc(col(p, "sub"), P->text2);
    P->faint_boost = json_num(json_get(p, "faint_boost"), 0); P->d_min = json_num(json_get(p, "d_min"), 0.3);
}

int style_load(Style *s, const char *path) {
    JVal *j = json_load(path);
    if (!j) return -1;
    memset(s, 0, sizeof *s);
    cpy(s->id, json_str(json_get(j, "id"), ""), sizeof s->id);
    cpy(s->sigla, json_str(json_get(j, "sigla"), ""), sizeof s->sigla);
    cpy(s->name, json_str(json_get(j, "name"), ""), sizeof s->name);
    cpy(s->atlas, json_str(json_get(j, "atlas"), s->sigla), sizeof s->atlas);
    cpy(s->authors, json_str(json_get(j, "authors"), s->name), sizeof s->authors);
    cpy(s->ref, json_str(json_get(j, "ref"), ""), sizeof s->ref);
    s->mlim = json_num(json_get(j, "mlim"), 8.5);
    s->mag_step = json_num(json_get(j, "mag_step"), 0.5);
    JVal *st = json_get(j, "star");
    s->d_faint = json_num(json_get(st, "d_faint"), 0.3);
    s->ratio = json_num(json_get(st, "ratio"), 1.3);
    s->d_max = json_num(json_get(st, "d_max"), 4.0);
    s->halo = json_num(json_get(st, "halo"), 0.22);
    s->rays_mag = json_num(json_get(st, "rays_mag"), NAN);
    JVal *t = json_get(st, "table");
    for (int i = 0; i < json_len(t) && i < 32; i++) {
        s->table[i][0] = json_num(json_at(json_at(t, i), 0), 0);
        s->table[i][1] = json_num(json_at(json_at(t, i), 1), 0);
        s->ntable++;
    }
    s->density = json_num(json_get(j, "density"), 2.0);
    s->native_scale = json_num(json_get(j, "native_mm_per_deg"), 8.0);
    s->dso_ratio = json_num(json_get(j, "dso_ratio"), 10.0);
    JVal *mw = json_get(j, "milkyway");
    cpy(s->milkyway, json_str(json_get(mw, "mode"), "levels"), sizeof s->milkyway);
    s->mw_outline = json_bool(json_get(mw, "outline"), 0);
    s->figures = json_bool(json_get(j, "figures"), 0);
    s->bound_dash = json_bool(json_get(json_get(j, "bounds"), "dash"), 1);
    JVal *g = json_get(j, "grid");
    s->ra_step = json_num(json_get(g, "ra_step_deg"), 15);
    s->dec_step = json_num(json_get(g, "dec_step_deg"), 10);
    s->ra_adaptive = json_bool(json_get(g, "ra_adaptive"), 0);
    s->ra_degrees = !strcmp(json_str(json_get(g, "ra_labels"), "hours"), "degrees");
    s->edge_outside = !strcmp(json_str(json_get(g, "edge_labels"), "inside"), "outside");
    s->label_ra = json_num(json_get(g, "label_ra_deg"), s->ra_step);
    s->label_dec = json_num(json_get(g, "label_dec_deg"), s->dec_step);
    JVal *l = json_get(j, "lines");
    s->ecliptic = json_bool(json_get(l, "ecliptic"), 0);
    s->gal_eq = json_bool(json_get(l, "gal_eq"), 0);
    JVal *c = json_get(j, "constellations");
    s->con_abbrev = json_bool(json_get(c, "abbrev"), 0);
    s->con_size = json_num(json_get(c, "size"), 8);
    s->con_spacing = json_num(json_get(c, "spacing"), 0.3);
    s->con_boundary = !strcmp(json_str(json_get(c, "placement"), "center"), "boundary");
    JVal *sl = json_get(j, "star_labels");
    cpy(s->star_fmt, json_str(json_get(sl, "format"), "bayer_or_flam"), sizeof s->star_fmt);
    s->star_size = json_num(json_get(sl, "size"), 6);
    s->proper = json_bool(json_get(sl, "proper"), 0);
    s->proper_mag = json_num(json_get(sl, "proper_mag"), 2);
    const char *font = json_str(json_get(sl, "font"), "FR");
    s->star_italic = font[strlen(font) - 1] == 'I';
    JVal *dl = json_get(j, "dso_labels");
    s->dso_labels = !json_bool(json_get(dl, "none"), 0);
    s->dso_size = json_num(json_get(dl, "size"), 5);
    cpy(s->ic_prefix, json_str(json_get(dl, "ic"), "IC "), sizeof s->ic_prefix);
    s->messier_labels = json_bool(json_get(dl, "messier"), 1);
    s->common_names = json_bool(json_get(dl, "common"), 0);
    cpy(s->common_sep, json_str(json_get(dl, "common_sep"), " "), sizeof s->common_sep);
    font = json_str(json_get(dl, "font"), "FL");
    s->dso_italic = font[strlen(font) - 1] == 'I';
    JVal *d = json_get(j, "dso");
    s->scale_arcmin = json_num(json_get(d, "scale_arcmin"), 10);
    JVal *ol = json_get(d, "outlines");
    for (int i = 0; i < json_len(ol) && i < 4; i++) s->outline_levels[s->noutline++] = (int)json_num(json_at(ol, i), 1);
    cpy(s->ocl_mode, json_str(json_get(d, "ocl"), "dotted"), sizeof s->ocl_mode);
    cpy(s->pn_mode, json_str(json_get(d, "pn"), "ring"), sizeof s->pn_mode);
    cpy(s->gal_mode, json_str(json_get(d, "gal"), "filled"), sizeof s->gal_mode);
    cpy(s->var_symbol, json_str(json_get(json_get(j, "variables"), "symbol"), ""), sizeof s->var_symbol);
    JVal *pals = json_get(j, "palettes");
    for (int i = 0; i < json_len(pals) && s->npal < 4; i++) read_palette(&s->pal[s->npal++], pals->keys[i], pals->items[i]);
    json_free(j);
    return s->npal ? 0 : -1;
}

const Palette *style_palette(const Style *s, const char *id) {
    for (int i = 0; i < s->npal; i++) if (!strcmp(s->pal[i].id, id)) return &s->pal[i];
    return &s->pal[0];
}
void style_label(const Style *s, char *out, size_t n) {
    if (s->authors[0]) snprintf(out, n, _("Estilo %s (%s)"), s->atlas, s->authors);
    else snprintf(out, n, _("Estilo %s"), s->atlas);
}

const Palette *style_desk(const Style *s) {
    for (int i = 0; i < s->npal; i++) if (strcmp(s->pal[i].id, "field")) return &s->pal[i];
    return &s->pal[0];
}
const Palette *style_field(const Style *s) { return style_palette(s, "field"); }

/* Night vision: only the luminance, in red, on black. */
static Col red(Col c) {
    if (!c.ok) return c;
    double l = 0.3 * c.r + 0.59 * c.g + 0.11 * c.b;
    Col o = { 0.25 + 0.75 * l, 0, 0, 1 };
    return o;
}
void palette_night(const Palette *in, Palette *o) {
    Col black = {0, 0, 0, 1}, none = {0, 0, 0, 0};
    *o = *in;
    snprintf(o->id, sizeof o->id, "night");
    o->bg = black; o->star = red(in->star); o->halo = black;
    for (int i = 0; i < in->nmw; i++) { Col c = { 0.04 + in->mw[i].r * 0.6, 0, 0, 1 }; o->mw[i] = c; }
    o->mw_line = red(in->mw_line);
    o->grid = red(in->grid); o->grid.r *= 0.7; o->bound = red(in->bound); o->lines = red(in->lines); o->fig = red(in->fig);
    o->con_name = red(in->con_name); o->greek = red(in->greek); o->label = red(in->label);
    o->dso_line = red(in->dso_line); o->gal_fill = none; o->gal_line = none; o->ocl_fill = none;
    o->ocl_line = red(in->ocl_line); o->gcl_fill = none; o->pn = red(in->pn); o->nneb = 0; o->neb_line = red(in->neb_line);
    o->text = red(in->text); o->text2 = red(in->text2); o->frame = red(in->frame); o->sub = red(in->sub);
}
