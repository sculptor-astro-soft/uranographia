/*
 * Sky photographs for SkyView.
 *
 * They come from CDS hips2fits (alasky.cds.unistra.fr), which cuts any HiPS survey to the field asked for: here
 * always gnomonic (TAN), north up and east to the left, the projection of SkyView itself. Each one is drawn into the
 * view through a mesh of small triangles, each with its own affine map, so it lies right under the stars however the
 * view is centred, rotated or mirrored, and several make a mosaic.
 *
 * Memory: a decoded 1600 × 1100 picture takes 7 MB. Only the pictures drawn lately are kept decoded, within a
 * budget; the others are read again from their file when they come back on the screen.
 */
#include "skyimg.h"
#include "../core/sas_compat.h"
#include <unistd.h>
#include "i18n.h"
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <math.h>
#include <stdint.h>
#include <sys/wait.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *SURVEY_ID[SKYIMG_NSURVEYS] = {
    "CDS/P/DSS2/color", "CDS/P/DSS2/red", "CDS/P/DSS2/blue", "CDS/P/PanSTARRS/DR1/color-z-zg-g", "CDS/P/2MASS/color",
    "CDS/P/SDSS9/color",
};
static const char *SURVEY_NAME[SKYIMG_NSURVEYS] = {
    "DSS2 color", N_("DSS2 rojo"), N_("DSS2 azul"), N_("Pan-STARRS DR1 color (dec > −30°)"), N_("2MASS infrarrojo color"), N_("SDSS9 color (norte)"),
};

const char *skyimg_survey_id(int i) { return SURVEY_ID[i < 0 || i >= SKYIMG_NSURVEYS ? 0 : i]; }
const char *skyimg_survey_name(int i) { return _(SURVEY_NAME[i < 0 || i >= SKYIMG_NSURVEYS ? 0 : i]); }
int skyimg_survey_index(const char *id) {
    for (int i = 0; i < SKYIMG_NSURVEYS; i++) if (!strcmp(SURVEY_ID[i], id)) return i;
    return 0;
}

static char dir[600];
static long long budget = 160LL << 20, used_bytes = 0, clock_ = 0;

void skyimg_set_dir(const char *d) { snprintf(dir, sizeof dir, "%s", d); }
const char *skyimg_dir(void) { return dir; }
void skyimg_set_budget(long long b) { budget = b; }

/* ---------- geometry ---------- */

static void image_proj(const SkyImage *im, Proj *p) {
    proj_init(p, im->ra, im->dec, proj_scale_for(1, im->fov, im->w), im->w / 2.0, im->h / 2.0, 0, 0, 0);
    p->gnomonic = 1;
}

void skyimg_outline(const SkyImage *im, int n, double *out) {
    Proj p; image_proj(im, &p);
    double c[4][2] = { { 0, 0 }, { im->w, 0 }, { im->w, im->h }, { 0, im->h } };
    int k = 0;
    for (int i = 0; i < 4; i++) for (int j = 0; j < n; j++) {
        double t = (double)j / n;
        proj_inv(&p, c[i][0] + (c[(i + 1) % 4][0] - c[i][0]) * t, c[i][1] + (c[(i + 1) % 4][1] - c[i][1]) * t,
                 &out[2 * k], &out[2 * k + 1]);
        k++;
    }
}

int skyimg_contains(const SkyImage *im, double ra, double dec) {
    Proj p; image_proj(im, &p);
    double x, y;
    return proj_xy(&p, ra, dec, &x, &y) > 0.1 && x >= 0 && y >= 0 && x <= im->w && y <= im->h;
}

/* ---------- the list ---------- */

void skyimg_release(SkyImage *im) {
    if (im->surf) {
        used_bytes -= (long long)im->w * im->h * 4;
        cairo_surface_destroy((cairo_surface_t *)im->surf);
        im->surf = NULL;
    }
}

void skyimg_list_add(ImageList **l, const SkyImage *im) {
    if (!*l) *l = calloc(1, sizeof(ImageList));
    ImageList *L = *l;
    if (L->n == L->cap) { L->cap = L->cap ? 2 * L->cap : 8; L->items = realloc(L->items, sizeof(SkyImage) * (size_t)L->cap); }
    L->items[L->n++] = *im;
}

void skyimg_list_remove(ImageList *l, int i) {
    if (!l || i < 0 || i >= l->n) return;
    skyimg_release(&l->items[i]);
    memmove(&l->items[i], &l->items[i + 1], sizeof(SkyImage) * (size_t)(l->n - i - 1));
    l->n--;
}

