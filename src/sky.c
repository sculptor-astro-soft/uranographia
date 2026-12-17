#include "sky.h"
#include "../core/sas_compat.h"
#include "proj.h"
#include "json.h"
#include "i18n.h"
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---------- CSV ---------- */

/* Splits one CSV line written by Python's csv module into at most max fields (in place). */
static int split_csv(char *line, char **f, int max) {
    int n = 0;
    char *o = line, *s = line;
    int quoted = 0;
    f[n++] = o;
    while (*s && *s != '\n' && *s != '\r') {
        if (quoted && *s == '"' && s[1] == '"') { *o++ = '"'; s += 2; continue; }
        if (*s == '"') { quoted = !quoted; s++; continue; }
        if (*s == ',' && !quoted) { *o++ = 0; s++; if (n < max) f[n++] = o; continue; }
        *o++ = *s++;
    }
    *o = 0;
    return n;
}

static double dnum(const char *s) { return (s && *s) ? atof(s) : NAN; }
static void cpy(char *d, const char *s, size_t n) { snprintf(d, n, "%s", s ? s : ""); }

typedef void (*RowFn)(char **f, int n, void *ud);

static int read_csv(const char *path, int skip_header, RowFn fn, void *ud) {
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    char line[4096]; char *f[32];
    int first = 1;
    while (fgets(line, sizeof line, fp)) {
        if (first && skip_header) { first = 0; continue; }
        first = 0;
        if (line[0] == '\n' || line[0] == '#' || line[0] == 0) continue;
        int n = split_csv(line, f, 32);
        fn(f, n, ud);
    }
    fclose(fp);
    return 0;
}

#define GROW(arr, n, cap) do { if ((n) == (cap)) { (cap) = (cap) ? (cap) * 2 : 256; (arr) = realloc((arr), sizeof(*(arr)) * (cap)); } } while (0)

typedef struct { Sky *s; int cap; } Acc;

static void row_star(char **f, int n, void *ud) {
    Acc *a = ud; if (n < 7) return;
    GROW(a->s->stars, a->s->nstars, a->cap);
    Star *st = &a->s->stars[a->s->nstars++];
    st->ra = atof(f[0]); st->dec = atof(f[1]); st->mag = atof(f[2]);
    cpy(st->bayer, f[3], sizeof st->bayer); cpy(st->flam, f[4], sizeof st->flam);
    cpy(st->con, f[5], sizeof st->con); cpy(st->proper, f[6], sizeof st->proper);
}
static void row_var(char **f, int n, void *ud) {
    Acc *a = ud; if (n < 5) return;
    GROW(a->s->vars, a->s->nvars, a->cap);
    Variable *v = &a->s->vars[a->s->nvars++];
    v->ra = atof(f[0]); v->dec = atof(f[1]); cpy(v->name, f[2], sizeof v->name);
    v->vmax = atof(f[3]); v->vmin = atof(f[4]);
}
static void row_dso(char **f, int n, void *ud) {
    Acc *a = ud; if (n < 13) return;
    GROW(a->s->dso, a->s->ndso, a->cap);
    Dso *o = &a->s->dso[a->s->ndso++];
    memset(o, 0, sizeof *o);
    cpy(o->id, f[0], sizeof o->id); cpy(o->cat, f[1], sizeof o->cat); cpy(o->num, f[2], sizeof o->num);
    cpy(o->type, f[3], sizeof o->type);
    o->ra = atof(f[4]); o->dec = atof(f[5]);
    o->mag = dnum(f[6]); o->maj = dnum(f[7]); o->min = dnum(f[8]); o->pa = dnum(f[9]);
    cpy(o->messier, f[10], sizeof o->messier); cpy(o->caldwell, f[11], sizeof o->caldwell);
    cpy(o->common, f[12], sizeof o->common);
}
static void row_con(char **f, int n, void *ud) {
    Acc *a = ud; if (n < 4) return;
    GROW(a->s->cons, a->s->ncons, a->cap);
    ConLabel *c = &a->s->cons[a->s->ncons++];
    cpy(c->id, f[0], sizeof c->id); cpy(c->name, f[1], sizeof c->name);
    c->ra = atof(f[2]); c->dec = atof(f[3]);
}

