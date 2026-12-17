#include "newmap.h"
#include "render.h"
#include "search.h"
#include "sheet.h"
#include "i18n.h"
#include "maps.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define FOV_MIN 0.5
#define FOV_MAX 120.0
/* Width of the chart on the A4 plate (landscape page, references beside), mm. */
#define PLATE_MM 214.0

double linked_mag(const Sky *sky, const Style *st, double fov, double ra, double dec, double density, double reach) {
    double local = sky_local_density(sky, ra, dec, fmax(5.0, fmin(fov, 60)));
    double print_scale = PLATE_MM / fmax(fov, 0.05);   /* mm/° of the map printed on the plate */
    double m = mag_for_density(st->density * density, print_scale, local);
    if (m < 3) m = 3;
    if (m > reach) m = reach;
    return round(m * 10) / 10;
}

typedef struct {
    const NewMapEnv *env;
    GtkWidget *dlg, *search, *results_view, *target_lab, *name, *fov, *mag, *mag_auto, *density, *style, *version,
              *aspect[4], *figures, *bright, *milky, *bounds, *grid, *edge, *ecl, *gal, *overlap, *mirror, *observer, *size_lab;
    GtkListStore *results;
    Target hits[32]; int nhits;
    int has_target; Target target;
    int updating;
    int name_touched;
    const MapRecipe *parent;   /* a submap: its centre inside this chart, its field no wider */
} Dlg;

/* Radio buttons in the order shown: plate, portrait, landscape, square. */
static const Aspect ASPECT_ORDER[4] = { ASPECT_SHEET, ASPECT_PORTRAIT, ASPECT_LANDSCAPE, ASPECT_SQUARE };
static int cur_aspect(Dlg *d) {
    for (int i = 0; i < 4; i++) if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->aspect[i]))) return ASPECT_ORDER[i];
    return ASPECT_SHEET;
}
static int aspect_button(Aspect a) {
    for (int i = 0; i < 4; i++) if (ASPECT_ORDER[i] == a) return i;
    return 0;
}
static const Style *cur_style(Dlg *d) {
    int i = gtk_combo_box_get_active(GTK_COMBO_BOX(d->style));
    return &d->env->styles[i < 0 ? 0 : i];
}

static void update_size(Dlg *d) {
    MapRecipe r; memset(&r, 0, sizeof r);
    r.fov = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->fov)); r.aspect = (Aspect)cur_aspect(d);
    char s[128]; snprintf(s, sizeof s, _("%.1f° × %.1f°   (en la lámina A4: %.1f mm/°)"), r.fov, map_fov_h(&r), PLATE_MM / r.fov);
    gtk_label_set_text(GTK_LABEL(d->size_lab), s);
}

static void relink(Dlg *d) {
    if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->mag_auto)) || !d->has_target) return;
    d->updating = 1;
    double m = linked_mag(d->env->sky, cur_style(d), gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->fov)), d->target.ra,
                          d->target.dec, gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->density)), d->env->reach);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->mag), m);
    d->updating = 0;
}

static double fov_for(Dlg *d, const Target *t) {
    if (!strcmp(t->kind, "con")) {
        const char *sp = strrchr(t->detail, ' ');
        const char *id = sp ? sp + 1 : t->detail;
        double ra, dec, fov;
        if (sky_constellation_frame(d->env->sky, id, aspect_ratio((Aspect)cur_aspect(d)), &ra, &dec, &fov)) return fov;
    }
    return fmin(fmax(t->fov, 2.0), 30.0);
}

