/*
 * Saved maps (port of Maps.kt). A map is a recipe, not a picture: it is drawn again every time it is opened.
 * Stored as a JSON array in ~/.local/share/uranographia/maps.json, the same fields as the Android app, so the
 * files shared between the two ("uranographia-maps") open on both.
 */
#ifndef URA_MAPS_H
#define URA_MAPS_H

#include "sky.h"

typedef enum { ASPECT_PORTRAIT = 0, ASPECT_LANDSCAPE = 1, ASPECT_SQUARE = 2, ASPECT_SHEET = 3 } Aspect;
/* The plate: the shape of the chart area of the printed page (landscape page, references beside), height / width. */
#define SHEET_RATIO 0.889
double aspect_ratio(Aspect a);   /* height / width */

/*
 * Annotations left on a map for other observers. Positions are on the sky (J2000), so they follow the map when it
 * is mirrored or rotated, and their texts are always written the right way round.
 */
/* LINE is a path (several points, arrow at the end); SEGMENT a plain straight line; RECT a CCD field. */
typedef enum { NOTE_TEXT = 0, NOTE_MARK = 1, NOTE_CIRCLE = 2, NOTE_LINE = 3, NOTE_RECT = 4, NOTE_SEGMENT = 5 } NoteType;
#define NOTE_NTYPES 6
typedef struct {
    NoteType type;
    double ra, dec;          /* text, mark, circle and rectangle centre */
    double radius;           /* circle, arcmin */
    double w, h, pa;         /* rectangle: width and height in arcmin, position angle of its height (N through E) */
    char text[96];           /* text, label of a mark or circle */
    int npts; double *pts;   /* line: ra, dec pairs */
} Note;
typedef struct { Note *items; int n, cap; } NoteList;

/*
 * Sky photographs behind a SkyView field (DSS and other surveys from CDS hips2fits): each one gnomonic, north up and
 * east to the left, `fov` degrees across its `w` pixels, centred on ra, dec. The pictures themselves are files in the
 * image folder; surf is their decoded copy, kept only while there is memory for it.
 */
typedef struct {
    char file[160], survey[48];
    double ra, dec, fov;
    int w, h;
    int pending;                 /* not saved: still being downloaded */
    void *surf; int variant; long long used;   /* not saved: cairo surface, which version (normal, night, print), when */
} SkyImage;
typedef struct { SkyImage *items; int n, cap; } ImageList;

void notes_add(NoteList *l, const Note *n);
void notes_remove(NoteList *l, int i);

typedef struct {
    long long id, created, parent_id;
    char name[96], kind[8], style[16], con[8], observer[64];
    char palette[12];            /* desktop only: "color" for the colour edition, "" otherwise */
    double ra, dec, fov, mlim, overlap, grid_dec, density, size_factor;
    double bright_soft;          /* 0 = star sizes of the atlas legend; 0.25 = bright stars a little smaller */
    double ratio;                /* not saved: height / width forced by the page (0 = the aspect's own) */
    double rot;                  /* desktop: rotation of the view, degrees */
    int locked;                  /* desktop: settings frozen (rotation, sliders, mirror, style, layers) */
    NoteList *notes;             /* annotations (shared by the copies of a recipe; NULL = none) */
    ImageList *images;           /* SkyView: sky photographs behind the stars (shared like the notes; NULL = none) */
    Aspect aspect;
    int field, figures, milky_way, boundaries, ecliptic, gal_eq, grid, mirror, edge_labels;
} MapRecipe;

/* Sheet geometry in the projection plane (stereographic, radius 1). */
double map_half_w(const MapRecipe *r);
double map_half_h(const MapRecipe *r);
double map_fov_h(const MapRecipe *r);
double map_outer_w(const MapRecipe *r);
double map_outer_h(const MapRecipe *r);
int map_contains(const MapRecipe *r, double ra, double dec);        /* the chart proper */
int map_contains_sheet(const MapRecipe *r, double ra, double dec);  /* with the overlap margin */
/* Outline of the chart proper on the sky: 4·n points as ra, dec pairs into out (8·n doubles). */
void map_outline(const MapRecipe *r, int n, double *out);

typedef struct { MapRecipe *items; int n, cap; } MapList;

int maps_load(MapList *l, const char *path);
int maps_save(const MapList *l, const char *path);
MapRecipe *maps_get(MapList *l, long long id);
void maps_put(MapList *l, const MapRecipe *r);          /* add or replace by id */
void maps_delete(MapList *l, long long id);             /* with its submaps */
int maps_count_subs(const MapList *l, long long id);

/* Shared files: {"format": "uranographia-maps", "version": 1, "maps": [ … ]} */
int maps_export(const MapList *l, long long id, const char *path);   /* a map and its submaps */
int maps_import(MapList *l, const char *path, long long *first_id);  /* returns number added, -1 not ours */

/* What lies on the sheet, for the object list and the PDF references. */
typedef struct { int kind; int index; double mag; } MapObject;   /* kind: 0 star, 1 dso, 2 variable */
int map_objects(const MapRecipe *r, const Sky *s, MapObject **out);

long long now_ms(void);

#endif
