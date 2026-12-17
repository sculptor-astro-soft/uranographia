/*
 * Online catalogues for SkyView, from VizieR (CDS) and, for Gaia, from the ESA Gaia archive.
 *
 * Each catalogue that is on is asked for the circle of the field on the screen (a little wider, so small moves need
 * nothing new), in the tab-separated ASU format, with the positions worked out by VizieR itself in J2000 degrees
 * (_RAJ2000, _DEJ2000) whatever the catalogue keeps. The columns are then taken by name from the header: a catalogue
 * without the expected magnitude or size column is still drawn, only without them. The answers are kept as files, so
 * a field visited again is drawn without the network.
 *
 * VizieR has mirrors (CDS in Strasbourg, CfA, IDIA, NAOJ, China-VO). A query goes to the one that answered last and,
 * when it fails or answers something that is not a table, to the next ones; the CDS itself was out for weeks in
 * November 2026. Gaia goes first to the ESA archive (TAP, ADQL), whose answer is rewritten as a VizieR table with the
 * positions taken back to J2000 by the proper motion; the big mirrors also keep Gaia, and come after.
 *
 * Wide fields would bring millions of stars: each catalogue has a widest field (Gaia 1°, Tycho-2 20°), and a row
 * limit, brightest first.
 */
#include "vizier.h"
#include "../core/sas_compat.h"
#include <unistd.h>
#include "i18n.h"
#include <glib.h>
#include <glib/gstdio.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

/* A short list, of what observers look for: positions and magnitudes, doubles, variables, galaxies, nebulae, clusters.
 * (APASS, 2MASS, USNO-B1.0, UGC, LBN, vdB and LDN were dropped in December 2026: UCAC4 already carries the APASS
 * magnitudes, and the others were for few.) */
static const CatDef DEFS[] = {
    /* stars: only by field (Gaia and UCAC4 are far too big to keep whole; Tycho-2 is in the star library already) */
    { "gaia",  "Gaia DR3", N_("Estrellas"), "I/355/gaiadr3", "Gmag",  "Source", NULL, 0, 1.0, 30000, CAT_STAR, 0.98, 0.78, 0.25, 1, 0, "Gmag=<18", 0 },
    { "ucac4", "UCAC4",    N_("Estrellas"), "I/322A/out",    "f.mag", "UCAC4",  NULL, 0, 1.5, 30000, CAT_STAR, 0.40, 0.80, 1.00, 0, 0, "f.mag=<16", 0 },
    { "tyc2",  "Tycho-2",  N_("Estrellas"), "I/259/tyc2",    "VTmag", NULL,     NULL, 0, 20,  20000, CAT_STAR, 0.95, 0.95, 0.55, 0, 0, NULL, 0 },
    /* doubles and variables: can be kept whole */
    { "wds",   N_("WDS dobles"),    N_("Dobles y variables"), "B/wds/wds", "mag1", "Disc", NULL, 0, 20, 10000, CAT_DOUBLE,   0.35, 0.95, 0.95, 0, 2, NULL, 15 },
    { "vsx",   N_("VSX variables"), N_("Dobles y variables"), "B/vsx/vsx", "max",  "Name", NULL, 0, 10, 10000, CAT_VARIABLE, 1.00, 0.55, 0.90, 0, 2, "max=<15", 40 },
    /* galaxies: can be kept whole (those of more than 0.3′) */
    { "pgc",   "PGC HyperLEDA", N_("Galaxias"), "VII/237/pgc", NULL, "PGC", "logD25", 1, 10, 10000, CAT_GALAXY, 1.00, 0.55, 0.40, 0, 2, "logD25=>0.5", 35 },
    /* nebulae and clusters: small, kept whole by themselves */
    { "sh2",   N_("Sharpless HII"),                N_("Nebulosas y cúmulos"), "VII/20/catalog",   NULL, "Sh2",     "Diam", 0, 60, 2000, CAT_NEBULA,  0.45, 1.00, 0.55, 0, 1, NULL, 1 },
    { "barn",  N_("Barnard oscuras"),              N_("Nebulosas y cúmulos"), "VII/220A/barnard", NULL, "Barn",    "Diam", 0, 60, 2000, CAT_DARK,    0.75, 0.70, 0.60, 0, 1, NULL, 1 },
    { "pn",    N_("Planetarias (Strasbourg-ESO)"), N_("Nebulosas y cúmulos"), "V/84/main",        NULL, "Name",    NULL,   0, 60, 2000, CAT_PN,      0.40, 1.00, 0.85, 0, 1, NULL, 1 },
    { "ocl",   N_("Cúmulos abiertos (Dias)"),      N_("Nebulosas y cúmulos"), "B/ocl/clusters",   NULL, "Cluster", "Diam", 0, 60, 2000, CAT_CLUSTER, 1.00, 0.90, 0.35, 0, 1, NULL, 1 },
};
#define NDEFS ((int)(sizeof DEFS / sizeof DEFS[0]))

