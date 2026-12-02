/*
 * The star library (port of StarLibrary / CatalogScreen): the Gaia DR3 packs published with the packs-v1 release of
 * uranographia-catalogs, downloaded with curl or wget, checked against the manifest's SHA-256 and kept in the packs
 * folder (the same files as on Android).
 */
#ifndef URA_STARLIB_H
#define URA_STARLIB_H

#include <gtk/gtk.h>
#include "sky.h"

#define STARLIB_RELEASE "https://github.com/sculptor-astro-soft/uranographia-catalogs/releases/download/packs-v1/"

/* Shows the library; changed() is called whenever packs are installed or removed. */
void starlib_dialog(GtkWindow *win, Sky *sky, void (*changed)(void));

#endif