static int cmp_star(const void *a, const void *b) {
    double x = ((const Star *)a)->mag, y = ((const Star *)b)->mag;
    return x < y ? -1 : x > y;
}

/* names.csv: "names|…;id;ra;dec;fov" */
static void load_named(Sky *s, const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[1024]; int cap = 0;
    while (fgets(line, sizeof line, fp)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        line[strcspn(line, "\r\n")] = 0;
        char *f[5]; int n = 0; char *p = line;
        f[n++] = p;
        while (*p && n < 5) { if (*p == ';') { *p = 0; f[n++] = p + 1; } p++; }
        if (n < 5) continue;
        GROW(s->named, s->nnamed, cap);
        NamedObject *o = &s->named[s->nnamed++];
        memset(o, 0, sizeof *o);
        cpy(o->id, f[1], sizeof o->id);
        o->ra = atof(f[2]); o->dec = atof(f[3]); o->fov = atof(f[4]);
        int k = 1; for (char *q = f[0]; *q; q++) if (*q == '|') k++;
        o->names = calloc((size_t)k, sizeof(char *));
        char *save = NULL;
        for (char *t = strtok_r(f[0], "|", &save); t; t = strtok_r(NULL, "|", &save)) o->names[o->nnames++] = strdup(t);
    }
    fclose(fp);
}

/* ---------- GeoJSON ---------- */

static Ring ring_of(const JVal *a) {
    Ring r; r.n = json_len(a); r.xy = malloc(sizeof(double) * 2 * (size_t)(r.n ? r.n : 1));
    for (int k = 0; k < r.n; k++) {
        const JVal *p = json_at(a, k);
        r.xy[2 * k] = norm360(json_num(json_at(p, 0), 0));
        r.xy[2 * k + 1] = json_num(json_at(p, 1), 0);
    }
    return r;
}
static void add_ring(RingSet *rs, Ring r, int *cap) { GROW(rs->rings, rs->nrings, *cap); rs->rings[rs->nrings++] = r; }

static int load_geo(const char *path, Feature **out) {
    JVal *root = json_load(path);
    if (!root) return 0;
    JVal *feats = json_get(root, "features");
    int n = json_len(feats);
    Feature *fs = calloc((size_t)(n ? n : 1), sizeof(Feature));
    for (int i = 0; i < n; i++) {
        JVal *f = json_at(feats, i);
        cpy(fs[i].id, json_str(json_get(f, "id"), ""), sizeof fs[i].id);
        const char *type = json_str(json_get(f, "type"), "");
        JVal *c = json_get(f, "coordinates");
        int cap = 0;
        if (!strcmp(type, "Polygon") || !strcmp(type, "MultiLineString"))
            for (int r = 0; r < json_len(c); r++) add_ring(&fs[i].parts, ring_of(json_at(c, r)), &cap);
        else if (!strcmp(type, "MultiPolygon"))
            for (int p = 0; p < json_len(c); p++) for (int r = 0; r < json_len(json_at(c, p)); r++)
                add_ring(&fs[i].parts, ring_of(json_at(json_at(c, p), r)), &cap);
        else if (!strcmp(type, "LineString")) add_ring(&fs[i].parts, ring_of(c), &cap);
    }
    json_free(root);
    *out = fs;
    return n;
}

/* outlines.json: { "IC0059": { "1": [[ra, dec, ra, dec, …], …], "2": … }, … } */
static void load_outlines(Sky *s, const char *path) {
    JVal *root = json_load(path);
    if (!root) return;
    for (int i = 0; i < root->n; i++) {
        Dso *o = NULL;
        for (int k = 0; k < s->ndso; k++) if (!strcmp(s->dso[k].id, root->keys[i])) { o = &s->dso[k]; break; }
        if (!o) continue;
        JVal *lv = root->items[i];
        for (int j = 0; j < lv->n; j++) {
            int level = atoi(lv->keys[j]);
            if (level < 1 || level >= MAX_OUTLINE_LV) continue;
            JVal *rings = lv->items[j];
            RingSet *rs = calloc(1, sizeof(RingSet));
            int cap = 0;
            for (int r = 0; r < json_len(rings); r++) {
                JVal *a = json_at(rings, r);
                Ring rg; rg.n = json_len(a) / 2; rg.xy = malloc(sizeof(double) * 2 * (size_t)(rg.n ? rg.n : 1));
                for (int q = 0; q < 2 * rg.n; q++) rg.xy[q] = json_num(json_at(a, q), 0);
                add_ring(rs, rg, &cap);
            }
            o->outline[level] = rs;
        }
    }
    json_free(root);
}

