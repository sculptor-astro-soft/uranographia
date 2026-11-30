/* Sky data: the same files as Uranographia for Android (assets/sky) and the Gaia star packs (.uast). */
#ifndef URA_SKY_H
#define URA_SKY_H

#include <stddef.h>

typedef struct {
    double ra, dec, mag;
    char bayer[8], flam[6], con[4], proper[24];
} Star;

typedef struct { double ra, dec, vmax, vmin; char name[12]; } Variable;

#define MAX_OUTLINE_LV 4
typedef struct { int n; double *xy; } Ring;          /* n points, xy = ra0, dec0, ra1, dec1, … */
typedef struct { int nrings; Ring *rings; } RingSet;

typedef struct {
    char id[16], cat[8], num[8], type[8], messier[6], caldwell[6], common[40];
    double ra, dec, mag, maj, min, pa;   /* NAN when unknown */
    RingSet *outline[MAX_OUTLINE_LV];   /* real outline by level (1 = faint outer), NULL if none */
} Dso;

typedef struct { char id[4]; char name[24]; double ra, dec; } ConLabel;
typedef struct { char id[16]; RingSet parts; } Feature;
typedef struct { int nnames; char **names; char id[16]; double ra, dec, fov; } NamedObject;

/* A mapped file of faint stars in 2° × 2° cells, stars sorted by magnitude in each cell. */
typedef struct {
    char name[64];
    const unsigned char *buf; size_t len;
    int pack;          /* 1 = .uast pack (5-byte records), 0 = deep.bin (10-byte records) */
    int ncells, cell;
    double lo, hi;
    size_t data;
} StarFile;

typedef void (*StarFn)(double ra, double dec, double mag, void *ud);
void starfile_each(const StarFile *f, double ra0, double dec0, double radius, double mlim, StarFn fn, void *ud);
long starfile_count(const StarFile *f);

typedef struct {
    Star *stars; int nstars;          /* sorted by magnitude */
    Variable *vars; int nvars;
    Dso *dso; int ndso;
    ConLabel *cons; int ncons;
    Feature *bounds; int nbounds;
    Feature *lines; int nlines;
    Feature *mw; int nmw;
    NamedObject *named; int nnamed;
    StarFile deep; int has_deep;
    StarFile packs[16]; int npacks;
    char datadir[512];
    char packdir[512];
} Sky;

int sky_load(Sky *s, const char *datadir);
void sky_load_packs(Sky *s);
/* Faintest V reachable with the built-in stars and the installed packs without gaps. */
double sky_reach(const Sky *s);
/* IAU abbreviation of the constellation that holds (ra, dec), "" if not found. */
const char *sky_constellation_at(const Sky *s, double ra, double dec);
const char *sky_con_name(const Sky *s, const char *id);
const char *con_name_es(const char *id);
/* Centre of a constellation and the width (degrees) of a sheet of shape `ratio` (height / width) that holds it. */
int sky_constellation_frame(const Sky *s, const char *id, double ratio, double *ra, double *dec, double *fov);
/* How crowded the sky is around (ra, dec) compared with the whole sky (0.25 … 5). */
double sky_local_density(const Sky *s, double ra, double dec, double radius);

/* Greek letter for a Bayer code ("Alp-2" → "α²"), into out; returns 0 if none. */
int bayer_greek(const char *bayer, char *out, size_t n);
void coord_text(double ra, double dec, char *out, size_t n);
int parse_coords(const char *text, double *ra, double *dec);

#endif
