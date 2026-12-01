/* A map drawn on its sheet (port of Sheet.kt): clipped to the sheet, overlap margin, edge labels, submaps. */
#ifndef URA_SHEET_H
#define URA_SHEET_H

#include "maps.h"
#include "render.h"

/* Version of a style: 0 Desk, 1 Field, 2 Color. */
int recipe_version(const MapRecipe *r);
void recipe_set_version(MapRecipe *r, int v);
const Palette *version_palette(const Style *st, int ver);
const Palette *sheet_palette(const Style *st, int ver, int night, Palette *buf);
void sheet_opts(const MapRecipe *r, const Style *st, ChartOpts *o);

/*
 * Draws r on its sheet around the projection p (centre, scale, rotation, mirror already set). Nothing is drawn
 * outside the sheet. subs: the submaps to outline (may be NULL). drawn receives what was drawn (may be NULL).
 */
void draw_sheet(cairo_t *cr, double w, double h, const MapRecipe *r, const Proj *p, const Sky *sky, const Style *st,
                const Palette *pal, const ChartOpts *o, double mm, double mlim, Col frame,
                const MapRecipe *subs, int nsubs, DrawnList *drawn);

/* The annotation nearest to (x, y) within tol pixels, or −1. */
int note_at(const MapRecipe *r, const Proj *p, double x, double y, double tol);

/* Corners of the sheet on the screen (4 points, x y pairs). */
/* The paper outside the frame that holds the grid numbers, when the style writes them there (0 if not). */
/* The annotations of r (texts, marks, oculars, CCD fields, lines, paths). */
void draw_notes(cairo_t *cr, const MapRecipe *r, const Proj *p, const Palette *pal, double mm);
/* Outline of a CCD field: 4·per_side ra, dec pairs. */
void note_rect_outline(const Note *n, int per_side, double *out);
double sheet_margin(const MapRecipe *r, const Style *st, double mm);
void sheet_corners(const MapRecipe *r, const Proj *p, double *xy);

/*
 * Picture of a style and version for the map cards, as on Android: a made-up patch of sky with one of each kind of
 * thing (Milky Way, stars of every size, clusters, a galaxy, a nebula, a planetary, a boundary), drawn by the real
 * renderer, with the style's abbreviation on top and the version below. px × px pixels.
 */
cairo_surface_t *style_thumbnail(const Style *st, int version, int night, int px);

/* Little picture of a map for its card, w pixels wide. */
cairo_surface_t *map_thumbnail(const MapRecipe *r, const Sky *sky, const Style *st, int version, int w);

#endif