static CatData data[NDEFS];
static char dir[600];

int vizier_count(void) { return NDEFS; }
const CatDef *vizier_def(int i) { return &DEFS[i]; }
CatData *vizier_data(int i) { return &data[i]; }
void vizier_set_dir(const char *d) { snprintf(dir, sizeof dir, "%s", d); }

/* ---------- reading an ASU table ---------- */

static void clear(CatData *c) {
    for (int i = 0; i < c->n; i++) g_free(c->rows[i].row);
    free(c->rows); c->rows = NULL; c->n = 0;
    g_strfreev(c->cols); c->cols = NULL; c->ncols = 0;
}

static int col_of(const CatData *c, const char *name) {
    if (!name) return -1;
    for (int i = 0; i < c->ncols; i++) if (!strcmp(c->cols[i], name)) return i;
    return -1;
}

static double num(const char *s) {
    while (*s == ' ') s++;
    if (!*s) return NAN;
    char *e; double v = g_ascii_strtod(s, &e);
    return e == s ? NAN : v;
}

/*
 * Header line, a line of units, a line of dashes, then the data; "#" lines are comments.
 * Returns 1 for a table (maybe with no rows), 0 for a valid answer with nothing in the field (VizieR then writes only
 * comments, which describe the table), -1 for anything else: an error page, comments without the table (the mirror
 * does not keep that catalogue), a cut answer.
 */
static int load_table(int k, const char *path) {
    const CatDef *d = &DEFS[k]; CatData nt, *c = &nt;   /* read aside: a bad answer leaves what is shown */
    memset(&nt, 0, sizeof nt);
    gchar *text; gsize len;
    if (!g_file_get_contents(path, &text, &len, NULL)) return -1;
    const char *t = text; while (*t == ' ' || *t == '\n' || *t == '\r' || *t == '\t') t++;
    if (*t == '<' || !*t) { g_free(text); return -1; }   /* HTML, or nothing at all */
    gchar **lines = g_strsplit(text, "\n", -1);
    g_free(text);
    int stage = 0, ira = -1, idec = -1, imag = -1, ilab = -1, isize = -1, cap = 0, error = 0, meta = 0;
    for (int i = 0; lines[i]; i++) {
        char *l = lines[i];
        size_t n = strlen(l); if (n && l[n - 1] == '\r') l[n - 1] = 0;
        if (l[0] == '#') {
            /* VizieR reports errors in its comments ("#***", "#++++ ... not found") */
            if (!c->cols && (!strncmp(l, "#***", 4) || strstr(l, "rror") || strstr(l, "not found") || strstr(l, "No catalogue")))
                error = 1;
            if (!strncmp(l, "#Name:", 6) || !strncmp(l, "#Table", 6) || !strncmp(l, "#Column", 7)) meta = 1;
            if (stage == 3) stage = 0;   /* a new table starts after comments */
            continue;
        }
        if (!l[0]) { if (stage == 3) stage = 0; continue; }
        if (stage == 0) {
            if (c->cols) continue;   /* only the first table */
            c->cols = g_strsplit(l, "\t", -1);
            c->ncols = (int)g_strv_length(c->cols);
            for (int q = 0; q < c->ncols; q++) g_strstrip(c->cols[q]);
            ira = col_of(c, "_RAJ2000"); idec = col_of(c, "_DEJ2000");
            imag = col_of(c, d->mag); isize = col_of(c, d->size);
            ilab = col_of(c, d->label);
            if (ilab < 0) for (int q = 0; q < c->ncols; q++) if (q != ira && q != idec) { ilab = q; break; }
            stage = 1; continue;
        }
        if (stage == 1) { stage = 2; continue; }   /* units */
        if (stage == 2) { stage = 3; continue; }   /* dashes */
        if (ira < 0 || idec < 0) break;
        gchar **f = g_strsplit(l, "\t", -1);
        int nf = (int)g_strv_length(f);
        if (nf > ira && nf > idec) {
            CatRow r; memset(&r, 0, sizeof r);
            r.ra = num(f[ira]); r.dec = num(f[idec]);
            r.mag = imag >= 0 && imag < nf ? num(f[imag]) : NAN;
            double s = isize >= 0 && isize < nf ? num(f[isize]) : NAN;
            if (d->size_kind == 1 && !isnan(s)) s = 0.1 * pow(10, s);                   /* log D25 in 0.1′ */
            else if (d->size_kind == 2 && !isnan(s)) s = 2 * sqrt(s / M_PI) * 60;        /* area in deg² */
            r.size = s;
            if (ilab >= 0 && ilab < nf) { snprintf(r.label, sizeof r.label, "%s", f[ilab]); g_strstrip(r.label); }
            if (!isnan(r.ra) && !isnan(r.dec)) {
                r.row = g_strdup(l);
                if (c->n == cap) { cap = cap ? 2 * cap : 256; c->rows = realloc(c->rows, sizeof(CatRow) * (size_t)cap); }
                c->rows[c->n++] = r;
            }
        }
        g_strfreev(f);
    }
    g_strfreev(lines);
    /* only comments: empty when they describe the table (the mirror has it), otherwise the mirror lacks it */
    int got = c->cols ? (ira >= 0 && idec >= 0 ? 1 : -1) : error || !meta ? -1 : 0;
    if (got < 0) { clear(c); return got; }
    CatData *o = &data[k];
    clear(o);
    o->rows = nt.rows; o->n = nt.n; o->cols = nt.cols; o->ncols = nt.ncols;
    return got;
}