/* ---------- mapped star files ---------- */

#ifdef _WIN32
/* Windows has no mmap: its own file mappings do the same (a pack of hundreds of MB is not read whole). */
#include <windows.h>
static int map_file(const char *path, const unsigned char **buf, size_t *len) {
    wchar_t w[1024];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1024)) return -1;
    HANDLE f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart < 24 || (unsigned long long)sz.QuadPart > (size_t)-1) { CloseHandle(f); return -1; }
    HANDLE m = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL);
    CloseHandle(f);
    if (!m) return -1;
    void *v = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(m);   /* the view keeps the mapping */
    if (!v) return -1;
    *buf = v; *len = (size_t)sz.QuadPart;
    return 0;
}
static void unmap_file(const void *buf, size_t len) { (void)len; UnmapViewOfFile(buf); }
#else
static void unmap_file(const void *buf, size_t len) { munmap((void *)buf, len); }
static int map_file(const char *path, const unsigned char **buf, size_t *len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size < 24) { close(fd); return -1; }
    void *m = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return -1;
    *buf = m; *len = (size_t)st.st_size;
    return 0;
}
#endif

static int rd_i32(const unsigned char *b) { return (int)((unsigned)b[0] | (unsigned)b[1] << 8 | (unsigned)b[2] << 16 | (unsigned)b[3] << 24); }
static unsigned rd_u16(const unsigned char *b) { return (unsigned)b[0] | (unsigned)b[1] << 8; }
static float rd_f32(const unsigned char *b) { unsigned u = (unsigned)rd_i32(b); float f; memcpy(&f, &u, 4); return f; }

static int open_deep(StarFile *f, const char *path) {
    memset(f, 0, sizeof *f);
    if (map_file(path, &f->buf, &f->len) < 0) return -1;
    f->pack = 0; f->cell = 2; f->ncells = rd_i32(f->buf);
    f->data = 4 + 4 * ((size_t)f->ncells + 1);
    f->lo = 7.0; f->hi = 11.0;
    cpy(f->name, "deep.bin", sizeof f->name);
    return 0;
}

static int open_pack(StarFile *f, const char *path, const char *name) {
    memset(f, 0, sizeof *f);
    if (map_file(path, &f->buf, &f->len) < 0) return -1;
    if (memcmp(f->buf, "UAST", 4) || rd_u16(f->buf + 4) != 2) { unmap_file(f->buf, f->len); return -1; }
    f->pack = 1; f->cell = (int)rd_u16(f->buf + 6);
    f->lo = rd_f32(f->buf + 8); f->hi = rd_f32(f->buf + 12);
    f->ncells = rd_i32(f->buf + 16);
    f->data = 20 + 4 * ((size_t)f->ncells + 1);
    cpy(f->name, name, sizeof f->name);
    return 0;
}

long starfile_count(const StarFile *f) {
    size_t hdr = f->pack ? 20 : 4;
    return rd_i32(f->buf + hdr + 4 * (size_t)f->ncells);
}

