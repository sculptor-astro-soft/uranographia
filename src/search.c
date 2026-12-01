#include "search.h"
#include "i18n.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Lower case without accents, punctuation as spaces, single spaces (UTF-8 in, ASCII out; Greek letters kept). */
static void norm(const char *in, char *out, size_t n) {
    static const char *from[] = { "á","à","ä","â","ã","é","è","ë","ê","í","ì","ï","î","ó","ò","ö","ô","õ","ú","ù","ü","û","ñ","ç",
                                  "Á","À","Ä","Â","É","È","Ë","Í","Ó","Ö","Ú","Ü","Ñ","Ç","ě","č","š","ž","ř","é" };
    static const char to[] = "aaaaaeeeeiiiiooooouuuunc" "aaaaeeeioouunc" "ecszre";
    size_t j = 0; int sp = 1;
    for (const unsigned char *s = (const unsigned char *)in; *s && j < n - 4;) {
        if (*s >= 0x80) {
            int done = 0;
            for (size_t k = 0; k < sizeof from / sizeof from[0]; k++) {
                size_t l = strlen(from[k]);
                if (!strncmp((const char *)s, from[k], l)) { out[j++] = to[k]; s += l; sp = 0; done = 1; break; }
            }
            if (!done) {   /* keep other characters (Greek) as they are */
                int l = (*s & 0xE0) == 0xC0 ? 2 : (*s & 0xF0) == 0xE0 ? 3 : 1;
                for (int k = 0; k < l && *s; k++) out[j++] = (char)*s++;
                sp = 0;
            }
            continue;
        }
        if (isalnum(*s) || *s == '+' || *s == '-' || *s == '.') { out[j++] = (char)tolower(*s); sp = 0; }
        else if (!sp) { out[j++] = ' '; sp = 1; }
        s++;
    }
    while (j && out[j - 1] == ' ') j--;
    out[j] = 0;
}

static const char *GREEK_KEYS[][6] = {
    {"Alp","alpha","alfa","alf","alp","α"},{"Bet","beta","bet","β"},{"Gam","gamma","gam","γ"},{"Del","delta","del","δ"},
    {"Eps","epsilon","eps","ε"},{"Zet","zeta","zet","ζ"},{"Eta","eta","η"},{"The","theta","tet","the","θ"},
    {"Iot","iota","iot","ι"},{"Kap","kappa","kap","κ"},{"Lam","lambda","lam","λ"},{"Mu","mu","μ"},{"Nu","nu","ν"},
    {"Xi","xi","ξ"},{"Omi","omicron","omi","ο"},{"Pi","pi","π"},{"Rho","rho","ρ"},{"Sig","sigma","sig","σ"},
    {"Tau","tau","τ"},{"Ups","upsilon","ups","υ"},{"Phi","phi","fi","φ"},{"Chi","chi","ji","χ"},{"Psi","psi","ψ"},
    {"Ome","omega","ome","ω"},
};

/* 0 exact, 1 prefix, 2 word inside, -1 none */
static int score(const char *key, const char *q) {
    if (!strcmp(key, q)) return 0;
    size_t l = strlen(q);
    if (!strncmp(key, q, l)) return 1;
    char buf[160]; snprintf(buf, sizeof buf, " %s", q);
    if (strstr(key, buf)) return 2;
    return -1;
}
static void best(int *b, const char *key, const char *q) {
    int s = score(key, q);
    if (s >= 0 && (*b < 0 || s < *b)) *b = s;
}

const char *dso_type_name(const char *t) {
    if (!strcmp(t, "G")) return _("Galaxia");
    if (!strcmp(t, "OCl")) return _("Cúmulo abierto");
    if (!strcmp(t, "GCl")) return _("Cúmulo globular");
    if (!strcmp(t, "PN")) return _("Nebulosa planetaria");
    if (!strcmp(t, "Cl+N")) return _("Cúmulo con nebulosa");
    if (!strcmp(t, "HII")) return _("Región HII");
    if (!strcmp(t, "EmN")) return _("Nebulosa de emisión");
    if (!strcmp(t, "RfN")) return _("Nebulosa de reflexión");
    if (!strcmp(t, "SNR")) return _("Resto de supernova");
    if (!strcmp(t, "Neb")) return _("Nebulosa");
    return t;
}