static void pick(Dlg *d, const Target *t) {
    char s[512], c[96];
    if (d->parent && !map_contains_sheet(d->parent, t->ra, t->dec)) {   /* a submap lies inside its chart */
        char *a = g_markup_escape_text(t->label, -1), *b = g_markup_escape_text(d->parent->name, -1);
        snprintf(s, sizeof s, _("<b>%s</b> queda fuera de «%s»: un submapa tiene que estar dentro de su mapa."), a, b);
        if (d->has_target) {
            char *p = g_markup_escape_text(d->target.label, -1);
            size_t n = strlen(s);
            snprintf(s + n, sizeof s - n, _(" El centro sigue en <b>%s</b>."), p);
            g_free(p);
        }
        g_free(a); g_free(b);
        gtk_label_set_markup(GTK_LABEL(d->target_lab), s);
        return;
    }
    d->target = *t; d->has_target = 1;
    coord_text(t->ra, t->dec, c, sizeof c);
    const char *con = sky_constellation_at(d->env->sky, t->ra, t->dec);
    snprintf(s, sizeof s, "<b>%s</b>  ·  %s%s%s", t->label, c, con[0] ? "  ·  " : "", con[0] ? sky_con_name(d->env->sky, con) : "");
    gtk_label_set_markup(GTK_LABEL(d->target_lab), s);
    if (!d->name_touched) { d->updating = 1; gtk_entry_set_text(GTK_ENTRY(d->name), t->label); d->updating = 0; }
    d->updating = 1;
    if (strcmp(t->kind, "coord")) gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->fov), fov_for(d, t));
    d->updating = 0;
    update_size(d);
    relink(d);
    gtk_dialog_set_response_sensitive(GTK_DIALOG(d->dlg), GTK_RESPONSE_OK, TRUE);
}

static void on_search(GtkWidget *w, Dlg *d) {
    (void)w;
    d->nhits = sky_search(d->env->sky, gtk_entry_get_text(GTK_ENTRY(d->search)), d->hits, 32);
    gtk_list_store_clear(d->results);
    for (int i = 0; i < d->nhits; i++) {
        GtkTreeIter it; gtk_list_store_append(d->results, &it);
        gtk_list_store_set(d->results, &it, 0, d->hits[i].label, 1, d->hits[i].detail, 2, i, -1);
    }
    if (d->nhits) {
        GtkTreePath *p = gtk_tree_path_new_first();
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(d->results_view)), p);
        gtk_tree_path_free(p);
        pick(d, &d->hits[0]);
    }
}

static void on_result(GtkTreeSelection *sel, Dlg *d) {
    GtkTreeModel *m; GtkTreeIter it; int i;
    if (d->updating || !gtk_tree_selection_get_selected(sel, &m, &it)) return;
    gtk_tree_model_get(m, &it, 2, &i, -1);
    if (i >= 0 && i < d->nhits) pick(d, &d->hits[i]);
}

static void on_fov(GtkSpinButton *s, Dlg *d) { (void)s; if (d->updating) return; update_size(d); relink(d); }
static void on_relink(GtkWidget *w, Dlg *d) { (void)w; if (d->updating) return; relink(d); }
static void on_mag(GtkSpinButton *s, Dlg *d) {
    (void)s;
    if (!d->updating) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->mag_auto), FALSE);
}
static void on_aspect(GtkToggleButton *b, Dlg *d) {
    if (!gtk_toggle_button_get_active(b) || d->updating) return;
    if (d->has_target && !strcmp(d->target.kind, "con")) {
        d->updating = 1; gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->fov), fov_for(d, &d->target)); d->updating = 0;
    }
    update_size(d); relink(d);
}
static void on_name(GtkEditable *e, Dlg *d) { (void)e; if (!d->updating) d->name_touched = 1; }

/* The layers start from the style's own conventions. */
static void style_layers(Dlg *d) {
    const Style *st = cur_style(d);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->figures), st->figures);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->milky), strcmp(st->milkyway, "none") != 0);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->ecl), st->ecliptic);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->gal), st->gal_eq);
}
static void on_style(GtkComboBox *c, Dlg *d) { (void)c; if (d->updating) return; style_layers(d); relink(d); }