/* ---------- the ESA Gaia archive: its CSV rewritten as a VizieR table ---------- */

/*
 * source_id,ra,dec,phot_g_mean_mag,bp_rp,parallax,pmra,pmdec (epoch 2016.0) → the columns VizieR gives for I/355,
 * with _RAJ2000/_DEJ2000 taken back 16 years by the proper motion, as VizieR does. Returns 0 if it is not that CSV.
 */
static int esa_to_tsv(const char *csv, const char *tsv) {
    gchar *text; gsize len;
    if (!g_file_get_contents(csv, &text, &len, NULL)) return 0;
    gchar **lines = g_strsplit(text, "\n", -1);
    g_free(text);
    if (!lines[0] || strncmp(lines[0], "source_id,ra,dec", 16)) { g_strfreev(lines); return 0; }
    FILE *f = g_fopen(tsv, "w");
    if (!f) { g_strfreev(lines); return 0; }
    fputs("#ESA Gaia archive, gaiadr3.gaia_source; _RAJ2000/_DEJ2000 at epoch J2000 by the proper motion\n", f);
    fputs("_RAJ2000\t_DEJ2000\tSource\tGmag\tBP-RP\tPlx\tpmRA\tpmDE\tRA_ICRS\tDE_ICRS\n", f);
    fputs("deg\tdeg\t\tmag\tmag\tmas\tmas/yr\tmas/yr\tdeg\tdeg\n", f);
    fputs("----------\t----------\t-------------------\t-------\t-------\t--------\t---------\t---------\t-----------\t-----------\n", f);
    for (int i = 1; lines[i]; i++) {
        gchar **v = g_strsplit(g_strstrip(lines[i]), ",", -1);
        if (g_strv_length(v) >= 8) {
            double ra = num(v[1]), de = num(v[2]), pa = num(v[6]), pd = num(v[7]);
            if (!isnan(ra) && !isnan(de)) {
                double ra0 = ra, de0 = de;
                if (!isnan(pa) && !isnan(pd)) {
                    de0 = de - pd * 16.0 / 3.6e6;
                    ra0 = ra - pa * 16.0 / 3.6e6 / fmax(1e-6, cos(de * M_PI / 180));
                    ra0 = fmod(ra0 + 360, 360);
                }
                char a[32], b[32], c1[32], c2[32];
                g_ascii_formatd(a, sizeof a, "%.7f", ra0); g_ascii_formatd(b, sizeof b, "%.7f", de0);
                g_ascii_formatd(c1, sizeof c1, "%.8f", ra); g_ascii_formatd(c2, sizeof c2, "%.8f", de);
                fprintf(f, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", a, b, v[0], v[3], v[4], v[5], v[6], v[7], c1, c2);
            }
        }
        g_strfreev(v);
    }
    fclose(f);
    g_strfreev(lines);
    return 1;
}


/* ---------- asking ---------- */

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

typedef struct { const char *name; char base[300]; double down_until; } Server;
static Server servers[8];
static int nservers, last_good;   /* VizieR mirrors, and the one that answered last */
static char esa_base[300];

static void servers_init(void) {
    if (nservers) return;
    const char *env = getenv("URANOGRAPHIA_VIZIER");   /* other servers, comma separated, for tests */
    if (env && *env) {
        gchar **v = g_strsplit(env, ",", 8);
        for (int i = 0; v[i] && nservers < 8; i++) {
            servers[nservers].name = "test";
            snprintf(servers[nservers++].base, sizeof servers[0].base, "%s", g_strstrip(v[i]));
        }
        g_strfreev(v);
    } else {
        static const char *const S[][2] = {
            { "CDS",      "https://vizier.cds.unistra.fr/viz-bin/asu-tsv" },
            { "CfA",      "https://vizier.cfa.harvard.edu/viz-bin/asu-tsv" },
            { "IDIA",     "https://vizier.idia.ac.za/viz-bin/asu-tsv" },
            { "NAOJ",     "http://vizier.nao.ac.jp/viz-bin/asu-tsv" },
            { "China-VO", "http://vizier.china-vo.org/viz-bin/asu-tsv" },
        };
        for (size_t i = 0; i < G_N_ELEMENTS(S); i++) {
            servers[nservers].name = S[i][0];
            snprintf(servers[nservers++].base, sizeof servers[0].base, "%s", S[i][1]);
        }
    }
    const char *g = getenv("URANOGRAPHIA_GAIA");
    snprintf(esa_base, sizeof esa_base, "%s", g && *g ? g : "https://gea.esac.esa.int/tap-server/tap/sync");
}

static double now_s(void) { return g_get_monotonic_time() / 1e6; }

typedef struct {
    int k, whole; double ra, dec, r; char path[800], tmp[820]; void (*changed)(void);
    int order[10], norder, at;   /* where to ask, in turn: -1 the ESA archive, otherwise a VizieR mirror */
    guint poll;                  /* the whole catalogue: watching the file grow */
} Job;

/* Where to ask: the ESA archive first for Gaia; then the mirrors from the one that answered last, those that did not
 * answer in the last minutes at the end. */
static void plan(Job *j) {
    const CatDef *d = &DEFS[j->k];
    servers_init();
    j->norder = 0;
    if (d->esa && !j->whole) j->order[j->norder++] = -1;
    double t = now_s();
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < nservers; i++) {
            int s = (last_good + i) % nservers;
            if ((servers[s].down_until > t) == pass) j->order[j->norder++] = s;
        }
}

