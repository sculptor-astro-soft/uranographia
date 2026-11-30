/* Search by name: constellations, named and lettered stars, Messier, NGC, IC, Caldwell, popular names, coordinates. */
#ifndef URA_SEARCH_H
#define URA_SEARCH_H

#include "sky.h"

typedef struct {
    char label[64], detail[128];
    char kind[8];            /* "con", "star", "dso", "coord" */
    double ra, dec, mag, fov;
} Target;

int sky_search(const Sky *s, const char *query, Target *out, int max);
void star_target(const Sky *s, const Star *st, Target *t);
void dso_target(const Dso *o, Target *t);
const char *dso_type_name(const char *type);

#endif