static GtkWidget *label(const char *s) {
    GtkWidget *l = gtk_label_new(s);
    gtk_misc_set_alignment(GTK_MISC(l), 1, 0.5);
    return l;
}
static GtkWidget *check(const char *s, int on) {
    GtkWidget *c = gtk_check_button_new_with_mnemonic(s);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c), on);
    return c;
}

int newmap_dialog(GtkWindow *win, const NewMapEnv *env, int mode, MapRecipe *r, const MapRecipe *parent,
                  int nsubs, double ra, double dec, const char *query) {
    Dlg D; memset(&D, 0, sizeof D); Dlg *d = &D;
    d->env = env;
    d->parent = parent;
    const char *title = mode == 0 ? _("Nuevo mapa") : (mode == 1 ? _("Propiedades del mapa") : _("Nuevo submapa"));
    d->dlg = gtk_dialog_new_with_buttons(title, win, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        _("Cancelar"), GTK_RESPONSE_CANCEL, mode == 1 ? "A_plicar" : _("_Crear"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(d->dlg), GTK_RESPONSE_OK);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(d->dlg));
    GtkWidget *t = gtk_table_new(16, 4, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(t), 10);
    gtk_table_set_row_spacings(GTK_TABLE(t), 4);
    gtk_table_set_col_spacings(GTK_TABLE(t), 8);
    gtk_box_pack_start(GTK_BOX(box), t, TRUE, TRUE, 0);
    int row = 0;
#define ROW(text, w) do { gtk_table_attach(GTK_TABLE(t), label(text), 0, 1, row, row + 1, GTK_FILL, GTK_FILL, 0, 0); \
        gtk_table_attach(GTK_TABLE(t), w, 1, 4, row, row + 1, GTK_FILL | GTK_EXPAND, GTK_FILL, 0, 0); row++; } while (0)

    /* what to chart */
    GtkWidget *sb = gtk_hbox_new(FALSE, 4);
    d->search = gtk_entry_new();
    gtk_widget_set_tooltip_text(d->search, _("Constelación, estrella, objeto o coordenadas: Cruz del Sur, alfa Cen, M42, NGC 3372, 12h53m -60°20′"));
    GtkWidget *go = gtk_button_new_with_mnemonic(_("_Buscar"));
    gtk_button_set_image(GTK_BUTTON(go), gtk_image_new_from_stock(GTK_STOCK_FIND, GTK_ICON_SIZE_BUTTON));
    gtk_box_pack_start(GTK_BOX(sb), d->search, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(sb), go, FALSE, FALSE, 0);
    g_signal_connect(d->search, "activate", G_CALLBACK(on_search), d);
    g_signal_connect(go, "clicked", G_CALLBACK(on_search), d);
    ROW(_("Centrar en:"), sb);
    d->results = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
    d->results_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(d->results));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(d->results_view), FALSE);
    gtk_tree_view_set_rules_hint(GTK_TREE_VIEW(d->results_view), TRUE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(d->results_view),
        gtk_tree_view_column_new_with_attributes("", gtk_cell_renderer_text_new(), "text", 0, NULL));
    GtkCellRenderer *dr = gtk_cell_renderer_text_new();
    g_object_set(dr, "foreground", "#666666", NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(d->results_view), gtk_tree_view_column_new_with_attributes("", dr, "text", 1, NULL));
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(d->results_view)), "changed", G_CALLBACK(on_result), d);
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sw), d->results_view);
    gtk_widget_set_size_request(sw, 440, 96);
    ROW("", sw);
    d->target_lab = gtk_label_new("—");
    gtk_misc_set_alignment(GTK_MISC(d->target_lab), 0, 0.5);
    gtk_label_set_line_wrap(GTK_LABEL(d->target_lab), TRUE);   /* the warning for a submap outside its chart is long */
    gtk_widget_set_size_request(d->target_lab, 440, -1);
    ROW(_("Centro:"), d->target_lab);
    d->name = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(d->name), TRUE);
    g_signal_connect(d->name, "changed", G_CALLBACK(on_name), d);
    ROW(_("Nombre:"), d->name);
    gtk_table_set_row_spacing(GTK_TABLE(t), row - 1, 10);

    /* the sheet */
    GtkWidget *ab = gtk_hbox_new(FALSE, 8);
    const char *an[4] = { _("_Lámina"), _("_Vertical"), _("_Apaisada"), _("C_uadrada") };
    for (int i = 0; i < 4; i++) {
        d->aspect[i] = i == 0 ? gtk_radio_button_new_with_mnemonic(NULL, an[i])
                              : gtk_radio_button_new_with_mnemonic_from_widget(GTK_RADIO_BUTTON(d->aspect[0]), an[i]);
        gtk_box_pack_start(GTK_BOX(ab), d->aspect[i], FALSE, FALSE, 0);
        g_signal_connect(d->aspect[i], "toggled", G_CALLBACK(on_aspect), d);
    }
    gtk_widget_set_tooltip_text(d->aspect[0], _("La forma del mapa en la lámina impresa (A4 apaisada con las referencias al costado)"));
    ROW(_("Hoja:"), ab);
    GtkWidget *fb = gtk_hbox_new(FALSE, 6);
    d->fov = gtk_spin_button_new_with_range(FOV_MIN, FOV_MAX, 0.5);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(d->fov), 1);
    if (parent) {   /* a submap goes deeper, never wider than its chart */
        gtk_spin_button_set_range(GTK_SPIN_BUTTON(d->fov), fmin(FOV_MIN, parent->fov), fmin(FOV_MAX, parent->fov));
        char tip[200];
        snprintf(tip, sizeof tip, _("Un submapa no puede ser más ancho que su mapa principal (%.1f°)"), parent->fov);
        gtk_widget_set_tooltip_text(d->fov, tip);
    }
    d->size_lab = gtk_label_new("");
    gtk_box_pack_start(GTK_BOX(fb), d->fov, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fb), gtk_label_new(_("° de ancho")), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fb), d->size_lab, FALSE, FALSE, 8);
    g_signal_connect(d->fov, "value-changed", G_CALLBACK(on_fov), d);
    ROW(_("Campo:"), fb);
    GtkWidget *mb = gtk_hbox_new(FALSE, 6);
    d->mag = gtk_spin_button_new_with_range(3, fmax(env->reach, 7), 0.1);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(d->mag), 1);
    d->mag_auto = check(_("_Automática (densidad del atlas)"), 1);
    d->density = gtk_spin_button_new_with_range(0.25, 4, 0.25);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(d->density), 2);
    gtk_widget_set_tooltip_text(d->density, _("Densidad de estrellas respecto del atlas impreso: 1 = como el atlas"));
    gtk_box_pack_start(GTK_BOX(mb), d->mag, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mb), d->mag_auto, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mb), gtk_label_new(_("densidad ×")), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mb), d->density, FALSE, FALSE, 0);
    g_signal_connect(d->mag, "value-changed", G_CALLBACK(on_mag), d);
    g_signal_connect(d->mag_auto, "toggled", G_CALLBACK(on_relink), d);
    g_signal_connect(d->density, "value-changed", G_CALLBACK(on_relink), d);
    ROW(_("Magnitud límite:"), mb);
    gtk_table_set_row_spacing(GTK_TABLE(t), row - 1, 10);

    /* the look */
    GtkWidget *stb = gtk_hbox_new(FALSE, 6);
    d->style = gtk_combo_box_new_text();
    for (int i = 0; i < env->nstyles; i++) {
        char s[200]; style_label(&env->styles[i], s, sizeof s);
        gtk_combo_box_append_text(GTK_COMBO_BOX(d->style), s);
    }
    d->version = gtk_combo_box_new_text();
    gtk_combo_box_append_text(GTK_COMBO_BOX(d->version), "Desk");
    gtk_combo_box_append_text(GTK_COMBO_BOX(d->version), "Field");
    gtk_combo_box_append_text(GTK_COMBO_BOX(d->version), "Color");
    gtk_box_pack_start(GTK_BOX(stb), d->style, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(stb), d->version, FALSE, FALSE, 0);
    g_signal_connect(d->style, "changed", G_CALLBACK(on_style), d);
    ROW(_("Estilo:"), stb);
    GtkWidget *lt = gtk_table_new(3, 3, TRUE);
    d->figures = check(_("_Figuras"), 0); d->milky = check(_("Vía _Láctea"), 1); d->bounds = check(_("_Límites"), 1);
    d->grid = check(_("_Grilla"), 1); d->edge = check(_("Coor_denadas en el borde"), 1); d->ecl = check(_("_Eclíptica"), 0);
    d->gal = check(_("Ecuador _galáctico"), 0); d->mirror = check(_("_Espejo E-O (diagonal)"), 0);
    GtkWidget *ls[8] = { d->figures, d->milky, d->bounds, d->grid, d->edge, d->ecl, d->gal, d->mirror };
    for (int i = 0; i < 8; i++) gtk_table_attach(GTK_TABLE(lt), ls[i], i % 3, i % 3 + 1, i / 3, i / 3 + 1, GTK_FILL, GTK_FILL, 0, 0);
    ROW(_("Capas:"), lt);
    GtkWidget *ob = gtk_hbox_new(FALSE, 6);
    d->overlap = gtk_spin_button_new_with_range(0, 20, 1);
    gtk_box_pack_start(GTK_BOX(ob), d->overlap, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ob), gtk_label_new(/* xgettext:no-c-format */ _("% de cielo extra en cada borde, para que los mapas vecinos se solapen")), FALSE, FALSE, 0);
    ROW(_("Solapamiento:"), ob);
    GtkWidget *bb = gtk_hbox_new(FALSE, 6);
    d->bright = gtk_spin_button_new_with_range(0, 60, 5);
    gtk_box_pack_start(GTK_BOX(bb), d->bright, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bb), gtk_label_new(/* xgettext:no-c-format */ _("% más chicas que en la leyenda del atlas (0 = tamaños del atlas)")), FALSE, FALSE, 0);
    ROW(_("Estrellas brillantes:"), bb);
    d->observer = gtk_entry_new();
    ROW(_("Observador:"), d->observer);