void star_target(const Sky *s, const Star *st, Target *t) {
    memset(t, 0, sizeof *t);
    char g[16], code[48] = "";
    if (st->bayer[0] && bayer_greek(st->bayer, g, sizeof g)) snprintf(code, sizeof code, "%s %s", g, st->con);
    else if (st->flam[0]) snprintf(code, sizeof code, "%s %s", st->flam, st->con);
    (void)s;
    if (st->proper[0]) { snprintf(t->label, sizeof t->label, "%s", st->proper); snprintf(t->detail, sizeof t->detail, "%s%smag %.1f", code, code[0] ? " · " : "", st->mag); }
    else { snprintf(t->label, sizeof t->label, "%s", code[0] ? code : _("Estrella")); snprintf(t->detail, sizeof t->detail, "mag %.1f", st->mag); }
    snprintf(t->kind, sizeof t->kind, "star");
    t->ra = st->ra; t->dec = st->dec; t->mag = st->mag; t->fov = 20;
}

void dso_target(const Dso *o, Target *t) {
    memset(t, 0, sizeof *t);
    char main[48], cat[24];
    snprintf(cat, sizeof cat, "%s %s", o->cat, o->num);
    if (o->messier[0]) snprintf(main, sizeof main, "M%d", atoi(o->messier));
    else if (o->caldwell[0] && o->common[0]) snprintf(main, sizeof main, "%s", o->common);
    else snprintf(main, sizeof main, "%s", cat);
    snprintf(t->label, sizeof t->label, "%s", main);
    size_t l = 0;
    if (strcmp(cat, main)) l += (size_t)snprintf(t->detail + l, sizeof t->detail - l, "%s", cat);
    if (o->common[0] && strcmp(o->common, main)) l += (size_t)snprintf(t->detail + l, sizeof t->detail - l, "%s%s", l ? " · " : "", o->common);
    if (!isnan(o->mag)) snprintf(t->detail + l, sizeof t->detail - l, "%smag %.1f", l ? " · " : "", o->mag);
    snprintf(t->kind, sizeof t->kind, "dso");
    t->ra = o->ra; t->dec = o->dec; t->mag = isnan(o->mag) ? 15 : o->mag;
    t->fov = isnan(o->maj) ? 10 : fmax(2.0, fmin(30.0, o->maj / 60 * 6));
}

typedef struct { int score; double mag; Target t; } Hit;
static int cmp_hit(const void *a, const void *b) {
    const Hit *x = a, *y = b;
    if (x->score != y->score) return x->score - y->score;
    return x->mag < y->mag ? -1 : x->mag > y->mag;
}

