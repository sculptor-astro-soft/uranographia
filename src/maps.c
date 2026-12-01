#include "maps.h"
#include "json.h"
#include "proj.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

long long now_ms(void) {
    struct timeval tv; gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

double aspect_ratio(Aspect a) {
    switch (a) {
    case ASPECT_PORTRAIT: return 1.414;
    case ASPECT_LANDSCAPE: return 1 / 1.414;
    case ASPECT_SHEET: return SHEET_RATIO;
    default: return 1.0;
    }
}

double map_half_w(const MapRecipe *r) { return 2 * tan(r->fov * D2R / 4); }
double map_half_h(const MapRecipe *r) { return map_half_w(r) * (r->ratio > 0 ? r->ratio : aspect_ratio(r->aspect)); }
double map_fov_h(const MapRecipe *r) { return 4 * atan(map_half_h(r) / 2) / D2R; }
double map_outer_w(const MapRecipe *r) { return map_half_w(r) * (1 + 2 * r->overlap); }
double map_outer_h(const MapRecipe *r) { return map_half_h(r) + map_half_w(r) * 2 * r->overlap; }

static int inside(const MapRecipe *r, double ra, double dec, double hw, double hh) {
    Proj p; proj_init(&p, r->ra, r->dec, 1.0, 0, 0, 0, 0, 0);
    double x, y;
    double c = proj_xy(&p, ra, dec, &x, &y);
    return c > 0 && fabs(x) <= hw && fabs(y) <= hh;
}
int map_contains(const MapRecipe *r, double ra, double dec) { return inside(r, ra, dec, map_half_w(r), map_half_h(r)); }
int map_contains_sheet(const MapRecipe *r, double ra, double dec) { return inside(r, ra, dec, map_outer_w(r), map_outer_h(r)); }

void map_outline(const MapRecipe *r, int n, double *out) {
    Proj p; proj_init(&p, r->ra, r->dec, 1.0, 0, 0, 0, 0, 0);
    double hw = map_half_w(r), hh = map_half_h(r);
    double c[4][2] = { { -hw, -hh }, { hw, -hh }, { hw, hh }, { -hw, hh } };
    int k = 0;
    for (int i = 0; i < 4; i++) for (int j = 0; j < n; j++) {
        double t = (double)j / n;
        double x = c[i][0] + (c[(i + 1) % 4][0] - c[i][0]) * t, y = c[i][1] + (c[(i + 1) % 4][1] - c[i][1]) * t;
        proj_inv(&p, x, y, &out[2 * k], &out[2 * k + 1]);
        k++;
    }
}

/* ---------- annotations ---------- */

void notes_add(NoteList *l, const Note *n) {
    if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 8; l->items = realloc(l->items, sizeof(Note) * (size_t)l->cap); }
    l->items[l->n++] = *n;
}

void notes_remove(NoteList *l, int i) {
    if (i < 0 || i >= l->n) return;
    free(l->items[i].pts);
    memmove(&l->items[i], &l->items[i + 1], sizeof(Note) * (size_t)(l->n - i - 1));
    l->n--;
}

static const char *NOTE_NAMES[] = { "text", "mark", "circle", "line", "rect", "segment" };

static NoteList *notes_from_json(const JVal *a) {
    if (!json_len(a)) return NULL;
    NoteList *l = calloc(1, sizeof(NoteList));
    for (int i = 0; i < json_len(a); i++) {
        const JVal *o = json_at(a, i);
        Note n; memset(&n, 0, sizeof n);
        const char *t = json_str(json_get(o, "type"), "text");
        int known = 0;
        for (int k = 0; k < NOTE_NTYPES; k++) if (!strcmp(t, NOTE_NAMES[k])) { n.type = (NoteType)k; known = 1; }
        if (!known) continue;   /* written by a newer version */
        n.ra = json_num(json_get(o, "ra"), 0); n.dec = json_num(json_get(o, "dec"), 0);
        n.radius = json_num(json_get(o, "radius"), 0);
        n.w = json_num(json_get(o, "w"), 0); n.h = json_num(json_get(o, "h"), 0); n.pa = json_num(json_get(o, "pa"), 0);
        snprintf(n.text, sizeof n.text, "%s", json_str(json_get(o, "text"), ""));
        const JVal *p = json_get(o, "points");
        n.npts = json_len(p) / 2;
        if (n.npts) {
            n.pts = malloc(sizeof(double) * 2 * (size_t)n.npts);
            for (int k = 0; k < 2 * n.npts; k++) n.pts[k] = json_num(json_at(p, k), 0);
        }
        if ((n.type == NOTE_LINE || n.type == NOTE_SEGMENT) && n.npts < 2) { free(n.pts); continue; }
        if (n.type == NOTE_RECT && (n.w <= 0 || n.h <= 0)) continue;
        notes_add(l, &n);
    }
    return l;
}

