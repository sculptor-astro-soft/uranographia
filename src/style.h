/* Chart styles, read from data/styles/<id>.json (same files as the Android app). */
#ifndef URA_STYLE_H
#define URA_STYLE_H

#include <stddef.h>
#include "json.h"

typedef struct { double r, g, b; int ok; } Col;

#define MAX_LEVELS 8
typedef struct {
    char id[16], name[32];
    Col bg, star, halo, mw[MAX_LEVELS], mw_line, grid, bound, lines, fig, con_name, greek, label,
        dso_line, gal_fill, gal_line, ocl_fill, ocl_line, gcl_fill, pn, neb_fill[MAX_LEVELS], neb_line, text, text2, frame, sub;
    int nmw, nneb;
    double faint_boost, d_min;
} Palette;

typedef struct {
    char id[16], sigla[12], name[48], ref[96];
    char atlas[64], authors[96];   /* "Sky Atlas 2000.0", "Wil Tirion": the style is shown as «Estilo atlas (authors)» */
    double mlim, mag_step, d_faint, ratio, d_max, density, native_scale, dso_ratio, halo, rays_mag;
    double table[32][2]; int ntable;
    char milkyway[8]; int mw_outline, figures;
    double ra_step, dec_step; int ra_adaptive, ra_degrees;
    int con_boundary;           /* constellation names along the inside of the boundary, as Tirion places them */
    int bound_dash;             /* constellation boundaries dashed (most atlases) or thin and continuous (SA2K) */
    int edge_outside;           /* the grid numbers on a paper margin outside the frame, as in the printed atlas */
    double label_ra, label_dec; /* their steps, for the style's own grid (they scale with a finer grid) */
    int ecliptic, gal_eq;
    int con_abbrev; double con_size, con_spacing;
    char star_fmt[24]; double star_size, proper_mag; int proper, star_italic;
    int dso_labels; double dso_size; char ic_prefix[8]; int messier_labels, common_names; char common_sep[8]; int dso_italic;
    double scale_arcmin; int outline_levels[4], noutline; char ocl_mode[12], gal_mode[12];
    char pn_mode[12];           /* planetary nebulae: "ring" or "filled" (SA2K: a green disc with four rays) */
    char var_symbol[12];
    Palette pal[4]; int npal;
} Style;

#define NSTYLES 8
extern const char *STYLE_ORDER[NSTYLES];

int style_load(Style *s, const char *path);
/* Palette by id ("desk", "field", "deluxe"…), or the first one. */
const Palette *style_palette(const Style *s, const char *id);
/* First palette that is not Field. */
/* «Estilo Sky Atlas 2000.0 (Wil Tirion)» */
void style_label(const Style *s, char *out, size_t n);
const Palette *style_desk(const Style *s);
const Palette *style_field(const Style *s);
void palette_night(const Palette *in, Palette *out);

#endif
