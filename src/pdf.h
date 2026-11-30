/* The printed map: the sheet and its references (data, magnitudes, symbols, objects by brightness). */
#ifndef URA_PDF_H
#define URA_PDF_H

#include "sheet.h"

typedef struct {
    const char *name;   /* "A4 apaisada"… */
    const char *id;     /* "a4", "a4v"… for the command line */
    double w, h;        /* mm */
} PageSize;

extern const PageSize PAGE_SIZES[];
extern const int NPAGE_SIZES;

typedef struct {
    const MapRecipe *map;
    const MapRecipe *parent;     /* for a submap, its chart (else NULL) */
    int sub_index;               /* 1-based number of the submap */
    const MapRecipe *subs; int nsubs;
    const Sky *sky;
    const Style *style;
    int version;                 /* 0 Desk, 1 Field, 2 Color */
    int references;              /* 0: only the sheet */
    int notes;                   /* draw the annotations */
    double page_w, page_h;       /* mm */
} PdfJob;

/* Writes the PDF; returns 0 or a message in err. */
int pdf_write(const char *path, const PdfJob *job, char *err, size_t errn);

const char *dso_type_short(const char *type);

#endif