#undef ROW

    /* starting values */
    d->updating = 1;
    MapRecipe init; memset(&init, 0, sizeof init);
    if (mode == 1) init = *r;
    else if (mode == 2 && parent) {
        init = *parent;
        init.ra = ra; init.dec = dec;
        init.fov = fmin(fmax(parent->fov / 3, FOV_MIN), FOV_MAX);
        snprintf(init.name, sizeof init.name, _("%s — submapa %d"), parent->name, nsubs + 1);
        snprintf(init.kind, sizeof init.kind, "coord");
    } else {
        init.fov = 20; init.aspect = ASPECT_SHEET; init.density = 1; init.overlap = 0.10; init.bright_soft = 0.25;
        snprintf(init.style, sizeof init.style, "%s", env->styles[0].id);
        init.milky_way = 1; init.boundaries = 1; init.grid = 1; init.edge_labels = 1;
        snprintf(init.observer, sizeof init.observer, "%s", env->observer ? env->observer : "");
    }
    int si = 0;
    for (int i = 0; i < env->nstyles; i++) if (!strcmp(env->styles[i].id, init.style)) si = i;
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->style), si);
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->version), recipe_version(&init));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->aspect[aspect_button(init.aspect)]), TRUE);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->bright), round(init.bright_soft * 100));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->fov), init.fov);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->density), init.density > 0 ? init.density : 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->overlap), round(init.overlap * 100));
    gtk_entry_set_text(GTK_ENTRY(d->observer), init.observer);
    if (mode == 0) style_layers(d);
    else {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->figures), init.figures);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->milky), init.milky_way);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->ecl), init.ecliptic);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->gal), init.gal_eq);
    }
    if (mode != 0) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->bounds), init.boundaries);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->grid), init.grid);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->edge), init.edge_labels);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->mirror), init.mirror);
    }
    d->updating = 0;
    if (mode != 0) {
        Target tg; memset(&tg, 0, sizeof tg);
        snprintf(tg.label, sizeof tg.label, "%s", init.name);
        snprintf(tg.kind, sizeof tg.kind, "coord");
        tg.ra = init.ra; tg.dec = init.dec; tg.fov = init.fov;
        d->updating = 1;
        gtk_entry_set_text(GTK_ENTRY(d->name), init.name);
        d->updating = 0;
        d->name_touched = 1;
        pick(d, &tg);
        if (mode == 1) {   /* keep the magnitude the map has */
            d->updating = 1;
            gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->mag), init.mlim);
            d->updating = 0;
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->mag_auto),
                fabs(init.mlim - linked_mag(env->sky, cur_style(d), init.fov, init.ra, init.dec, init.density, env->reach)) < 0.05);
        } else relink(d);
    } else {
        gtk_dialog_set_response_sensitive(GTK_DIALOG(d->dlg), GTK_RESPONSE_OK, FALSE);
        if (query && *query) { gtk_entry_set_text(GTK_ENTRY(d->search), query); on_search(NULL, d); }
    }
    update_size(d);
    GtkWidget *spins[] = { d->fov, d->mag, d->density, d->overlap, d->bright, d->observer };
    for (size_t i = 0; i < G_N_ELEMENTS(spins); i++) gtk_entry_set_activates_default(GTK_ENTRY(spins[i]), TRUE);
    gtk_widget_show_all(d->dlg);
    if (mode == 0) gtk_widget_grab_focus(d->search);

    int ok = 0;
    while (gtk_dialog_run(GTK_DIALOG(d->dlg)) == GTK_RESPONSE_OK) {
        if (!d->has_target) continue;
        MapRecipe o = init;
        if (mode != 1) { o.id = now_ms(); o.created = o.id; }
        o.parent_id = mode == 2 && parent ? parent->id : (mode == 1 ? init.parent_id : 0);
        const char *nm = gtk_entry_get_text(GTK_ENTRY(d->name));
        snprintf(o.name, sizeof o.name, "%s", *nm ? nm : d->target.label);
        if (mode == 0) snprintf(o.kind, sizeof o.kind, "%s", d->target.kind);
        o.ra = d->target.ra; o.dec = d->target.dec;
        o.fov = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->fov));
        o.mlim = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->mag));
        o.density = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->density));
        o.aspect = (Aspect)cur_aspect(d);
        snprintf(o.style, sizeof o.style, "%s", cur_style(d)->id);
        recipe_set_version(&o, gtk_combo_box_get_active(GTK_COMBO_BOX(d->version)));
        o.figures = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->figures));
        o.milky_way = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->milky));
        o.boundaries = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->bounds));
        o.grid = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->grid));
        o.edge_labels = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->edge));
        o.ecliptic = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->ecl));
        o.gal_eq = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->gal));
        o.mirror = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->mirror));
        o.overlap = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->overlap)) / 100.0;
        o.bright_soft = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->bright)) / 100.0;
        o.ratio = 0;
        snprintf(o.observer, sizeof o.observer, "%s", gtk_entry_get_text(GTK_ENTRY(d->observer)));
        snprintf(o.con, sizeof o.con, "%s", sky_constellation_at(env->sky, o.ra, o.dec));
        if (o.size_factor <= 0) o.size_factor = 1;
        if (mode != 1 || o.grid_dec <= 0) o.grid_dec = 0;
        *r = o;
        ok = 1;
        break;
    }
    gtk_widget_destroy(d->dlg);
    return ok;
}