/* ---------- decoding, in the three versions ---------- */

static cairo_surface_t *decode(const SkyImage *im, int variant) {
    char *path = g_build_filename(dir, im->file, NULL);
    GdkPixbuf *pb = gdk_pixbuf_new_from_file(path, NULL);
    g_free(path);
    if (!pb) return NULL;
    int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb), nc = gdk_pixbuf_get_n_channels(pb);
    int rs = gdk_pixbuf_get_rowstride(pb);
    const guchar *src = gdk_pixbuf_get_pixels(pb);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    unsigned char *dst = cairo_image_surface_get_data(s);
    int ds = cairo_image_surface_get_stride(s);
    for (int y = 0; y < h; y++) {
        const guchar *p = src + y * rs;
        uint32_t *q = (uint32_t *)(dst + y * ds);
        for (int x = 0; x < w; x++, p += nc) {
            int r = p[0], g = nc >= 3 ? p[1] : p[0], b = nc >= 3 ? p[2] : p[0];
            if (variant == SKYIMG_NIGHT) {          /* red, and dim: the eye keeps its dark adaptation */
                int l = (77 * r + 151 * g + 28 * b) >> 8;
                r = l * 3 / 4; g = b = 0;
            } else if (variant == SKYIMG_PRINT) {   /* light grey negative: dark stars on white, little ink */
                int l = (77 * r + 151 * g + 28 * b) >> 8;
                int v = 255 - l * 4 / 5;
                r = g = b = v;
            }
            *q++ = (uint32_t)(r << 16 | g << 8 | b);
        }
    }
    cairo_surface_mark_dirty(s);
    g_object_unref(pb);
    return s;
}

/* Keeps the decoded copies within the budget, the least recently drawn going first. */
static void trim(ImageList *l, const SkyImage *keep) {
    while (used_bytes > budget) {
        SkyImage *old = NULL;
        for (int i = 0; l && i < l->n; i++) {
            SkyImage *s = &l->items[i];
            if (s->surf && s != keep && (!old || s->used < old->used)) old = s;
        }
        if (!old) break;
        skyimg_release(old);
    }
}

static cairo_surface_t *surface_of(SkyImage *im, int variant) {
    if (im->surf && im->variant != variant) skyimg_release(im);
    if (!im->surf) {
        cairo_surface_t *s = decode(im, variant);
        if (!s) return NULL;
        im->surf = s; im->variant = variant;
        used_bytes += (long long)im->w * im->h * 4;
    }
    im->used = ++clock_;
    return (cairo_surface_t *)im->surf;
}

/* ---------- drawing ---------- */

/* The affine map that takes the image points (u, v) to the screen points (x, y) of a triangle. */
static int tri_matrix(const double u[3], const double v[3], const double x[3], const double y[3], cairo_matrix_t *m) {
    double du1 = u[1] - u[0], dv1 = v[1] - v[0], du2 = u[2] - u[0], dv2 = v[2] - v[0];
    double det = du1 * dv2 - du2 * dv1;
    if (fabs(det) < 1e-9) return 0;
    double dx1 = x[1] - x[0], dy1 = y[1] - y[0], dx2 = x[2] - x[0], dy2 = y[2] - y[0];
    double a = (dx1 * dv2 - dx2 * dv1) / det, c = (dx2 * du1 - dx1 * du2) / det;
    double b = (dy1 * dv2 - dy2 * dv1) / det, d = (dy2 * du1 - dy1 * du2) / det;
    cairo_matrix_init(m, a, b, c, d, x[0] - a * u[0] - c * v[0], y[0] - b * u[0] - d * v[0]);
    return cairo_matrix_invert(m) == CAIRO_STATUS_SUCCESS;   /* the pattern wants screen → image */
}

static void pending_outline(cairo_t *cr, const Proj *p, const SkyImage *im) {
    double pts[2 * 4 * 8]; skyimg_outline(im, 8, pts);
    cairo_new_path(cr);
    for (int k = 0; k < 32; k++) {
        double x, y; proj_xy(p, pts[2 * k], pts[2 * k + 1], &x, &y);
        if (k == 0) cairo_move_to(cr, x, y); else cairo_line_to(cr, x, y);
    }
    cairo_close_path(cr);
    double d[2] = { 5, 4 };
    cairo_set_dash(cr, d, 2, 0);
    cairo_set_line_width(cr, 1.2);
    cairo_set_source_rgba(cr, 0.6, 0.6, 0.6, 0.9);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
}