/* ---------- JSON ---------- */

static void cpy(char *d, const char *s, size_t n) { snprintf(d, n, "%s", s ? s : ""); }

static void from_json(MapRecipe *r, const JVal *o) {
    memset(r, 0, sizeof *r);
    r->id = (long long)json_num(json_get(o, "id"), 0);
    r->created = (long long)json_num(json_get(o, "created"), (double)r->id);
    cpy(r->name, json_str(json_get(o, "name"), "Mapa"), sizeof r->name);
    cpy(r->kind, json_str(json_get(o, "kind"), ""), sizeof r->kind);
    r->ra = json_num(json_get(o, "ra"), 0); r->dec = json_num(json_get(o, "dec"), 0);
    r->fov = json_num(json_get(o, "fov"), 20); r->mlim = json_num(json_get(o, "mlim"), 8);
    const char *a = json_str(json_get(o, "aspect"), "PORTRAIT");
    r->aspect = !strcmp(a, "LANDSCAPE") ? ASPECT_LANDSCAPE : !strcmp(a, "SQUARE") ? ASPECT_SQUARE : !strcmp(a, "SHEET") ? ASPECT_SHEET : ASPECT_PORTRAIT;
    cpy(r->style, json_str(json_get(o, "style"), "sa2k"), sizeof r->style);
    r->field = json_bool(json_get(o, "field"), 0);
    r->figures = json_bool(json_get(o, "figures"), 0);
    r->milky_way = json_bool(json_get(o, "milkyWay"), 1);
    r->boundaries = json_bool(json_get(o, "boundaries"), 1);
    r->ecliptic = json_bool(json_get(o, "ecliptic"), 0);
    r->gal_eq = json_bool(json_get(o, "galEq"), 0);
    r->grid = json_bool(json_get(o, "grid"), 1);
    cpy(r->con, json_str(json_get(o, "con"), ""), sizeof r->con);
    r->mirror = json_bool(json_get(o, "mirror"), 0);
    r->size_factor = json_num(json_get(o, "sizeFactor"), 1);
    r->overlap = fmin(fmax(json_num(json_get(o, "overlap"), 0), 0), 0.3);
    r->parent_id = (long long)json_num(json_get(o, "parentId"), 0);
    r->grid_dec = json_num(json_get(o, "gridDec"), 0);
    r->edge_labels = json_bool(json_get(o, "edgeLabels"), 1);
    cpy(r->observer, json_str(json_get(o, "observer"), ""), sizeof r->observer);
    r->density = json_num(json_get(o, "density"), 1);
    r->bright_soft = json_num(json_get(o, "brightSoft"), 0.25);
    r->rot = json_num(json_get(o, "rot"), 0);
    r->locked = json_bool(json_get(o, "locked"), 0);
    r->notes = notes_from_json(json_get(o, "notes"));
    const JVal *im = json_get(o, "images");
    if (json_len(im)) {
        r->images = calloc(1, sizeof(ImageList));
        for (int i = 0; i < json_len(im); i++) {
            const JVal *e = json_at(im, i);
            SkyImage s; memset(&s, 0, sizeof s);
            cpy(s.file, json_str(json_get(e, "file"), ""), sizeof s.file);
            cpy(s.survey, json_str(json_get(e, "survey"), ""), sizeof s.survey);
            s.ra = json_num(json_get(e, "ra"), 0); s.dec = json_num(json_get(e, "dec"), 0); s.fov = json_num(json_get(e, "fov"), 0);
            s.w = (int)json_num(json_get(e, "w"), 0); s.h = (int)json_num(json_get(e, "h"), 0);
            if (!s.file[0] || s.fov <= 0 || s.w <= 0 || s.h <= 0) continue;
            if (r->images->n == r->images->cap) {
                r->images->cap = r->images->cap ? 2 * r->images->cap : 8;
                r->images->items = realloc(r->images->items, sizeof(SkyImage) * (size_t)r->images->cap);
            }
            r->images->items[r->images->n++] = s;
        }
    }
    cpy(r->palette, json_str(json_get(o, "palette"), ""), sizeof r->palette);
}