static void try_next(Job *j);
static void loaded_whole(int k);

static gboolean poll_size(gpointer ud) {
    Job *j = ud;
    GStatBuf st;
    data[j->k].saving_bytes = g_stat(j->tmp, &st) == 0 ? (long long)st.st_size : 0;
    if (j->changed) j->changed();
    return TRUE;
}

static void on_table(GPid pid, gint status, gpointer ud) {
    Job *j = ud;
    g_spawn_close_pid(pid);
    if (j->poll) { g_source_remove(j->poll); j->poll = 0; }
    CatData *c = &data[j->k];
    int src = j->order[j->at], got = -1;
    int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (ok) {
        if (src < 0) {   /* the ESA archive: rewrite its CSV */
            char conv[840]; snprintf(conv, sizeof conv, "%s.tsv", j->tmp);
            if (esa_to_tsv(j->tmp, conv)) rename(conv, j->tmp); else g_unlink(conv);
        }
        got = load_table(j->k, j->tmp);
    } else if (src >= 0) servers[src].down_until = now_s() + 300;   /* did not answer: last, for five minutes */
    if (got >= 0 && rename(j->tmp, j->path) == 0) {
        c->via = src < 0 ? "ESA Gaia" : servers[src].name; c->asking = NULL;
        if (src >= 0) { last_good = src; servers[src].down_until = 0; }
        if (j->whole) { c->saving = 0; c->save_failed = 0; loaded_whole(j->k); }
        else { c->qra = j->ra; c->qdec = j->dec; c->qr = j->r; c->failed = 0; c->pending = 0; }
        if (j->changed) j->changed();
        g_free(j);
        return;
    }
    g_unlink(j->tmp);
    j->at++;
    try_next(j);
}

