/* Stereographic projection (the atlas) or gnomonic (SkyView: what a CCD sees), and sky geometry. */
#ifndef URA_PROJ_H
#define URA_PROJ_H

#define D2R (3.14159265358979323846 / 180.0)

typedef struct {
    double ra0, dec0;   /* centre, degrees */
    double scale;       /* pixels per radian at the centre */
    double cx, cy;      /* screen position of the centre */
    double rot;         /* degrees */
    int mirror;         /* East-West flip (odd number of mirrors) */
    int flipv;          /* North-South flip */
    int gnomonic;       /* tangent plane instead of stereographic; set after proj_init */
    /* cached */
    double r0, sd0, cd0, cr, sr;
} Proj;

void proj_init(Proj *p, double ra0, double dec0, double scale, double cx, double cy, double rot, int mirror, int flipv);
/* Screen x, y of (ra, dec); returns cos of the distance to the centre. */
double proj_xy(const Proj *p, double ra, double dec, double *x, double *y);
void proj_inv(const Proj *p, double x, double y, double *ra, double *dec);
double proj_fov(const Proj *p, double width_px);
/* Pixels per radian at the centre for a field of fov degrees across width_px. */
double proj_scale_for(int gnomonic, double fov, double width_px);
double proj_north_angle(const Proj *p, double ra, double dec);
int proj_east_sign(const Proj *p, double ra, double dec);

double ang_sep(double ra1, double de1, double ra2, double de2);
void gal_equator(double l, double *ra, double *dec);
void ecliptic_pt(double lam, double *ra, double *dec);
double ra_window(double dec0, double radius);
double norm360(double a);

#endif