void skyimg_draw(cairo_t *cr, const Proj *p, double w, double h, ImageList *l, int variant) {
    if (!l) return;
    for (int i = 0; i < l->n; i++) {
        SkyImage *im = &l->items[i];
        if (im->pending) { pending_outline(cr, p, im); continue; }
        /* off the screen: not even decoded */
        {
            double x, y;
            double half = ang_sep(im->ra, im->dec, p->ra0, p->dec0);
            double vr = 0.5 * hypot(w, h) / p->scale / D2R, ir = 0.75 * im->fov * hypot(1, (double)im->h / im->w);
            if (half > vr + ir || proj_xy(p, im->ra, im->dec, &x, &y) < 0.1) continue;
        }
        cairo_surface_t *s = surface_of(im, variant);
        if (!s) continue;
        Proj ip; image_proj(im, &ip);
        cairo_pattern_t *pat = cairo_pattern_create_for_surface(s);
        cairo_pattern_set_filter(pat, CAIRO_FILTER_GOOD);
        cairo_pattern_set_extend(pat, CAIRO_EXTEND_PAD);
        cairo_save(cr);
        cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);   /* triangles side by side, without hairline seams */
        enum { N = 12 };
        double X[N + 1][N + 1], Y[N + 1][N + 1]; int ok[N + 1][N + 1];
        for (int j = 0; j <= N; j++) for (int k = 0; k <= N; k++) {
            double ra, dec; proj_inv(&ip, im->w * (double)k / N, im->h * (double)j / N, &ra, &dec);
            ok[j][k] = proj_xy(p, ra, dec, &X[j][k], &Y[j][k]) > 0.1;
        }
        for (int j = 0; j < N; j++) for (int k = 0; k < N; k++) {
            if (!ok[j][k] || !ok[j][k + 1] || !ok[j + 1][k] || !ok[j + 1][k + 1]) continue;
            double x0 = fmin(fmin(X[j][k], X[j][k + 1]), fmin(X[j + 1][k], X[j + 1][k + 1]));
            double x1 = fmax(fmax(X[j][k], X[j][k + 1]), fmax(X[j + 1][k], X[j + 1][k + 1]));
            double y0 = fmin(fmin(Y[j][k], Y[j][k + 1]), fmin(Y[j + 1][k], Y[j + 1][k + 1]));
            double y1 = fmax(fmax(Y[j][k], Y[j][k + 1]), fmax(Y[j + 1][k], Y[j + 1][k + 1]));
            if (x1 < 0 || y1 < 0 || x0 > w || y0 > h) continue;
            double u0 = im->w * (double)k / N, u1 = im->w * (double)(k + 1) / N;
            double v0 = im->h * (double)j / N, v1 = im->h * (double)(j + 1) / N;
            for (int t = 0; t < 2; t++) {
                double U[3], V[3], XX[3], YY[3];
                if (t == 0) {
                    U[0] = u0; V[0] = v0; XX[0] = X[j][k];     YY[0] = Y[j][k];
                    U[1] = u1; V[1] = v0; XX[1] = X[j][k + 1]; YY[1] = Y[j][k + 1];
                    U[2] = u1; V[2] = v1; XX[2] = X[j + 1][k + 1]; YY[2] = Y[j + 1][k + 1];
                } else {
                    U[0] = u0; V[0] = v0; XX[0] = X[j][k];     YY[0] = Y[j][k];
                    U[1] = u1; V[1] = v1; XX[1] = X[j + 1][k + 1]; YY[1] = Y[j + 1][k + 1];
                    U[2] = u0; V[2] = v1; XX[2] = X[j + 1][k]; YY[2] = Y[j + 1][k];
                }
                cairo_matrix_t m;
                if (!tri_matrix(U, V, XX, YY, &m)) continue;
                cairo_pattern_set_matrix(pat, &m);
                cairo_set_source(cr, pat);
                cairo_new_path(cr);
                cairo_move_to(cr, XX[0], YY[0]); cairo_line_to(cr, XX[1], YY[1]); cairo_line_to(cr, XX[2], YY[2]);
                cairo_close_path(cr);
                cairo_fill(cr);
            }
        }
        cairo_restore(cr);
        cairo_pattern_destroy(pat);
    }
    trim(l, NULL);
}

/* ---------- download ---------- */