static void try_next(Job *j) {
    const CatDef *d = &DEFS[j->k]; CatData *c = &data[j->k];
    char *curl = g_find_program_in_path("curl"), *wget = curl ? NULL : g_find_program_in_path("wget");
    for (; j->at < j->norder && (curl || wget); j->at++) {
        int src = j->order[j->at];
        char url[2400];
        if (src < 0) {
            char q[700], ra[32], de[32], r[32];
            g_ascii_formatd(ra, sizeof ra, "%.6f", j->ra); g_ascii_formatd(de, sizeof de, "%.6f", j->dec);
            g_ascii_formatd(r, sizeof r, "%.5f", j->r);
            /* no ORDER BY: sorting a wide field of the Milky Way takes longer than the archive allows */
            snprintf(q, sizeof q, "SELECT TOP %d source_id, ra, dec, phot_g_mean_mag, bp_rp, parallax, pmra, pmdec "
                     "FROM gaiadr3.gaia_source WHERE 1 = CONTAINS(POINT('ICRS', ra, dec), CIRCLE('ICRS', %s, %s, %s)) "
                     "AND phot_g_mean_mag < 18", d->max_rows, ra, de, r);
            char *e = g_uri_escape_string(q, NULL, FALSE);
            snprintf(url, sizeof url, "%s?REQUEST=doQuery&LANG=ADQL&FORMAT=csv&QUERY=%s", esa_base, e);
            g_free(e);
        } else {
            char *s = g_uri_escape_string(d->source, "/", FALSE);
            char extra[160] = "";
            if (d->filter) {   /* "max=<15": the name as it is, the value escaped */
                const char *eq = strchr(d->filter, '=');
                char *v = g_uri_escape_string(eq + 1, NULL, FALSE);
                snprintf(extra, sizeof extra, "&%.*s=%s", (int)(eq - d->filter), d->filter, v);
                g_free(v);
            }
            if (j->whole)
                snprintf(url, sizeof url, "%s?-source=%s&-out.max=unlimited&-out.add=_RAJ2000,_DEJ2000&-oc.form=dec%s",
                         servers[src].base, s, extra);
            else {
                char sort[64] = "", ra[32], de[32], r[32];
                /* the brightest first, except for the star catalogues: sorting millions of rows is too slow; their
                 * magnitude limit does that job */
                if (d->mag && d->shape != CAT_STAR) {
                    char *m = g_uri_escape_string(d->mag, NULL, FALSE); snprintf(sort, sizeof sort, "&-sort=%s", m); g_free(m);
                }
                g_ascii_formatd(ra, sizeof ra, "%.6f", j->ra); g_ascii_formatd(de, sizeof de, "%+.6f", j->dec);
                g_ascii_formatd(r, sizeof r, "%.5f", j->r);
                char *dee = g_uri_escape_string(de, NULL, FALSE);   /* the sign: "+" would arrive as a space */
                snprintf(url, sizeof url, "%s?-source=%s&-c=%s%%20%s&-c.rd=%s&-out.max=%d&-out.add=_RAJ2000,_DEJ2000&-oc.form=dec%s%s",
                         servers[src].base, s, ra, dee, r, d->max_rows, sort, extra);
                g_free(dee);
            }
            g_free(s);
        }
        const char *tmax = j->whole ? "3600" : "60";
        gchar *argv[20]; int a = 0;
        if (curl) {
            argv[a++] = curl; argv[a++] = "-fsL"; argv[a++] = "--connect-timeout"; argv[a++] = "8"; argv[a++] = "--max-time"; argv[a++] = (gchar *)tmax;
            argv[a++] = "-o"; argv[a++] = j->tmp; argv[a++] = url;
        } else {
            argv[a++] = wget; argv[a++] = "-q"; argv[a++] = "-T"; argv[a++] = j->whole ? "120" : "30"; argv[a++] = "-t"; argv[a++] = "1";
            argv[a++] = "-O"; argv[a++] = j->tmp; argv[a++] = url;
        }
        argv[a] = NULL;
        GPid pid;
        if (spawn_quiet(argv, &pid)) {
            if (j->whole) { c->saving = 1; c->saving_bytes = 0; j->poll = g_timeout_add(1000, poll_size, j); }
            else c->pending = 1;
            c->asking = src < 0 ? "ESA Gaia" : servers[src].name;   /* who is being asked, for the panel */
            g_child_watch_add(pid, on_table, j);
            g_free(curl); g_free(wget);
            return;
        }
    }
    /* nobody answered (or there is neither curl nor wget) */
    g_free(curl); g_free(wget);
    if (j->whole) { c->saving = 0; c->save_failed = 1; }
    else { c->pending = 0; c->failed = 1; }
    c->asking = NULL;
    if (j->changed) j->changed();
    g_free(j);
}