void starfile_each(const StarFile *f, double ra0, double dec0, double radius, double mlim, StarFn fn, void *ud) {
    if (!f->buf || mlim <= f->lo) return;
    int cell = f->cell, nra = 360 / cell, nde = 180 / cell;
    size_t hdr = f->pack ? 20 : 4;
    int lim = f->pack ? (int)((mlim - f->lo) * 100) : (int)(mlim * 100);
    if (f->pack && lim > 255) lim = 255;
    int blo = (int)((dec0 - radius + 90) / cell), bhi = (int)((dec0 + radius + 90) / cell);
    if (blo < 0) blo = 0; if (bhi > nde - 1) bhi = nde - 1;
    for (int b = blo; b <= bhi; b++) {
        for (int r = 0; r < nra; r++) {
            double cra = r * cell + cell / 2.0, cde = b * cell - 90 + cell / 2.0;
            if (ang_sep(cra, cde, ra0, dec0) > radius + cell * 0.75) continue;
            int i = b * nra + r;
            int k = rd_i32(f->buf + hdr + 4 * (size_t)i), end = rd_i32(f->buf + hdr + 4 * (size_t)(i + 1));
            for (; k < end; k++) {
                if (f->pack) {
                    const unsigned char *at = f->buf + f->data + 5 * (size_t)k;
                    int q = at[4];
                    if (q > lim) break;
                    fn(r * cell + rd_u16(at) / 65535.0 * cell, b * cell - 90 + rd_u16(at + 2) / 65535.0 * cell, f->lo + q / 100.0, ud);
                } else {
                    const unsigned char *at = f->buf + f->data + 10 * (size_t)k;
                    int m = (short)rd_u16(at + 8);
                    if (m > lim) break;
                    fn(rd_f32(at), rd_f32(at + 4), m / 100.0, ud);
                }
            }
        }
    }
}

static int cmp_pack(const void *a, const void *b) {
    double x = ((const StarFile *)a)->lo, y = ((const StarFile *)b)->lo;
    return x < y ? -1 : x > y;
}

void sky_load_packs(Sky *s) {
    for (int i = 0; i < s->npacks; i++) unmap_file(s->packs[i].buf, s->packs[i].len);
    s->npacks = 0;
    DIR *d = opendir(s->packdir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && s->npacks < 16) {
        size_t l = strlen(e->d_name);
        if (l < 6 || strcmp(e->d_name + l - 5, ".uast")) continue;
        char path[1024]; snprintf(path, sizeof path, "%s/%s", s->packdir, e->d_name);
        if (open_pack(&s->packs[s->npacks], path, e->d_name) == 0) s->npacks++;
    }
    closedir(d);
    qsort(s->packs, (size_t)s->npacks, sizeof(StarFile), cmp_pack);
}

double sky_reach(const Sky *s) {
    double m = s->has_deep ? 11.0 : 7.0;
    for (int i = 0; i < s->npacks; i++) if (s->packs[i].lo <= m + 1e-6 && s->packs[i].hi > m) m = s->packs[i].hi;
    return m;
}

int sky_load(Sky *s, const char *dir) {
    memset(s, 0, sizeof *s);
    cpy(s->datadir, dir, sizeof s->datadir);
    char p[1024]; Acc a;
#define PATH(name) (snprintf(p, sizeof p, "%s/sky/%s", dir, name), p)
    a.s = s; a.cap = 0; if (read_csv(PATH("stars.csv"), 1, row_star, &a) < 0) return -1;
    qsort(s->stars, (size_t)s->nstars, sizeof(Star), cmp_star);
    a.cap = 0; read_csv(PATH("vars.csv"), 1, row_var, &a);
    a.cap = 0; read_csv(PATH("dso.csv"), 1, row_dso, &a);
    a.cap = 0; read_csv(PATH("cons.csv"), 1, row_con, &a);
    s->nbounds = load_geo(PATH("bounds.json"), &s->bounds);
    s->nlines = load_geo(PATH("lines.json"), &s->lines);
    s->nmw = load_geo(PATH("mw.json"), &s->mw);
    load_outlines(s, PATH("outlines.json"));
    load_named(s, PATH("names.csv"));
    s->has_deep = open_deep(&s->deep, PATH("deep.bin")) == 0;
#undef PATH
    char base[700];   /* $XDG_DATA_HOME or ~/.local/share; on Windows %LOCALAPPDATA% */
    snprintf(s->packdir, sizeof s->packdir, "%s/uranographia/packs", sas_user_data_dir(base, sizeof base));
    sky_load_packs(s);
    return 0;
}

/* ---------- names ---------- */