typedef struct {
    char file[160], tmp[700], final_[700];
    void (*done)(const char *file, int ok, void *ud);
    void *ud;
} Job;

static gboolean already(gpointer d) {
    Job *j = d;
    j->done(j->file, 1, j->ud);
    g_free(j);
    return FALSE;
}

static void on_fetch_done(GPid pid, gint status, gpointer d) {
    Job *j = d;
    g_spawn_close_pid(pid);
    int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (ok) {
        /* a real picture? hips2fits answers errors as text */
        GdkPixbufFormat *f = gdk_pixbuf_get_file_info(j->tmp, NULL, NULL);
        ok = f != NULL;
    }
    if (ok) ok = rename(j->tmp, j->final_) == 0;   /* rename: on Windows sas_compat replaces an old file */
    else g_unlink(j->tmp);
    j->done(j->file, ok, j->ud);
    g_free(j);
}

static void survey_tag(const char *id, char *o, size_t n) {
    size_t k = 0;
    for (const char *p = id; *p && k + 1 < n; p++) o[k++] = (*p == '/' || *p == ' ') ? '_' : *p;
    o[k] = 0;
}


/* Starts a download without waiting. On Windows without a console window (g_spawn opens one for curl). */
static gboolean spawn_quiet(char **argv, GPid *pid) {
#ifdef _WIN32
    void *proc = NULL; int errfd = -1;
    if (sas_spawn_hidden(argv, &proc, &errfd) != 0) return FALSE;
    if (errfd >= 0) close(errfd);
    *pid = proc;
    return TRUE;
#else
    return g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL |
                         G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, pid, NULL);
#endif
}

int skyimg_request(SkyImage *im, const char *survey, double ra, double dec, double fov, int w, int h,
                   void (*done)(const char *file, int ok, void *ud), void *ud) {
    memset(im, 0, sizeof *im);
    snprintf(im->survey, sizeof im->survey, "%s", survey);
    im->ra = ra; im->dec = dec; im->fov = fov; im->w = w; im->h = h; im->pending = 1;
    char tag[64]; survey_tag(survey, tag, sizeof tag);
    snprintf(im->file, sizeof im->file, "%s_%09.5f_%+09.5f_%.4f_%dx%d.jpg", tag, ra, dec, fov, w, h);
    g_mkdir_with_parents(dir, 0755);
    Job *j = g_new0(Job, 1);
    snprintf(j->file, sizeof j->file, "%s", im->file);
    snprintf(j->final_, sizeof j->final_, "%s/%s", dir, im->file);
    snprintf(j->tmp, sizeof j->tmp, "%s/.%s.part", dir, im->file);
    j->done = done; j->ud = ud;
    if (g_file_test(j->final_, G_FILE_TEST_EXISTS)) { g_idle_add(already, j); return 0; }

    const char *base = getenv("URANOGRAPHIA_HIPS2FITS");   /* another server, for tests */
    if (!base || !*base) base = "https://alasky.cds.unistra.fr/hips-image-services/hips2fits";
    char *esc = g_uri_escape_string(survey, NULL, FALSE);
    char url[1200];
    snprintf(url, sizeof url, "%s?hips=%s&width=%d&height=%d&fov=%.6f&projection=TAN&coordsys=icrs&ra=%.6f&dec=%.6f&format=jpg",
             base, esc, w, h, fov, ra, dec);
    g_free(esc);
    char *curl = g_find_program_in_path("curl"), *wget = curl ? NULL : g_find_program_in_path("wget");
    gchar *argv[16]; int a = 0;
    if (curl) {
        argv[a++] = curl; argv[a++] = "-fsL"; argv[a++] = "--retry"; argv[a++] = "1";
        argv[a++] = "--connect-timeout"; argv[a++] = "20"; argv[a++] = "--max-time"; argv[a++] = "180";
        argv[a++] = "-o"; argv[a++] = j->tmp; argv[a++] = url;
    } else if (wget) {
        argv[a++] = wget; argv[a++] = "-q"; argv[a++] = "-T"; argv[a++] = "60"; argv[a++] = "-O"; argv[a++] = j->tmp; argv[a++] = url;
    } else { g_free(j); return -1; }
    argv[a] = NULL;
    GPid pid;
    int ok = spawn_quiet(argv, &pid);
    g_free(curl); g_free(wget);
    if (!ok) { g_free(j); return -1; }
    g_child_watch_add(pid, on_fetch_done, j);
    return 0;
}