/* Fields are asked on a coarse grid of centres and radii, so a field visited again finds its file. */
static double quant_r(double r) {
    double q = pow(2, ceil(log2(r) * 2) / 2);   /* steps of √2 */
    return q;
}

static void ask(int k, double ra, double dec, double r, void (*changed)(void)) {
    const CatDef *d = &DEFS[k]; CatData *c = &data[k];
    r = quant_r(r);
    double step = fmax(r / 4, 0.005);
    ra = round(ra / step) * step; dec = round(dec / step) * step;
    Job *j = g_new0(Job, 1);
    j->k = k; j->ra = ra; j->dec = dec; j->r = r; j->changed = changed;
    char *sub = g_build_filename(dir, d->id, NULL);
    g_mkdir_with_parents(sub, 0755);
    snprintf(j->path, sizeof j->path, "%s/%09.4f_%+08.4f_%.4f.tsv", sub, ra, dec, r);
    snprintf(j->tmp, sizeof j->tmp, "%s.part", j->path);
    g_free(sub);
    if (g_file_test(j->path, G_FILE_TEST_EXISTS)) {
        int got = load_table(k, j->path);
        if (got >= 0) {
            c->qra = ra; c->qdec = dec; c->qr = r; c->failed = 0; c->via = "";
            g_free(j);
            if (changed) changed();
            return;
        }
        g_unlink(j->path);
    }
    plan(j);
    try_next(j);
}

/* ---------- the whole catalogue on disk ---------- */

static char *whole_path(int k) {
    char *sub = g_build_filename(dir, DEFS[k].id, NULL);
    g_mkdir_with_parents(sub, 0755);
    char *p = g_build_filename(sub, "all.tsv", NULL);
    g_free(sub);
    return p;
}

static int by_dec(const void *a, const void *b) {
    double x = ((const CatRow *)a)->dec, y = ((const CatRow *)b)->dec;
    return x < y ? -1 : x > y;
}

/* The rows just read are the whole catalogue: sorted by declination, they cover the sky. */
static void loaded_whole(int k) {
    CatData *c = &data[k];
    qsort(c->rows, (size_t)c->n, sizeof(CatRow), by_dec);
    c->saved = 1; c->qra = 0; c->qdec = 0; c->qr = 360; c->failed = 0; c->pending = 0;
}

static int load_whole(int k) {
    char *p = whole_path(k);
    int got = g_file_test(p, G_FILE_TEST_EXISTS) ? load_table(k, p) : -1;
    g_free(p);
    if (got < 0) return 0;
    loaded_whole(k);
    data[k].via = "";
    return 1;
}

void vizier_save_whole(int k, void (*changed)(void)) {
    CatData *c = &data[k];
    if (c->saving || c->saved || !DEFS[k].whole) return;
    Job *j = g_new0(Job, 1);
    j->k = k; j->whole = 1; j->changed = changed;
    char *p = whole_path(k);
    snprintf(j->path, sizeof j->path, "%s", p);
    snprintf(j->tmp, sizeof j->tmp, "%s.part", p);
    g_free(p);
    plan(j);
    try_next(j);
    if (changed) changed();
}

void vizier_forget_whole(int k) {
    CatData *c = &data[k];
    char *p = whole_path(k);
    g_unlink(p);
    g_free(p);
    if (c->saved) { clear(c); c->saved = 0; c->qr = 0; }
}

long long vizier_whole_bytes(int k) {
    char *p = whole_path(k);
    GStatBuf st;
    long long n = g_stat(p, &st) == 0 ? (long long)st.st_size : 0;
    g_free(p);
    return n;
}

static double ang(double ra1, double de1, double ra2, double de2) {
    double a = sin(de1 * M_PI / 180) * sin(de2 * M_PI / 180) + cos(de1 * M_PI / 180) * cos(de2 * M_PI / 180) * cos((ra1 - ra2) * M_PI / 180);
    return acos(fmax(-1, fmin(1, a))) * 180 / M_PI;
}

