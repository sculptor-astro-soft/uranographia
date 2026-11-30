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

double star_diam(double m, double mlim, const Style *st, const Palette *pal);
double mag_for_density(double density, double mm_per_deg, double local);
double mag_limit_for(double fov_deg, double max_mag);
double auto_dec_step(const Style *st, double fov_deg);

#endif
