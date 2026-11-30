/*
 * The presentation window shown while the sky loads: the logo, what the program is, Sculptor Astro Soft, and how far
 * the loading has gone. Dark, so it does not dazzle at the telescope.
 */
#include "splash.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static GtkWidget *win, *area;
static GdkPixbuf *logo;
static double frac;
static char msg[128];
static char ver[32];
static gint64 shown_at;

static void gold(cairo_t *cr) { cairo_set_source_rgb(cr, 0.85, 0.69, 0.33); }

static void text(cairo_t *cr, const char *font, const char *s, double x, double y, double w) {
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(ly, fd);
    if (w > 0) { pango_layout_set_width(ly, (int)(w * PANGO_SCALE)); pango_layout_set_wrap(ly, PANGO_WRAP_WORD); }
    pango_layout_set_markup(ly, s, -1);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, ly);
    pango_font_description_free(fd);
    g_object_unref(ly);
}

static gboolean expose(GtkWidget *w, GdkEventExpose *ev, gpointer d) {
    (void)ev; (void)d;
    GtkAllocation al; gtk_widget_get_allocation(w, &al);
    double W = al.width, H = al.height;
    cairo_t *cr = gdk_cairo_create(gtk_widget_get_window(w));
    /* night sky */
    cairo_pattern_t *g = cairo_pattern_create_linear(0, 0, 0, H);
    cairo_pattern_add_color_stop_rgb(g, 0, 0.05, 0.07, 0.12);
    cairo_pattern_add_color_stop_rgb(g, 1, 0.02, 0.03, 0.05);
    cairo_set_source(cr, g); cairo_paint(cr); cairo_pattern_destroy(g);
    unsigned long long seed = 11;
    for (int i = 0; i < 220; i++) {
        double r[3];
        for (int k = 0; k < 3; k++) { seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; r[k] = (double)((seed >> 11) & 0xFFFFF) / 0xFFFFF; }
        double m = r[2] * r[2], sx = r[0] * W, sy = r[1] * (H - 40);
        if ((sx > 18 && sx < 206 && sy > 26 && sy < 210) || (sx > 214 && sy > 28 && sy < 238)) continue;   /* logo and text */
        cairo_set_source_rgba(cr, 1, 1, 1, 0.15 + 0.45 * (1 - m));
        cairo_arc(cr, sx, sy, 0.4 + 1.1 * (1 - m) * (1 - m), 0, 2 * M_PI);
        cairo_fill(cr);
    }
    /* thin gold frame */
    gold(cr); cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 0.5, 0.5, W - 1, H - 1); cairo_stroke(cr);
    /* logo */
    if (logo) {
        gdk_cairo_set_source_pixbuf(cr, logo, 28, 34);
        cairo_paint(cr);
    }
    double x = 222, tw = W - x - 26;
    cairo_set_source_rgb(cr, 0.95, 0.95, 0.95);
    text(cr, "Serif Bold 27", "Uranographia", x, 36, 0);
    gold(cr);
    text(cr, "Sans 11", "Desktop · <i>Epoch Atlas</i>", x, 80, 0);
    cairo_set_source_rgb(cr, 0.78, 0.80, 0.84);
    text(cr, "Sans 9.5", "Mapas estelares en la tradición de los grandes atlas impresos, para preparar la observación y "
                         "llevarlos al telescopio: estilos Desk, Field y Color, submapas, anotaciones y láminas en PDF.",
         x, 112, tw);
    gold(cr);
    text(cr, "Sans Bold 10.5", "Sculptor Astro Soft", x, 200, 0);
    cairo_set_source_rgb(cr, 0.55, 0.58, 0.64);
    char v[96]; snprintf(v, sizeof v, "versión %s · software libre, GPL v3", ver);
    text(cr, "Sans 8.5", v, x, 220, 0);
    /* loading */
    cairo_set_source_rgb(cr, 0.55, 0.58, 0.64);
    text(cr, "Sans 8", msg, 28, H - 34, 0);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.12);
    cairo_rectangle(cr, 28, H - 14, W - 56, 3); cairo_fill(cr);
    gold(cr);
    cairo_rectangle(cr, 28, H - 14, (W - 56) * fmin(fmax(frac, 0), 1), 3); cairo_fill(cr);
    cairo_destroy(cr);
    return TRUE;
}

static void pump(void) {
    while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
}

void splash_show(const char *datadir, const char *version) {
    snprintf(ver, sizeof ver, "%s", version);
    char *p = g_build_filename(datadir, "icons", "uranographia-168.png", NULL);
    logo = gdk_pixbuf_new_from_file(p, NULL);
    g_free(p);
    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Uranographia");
    gtk_window_set_type_hint(GTK_WINDOW(win), GDK_WINDOW_TYPE_HINT_SPLASHSCREEN);
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 540, 290);
    area = gtk_drawing_area_new();
    g_signal_connect(area, "expose-event", G_CALLBACK(expose), NULL);
    gtk_container_add(GTK_CONTAINER(win), area);
    snprintf(msg, sizeof msg, "Iniciando…");
    gtk_widget_show_all(win);
    shown_at = g_get_monotonic_time();
    /* let the window manager map it and the first frame be drawn */
    for (int i = 0; i < 20; i++) { pump(); g_usleep(5000); }
}

void splash_step(double f, const char *m) {
    if (!win) return;
    frac = f;
    snprintf(msg, sizeof msg, "%s", m);
    gtk_widget_queue_draw(area);
    pump();
}

void splash_close(void) {
    if (!win) return;
    splash_step(1.0, "Listo.");
    /* stays long enough to be read, even when the loading is quick */
    while ((g_get_monotonic_time() - shown_at) < 1600000) { pump(); g_usleep(20000); }
    gtk_widget_destroy(win);
    win = NULL;
    if (logo) g_object_unref(logo);
    logo = NULL;
    pump();
}