void vizier_update(double ra, double dec, double radius, void (*changed)(void)) {
    for (int k = 0; k < NDEFS; k++) {
        CatData *c = &data[k];
        if (!c->on || c->pending) continue;
        if (c->saved) continue;
        if (DEFS[k].whole && load_whole(k)) { if (changed) changed(); continue; }   /* kept on disk */
        if (DEFS[k].whole == 1) {   /* small: it is downloaded whole, once */
            if (!c->saving && !c->save_failed) vizier_save_whole(k, changed);
            if (!c->save_failed) continue;
        }
        if (2 * radius > DEFS[k].max_fov * 1.42) continue;   /* too wide for this one: the panel says so */
        if (c->qr > 0 && ang(ra, dec, c->qra, c->qdec) + radius <= c->qr) continue;   /* already covered */
        double r = fmin(radius * 1.5, DEFS[k].max_fov * 0.75);
        if (r < radius) r = radius;
        ask(k, ra, dec, r, changed);
    }
}

/* ---------- drawing ---------- */
static void symbol(cairo_t *cr, int shape, double x, double y, double rad, double mm) {
    cairo_new_path(cr);
    switch (shape) {
    case CAT_STAR: cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr); break;
    case CAT_GALAXY: {
        cairo_save(cr); cairo_translate(cr, x, y); cairo_scale(cr, 1, 0.55);
        cairo_arc(cr, 0, 0, rad, 0, 2 * M_PI); cairo_restore(cr); cairo_stroke(cr); break;
    }
    case CAT_NEBULA: cairo_rectangle(cr, x - rad, y - rad, 2 * rad, 2 * rad); cairo_stroke(cr); break;
    case CAT_DARK: {
        double d[2] = { 0.8 * mm, 0.6 * mm }; cairo_set_dash(cr, d, 2, 0);
        cairo_rectangle(cr, x - rad, y - rad, 2 * rad, 2 * rad); cairo_stroke(cr); cairo_set_dash(cr, NULL, 0, 0); break;
    }
    case CAT_CLUSTER: {
        double d[2] = { 0.3 * mm, 0.5 * mm }; cairo_set_dash(cr, d, 2, 0);
        cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr); cairo_set_dash(cr, NULL, 0, 0); break;
    }
    case CAT_PN:
        cairo_arc(cr, x, y, rad * 0.6, 0, 2 * M_PI); cairo_stroke(cr);
        for (int k = 0; k < 4; k++) {
            double a = k * M_PI / 2;
            cairo_move_to(cr, x + rad * 0.6 * cos(a), y + rad * 0.6 * sin(a)); cairo_line_to(cr, x + rad * 1.2 * cos(a), y + rad * 1.2 * sin(a));
        }
        cairo_stroke(cr); break;
    case CAT_DOUBLE:
        cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr);
        cairo_move_to(cr, x - rad * 1.8, y); cairo_line_to(cr, x - rad, y);
        cairo_move_to(cr, x + rad, y); cairo_line_to(cr, x + rad * 1.8, y); cairo_stroke(cr); break;
    case CAT_VARIABLE:
        cairo_arc(cr, x, y, rad, 0, 2 * M_PI); cairo_stroke(cr);
        cairo_arc(cr, x, y, rad * 0.35, 0, 2 * M_PI); cairo_fill(cr); break;
    }
}

/* The rows to look at for the view: all of them, or for a whole catalogue (sorted by dec) those in its band of
 * declination. *cra, *cdec, *cr: the circle of the view. */
static void window(const CatData *c, const Proj *p, double w, double h, int *i0, int *i1, double *cra, double *cdec, double *cr) {
    *i0 = 0; *i1 = c->n;
    double ra0, de0, ra1, de1;
    proj_inv(p, w / 2, h / 2, &ra0, &de0);
    proj_inv(p, 0, 0, &ra1, &de1);
    *cra = ra0; *cdec = de0; *cr = ang(ra0, de0, ra1, de1) * 1.05 + 0.05;
    if (!c->saved || *cr > 60) { *cr = 360; return; }
    double lo = de0 - *cr, hi = de0 + *cr;
    int a = 0, b = c->n;
    while (a < b) { int m = (a + b) / 2; if (c->rows[m].dec < lo) a = m + 1; else b = m; }
    *i0 = a;
    b = c->n;
    while (a < b) { int m = (a + b) / 2; if (c->rows[m].dec <= hi) a = m + 1; else b = m; }
    *i1 = a;
}

/* Long survey names ("ASASSN-V J053924.57-022044.2", "Gaia DR3 3216…") would cover the field: those only on a click. */
static double last_maglim = 99;
static int short_label(const char *s) { return g_utf8_strlen(s, -1) <= 14; }

