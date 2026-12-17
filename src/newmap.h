/* The "Nuevo mapa" dialog, also used to change a map's properties and to make a submap (port of NewMapScreen.kt). */
#ifndef URA_NEWMAP_H
#define URA_NEWMAP_H

#include <gtk/gtk.h>
#include "maps.h"
#include "style.h"

typedef struct {
    const Sky *sky;
    const Style *styles; int nstyles;
    const char *observer;      /* default observer */
    double reach;              /* faintest magnitude of the installed stars */
} NewMapEnv;

/*
 * mode 0: new map (query: what to search first, may be NULL); 1: edit r; 2: submap of parent centred at (ra, dec).
 * With a parent (mode 2, or mode 1 for a submap) the centre has to fall on the parent's sheet and the field cannot be
 * wider than the parent's: a submap is a deeper look at part of its chart.
 * Returns 1 when the user accepted; r then holds the recipe (id and created are set for new maps).
 */
int newmap_dialog(GtkWindow *win, const NewMapEnv *env, int mode, MapRecipe *r, const MapRecipe *parent,
                  int nsubs, double ra, double dec, const char *query);

/* Magnitude that keeps the style's star density on a printed page of this field, where the map is. */
double linked_mag(const Sky *sky, const Style *st, double fov, double ra, double dec, double density, double reach);

#endif
