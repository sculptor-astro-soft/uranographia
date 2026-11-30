/* Renders one chart to PNG: render_png <data> <style> <palette> <ra> <dec> <fov> <out.png> [mirror] */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "../src/render.h"
int main(int argc, char **argv) {
    if (argc < 8) return 2;
    Sky sky; if (sky_load(&sky, argv[1])) { fprintf(stderr, "no data\n"); return 1; }
    char path[512]; snprintf(path, sizeof path, "%s/styles/%s.json", argv[1], argv[2]);
    Style st; if (style_load(&st, path)) { fprintf(stderr, "no style\n"); return 1; }
    const Palette *pal = style_palette(&st, argv[3]);
    Palette night; if (!strcmp(argv[3], "night")) { palette_night(style_field(&st), &night); pal = &night; }
    int W = 1200, H = 800; double mm = 96 / 25.4;
    double fov = atof(argv[6]);
    double scale = W / 2.0 / (2 * tan(fov * D2R / 4));
    Proj p; proj_init(&p, atof(argv[4]), atof(argv[5]), scale, W / 2.0, H / 2.0, 0, argc > 8, 0);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H);
    cairo_t *cr = cairo_create(s);
    ChartOpts o; chart_opts_default(&o); o.adaptive_size = 1; o.dso_per_cm2 = st.density / st.dso_ratio;
    double mmpd = scale * D2R / mm;
    double mlim = fmin(sky_reach(&sky), mag_for_density(st.density, mmpd, sky_local_density(&sky, p.ra0, p.dec0, fmax(5, fov))));
    DrawnList dl = {0};
    render_chart(cr, W, H, &p, &sky, &st, pal, &o, mm, mlim, &dl);
    printf("mlim %.2f drawn %d faint %ld\n", mlim, dl.n, dl.faint);
    cairo_surface_write_to_png(s, argv[7]);
    return 0;
}