static const char *CON_ES[][2] = {
    {"And",N_("Andrómeda")},{"Ant",N_("Máquina Neumática")},{"Aps",N_("Ave del Paraíso")},{"Aqr",N_("Acuario")},{"Aql",N_("Águila")},
    {"Ara",N_("Altar")},{"Ari",N_("Aries")},{"Aur",N_("Cochero")},{"Boo",N_("Boyero")},{"Cae",N_("Cincel")},{"Cam",N_("Jirafa")},
    {"Cnc",N_("Cáncer")},{"CVn",N_("Perros de Caza")},{"CMa",N_("Can Mayor")},{"CMi",N_("Can Menor")},{"Cap",N_("Capricornio")},
    {"Car",N_("Quilla")},{"Cas",N_("Casiopea")},{"Cen",N_("Centauro")},{"Cep",N_("Cefeo")},{"Cet",N_("Ballena")},{"Cha",N_("Camaleón")},
    {"Cir",N_("Compás")},{"Col",N_("Paloma")},{"Com",N_("Cabellera de Berenice")},{"CrA",N_("Corona Austral")},{"CrB",N_("Corona Boreal")},
    {"Crv",N_("Cuervo")},{"Crt",N_("Copa")},{"Cru",N_("Cruz del Sur")},{"Cyg",N_("Cisne")},{"Del",N_("Delfín")},{"Dor",N_("Dorado")},
    {"Dra",N_("Dragón")},{"Equ",N_("Caballito")},{"Eri",N_("Erídano")},{"For",N_("Horno")},{"Gem",N_("Géminis")},{"Gru",N_("Grulla")},
    {"Her",N_("Hércules")},{"Hor",N_("Reloj")},{"Hya",N_("Hidra")},{"Hyi",N_("Hidra Macho")},{"Ind",N_("Indio")},{"Lac",N_("Lagarto")},
    {"Leo",N_("León")},{"LMi",N_("León Menor")},{"Lep",N_("Liebre")},{"Lib",N_("Libra")},{"Lup",N_("Lobo")},{"Lyn",N_("Lince")},
    {"Lyr",N_("Lira")},{"Men",N_("Mesa")},{"Mic",N_("Microscopio")},{"Mon",N_("Unicornio")},{"Mus",N_("Mosca")},{"Nor",N_("Escuadra")},
    {"Oct",N_("Octante")},{"Oph",N_("Ofiuco")},{"Ori",N_("Orión")},{"Pav",N_("Pavo")},{"Peg",N_("Pegaso")},{"Per",N_("Perseo")},
    {"Phe",N_("Fénix")},{"Pic",N_("Pintor")},{"Psc",N_("Peces")},{"PsA",N_("Pez Austral")},{"Pup",N_("Popa")},{"Pyx",N_("Brújula")},
    {"Ret",N_("Retículo")},{"Sge",N_("Flecha")},{"Sgr",N_("Sagitario")},{"Sco",N_("Escorpio")},{"Scl",N_("Escultor")},{"Sct",N_("Escudo")},
    {"Ser",N_("Serpiente")},{"Sex",N_("Sextante")},{"Tau",N_("Tauro")},{"Tel",N_("Telescopio")},{"Tri",N_("Triángulo")},
    {"TrA",N_("Triángulo Austral")},{"Tuc",N_("Tucán")},{"UMa",N_("Osa Mayor")},{"UMi",N_("Osa Menor")},{"Vel",N_("Vela")},
    {"Vir",N_("Virgo")},{"Vol",N_("Pez Volador")},{"Vul",N_("Zorra")},
};

const char *con_name_es(const char *id) {
    for (size_t i = 0; i < sizeof CON_ES / sizeof CON_ES[0]; i++) if (!strcmp(CON_ES[i][0], id)) return _(CON_ES[i][1]);
    return NULL;
}

const char *sky_con_name(const Sky *s, const char *id) {
    for (int i = 0; i < s->ncons; i++) if (!strcmp(s->cons[i].id, id)) return s->cons[i].name;
    return id;
}

