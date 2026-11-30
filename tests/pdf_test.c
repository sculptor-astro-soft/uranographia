/* pdf_test <data> <style> <version> <ra> <dec> <fov> <aspect 0/1/2> <page a4|a4v> <out.pdf> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../src/pdf.h"
int main(int argc, char **argv) {
    if (argc < 10) return 2;
    Sky sky; if (sky_load(&sky, argv[1])) return 1;
    char p[512]; snprintf(p, sizeof p, "%s/styles/%s.json", argv[1], argv[2]);
    Style st; if (style_load(&st, p)) return 1;
    MapRecipe r; memset(&r, 0, sizeof r);
    r.id = 1; snprintf(r.name, sizeof r.name, "Prueba"); snprintf(r.style, sizeof r.style, "%s", argv[2]);
    r.ra = atof(argv[4]); r.dec = atof(argv[5]); r.fov = atof(argv[6]); r.aspect = atoi(argv[7]);
    r.mlim = mag_limit_for(r.fov, 11); r.milky_way = 1; r.boundaries = 1; r.grid = 1; r.edge_labels = 1; r.overlap = 0.05;
    r.density = 1; r.size_factor = 1; r.figures = st.figures; r.ecliptic = st.ecliptic; r.gal_eq = st.gal_eq;
    snprintf(r.observer, sizeof r.observer, "Santiago");
    MapRecipe sub = r; sub.id = 2; sub.parent_id = 1; sub.fov = r.fov / 3; snprintf(sub.name, sizeof sub.name, "Prueba 1");
    PdfJob j; memset(&j, 0, sizeof j);
    j.map = &r; j.sky = &sky; j.style = &st; j.version = atoi(argv[3]); j.references = 1; j.subs = &sub; j.nsubs = 1;
    const PageSize *ps = &PAGE_SIZES[0];
    for (int i = 0; i < NPAGE_SIZES; i++) if (!strcmp(PAGE_SIZES[i].id, argv[8])) ps = &PAGE_SIZES[i];
    j.page_w = ps->w; j.page_h = ps->h;
    char err[256];
    if (pdf_write(argv[9], &j, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
    printf("mlim %.1f\n", r.mlim);
    return 0;
}