void vizier_draw(cairo_t *cr, const Proj *p, double w, double h, double mm, int labels, int night, double maglim) {
    last_maglim = maglim;
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("Sans");
    pango_font_description_set_absolute_size(fd, 2.1 * mm * PANGO_SCALE);
    pango_layout_set_font_description(ly, fd);
    for (int k = 0; k < NDEFS; k++) {
        const CatDef *d = &DEFS[k]; CatData *c = &data[k];
        c->shown = 0;
        if (!c->on || !c->n) continue;
        if (night) cairo_set_source_rgb(cr, 0.55 + 0.3 * (k % 2), 0, 0); else cairo_set_source_rgb(cr, d->r, d->g, d->b);
        cairo_set_line_width(cr, fmax(0.8, 0.14 * mm));
        int i0, i1; double vra, vdec, vr;
        window(c, p, w, h, &i0, &i1, &vra, &vdec, &vr);
        /* doubles and variables follow the map's magnitude limit (VSX alone brings hundreds of faint survey variables);
         * the star catalogues are there to go deeper than the map, their own query limits them */
        int starlike = d->shape == CAT_DOUBLE || d->shape == CAT_VARIABLE;
        /* a scale of sizes from the brightest to the faintest of what is in view */
        double m0 = 99, m1 = -99;
        for (int i = i0; i < i1; i++) {
            const CatRow *r = &c->rows[i];
            if (isnan(r->mag) || (starlike && r->mag > maglim)) continue;
            if (vr < 360 && ang(r->ra, r->dec, vra, vdec) > vr) continue;
            m0 = fmin(m0, r->mag); m1 = fmax(m1, r->mag);
        }
        int nlab = 0;
        for (int i = i0; i < i1; i++) {
            const CatRow *r = &c->rows[i];
            if (starlike && !isnan(r->mag) && r->mag > maglim) continue;
            if (vr < 360 && fabs(r->dec - vdec) > vr) continue;
            double x, y;
            if (proj_xy(p, r->ra, r->dec, &x, &y) < 0.1 || x < -20 || y < -20 || x > w + 20 || y > h + 20) continue;
            double rad;
            if (!isnan(r->size) && r->size > 0) rad = fmax(0.6 * mm, r->size / 120.0 * D2R * p->scale);   /* its real size */
            else if (!isnan(r->mag) && m1 > m0) rad = (0.5 + 1.1 * (m1 - r->mag) / (m1 - m0)) * mm;
            else rad = 0.9 * mm;
            symbol(cr, d->shape, x, y, rad, mm);
            c->shown++;
            if (labels && r->label[0] && nlab < 300 && short_label(r->label)) {
                pango_layout_set_text(ly, r->label, -1);
                cairo_move_to(cr, x + rad + 0.6 * mm, y - 1.1 * mm);
                pango_cairo_show_layout(cr, ly);
                nlab++;
            }
        }
    }
    pango_font_description_free(fd); g_object_unref(ly);
}

int vizier_pick(const Proj *p, double x, double y, double tol, int *row) {
    int best = -1; double bd = tol;
    for (int k = 0; k < NDEFS; k++) {
        CatData *c = &data[k];
        if (!c->on) continue;
        int i0 = 0, i1 = c->n;
        if (c->saved) {   /* only the band of declination around the point */
            double ra, dec; proj_inv(p, x, y, &ra, &dec);
            double tdeg = tol / fmax(1e-9, p->scale) / D2R * 2 + 0.01;
            int a = 0, b = c->n;
            while (a < b) { int m = (a + b) / 2; if (c->rows[m].dec < dec - tdeg) a = m + 1; else b = m; }
            i0 = a; b = c->n;
            while (a < b) { int m = (a + b) / 2; if (c->rows[m].dec <= dec + tdeg) a = m + 1; else b = m; }
            i1 = a;
        }
        int hide = DEFS[k].shape == CAT_DOUBLE || DEFS[k].shape == CAT_VARIABLE;   /* what the drawing leaves out */
        for (int i = i0; i < i1; i++) {
            double px, py;
            if (hide && !isnan(c->rows[i].mag) && c->rows[i].mag > last_maglim) continue;
            if (proj_xy(p, c->rows[i].ra, c->rows[i].dec, &px, &py) < 0.1) continue;
            double dd = hypot(px - x, py - y);
            if (dd < bd) { bd = dd; best = k; *row = i; }
        }
    }
    return best;
}
