/* Draws one chart with Cairo (port of ChartRenderer.kt). */
#ifndef URA_RENDER_H
#define URA_RENDER_H

#include <cairo.h>
#include "proj.h"
#include "sky.h"
#include "style.h"

typedef struct {
    int figures, milkyway, ecliptic, gal_eq;   /* -1 = as the style says */
    int boundaries, grid, labels, edge_labels;
    double grid_dec;      /* NAN = automatic */
    double dso_max_mag;   /* NAN = no limit */
    double dso_per_cm2;   /* NAN = all objects (print) */
    double size_factor;
    int adaptive_size;
    double bright_soft;   /* 0 = the atlas sizes; 0.25 = bright stars a little smaller */
    int notes;            /* draw the map's annotations (sheet only) */
    int stars, dso;       /* the stars (with the variables) and the deep-sky objects of the built-in catalogues */
    /* SkyView: drawn over the Milky Way and under the grid, lines and stars (the DSS images) */
    void (*backdrop)(cairo_t *cr, const Proj *p, double w, double h, void *ud);
    void *backdrop_ud;
} ChartOpts;

void chart_opts_default(ChartOpts *o);

/* What ended up on the chart, for the object list and for clicks. */
typedef struct { int kind; int index; double x, y, r; } Drawn;   /* kind: 0 star (sky->stars), 1 dso, 2 variable */
typedef struct { Drawn *items; int n, cap; long faint; } DrawnList;

void drawn_clear(DrawnList *d);

/*
 * Draws the chart into cr, w × h user units. mm = user units per millimetre (screen pixels or PDF points), so the
 * style's sizes keep their size on paper. drawn (may be NULL) receives what was drawn.
 */
void render_chart(cairo_t *cr, double w, double h, const Proj *p, const Sky *sky, const Style *st, const Palette *pal,
                  const ChartOpts *opt, double mm, double mlim, DrawnList *drawn);

/* A legend symbol: a deep-sky object of `type` ("G", "OCl", "GCl", "PN", "Neb", "Cl+N") centred at (x, y). */
void render_symbol(cairo_t *cr, const char *type, double x, double y, double mm, const Style *st, const Palette *pal);
/* A star of magnitude m in a legend, with its ring. */
void render_star(cairo_t *cr, double x, double y, double m, double mlim, double mm, const Style *st, const Palette *pal, double soft);

/*
 * Star diameter in mm from the style's legend (measured on the printed atlas), stretched to the chart's limit.
 * soft > 0 tones down the bright end: above KNEE mm, d = KNEE · (d / KNEE)^(1 − soft).
 */
/* Scale applied to the stars of a chart drawn at mm_per_deg (adaptive size and the size factor). */
double chart_star_scale(const ChartOpts *o, const Style *st, double mm_per_deg);

double star_diam(double m, double mlim, const Style *st, const Palette *pal, double soft);
double mag_for_density(double density, double mm_per_deg, double local);
double mag_limit_for(double fov_deg, double max_mag);
double grid_ra_step(const Style *st, double dec_step, double dec0);
double auto_dec_step(const Style *st, double fov_deg);

#endif