static void jstr(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') fprintf(f, "\\%c", c);
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static void to_json(FILE *f, const MapRecipe *r, const char *ind) {
    static const char *AS[] = { "PORTRAIT", "LANDSCAPE", "SQUARE", "SHEET" };
    fprintf(f, "%s{\"id\": %lld, \"created\": %lld, \"name\": ", ind, r->id, r->created); jstr(f, r->name);
    fprintf(f, ", \"kind\": "); jstr(f, r->kind);
    fprintf(f, ", \"ra\": %.6f, \"dec\": %.6f, \"fov\": %.4f, \"mlim\": %.2f, \"aspect\": \"%s\", \"style\": ",
            r->ra, r->dec, r->fov, r->mlim, AS[r->aspect]);
    jstr(f, r->style);
    fprintf(f, ", \"field\": %s, \"figures\": %s, \"milkyWay\": %s, \"boundaries\": %s, \"ecliptic\": %s, \"galEq\": %s, \"grid\": %s, \"con\": ",
            r->field ? "true" : "false", r->figures ? "true" : "false", r->milky_way ? "true" : "false",
            r->boundaries ? "true" : "false", r->ecliptic ? "true" : "false", r->gal_eq ? "true" : "false", r->grid ? "true" : "false");
    jstr(f, r->con);
    fprintf(f, ", \"mirror\": %s, \"sizeFactor\": %.3f, \"overlap\": %.3f, \"parentId\": %lld, \"gridDec\": %.4f, \"edgeLabels\": %s, \"observer\": ",
            r->mirror ? "true" : "false", r->size_factor, r->overlap, r->parent_id, r->grid_dec, r->edge_labels ? "true" : "false");
    jstr(f, r->observer);
    fprintf(f, ", \"density\": %.3f, \"brightSoft\": %.2f, \"rot\": %.2f, \"locked\": %s", r->density, r->bright_soft,
            r->rot, r->locked ? "true" : "false");
    if (r->palette[0]) { fprintf(f, ", \"palette\": "); jstr(f, r->palette); }
    int nimg = 0;
    if (r->images) for (int i = 0; i < r->images->n; i++) if (!r->images->items[i].pending) nimg++;
    if (nimg) {
        fprintf(f, ", \"images\": [");
        int k = 0;
        for (int i = 0; i < r->images->n; i++) {
            const SkyImage *s = &r->images->items[i];
            if (s->pending) continue;
            fprintf(f, "%s{\"file\": ", k++ ? ", " : ""); jstr(f, s->file);
            fprintf(f, ", \"survey\": "); jstr(f, s->survey);
            fprintf(f, ", \"ra\": %.6f, \"dec\": %.6f, \"fov\": %.6f, \"w\": %d, \"h\": %d}", s->ra, s->dec, s->fov, s->w, s->h);
        }
        fprintf(f, "]");
    }
    if (r->notes && r->notes->n) {
        fprintf(f, ", \"notes\": [");
        for (int i = 0; i < r->notes->n; i++) {
            const Note *n = &r->notes->items[i];
            fprintf(f, "%s{\"type\": \"%s\"", i ? ", " : "", NOTE_NAMES[n->type]);
            if (n->type == NOTE_LINE || n->type == NOTE_SEGMENT) {
                fprintf(f, ", \"points\": [");
                for (int k = 0; k < 2 * n->npts; k++) fprintf(f, "%s%.5f", k ? ", " : "", n->pts[k]);
                fprintf(f, "]");
            } else fprintf(f, ", \"ra\": %.5f, \"dec\": %.5f", n->ra, n->dec);
            if (n->type == NOTE_CIRCLE) fprintf(f, ", \"radius\": %.2f", n->radius);
            if (n->type == NOTE_RECT) fprintf(f, ", \"w\": %.3f, \"h\": %.3f, \"pa\": %.2f", n->w, n->h, n->pa);
            if (n->text[0]) { fprintf(f, ", \"text\": "); jstr(f, n->text); }
            fprintf(f, "}");
        }
        fprintf(f, "]");
    }
    fprintf(f, "}");
}

static void add(MapList *l, const MapRecipe *r) {
    if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 32; l->items = realloc(l->items, sizeof(MapRecipe) * (size_t)l->cap); }
    l->items[l->n++] = *r;
}

int maps_load(MapList *l, const char *path) {
    l->n = 0;
    JVal *a = json_load(path);
    if (!a) return 0;
    for (int i = 0; i < json_len(a); i++) { MapRecipe r; from_json(&r, json_at(a, i)); if (r.id) add(l, &r); }
    json_free(a);
    return l->n;
}

int maps_save(const MapList *l, const char *path) {
    char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    fprintf(f, "[\n");
    for (int i = 0; i < l->n; i++) { to_json(f, &l->items[i], " "); fprintf(f, i + 1 < l->n ? ",\n" : "\n"); }
    fprintf(f, "]\n");
    if (fclose(f)) return -1;
    return rename(tmp, path);
}

MapRecipe *maps_get(MapList *l, long long id) {
    for (int i = 0; i < l->n; i++) if (l->items[i].id == id) return &l->items[i];
    return NULL;
}

void maps_put(MapList *l, const MapRecipe *r) {
    MapRecipe *o = maps_get(l, r->id);
    if (o) *o = *r; else add(l, r);
}