int sky_search(const Sky *s, const char *query, Target *out, int max) {
    int n = 0;
    double ra, dec;
    if (parse_coords(query, &ra, &dec) && n < max) {
        Target *t = &out[n++]; memset(t, 0, sizeof *t);
        coord_text(ra, dec, t->label, sizeof t->label);
        snprintf(t->kind, sizeof t->kind, "coord");
        t->ra = ra; t->dec = dec; t->fov = 20;
    }
    char q[128]; norm(query, q, sizeof q);
    if (strlen(q) < 2) return n;
    int cap = 256, nh = 0; Hit *h = malloc(sizeof(Hit) * (size_t)cap);
#define ADD(sc, rank, magv, fill) do { if (nh == cap) { cap *= 2; h = realloc(h, sizeof(Hit) * (size_t)cap); } \
        h[nh].score = (sc) * 10 + (rank); h[nh].mag = (magv); fill; nh++; } while (0)
    char k[160];
    for (int i = 0; i < s->ncons; i++) {
        const ConLabel *c = &s->cons[i];
        int b = -1;
        norm(c->name, k, sizeof k); best(&b, k, q);
        norm(c->id, k, sizeof k); best(&b, k, q);
        const char *es = con_name_es(c->id);
        if (es) { norm(es, k, sizeof k); best(&b, k, q); }
        if (b < 0) continue;
        ADD(b, 0, -5, {
            Target *t = &h[nh].t; memset(t, 0, sizeof *t);
            snprintf(t->label, sizeof t->label, "%s", c->name);
            snprintf(t->detail, sizeof t->detail, "%s%s%s", es ? es : "", es ? " · " : "", c->id);
            snprintf(t->kind, sizeof t->kind, "con");
            if (!sky_constellation_frame(s, c->id, 1.0, &t->ra, &t->dec, &t->fov)) { t->ra = c->ra; t->dec = c->dec; t->fov = 40; }
            t->mag = -5;
        });
    }
    for (int i = 0; i < s->nstars; i++) {
        const Star *st = &s->stars[i];
        int b = -1;
        if (st->proper[0]) { norm(st->proper, k, sizeof k); best(&b, k, q); }
        char con[8]; norm(st->con, con, sizeof con);
        if (st->bayer[0] && con[0]) {
            char base[8]; const char *dash = strchr(st->bayer, '-');
            size_t l = dash ? (size_t)(dash - st->bayer) : strlen(st->bayer);
            if (l < sizeof base) {
                memcpy(base, st->bayer, l); base[l] = 0;
                const char *idx = dash ? dash + 1 : "";
                for (size_t g = 0; g < sizeof GREEK_KEYS / sizeof GREEK_KEYS[0]; g++) if (!strcmp(GREEK_KEYS[g][0], base))
                    for (int a = 1; a < 6 && GREEK_KEYS[g][a]; a++) {
                        snprintf(k, sizeof k, "%s%s %s", GREEK_KEYS[g][a], idx, con); best(&b, k, q);
                        if (*idx) { snprintf(k, sizeof k, "%s %s", GREEK_KEYS[g][a], con); best(&b, k, q); }
                    }
            }
        }
        if (st->flam[0] && con[0]) { snprintf(k, sizeof k, "%s %s", st->flam, con); best(&b, k, q); }
        if (b < 0) continue;
        ADD(b, 1, st->mag, star_target(s, st, &h[nh].t));
    }
    for (int i = 0; i < s->ndso; i++) {
        const Dso *o = &s->dso[i];
        int b = -1;
        char cat[16]; norm(o->cat, cat, sizeof cat);
        snprintf(k, sizeof k, "%s %s", cat, o->num); best(&b, k, q);
        snprintf(k, sizeof k, "%s%s", cat, o->num); best(&b, k, q);
        if (o->messier[0]) {
            int m = atoi(o->messier);
            snprintf(k, sizeof k, "m%d", m); best(&b, k, q);
            snprintf(k, sizeof k, "m %d", m); best(&b, k, q);
            snprintf(k, sizeof k, "messier %d", m); best(&b, k, q);
        }
        if (o->caldwell[0]) {
            int c = atoi(o->caldwell);
            snprintf(k, sizeof k, "c%d", c); best(&b, k, q);
            snprintf(k, sizeof k, "caldwell %d", c); best(&b, k, q);
        }
        if (o->common[0]) { norm(o->common, k, sizeof k); best(&b, k, q); }
        if (b < 0) continue;
        ADD(b, 2, isnan(o->mag) ? 15 : o->mag, dso_target(o, &h[nh].t));
    }
    for (int i = 0; i < s->nnamed; i++) {
        const NamedObject *o = &s->named[i];
        for (int j = 0; j < o->nnames; j++) {
            int b = -1; norm(o->names[j], k, sizeof k); best(&b, k, q);
            if (b < 0) continue;
            ADD(b, 2, -1, {
                Target *t = &h[nh].t; memset(t, 0, sizeof *t);
                snprintf(t->label, sizeof t->label, "%s", o->names[j]);
                snprintf(t->detail, sizeof t->detail, "%s", o->nnames > 1 ? o->names[j == 0 ? 1 : 0] : "");
                snprintf(t->kind, sizeof t->kind, "dso");
                t->ra = o->ra; t->dec = o->dec; t->fov = o->fov > 0 ? o->fov : 10; t->mag = 5;
            });
            break;
        }
    }
#undef ADD
    qsort(h, (size_t)nh, sizeof(Hit), cmp_hit);
    for (int i = 0; i < nh && n < max; i++) {
        int dup = 0;
        for (int j = 0; j < n; j++) if (fabs(out[j].ra - h[i].t.ra) < 0.01 && fabs(out[j].dec - h[i].t.dec) < 0.01 && !strcmp(out[j].kind, h[i].t.kind)) { dup = 1; break; }
        if (!dup) out[n++] = h[i].t;
    }
    free(h);
    return n;
}
