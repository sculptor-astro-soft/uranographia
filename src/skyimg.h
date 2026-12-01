/* Sky photographs for SkyView: downloaded from CDS hips2fits, kept in a folder, drawn under the stars. */
#ifndef URA_SKYIMG_H
#define URA_SKYIMG_H

#include <cairo.h>
#include "maps.h"
#include "proj.h"

#define SKYIMG_NSURVEYS 6
const char *skyimg_survey_id(int i);     /* the HiPS, e.g. "CDS/P/DSS2/color" */
const char *skyimg_survey_name(int i);   /* "DSS2 color" */
int skyimg_survey_index(const char *id);

/* How an image is shown: as it is, red and dim for the night, or as a light grey negative for printing. */
enum { SKYIMG_NORMAL = 0, SKYIMG_NIGHT = 1, SKYIMG_PRINT = 2 };

void skyimg_set_dir(const char *dir);    /* where the pictures are kept */
const char *skyimg_dir(void);
void skyimg_set_budget(long long bytes); /* memory for decoded pictures (the rest stay on disk) */

/*
 * A new picture centred on ra, dec, fov degrees across w × h pixels, north up, gnomonic. Fills im (pending) and
 * starts the download; done is called on the main loop with the file name and whether it arrived. A picture already
 * in the folder is not downloaded again (done is called at once). Returns 0, or -1 without curl or wget.
 */
int skyimg_request(SkyImage *im, const char *survey, double ra, double dec, double fov, int w, int h,
                   void (*done)(const char *file, int ok, void *ud), void *ud);

/* Draws the pictures of l (in order: the later on top) into the view p of size w × h. */
void skyimg_draw(cairo_t *cr, const Proj *p, double w, double h, ImageList *l, int variant);

/* Outline of a picture on the sky: 4·n ra, dec pairs. */
void skyimg_outline(const SkyImage *im, int n, double *out);
/* Whether the sky point is on the picture. */
int skyimg_contains(const SkyImage *im, double ra, double dec);

void skyimg_list_add(ImageList **l, const SkyImage *im);
void skyimg_list_remove(ImageList *l, int i);   /* frees its decoded copy, keeps the file */
void skyimg_release(SkyImage *im);              /* frees the decoded copy */

#endif
