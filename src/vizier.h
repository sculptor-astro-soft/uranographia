/* Online catalogues for SkyView: VizieR (CDS and its mirrors) and the ESA Gaia archive, queried for the field on the
 * screen, kept in a folder, drawn on top. */
#ifndef URA_VIZIER_H
#define URA_VIZIER_H

#include <cairo.h>
#include "proj.h"

enum { CAT_STAR, CAT_GALAXY, CAT_NEBULA, CAT_DARK, CAT_CLUSTER, CAT_PN, CAT_DOUBLE, CAT_VARIABLE };

typedef struct {
    const char *id, *name, *group;   /* "gaia", "Gaia DR3", "Estrellas" */
    const char *source;              /* the VizieR table, "I/355/gaiadr3" */
    const char *mag, *label, *size;  /* columns: magnitude (sort), name for the label, size; NULL = none or the first */
    int size_kind;                   /* 0 arcmin, 1 log10 of 0.1′ (HyperLEDA D25), 2 square degrees (LDN area) */
    double max_fov;                  /* widest field it is asked for, degrees */
    int max_rows;
    int shape;
    double r, g, b;
    int esa;                         /* 1: asked first to the ESA Gaia archive (only Gaia DR3) */
} CatDef;

typedef struct {
    double ra, dec, mag, size;       /* size: diameter in arcmin, NAN if none */
    char label[40];
    char *row;                       /* the whole line as VizieR wrote it (tab separated) */
} CatRow;

typedef struct {
    int on;                          /* shown */
    int pending;                     /* being downloaded */
    int failed;                      /* the last query did not come */
    const char *via;                 /* who answered it: "VizieR CfA", "ESA Gaia", "" (the copy kept) */
    double qra, qdec, qr;            /* what was asked for: centre and radius, degrees (qr 0 = nothing yet) */
    CatRow *rows; int n;
    char **cols; int ncols;          /* header of the table */
    int shown;                       /* drawn on the screen last time */
} CatData;

int vizier_count(void);
const CatDef *vizier_def(int i);
CatData *vizier_data(int i);

void vizier_set_dir(const char *dir);

/*
 * The field on the screen changed (centre, radius of its circle, in degrees): asks VizieR again for the catalogues that
 * are on and do not cover it yet, as long as the field is no wider than each one allows. changed is called on the main
 * loop when a table arrives (or fails).
 */
void vizier_update(double ra, double dec, double radius, void (*changed)(void));

/* Draws the catalogues that are on. labels: their names too. night: in red. */
void vizier_draw(cairo_t *cr, const Proj *p, double w, double h, double mm, int labels, int night);

/* The catalogue object nearest to (x, y) within tol pixels: returns its catalogue (and row in *row), or -1. */
int vizier_pick(const Proj *p, double x, double y, double tol, int *row);

#endif
