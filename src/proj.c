#include "proj.h"
#include <math.h>

double norm360(double a) { a = fmod(a, 360.0); return a < 0 ? a + 360.0 : a; }

void proj_init(Proj *p, double ra0, double dec0, double scale, double cx, double cy, double rot, int mirror, int flipv) {
    p->ra0 = ra0; p->dec0 = dec0; p->scale = scale; p->cx = cx; p->cy = cy;
    p->rot = rot; p->mirror = mirror; p->flipv = flipv; p->gnomonic = 0;
    p->r0 = ra0 * D2R; p->sd0 = sin(dec0 * D2R); p->cd0 = cos(dec0 * D2R);
    p->cr = cos(rot * D2R); p->sr = sin(rot * D2R);
}

/* The sky is seen from inside: East to the left, North up when rot = 0. */
double proj_xy(const Proj *p, double ra, double dec, double *x, double *y) {
    double d = dec * D2R, dra = ra * D2R - p->r0;
    double sd = sin(d), cd = cos(d), cdra = cos(dra);
    double cosc = p->sd0 * sd + p->cd0 * cd * cdra;
    /* gnomonic: the far half has no image; points past ~84° are pulled in along their direction, far off the screen,
       so outlines that reach round the sky do not tear across it */
    double k = p->gnomonic ? 1.0 / (cosc > 0.1 ? cosc : 0.1) : 2.0 / (1.0 + (cosc > -0.999 ? cosc : -0.999));
    double sx = -k * cd * sin(dra) * p->scale;
    double sy = -k * (p->cd0 * sd - p->sd0 * cd * cdra) * p->scale;
    if (p->mirror) sx = -sx;
    if (p->flipv) sy = -sy;
    *x = p->cx + sx * p->cr - sy * p->sr;
    *y = p->cy + sx * p->sr + sy * p->cr;
    return cosc;
}

void proj_inv(const Proj *p, double x, double y, double *ra, double *dec) {
    double dx = x - p->cx, dy = y - p->cy;
    double sx = dx * p->cr + dy * p->sr;
    double sy = -dx * p->sr + dy * p->cr;
    if (p->mirror) sx = -sx;
    if (p->flipv) sy = -sy;
    double px = -sx / p->scale, py = -sy / p->scale;
    double rho = hypot(px, py);
    if (rho < 1e-12) { *ra = p->ra0; *dec = p->dec0; return; }
    double c = p->gnomonic ? atan(rho) : 2 * atan(rho / 2), sc = sin(c), cc = cos(c);
    double v = cc * p->sd0 + py * sc * p->cd0 / rho;
    if (v > 1) v = 1; if (v < -1) v = -1;
    *dec = asin(v) / D2R;
    *ra = norm360((p->r0 + atan2(px * sc, rho * p->cd0 * cc - py * p->sd0 * sc)) / D2R);
}

double proj_fov(const Proj *p, double w) {
    return p->gnomonic ? 2 * atan(w / 2.0 / p->scale) / D2R : 2 * (2 * atan(w / 2.0 / p->scale / 2.0)) / D2R;
}

double proj_scale_for(int gnomonic, double fov, double w) {
    double h = fov / 2 * D2R;
    return gnomonic ? w / 2.0 / tan(h) : w / 2.0 / (2 * tan(h / 2));
}

double proj_north_angle(const Proj *p, double ra, double dec) {
    double ax, ay, bx, by;
    proj_xy(p, ra, dec, &ax, &ay);
    proj_xy(p, ra, dec + 0.01 < 89.999 ? dec + 0.01 : 89.999, &bx, &by);
    return atan2(by - ay, bx - ax);
}

int proj_east_sign(const Proj *p, double ra, double dec) {
    double ox, oy, nx, ny, ex, ey;
    double c = cos(dec * D2R); if (c < 1e-3) c = 1e-3;
    proj_xy(p, ra, dec, &ox, &oy);
    proj_xy(p, ra, dec + 0.01, &nx, &ny);
    proj_xy(p, ra + 0.01 / c, dec, &ex, &ey);
    double cross = (nx - ox) * (ey - oy) - (ny - oy) * (ex - ox);
    return cross < 0 ? 1 : -1;
}

double ang_sep(double ra1, double de1, double ra2, double de2) {
    double a = sin(de1 * D2R) * sin(de2 * D2R) + cos(de1 * D2R) * cos(de2 * D2R) * cos((ra1 - ra2) * D2R);
    if (a > 1) a = 1; if (a < -1) a = -1;
    return acos(a) / D2R;
}

void gal_equator(double l, double *ra, double *dec) {
    double ag = 192.85948 * D2R, dg = 27.12825 * D2R, ln = 122.93192 * D2R, lr = l * D2R;
    *dec = asin(cos(dg) * cos(ln - lr)) / D2R;
    *ra = norm360((ag + atan2(sin(ln - lr), -sin(dg) * cos(ln - lr))) / D2R);
}

void ecliptic_pt(double lam, double *ra, double *dec) {
    double e = 23.4393 * D2R, l = lam * D2R;
    *dec = asin(sin(e) * sin(l)) / D2R;
    *ra = norm360(atan2(cos(e) * sin(l), cos(l)) / D2R);
}

double ra_window(double dec0, double radius) {
    if (radius >= 90 - fabs(dec0)) return 180.0;
    double v = sin(radius * D2R) / cos(dec0 * D2R);
    if (v > 1) v = 1; if (v < -1) v = -1;
    return asin(v) / D2R + 0.5;
}