static const char *GREEK[][2] = {
    {"Alp","α"},{"Bet","β"},{"Gam","γ"},{"Del","δ"},{"Eps","ε"},{"Zet","ζ"},{"Eta","η"},{"The","θ"},
    {"Iot","ι"},{"Kap","κ"},{"Lam","λ"},{"Mu","μ"},{"Nu","ν"},{"Xi","ξ"},{"Omi","ο"},{"Pi","π"},
    {"Rho","ρ"},{"Sig","σ"},{"Tau","τ"},{"Ups","υ"},{"Phi","φ"},{"Chi","χ"},{"Psi","ψ"},{"Ome","ω"},
};
static const char *SUP[] = { "", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹" };

int bayer_greek(const char *bayer, char *out, size_t n) {
    char base[8]; const char *dash = strchr(bayer, '-');
    size_t l = dash ? (size_t)(dash - bayer) : strlen(bayer);
    if (l == 0 || l >= sizeof base) return 0;
    memcpy(base, bayer, l); base[l] = 0;
    for (size_t i = 0; i < sizeof GREEK / sizeof GREEK[0]; i++) if (!strcmp(GREEK[i][0], base)) {
        int idx = (dash && isdigit((unsigned char)dash[1])) ? dash[1] - '0' : 0;
        snprintf(out, n, "%s%s", GREEK[i][1], SUP[idx]);
        return 1;
    }
    return 0;
}

void coord_text(double ra, double dec, char *out, size_t n) {
    double h = ra / 15; int hh = (int)h; double mm = (h - hh) * 60;
    double ad = fabs(dec); int dd = (int)ad; int dm = (int)((ad - dd) * 60); int ds = (int)(((ad - dd) * 60 - dm) * 60);
    snprintf(out, n, "%02dh %04.1fm  %s%02d° %02d′ %02d″", hh, mm, dec < 0 ? "−" : "+", dd, dm, ds);
}

/*
 * Coordinates typed by the user: hours when written with h, m, s or ':' ("12h53m -60°20'", "12:53 -60:20"),
 * plain decimals are degrees ("193.4 -60.3").
 */
int parse_coords(const char *text, double *ra, double *dec) {
    char t[256]; size_t j = 0; int hours = 0;
    for (const unsigned char *s = (const unsigned char *)text; *s && j < sizeof t - 2; s++) {
        if (s[0] == 0xE2 && s[1] == 0x88 && s[2] == 0x92) { t[j++] = '-'; s += 2; continue; }   /* − */
        if (s[0] == 0xE2 && s[1] == 0x80 && s[2] == 0x93) { t[j++] = '-'; s += 2; continue; }   /* – */
        if (*s >= 0x80) { t[j++] = ' '; continue; }
        if (isalpha(*s)) {
            int c = tolower(*s);
            if (c != 'h' && c != 'm' && c != 's' && c != 'd') return 0;
            if (c == 'h') hours = 1;
        }
        if (*s == ':') hours = 1;
        t[j++] = *s == ',' ? ' ' : (char)*s;
    }
    t[j] = 0;
    double v[6]; int sg[6]; int nn = 0;
    for (char *p = t; *p && nn < 6;) {
        if (isdigit((unsigned char)*p) || ((*p == '-' || *p == '+') && isdigit((unsigned char)p[1]))) {
            sg[nn] = *p == '-' ? -1 : (*p == '+' ? 1 : 0);
            char *e; v[nn] = strtod(p, &e); nn++; p = e;
        } else p++;
    }
    if (nn < 2) return 0;
    int cut = -1;
    for (int i = 1; i < nn; i++) if (sg[i]) { cut = i; break; }
    if (cut < 0) cut = nn / 2;
    if (nn == 3 && cut == 1 && !sg[1]) cut = 2;
    int nr = cut, nd = nn - cut;
    if (nr > 3 || nd > 3 || nd < 1) return 0;
    double r = fabs(v[0]) + (nr > 1 ? v[1] / 60 : 0) + (nr > 2 ? v[2] / 3600 : 0);
    double d = fabs(v[cut]) + (nd > 1 ? v[cut + 1] / 60 : 0) + (nd > 2 ? v[cut + 2] / 3600 : 0);
    if (hours || nr > 1) r *= 15;
    if (sg[cut] < 0) d = -d;
    if (r < 0 || r >= 360 || d < -90 || d > 90) return 0;
    *ra = r; *dec = d;
    return 1;
}

/* ---------- constellations ---------- */

static void vec(double ra, double dec, double *v) {
    v[0] = cos(dec * D2R) * cos(ra * D2R); v[1] = cos(dec * D2R) * sin(ra * D2R); v[2] = sin(dec * D2R);
}
static double azimuth(double ra0, double dec0, double ra, double dec) {
    double d = (ra - ra0) * D2R;
    return atan2(sin(d) * cos(dec * D2R), cos(dec0 * D2R) * sin(dec * D2R) - sin(dec0 * D2R) * cos(dec * D2R) * cos(d));
}

const char *sky_constellation_at(const Sky *s, double ra, double dec) {
    double p[3]; vec(ra, dec, p);
    for (int i = 0; i < s->nbounds; i++) for (int r = 0; r < s->bounds[i].parts.nrings; r++) {
        const Ring *g = &s->bounds[i].parts.rings[r];
        if (g->n < 3) continue;
        double c[3] = {0, 0, 0}, v[3];
        for (int k = 0; k < g->n; k++) { vec(g->xy[2 * k], g->xy[2 * k + 1], v); c[0] += v[0]; c[1] += v[1]; c[2] += v[2]; }
        if (c[0] * p[0] + c[1] * p[1] + c[2] * p[2] <= 0) continue;
        double sum = 0, prev = azimuth(ra, dec, g->xy[0], g->xy[1]);
        for (int k = 1; k <= g->n; k++) {
            int q = k % g->n;
            double a = azimuth(ra, dec, g->xy[2 * q], g->xy[2 * q + 1]), da = a - prev;
            while (da > M_PI) da -= 2 * M_PI;
            while (da < -M_PI) da += 2 * M_PI;
            sum += da; prev = a;
        }
        if (fabs(sum) > M_PI) return s->bounds[i].id;
    }
    return "";
}

int sky_constellation_frame(const Sky *s, const char *id, double ratio, double *ra, double *dec, double *fov) {
    double x = 0, y = 0, z = 0, v[3]; int any = 0;
    for (int i = 0; i < s->nbounds; i++) {
        if (strcmp(s->bounds[i].id, id)) continue;
        for (int r = 0; r < s->bounds[i].parts.nrings; r++) {
            const Ring *g = &s->bounds[i].parts.rings[r];
            int n = g->n;
            if (n > 1 && g->xy[0] == g->xy[2 * n - 2] && g->xy[1] == g->xy[2 * n - 1]) n--;
            for (int k = 0; k < n; k++) { vec(g->xy[2 * k], g->xy[2 * k + 1], v); x += v[0]; y += v[1]; z += v[2]; any = 1; }
        }
    }
    if (!any) return 0;
    double l = sqrt(x * x + y * y + z * z);
    *ra = norm360(atan2(y, x) / D2R);
    *dec = asin(z / l) / D2R;
    Proj pr; proj_init(&pr, *ra, *dec, 1.0, 0, 0, 0, 0, 0);
    double mx = 0, my = 0, px, py;
    for (int i = 0; i < s->nbounds; i++) {
        if (strcmp(s->bounds[i].id, id)) continue;
        for (int r = 0; r < s->bounds[i].parts.nrings; r++) {
            const Ring *g = &s->bounds[i].parts.rings[r];
            for (int k = 0; k < g->n; k++) {
                proj_xy(&pr, g->xy[2 * k], g->xy[2 * k + 1], &px, &py);
                if (fabs(px) > mx) mx = fabs(px);
                if (fabs(py) > my) my = fabs(py);
            }
        }
    }
    double hw = (mx > my / ratio ? mx : my / ratio) * 1.08;
    double f = 4 * atan(hw / 2) / D2R;
    *fov = f < 2 ? 2 : (f > 120 ? 120 : f);
    return 1;
}

double sky_local_density(const Sky *s, double ra, double dec, double radius) {
    int n = 0, all = 0;
    for (int i = 0; i < s->nstars && s->stars[i].mag <= 7.0; i++) {
        all++;
        if (ang_sep(ra, dec, s->stars[i].ra, s->stars[i].dec) < radius) n++;
    }
    double area = 2 * M_PI * (1 - cos(radius * D2R)) / (D2R * D2R);
    double expected = all * area / 41253.0;
    if (expected <= 0) return 1.0;
    double d = n / expected;
    return d < 0.25 ? 0.25 : (d > 5 ? 5 : d);
}