void maps_delete(MapList *l, long long id) {
    int k = 0;
    for (int i = 0; i < l->n; i++) if (l->items[i].id != id && l->items[i].parent_id != id) l->items[k++] = l->items[i];
    l->n = k;
}

int maps_count_subs(const MapList *l, long long id) {
    int n = 0;
    for (int i = 0; i < l->n; i++) if (l->items[i].parent_id == id) n++;
    return n;
}

int maps_export(const MapList *l, long long id, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "{\n \"format\": \"uranographia-maps\",\n \"version\": 1,\n \"maps\": [\n");
    int first = 1;
    for (int i = 0; i < l->n; i++) {
        const MapRecipe *r = &l->items[i];
        if (r->id != id && r->parent_id != id) continue;
        if (!first) fprintf(f, ",\n");
        to_json(f, r, "  "); first = 0;
    }
    fprintf(f, "\n ]\n}\n");
    return fclose(f);
}

int maps_import(MapList *l, const char *path, long long *first_id) {
    JVal *o = json_load(path);
    if (!o) return -1;
    const char *fmt = json_str(json_get(o, "format"), "");
    if (strcmp(fmt, "uranographia-maps") && strcmp(fmt, "uranographer-maps")) { json_free(o); return -1; }
    JVal *a = json_get(o, "maps");
    int n = json_len(a), added = 0;
    long long now = now_ms();
    long long *from = calloc((size_t)(n ? n : 1), sizeof(long long)), *to = calloc((size_t)(n ? n : 1), sizeof(long long));
    MapRecipe *in = calloc((size_t)(n ? n : 1), sizeof(MapRecipe));
    for (int i = 0; i < n; i++) {
        from_json(&in[i], json_at(a, i));
        MapRecipe *here = maps_get(l, in[i].id);
        from[i] = in[i].id;
        if (here && here->created == in[i].created) { to[i] = in[i].id; in[i].id = 0; continue; }   /* already here */
        to[i] = here ? now + i : in[i].id;
    }
    for (int i = 0; i < n; i++) {
        if (!in[i].id) continue;
        in[i].id = to[i];
        if (in[i].parent_id) {
            long long p = 0;
            for (int k = 0; k < n; k++) if (from[k] == in[i].parent_id) p = to[k];
            if (!p && maps_get(l, in[i].parent_id)) p = in[i].parent_id;
            in[i].parent_id = p;
        }
        add(l, &in[i]);
        if (first_id && !added) *first_id = in[i].id;
        added++;
    }
    if (first_id && !added && n) *first_id = to[0];
    free(from); free(to); free(in);
    json_free(o);
    return added;
}

/* ---------- objects on the sheet ---------- */

static int cmp_obj(const void *a, const void *b) {
    double x = ((const MapObject *)a)->mag, y = ((const MapObject *)b)->mag;
    return x < y ? -1 : x > y;
}

int map_objects(const MapRecipe *r, const Sky *s, MapObject **out) {
    int cap = 256, n = 0;
    MapObject *o = malloc(sizeof(MapObject) * (size_t)cap);
    double reach = hypot(r->fov, map_fov_h(r)) / 2 * (1 + 2 * r->overlap) + 0.5;
#define PUSH(k, i, m) do { if (n == cap) { cap *= 2; o = realloc(o, sizeof(MapObject) * (size_t)cap); } o[n].kind = (k); o[n].index = (i); o[n].mag = (m); n++; } while (0)
    for (int i = 0; i < s->nstars; i++) {
        const Star *st = &s->stars[i];
        if (st->mag > r->mlim) break;
        if (!st->proper[0] && !st->bayer[0] && !st->flam[0]) continue;
        if (ang_sep(st->ra, st->dec, r->ra, r->dec) > reach) continue;
        if (map_contains_sheet(r, st->ra, st->dec)) PUSH(0, i, st->mag);
    }
    double dso_lim = fmin(r->mlim + 4.5, 12.0);
    for (int i = 0; i < s->ndso; i++) {
        const Dso *d = &s->dso[i];
        int famous = d->messier[0] || d->caldwell[0];
        if (!isnan(d->mag) && d->mag > dso_lim && !famous) continue;
        if (ang_sep(d->ra, d->dec, r->ra, r->dec) > reach) continue;
        if (map_contains_sheet(r, d->ra, d->dec)) PUSH(1, i, isnan(d->mag) ? 99 : d->mag);
    }
    for (int i = 0; i < s->nvars; i++) {
        const Variable *v = &s->vars[i];
        if (v->vmax > r->mlim) continue;
        if (ang_sep(v->ra, v->dec, r->ra, r->dec) > reach) continue;
        if (map_contains_sheet(r, v->ra, v->dec)) PUSH(2, i, v->vmax);
    }
#undef PUSH
    qsort(o, (size_t)n, sizeof(MapObject), cmp_obj);
    *out = o;
    return n;
}
