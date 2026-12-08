#define _POSIX_C_SOURCE 200809L

#include "pages.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>

/* ── Compositor Page State (keeps UI synced with disk & preset button) ── */
typedef struct {
    AppState *st;
    GtkWidget *sp_gaps_in;
    GtkWidget *sp_gaps_out;
    GtkWidget *sp_border;
    GtkWidget *sp_rounding;
    GtkWidget *sw_anim;
    GtkWidget *sw_blur;
    GtkWidget *sw_shadow;
    GtkWidget *dpi_btns[3];
    bool       syncing;
} CompositorUI;

static void hypr_set_lua_and_live(AppState *st, const char *lua_key, const char *lua_val, const char *hypr_kw, const char *hypr_val) {
    char path[512];
    expand_home("~/.config/hypr/rofi.lua", path, sizeof(path));
    char line[128];
    snprintf(line, sizeof(line), "%s = %s,", lua_key, lua_val);
    update_config_key_line(path, lua_key, line);
    if (hypr_kw && hypr_val) {
        const char *argv[] = { "hyprctl", "keyword", hypr_kw, hypr_val, NULL };
        run_argv_async(argv);
    }
    app_set_status(st, "Saved & applied %s = %s", lua_key, lua_val);
}

static void on_gaps_in_changed(GtkSpinButton *sb, gpointer u) {
    CompositorUI *ui = (CompositorUI *)u;
    if (ui->syncing) return;
    char val[32];
    snprintf(val, sizeof(val), "%d", gtk_spin_button_get_value_as_int(sb));
    hypr_set_lua_and_live(ui->st, "gaps_in", val, "general:gaps_in", val);
}

static void on_gaps_out_changed(GtkSpinButton *sb, gpointer u) {
    CompositorUI *ui = (CompositorUI *)u;
    if (ui->syncing) return;
    char val[32];
    snprintf(val, sizeof(val), "%d", gtk_spin_button_get_value_as_int(sb));
    hypr_set_lua_and_live(ui->st, "gaps_out", val, "general:gaps_out", val);
}

static void on_border_changed(GtkSpinButton *sb, gpointer u) {
    CompositorUI *ui = (CompositorUI *)u;
    if (ui->syncing) return;
    char val[32];
    snprintf(val, sizeof(val), "%d", gtk_spin_button_get_value_as_int(sb));
    hypr_set_lua_and_live(ui->st, "border_size", val, "general:border_size", val);
}

static void on_rounding_changed(GtkSpinButton *sb, gpointer u) {
    CompositorUI *ui = (CompositorUI *)u;
    if (ui->syncing) return;
    char val[32];
    snprintf(val, sizeof(val), "%d", gtk_spin_button_get_value_as_int(sb));
    hypr_set_lua_and_live(ui->st, "rounding", val, "decoration:rounding", val);
}

static void persist_and_apply_bool(AppState *st, const char *lua_sec, const char *hypr_kw, bool state, const char *label) {
    char path[512];
    expand_home("~/.config/hypr/rofi.lua", path, sizeof(path));
    update_lua_section_bool(path, lua_sec, state);
    const char *v = state ? "true" : "false";
    const char *argv[] = { "hyprctl", "keyword", hypr_kw, v, NULL };
    run_argv_async(argv);
    app_set_status(st, "%s %s (saved to rofi.lua + applied live)", label, state ? "enabled" : "disabled");
}

static gboolean on_blur_switch(GtkSwitch *sw, gboolean state, gpointer u) {
    (void)sw;
    CompositorUI *ui = (CompositorUI *)u;
    if (!ui->syncing) persist_and_apply_bool(ui->st, "blur =", "decoration:blur:enabled", state, "GPU blur");
    return FALSE;
}

static gboolean on_shadow_switch(GtkSwitch *sw, gboolean state, gpointer u) {
    (void)sw;
    CompositorUI *ui = (CompositorUI *)u;
    if (!ui->syncing) persist_and_apply_bool(ui->st, "shadow =", "decoration:shadow:enabled", state, "Shadows");
    return FALSE;
}

static gboolean on_anim_switch(GtkSwitch *sw, gboolean state, gpointer u) {
    (void)sw;
    CompositorUI *ui = (CompositorUI *)u;
    if (!ui->syncing) persist_and_apply_bool(ui->st, "animations =", "animations:enabled", state, "Animations");
    return FALSE;
}

static void on_iris_sharp_preset(GtkButton *btn, gpointer u) {
    (void)btn;
    CompositorUI *ui = (CompositorUI *)u;
    ui->syncing = true;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->sp_gaps_in), 0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->sp_gaps_out), 0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->sp_border), 0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->sp_rounding), 0);
    gtk_switch_set_active(GTK_SWITCH(ui->sw_blur), FALSE);
    gtk_switch_set_active(GTK_SWITCH(ui->sw_shadow), FALSE);
    ui->syncing = false;

    hypr_set_lua_and_live(ui->st, "gaps_in", "0", "general:gaps_in", "0");
    hypr_set_lua_and_live(ui->st, "gaps_out", "0", "general:gaps_out", "0");
    hypr_set_lua_and_live(ui->st, "border_size", "0", "general:border_size", "0");
    hypr_set_lua_and_live(ui->st, "rounding", "0", "decoration:rounding", "0");
    persist_and_apply_bool(ui->st, "blur =", "decoration:blur:enabled", false, "GPU blur");
    persist_and_apply_bool(ui->st, "shadow =", "decoration:shadow:enabled", false, "Shadows");
    app_set_status(ui->st, "Applied & saved Iris 0px Sharp Preset");
}

typedef struct {
    CompositorUI *ui;
    int           idx;
    int           dpi;
    char          qt_scale[16];
    int           cursor_sz;
} DpiBtnData;

static void highlight_dpi_btn(CompositorUI *ui, int active_idx) {
    for (int i = 0; i < 3; i++) {
        if (!ui->dpi_btns[i]) continue;
        if (i == active_idx) {
            gtk_widget_remove_css_class(ui->dpi_btns[i], "iris-btn");
            gtk_widget_add_css_class(ui->dpi_btns[i], "iris-btn-accent");
        } else {
            gtk_widget_remove_css_class(ui->dpi_btns[i], "iris-btn-accent");
            gtk_widget_add_css_class(ui->dpi_btns[i], "iris-btn");
        }
    }
}

static void on_openbox_dpi(GtkButton *btn, gpointer u) {
    (void)btn;
    DpiBtnData *d = (DpiBtnData *)u;
    char xres[512], obenv[512], pbc[512];
    expand_home("~/.Xresources", xres, sizeof(xres));
    expand_home("~/.config/openbox/environment", obenv, sizeof(obenv));
    expand_home("~/.config/polybar/config.ini", pbc, sizeof(pbc));

    char l1[64], l2[64], l3[64], l4[64], l5[64];
    snprintf(l1, sizeof(l1), "Xft.dpi: %d", d->dpi);
    snprintf(l2, sizeof(l2), "Xcursor.size: %d", d->cursor_sz);
    snprintf(l3, sizeof(l3), "export QT_SCALE_FACTOR=%s", d->qt_scale);
    snprintf(l4, sizeof(l4), "export XCURSOR_SIZE=%d", d->cursor_sz);
    snprintf(l5, sizeof(l5), "dpi = %d", d->dpi);
    update_config_key_line(xres, "Xft.dpi:", l1);
    update_config_key_line(xres, "Xcursor.size:", l2);
    update_config_key_line(obenv, "export QT_SCALE_FACTOR=", l3);
    update_config_key_line(obenv, "export XCURSOR_SIZE=", l4);
    update_config_key_line(pbc, "dpi =", l5);

    char dpi_str[16];
    snprintf(dpi_str, sizeof(dpi_str), "%d", d->dpi);
    const char *a1[] = { "xrdb", "-merge", xres, NULL };
    const char *a2[] = { "xrandr", "--dpi", dpi_str, NULL };
    run_argv_async(a1);
    run_argv_async(a2);
    highlight_dpi_btn(d->ui, d->idx);
    app_set_status(d->ui->st, "Openbox scaling set to %sx (%d DPI, cursor %dpx)", d->qt_scale, d->dpi, d->cursor_sz);
}

/* ── Page 2: Compositor & WM ── */
GtkWidget *build_compositor_page(AppState *st) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    CompositorUI *ui = g_new0(CompositorUI, 1);
    ui->st = st;
    g_object_set_data_full(G_OBJECT(page), "compositor-ui", ui, g_free);

    /* Read live persisted values from ~/.config/hypr/rofi.lua */
    char lua_path[512];
    expand_home("~/.config/hypr/rofi.lua", lua_path, sizeof(lua_path));
    int v_gi = 0, v_go = 0, v_bs = 0, v_rd = 0;
    bool v_anim = false, v_blur = false, v_shadow = false;
    read_config_int(lua_path, "gaps_in", &v_gi);
    read_config_int(lua_path, "gaps_out", &v_go);
    read_config_int(lua_path, "border_size", &v_bs);
    read_config_int(lua_path, "rounding", &v_rd);
    read_lua_section_bool(lua_path, "animations =", &v_anim);
    read_lua_section_bool(lua_path, "blur =", &v_blur);
    read_lua_section_bool(lua_path, "shadow =", &v_shadow);

    gtk_box_append(GTK_BOX(page), make_section_title("HYPRLAND GEOMETRY & EFFECTS"));
    GtkWidget *card = make_card();

    GtkWidget *preset_btn = gtk_button_new_with_label("Apply 0px Sharp Preset");
    gtk_widget_add_css_class(preset_btn, "iris-btn-accent");
    g_signal_connect(preset_btn, "clicked", G_CALLBACK(on_iris_sharp_preset), ui);
    gtk_box_append(GTK_BOX(card), make_setting_row(
        "Iris Sharp Architecture",
        "Restores 0px corners, 0 gaps, 0 borders, zero blur, and zero shadows (persisted to rofi.lua)",
        preset_btn
    ));

    ui->sp_gaps_in = gtk_spin_button_new_with_range(0, 20, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->sp_gaps_in), v_gi);
    g_signal_connect(ui->sp_gaps_in, "value-changed", G_CALLBACK(on_gaps_in_changed), ui);
    gtk_box_append(GTK_BOX(card), make_setting_row("Inner Gaps (px)", "Space between tiled windows", ui->sp_gaps_in));

    ui->sp_gaps_out = gtk_spin_button_new_with_range(0, 24, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->sp_gaps_out), v_go);
    g_signal_connect(ui->sp_gaps_out, "value-changed", G_CALLBACK(on_gaps_out_changed), ui);
    gtk_box_append(GTK_BOX(card), make_setting_row("Outer Gaps (px)", "Space between windows and screen edges", ui->sp_gaps_out));

    ui->sp_border = gtk_spin_button_new_with_range(0, 4, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->sp_border), v_bs);
    g_signal_connect(ui->sp_border, "value-changed", G_CALLBACK(on_border_changed), ui);
    gtk_box_append(GTK_BOX(card), make_setting_row("Border Size (px)", "Window border thickness", ui->sp_border));

    ui->sp_rounding = gtk_spin_button_new_with_range(0, 16, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui->sp_rounding), v_rd);
    g_signal_connect(ui->sp_rounding, "value-changed", G_CALLBACK(on_rounding_changed), ui);
    gtk_box_append(GTK_BOX(card), make_setting_row("Corner Rounding (px)", "0px keeps strictly sharp corners", ui->sp_rounding));

    ui->sw_anim = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(ui->sw_anim), v_anim);
    g_signal_connect(ui->sw_anim, "state-set", G_CALLBACK(on_anim_switch), ui);
    gtk_box_append(GTK_BOX(card), make_setting_row("Window Animations", "Persisted to rofi.lua & applied live", ui->sw_anim));

    ui->sw_blur = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(ui->sw_blur), v_blur);
    g_signal_connect(ui->sw_blur, "state-set", G_CALLBACK(on_blur_switch), ui);
    gtk_box_append(GTK_BOX(card), make_setting_row("GPU Blur Shaders", "Off by default for Intel HD 500 performance", ui->sw_blur));

    ui->sw_shadow = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(ui->sw_shadow), v_shadow);
    g_signal_connect(ui->sw_shadow, "state-set", G_CALLBACK(on_shadow_switch), ui);
    gtk_box_append(GTK_BOX(card), make_setting_row("Window Shadows", "Off for crisp zero-overhead rendering", ui->sw_shadow));

    gtk_box_append(GTK_BOX(page), card);

    gtk_box_append(GTK_BOX(page), make_section_title("OPENBOX & NIRI"));
    GtkWidget *card2 = make_card();

    /* Read active DPI from ~/.Xresources */
    char xres[512];
    expand_home("~/.Xresources", xres, sizeof(xres));
    int cur_dpi = 120;
    read_config_int(xres, "Xft.dpi:", &cur_dpi);

    GtkWidget *dpi_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    const int dpis[] = { 96, 120, 144 };
    const char *scales[] = { "1.0", "1.25", "1.5" };
    const int curs[] = { 24, 30, 36 };
    int active_dpi_idx = 1;
    for (int i = 0; i < 3; i++) {
        if (cur_dpi == dpis[i]) active_dpi_idx = i;
        char lbl[32];
        snprintf(lbl, sizeof(lbl), "%sx (%d)", scales[i], dpis[i]);
        GtkWidget *b = gtk_button_new_with_label(lbl);
        ui->dpi_btns[i] = b;
        DpiBtnData *dd = g_new0(DpiBtnData, 1);
        dd->ui = ui;
        dd->idx = i;
        dd->dpi = dpis[i];
        snprintf(dd->qt_scale, sizeof(dd->qt_scale), "%s", scales[i]);
        dd->cursor_sz = curs[i];
        g_signal_connect_data(b, "clicked", G_CALLBACK(on_openbox_dpi), dd, free_closure_data, 0);
        gtk_box_append(GTK_BOX(dpi_box), b);
    }
    highlight_dpi_btn(ui, active_dpi_idx);

    gtk_box_append(GTK_BOX(card2), make_setting_row(
        "Openbox X11 Scaling",
        "Updates ~/.Xresources, Openbox environment (QT_SCALE_FACTOR + XCURSOR_SIZE) & Polybar DPI",
        dpi_box
    ));

    gtk_box_append(GTK_BOX(page), card2);
    return make_scrolled_page(page);
}

/* ── Page 3: Bar, Launcher & Terminal ── */
static void on_reload_waybar(GtkButton *btn, gpointer u) {
    (void)btn;
    AppState *st = (AppState *)u;
    const char *k[] = { "pkill", "-x", "waybar", NULL };
    run_argv_sync(k, NULL, 0);
    const char *s[] = { "waybar", NULL };
    run_argv_async(s);
    app_set_status(st, "Reloaded Waybar");
}

static void on_kitty_font_changed(GtkSpinButton *sb, gpointer u) {
    AppState *st = (AppState *)u;
    char conf[512], line[64];
    expand_home("~/.config/kitty/kitty.conf", conf, sizeof(conf));
    snprintf(line, sizeof(line), "font_size %.1f", gtk_spin_button_get_value(sb));
    if (update_config_key_line(conf, "font_size", line)) {
        const char *a[] = { "pkill", "-USR1", "-x", "kitty", NULL };
        run_argv_async(a);
        app_set_status(st, "Kitty %s (reloaded live)", line);
    }
}

typedef struct {
    AppState *st;
    char      path[256];
} EditFileData;

static void on_edit_file_btn(GtkButton *btn, gpointer u) {
    (void)btn;
    EditFileData *d = (EditFileData *)u;
    char full[512];
    expand_home(d->path, full, sizeof(full));
    open_in_kitty_nvim(full);
    app_set_status(d->st, "Opened %s in Kitty + LazyVim", d->path);
}

static GtkWidget *make_edit_btn(AppState *st, const char *label, const char *rel_path) {
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(b, "iris-btn");
    EditFileData *d = g_new0(EditFileData, 1);
    d->st = st;
    snprintf(d->path, sizeof(d->path), "%s", rel_path);
    g_signal_connect_data(b, "clicked", G_CALLBACK(on_edit_file_btn), d, free_closure_data, 0);
    return b;
}

typedef struct {
    AppState *st;
    char      style[16];
} WaybarStyleData;

static void on_waybar_style_btn(GtkButton *btn, gpointer u) {
    (void)btn;
    WaybarStyleData *d = (WaybarStyleData *)u;
    char bin[512];
    expand_home("~/.local/bin/iris-waybar-style", bin, sizeof(bin));
    const char *a[] = { bin, d->style, NULL };
    run_argv_async(a);
    app_set_status(d->st, "Switched Waybar layout -> %s", d->style);
}

static void on_live_wall_action(GtkButton *btn, gpointer u) {
    (void)btn;
    WaybarStyleData *d = (WaybarStyleData *)u;
    char bin[512];
    expand_home("~/.local/bin/iris-live-wallpaper", bin, sizeof(bin));
    if (d->style[0]) {
        const char *a[] = { bin, d->style, NULL };
        run_argv_async(a);
    } else {
        const char *a[] = { bin, NULL };
        run_argv_async(a);
    }
    app_set_status(d->st, "Live wallpaper action: %s", d->style[0] ? d->style : "default");
}

static GtkWidget *make_wb_style_btn(AppState *st, const char *label, const char *style, bool accent) {
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(b, accent ? "iris-btn-accent" : "iris-btn");
    WaybarStyleData *d = g_new0(WaybarStyleData, 1);
    d->st = st;
    snprintf(d->style, sizeof(d->style), "%s", style);
    g_signal_connect_data(b, "clicked", G_CALLBACK(on_waybar_style_btn), d, free_closure_data, 0);
    return b;
}

static GtkWidget *make_live_wall_btn(AppState *st, const char *label, const char *arg, bool accent) {
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(b, accent ? "iris-btn-accent" : "iris-btn");
    WaybarStyleData *d = g_new0(WaybarStyleData, 1);
    d->st = st;
    snprintf(d->style, sizeof(d->style), "%s", arg);
    g_signal_connect_data(b, "clicked", G_CALLBACK(on_live_wall_action), d, free_closure_data, 0);
    return b;
}

GtkWidget *build_bar_launcher_page(AppState *st) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);

    gtk_box_append(GTK_BOX(page), make_section_title("WAYBAR & POLYBAR"));
    GtkWidget *c1 = make_card();

    GtkWidget *ws_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(ws_box), make_wb_style_btn(st, "Centered", "centered", true));
    gtk_box_append(GTK_BOX(ws_box), make_wb_style_btn(st, "Strip", "strip", false));
    gtk_box_append(GTK_BOX(ws_box), make_wb_style_btn(st, "Island", "island", false));
    gtk_box_append(GTK_BOX(ws_box), make_wb_style_btn(st, "Pills", "pills", false));
    gtk_box_append(GTK_BOX(c1), make_setting_row(
        "Waybar Layout Style",
        "Switch live between Centered, Full Strip, Floating Island, or Modular Pills",
        ws_box
    ));

    GtkWidget *lw_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(lw_box), make_live_wall_btn(st, "Pick Video", "--pick", true));
    gtk_box_append(GTK_BOX(lw_box), make_live_wall_btn(st, "Hollow Knight", "", false));
    gtk_box_append(GTK_BOX(lw_box), make_live_wall_btn(st, "Stop Live", "--stop", false));
    gtk_box_append(GTK_BOX(c1), make_setting_row(
        "Live Wallpaper (awww WebP)",
        "Lightweight 960x540@15fps animated WebP playback via awww-daemon",
        lw_box
    ));

    GtkWidget *wb_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *wb_rel = gtk_button_new_with_label("Reload Waybar");
    gtk_widget_add_css_class(wb_rel, "iris-btn-accent");
    g_signal_connect(wb_rel, "clicked", G_CALLBACK(on_reload_waybar), st);
    gtk_box_append(GTK_BOX(wb_box), wb_rel);
    gtk_box_append(GTK_BOX(wb_box), make_edit_btn(st, "config.jsonc", "~/.config/waybar/config.jsonc"));
    gtk_box_append(GTK_BOX(wb_box), make_edit_btn(st, "style.css", "~/.config/waybar/style.css"));
    gtk_box_append(GTK_BOX(c1), make_setting_row(
        "Waybar (Hyprland & Niri)",
        "Compact centered 28px top bar synced to Material You 3 colors",
        wb_box
    ));

    GtkWidget *pb_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(pb_box), make_edit_btn(st, "config.ini", "~/.config/polybar/config.ini"));
    gtk_box_append(GTK_BOX(c1), make_setting_row("Polybar (Openbox)", "X11 status bar configuration", pb_box));
    gtk_box_append(GTK_BOX(page), c1);

    gtk_box_append(GTK_BOX(page), make_section_title("ROFI & KITTY TERMINAL"));
    GtkWidget *c2 = make_card();

    GtkWidget *rf_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(rf_box), make_edit_btn(st, "chrysalis.rasi", "~/.config/rofi/chrysalis.rasi"));
    gtk_box_append(GTK_BOX(rf_box), make_edit_btn(st, "clipboard.rasi", "~/.config/rofi/chrysalis-clipboard.rasi"));
    gtk_box_append(GTK_BOX(c2), make_setting_row("Rofi Launcher", "Split-hero 0px launcher & clipboard picker themes", rf_box));

    char kconf[512];
    expand_home("~/.config/kitty/kitty.conf", kconf, sizeof(kconf));
    double cur_kfont = 11.0;
    read_config_double(kconf, "font_size", &cur_kfont);

    GtkWidget *kf = gtk_spin_button_new_with_range(8.0, 18.0, 0.5);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(kf), cur_kfont);
    g_signal_connect(kf, "value-changed", G_CALLBACK(on_kitty_font_changed), st);
    gtk_box_append(GTK_BOX(c2), make_setting_row("Kitty Font Size (pt)", "Read from kitty.conf; reloads open terminals live", kf));

    GtkWidget *sh_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_append(GTK_BOX(sh_box), make_edit_btn(st, "kitty.conf", "~/.config/kitty/kitty.conf"));
    gtk_box_append(GTK_BOX(sh_box), make_edit_btn(st, "starship.toml", "~/.config/starship.toml"));
    gtk_box_append(GTK_BOX(sh_box), make_edit_btn(st, "fastfetch", "~/.config/fastfetch/config.jsonc"));
    gtk_box_append(GTK_BOX(c2), make_setting_row("Terminal & Shell Configs", "Edit Kitty, Starship prompt, or Fastfetch", sh_box));

    gtk_box_append(GTK_BOX(page), c2);
    return make_scrolled_page(page);
}

/* ── Page 4: Audio & Display (Debounced sliders — zero subprocess storms) ── */
typedef struct {
    AppState *st;
    guint     timer_id;
    int       pending_pct;
    bool      is_brightness;
} SliderDebounce;

static gboolean apply_debounced_slider(gpointer u) {
    SliderDebounce *sd = (SliderDebounce *)u;
    sd->timer_id = 0;
    char arg[32];
    snprintf(arg, sizeof(arg), "%d%%", sd->pending_pct);
    if (sd->is_brightness) {
        const char *argv[] = { "brightnessctl", "set", arg, NULL };
        run_argv_async(argv);
        app_set_status(sd->st, "Display brightness: %d%%", sd->pending_pct);
    } else {
        const char *argv[] = { "wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", arg, NULL };
        run_argv_async(argv);
        app_set_status(sd->st, "Master volume: %d%%", sd->pending_pct);
    }
    return G_SOURCE_REMOVE;
}

static void on_debounced_slider_changed(GtkRange *range, gpointer u) {
    SliderDebounce *sd = (SliderDebounce *)u;
    sd->pending_pct = (int)(gtk_range_get_value(range) + 0.5);
    if (sd->timer_id > 0) g_source_remove(sd->timer_id);
    sd->timer_id = g_timeout_add(65, apply_debounced_slider, sd);
}

static void slider_debounce_destroy(gpointer u) {
    SliderDebounce *sd = (SliderDebounce *)u;
    if (sd->timer_id > 0) g_source_remove(sd->timer_id);
    g_free(sd);
}

static void on_mute_sink(GtkButton *b, gpointer u) {
    (void)b;
    const char *argv[] = { "wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle", NULL };
    run_argv_async(argv);
    app_set_status((AppState *)u, "Toggled speaker mute");
}

static void on_mute_src(GtkButton *b, gpointer u) {
    (void)b;
    const char *argv[] = { "wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle", NULL };
    run_argv_async(argv);
    app_set_status((AppState *)u, "Toggled microphone mute");
}

static void on_open_wiremix(GtkButton *b, gpointer u) {
    (void)b;
    const char *argv[] = { "kitty", "--title", "Audio Mixer", "-e", "wiremix", NULL };
    run_argv_async(argv);
    app_set_status((AppState *)u, "Opened Wiremix audio mixer");
}

GtkWidget *build_audio_display_page(AppState *st) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);

    gtk_box_append(GTK_BOX(page), make_section_title("AUDIO (PIPEWIRE / WIREPLUMBER)"));
    GtkWidget *c1 = make_card();

    int cur_vol = 50;
    char vbuf[128] = "";
    const char *gv[] = { "wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", NULL };
    if (run_argv_sync(gv, vbuf, sizeof(vbuf))) {
        double v = 0.5;
        if (sscanf(vbuf, "Volume: %lf", &v) == 1) cur_vol = (int)(v * 100.0 + 0.5);
    }

    GtkWidget *vol_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 2);
    gtk_widget_set_size_request(vol_scale, 240, -1);
    gtk_scale_set_draw_value(GTK_SCALE(vol_scale), TRUE);
    gtk_range_set_value(GTK_RANGE(vol_scale), cur_vol);
    SliderDebounce *vsd = g_new0(SliderDebounce, 1);
    vsd->st = st;
    vsd->is_brightness = false;
    g_object_set_data_full(G_OBJECT(vol_scale), "debounce", vsd, slider_debounce_destroy);
    g_signal_connect(vol_scale, "value-changed", G_CALLBACK(on_debounced_slider_changed), vsd);
    gtk_box_append(GTK_BOX(c1), make_setting_row("Master Output Volume", "Debounced PipeWire default sink control", vol_scale));

    GtkWidget *ab = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *m1 = gtk_button_new_with_label("Toggle Mute");
    gtk_widget_add_css_class(m1, "iris-btn");
    g_signal_connect(m1, "clicked", G_CALLBACK(on_mute_sink), st);
    GtkWidget *m2 = gtk_button_new_with_label("Toggle Mic");
    gtk_widget_add_css_class(m2, "iris-btn");
    g_signal_connect(m2, "clicked", G_CALLBACK(on_mute_src), st);
    GtkWidget *wm = gtk_button_new_with_label("Wiremix");
    gtk_widget_add_css_class(wm, "iris-btn-accent");
    g_signal_connect(wm, "clicked", G_CALLBACK(on_open_wiremix), st);
    gtk_box_append(GTK_BOX(ab), m1);
    gtk_box_append(GTK_BOX(ab), m2);
    gtk_box_append(GTK_BOX(ab), wm);
    gtk_box_append(GTK_BOX(c1), make_setting_row("Quick Audio Controls", "Mute toggles and full TUI mixer", ab));
    gtk_box_append(GTK_BOX(page), c1);

    gtk_box_append(GTK_BOX(page), make_section_title("DISPLAY & BRIGHTNESS"));
    GtkWidget *c2 = make_card();

    /* Read hardware backlight directly from sysfs (zero subprocess spawns!) */
    int cur_br = 60;
    char b_now[32] = "", b_max[32] = "";
    if (read_file_trimmed("/sys/class/backlight/intel_backlight/brightness", b_now, sizeof(b_now)) &&
        read_file_trimmed("/sys/class/backlight/intel_backlight/max_brightness", b_max, sizeof(b_max))) {
        long cur = strtol(b_now, NULL, 10);
        long mx = strtol(b_max, NULL, 10);
        if (mx > 0) cur_br = (int)((cur * 100) / mx);
    }

    GtkWidget *br_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 5, 100, 2);
    gtk_widget_set_size_request(br_scale, 240, -1);
    gtk_scale_set_draw_value(GTK_SCALE(br_scale), TRUE);
    gtk_range_set_value(GTK_RANGE(br_scale), cur_br);
    SliderDebounce *bsd = g_new0(SliderDebounce, 1);
    bsd->st = st;
    bsd->is_brightness = true;
    g_object_set_data_full(G_OBJECT(br_scale), "debounce", bsd, slider_debounce_destroy);
    g_signal_connect(br_scale, "value-changed", G_CALLBACK(on_debounced_slider_changed), bsd);
    gtk_box_append(GTK_BOX(c2), make_setting_row("Backlight Brightness", "Debounced intel_backlight control", br_scale));

    GtkWidget *disp_lbl = gtk_label_new("eDP-1 · 1920x1080 @ 60Hz · Scale 1.2");
    gtk_widget_add_css_class(disp_lbl, "iris-badge");
    gtk_box_append(GTK_BOX(c2), make_setting_row("Primary Monitor", "Configured in Hyprland & Niri", disp_lbl));

    gtk_box_append(GTK_BOX(page), c2);
    return make_scrolled_page(page);
}

/* ── Page 5: Network & Security ── */
static gboolean on_wifi_switch(GtkSwitch *sw, gboolean state, gpointer u) {
    (void)sw;
    const char *argv[] = { "nmcli", "radio", "wifi", state ? "on" : "off", NULL };
    run_argv_async(argv);
    app_set_status((AppState *)u, "Wi-Fi radio turned %s", state ? "ON" : "OFF");
    return FALSE;
}

static void on_open_nmtui(GtkButton *b, gpointer u) {
    (void)b;
    const char *argv[] = { "kitty", "--title", "Network Manager", "-e", "nmtui", NULL };
    run_argv_async(argv);
    app_set_status((AppState *)u, "Opened nmtui Wi-Fi manager");
}

GtkWidget *build_network_page(AppState *st) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);

    gtk_box_append(GTK_BOX(page), make_section_title("WI-FI & NETWORKMANAGER"));
    GtkWidget *c1 = make_card();

    char wifi_state[32] = "enabled";
    const char *gw[] = { "nmcli", "radio", "wifi", NULL };
    run_argv_sync(gw, wifi_state, sizeof(wifi_state));

    GtkWidget *sw_wifi = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(sw_wifi), strstr(wifi_state, "enabled") != NULL);
    g_signal_connect(sw_wifi, "state-set", G_CALLBACK(on_wifi_switch), st);
    gtk_box_append(GTK_BOX(c1), make_setting_row("Wi-Fi Radio", "Enable or disable wireless adapter via nmcli", sw_wifi));

    char conn_buf[256] = "Disconnected";
    const char *gc[] = { "nmcli", "-t", "-f", "NAME,TYPE,DEVICE", "connection", "show", "--active", NULL };
    run_argv_sync(gc, conn_buf, sizeof(conn_buf));
    char *nl = strchr(conn_buf, '\n');
    if (nl) *nl = '\0';
    GtkWidget *conn_lbl = gtk_label_new(conn_buf);
    gtk_widget_add_css_class(conn_lbl, "iris-badge");
    gtk_box_append(GTK_BOX(c1), make_setting_row("Active Connection", "Current NetworkManager interface", conn_lbl));

    GtkWidget *nmtui_btn = gtk_button_new_with_label("Open nmtui");
    gtk_widget_add_css_class(nmtui_btn, "iris-btn-accent");
    g_signal_connect(nmtui_btn, "clicked", G_CALLBACK(on_open_nmtui), st);
    gtk_box_append(GTK_BOX(c1), make_setting_row("Connect to Network", "Scan SSIDs, edit Wi-Fi passwords & VPNs", nmtui_btn));

    char fw_buf[64] = "disabled";
    const char *gfw[] = { "systemctl", "is-enabled", "ufw.service", NULL };
    run_argv_sync(gfw, fw_buf, sizeof(fw_buf));
    GtkWidget *fw_lbl = gtk_label_new(fw_buf);
    gtk_widget_add_css_class(fw_lbl, "iris-badge");
    gtk_box_append(GTK_BOX(c1), make_setting_row("UFW Firewall Service", "System firewall daemon status", fw_lbl));

    gtk_box_append(GTK_BOX(page), c1);
    return make_scrolled_page(page);
}

/* ── Page 6: Power, Session & Boot Themes (Confirmed Reboot/Power Off) ── */
typedef struct {
    AppState   *st;
    const char *action; /* "reboot" or "poweroff" */
} PowerConfirmData;

static void on_power_dialog_response(GObject *source, GAsyncResult *res, gpointer u) {
    PowerConfirmData *d = (PowerConfirmData *)u;
    GError *err = NULL;
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), res, &err);
    if (err) g_error_free(err);
    if (choice == 1) {
        const char *a[] = { "systemctl", d->action, NULL };
        run_argv_async(a);
        app_set_status(d->st, "Executing systemctl %s...", d->action);
    }
    g_free(d);
}

static void confirm_power_action(AppState *st, const char *title, const char *detail, const char *action) {
    GtkAlertDialog *dlg = gtk_alert_dialog_new("%s", title);
    gtk_alert_dialog_set_detail(dlg, detail);
    const char *buttons[] = { "Cancel", title, NULL };
    gtk_alert_dialog_set_buttons(dlg, buttons);
    gtk_alert_dialog_set_cancel_button(dlg, 0);
    gtk_alert_dialog_set_default_button(dlg, 0);

    PowerConfirmData *d = g_new0(PowerConfirmData, 1);
    d->st = st;
    d->action = action;
    gtk_alert_dialog_choose(dlg, st->win, NULL, on_power_dialog_response, d);
    g_object_unref(dlg);
}

static void on_lock_btn(GtkButton *b, gpointer u) {
    (void)b;
    char p[512];
    expand_home("~/.config/hypr/scripts/chrysalis-lock.sh", p, sizeof(p));
    const char *a[] = { p, NULL };
    run_argv_async(a);
    app_set_status((AppState *)u, "Locking screen...");
}

static void on_suspend_btn(GtkButton *b, gpointer u) {
    (void)b;
    const char *a[] = { "systemctl", "suspend", NULL };
    run_argv_async(a);
    app_set_status((AppState *)u, "Suspending...");
}

static void on_reboot_btn(GtkButton *b, gpointer u) {
    (void)b;
    confirm_power_action((AppState *)u, "Reboot", "Restart the system now?", "reboot");
}

static void on_poweroff_btn(GtkButton *b, gpointer u) {
    (void)b;
    confirm_power_action((AppState *)u, "Power Off", "Shut down the laptop now?", "poweroff");
}

static void on_preview_sddm(GtkButton *b, gpointer u) {
    (void)b;
    char theme_dir[512];
    expand_home("~/chrysalis-boot-themes/sddm/chrysalis-sddm", theme_dir, sizeof(theme_dir));
    const char *a[] = { "sddm-greeter-qt6", "--test-mode", "--theme", theme_dir, NULL };
    run_argv_async(a);
    app_set_status((AppState *)u, "Launched SDDM preview (close with Alt+F4 or Super+Q)");
}

GtkWidget *build_power_boot_page(AppState *st) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);

    gtk_box_append(GTK_BOX(page), make_section_title("SESSION & POWER"));
    GtkWidget *c1 = make_card();

    GtkWidget *pbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *bl = gtk_button_new_with_label("Lock");
    GtkWidget *bs = gtk_button_new_with_label("Suspend");
    GtkWidget *br = gtk_button_new_with_label("Reboot");
    GtkWidget *bp = gtk_button_new_with_label("Power Off");
    gtk_widget_add_css_class(bl, "iris-btn");
    gtk_widget_add_css_class(bs, "iris-btn");
    gtk_widget_add_css_class(br, "iris-btn");
    gtk_widget_add_css_class(bp, "iris-btn-danger");
    g_signal_connect(bl, "clicked", G_CALLBACK(on_lock_btn), st);
    g_signal_connect(bs, "clicked", G_CALLBACK(on_suspend_btn), st);
    g_signal_connect(br, "clicked", G_CALLBACK(on_reboot_btn), st);
    g_signal_connect(bp, "clicked", G_CALLBACK(on_poweroff_btn), st);
    gtk_box_append(GTK_BOX(pbox), bl);
    gtk_box_append(GTK_BOX(pbox), bs);
    gtk_box_append(GTK_BOX(pbox), br);
    gtk_box_append(GTK_BOX(pbox), bp);
    gtk_box_append(GTK_BOX(c1), make_setting_row("Power Controls", "Reboot & Power Off prompt for confirmation", pbox));

    char zram_buf[256] = "Not active";
    const char *gz[] = { "zramctl", "--noheadings", "--output", "NAME,ALGORITHM,DISKSIZE,DATA,COMPR", NULL };
    run_argv_sync(gz, zram_buf, sizeof(zram_buf));
    GtkWidget *zl = gtk_label_new(zram_buf);
    gtk_widget_add_css_class(zl, "iris-badge");
    gtk_box_append(GTK_BOX(c1), make_setting_row("ZRAM Compressed Swap", "Live zram0 allocation & compression ratio", zl));

    char eo_buf[64] = "disabled";
    const char *geo[] = { "systemctl", "is-enabled", "earlyoom.service", NULL };
    run_argv_sync(geo, eo_buf, sizeof(eo_buf));
    GtkWidget *eol = gtk_label_new(eo_buf);
    gtk_widget_add_css_class(eol, "iris-badge");
    gtk_box_append(GTK_BOX(c1), make_setting_row("earlyoom Daemon", "Prevents low-RAM freezes on 3.7 GiB RAM", eol));
    gtk_box_append(GTK_BOX(page), c1);

    gtk_box_append(GTK_BOX(page), make_section_title("GRUB2 & ANIMATED SDDM BOOT THEMES"));
    GtkWidget *c2 = make_card();

    GtkWidget *sddm_btn = gtk_button_new_with_label("Preview SDDM");
    gtk_widget_add_css_class(sddm_btn, "iris-btn-accent");
    g_signal_connect(sddm_btn, "clicked", G_CALLBACK(on_preview_sddm), st);
    gtk_box_append(GTK_BOX(c2), make_setting_row(
        "Chrysalis SDDM & GRUB2",
        "Staged in ~/chrysalis-boot-themes/ (animated 1080p30 video + Instrument Serif / JetBrains Mono)",
        sddm_btn
    ));
    gtk_box_append(GTK_BOX(page), c2);

    return make_scrolled_page(page);
}

/* ── Page 7: Notifications & Quick Apps ── */
static void on_test_notif(GtkButton *b, gpointer u) {
    (void)b;
    const char *a[] = { "notify-send", "-a", "Iris Control Center", "Notification Test", "Your notification daemon is working cleanly.", NULL };
    run_argv_async(a);
    app_set_status((AppState *)u, "Sent test notification");
}

static void on_dismiss_notif(GtkButton *b, gpointer u) {
    (void)b;
    const char *a[] = { "makoctl", "dismiss", "-a", NULL };
    run_argv_async(a);
    app_set_status((AppState *)u, "Dismissed all active notifications");
}

typedef struct {
    AppState   *st;
    const char *label;
    const char *cmd;
    bool        in_kitty;
} AppLaunchData;

static void on_quick_launch(GtkButton *b, gpointer u) {
    (void)b;
    AppLaunchData *d = (AppLaunchData *)u;
    char full[512];
    expand_home(d->cmd, full, sizeof(full));
    if (d->in_kitty) {
        const char *a[] = { "kitty", "--title", d->label, "-e", full, NULL };
        run_argv_async(a);
    } else {
        const char *a[] = { full, NULL };
        run_argv_async(a);
    }
    app_set_status(d->st, "Launched %s", d->label);
}

static GtkWidget *make_launch_btn(AppState *st, const char *label, const char *cmd, bool in_kitty) {
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_add_css_class(b, "iris-btn");
    AppLaunchData *d = g_new0(AppLaunchData, 1);
    d->st = st;
    d->label = label;
    d->cmd = cmd;
    d->in_kitty = in_kitty;
    g_signal_connect_data(b, "clicked", G_CALLBACK(on_quick_launch), d, free_closure_data, 0);
    return b;
}

GtkWidget *build_notifications_apps_page(AppState *st) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);

    gtk_box_append(GTK_BOX(page), make_section_title("NOTIFICATIONS (MAKO / DUNST)"));
    GtkWidget *c1 = make_card();

    GtkWidget *nb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *tbtn = gtk_button_new_with_label("Send Test");
    gtk_widget_add_css_class(tbtn, "iris-btn-accent");
    g_signal_connect(tbtn, "clicked", G_CALLBACK(on_test_notif), st);
    GtkWidget *dbtn = gtk_button_new_with_label("Dismiss All");
    gtk_widget_add_css_class(dbtn, "iris-btn");
    g_signal_connect(dbtn, "clicked", G_CALLBACK(on_dismiss_notif), st);
    gtk_box_append(GTK_BOX(nb), tbtn);
    gtk_box_append(GTK_BOX(nb), dbtn);
    gtk_box_append(GTK_BOX(nb), make_edit_btn(st, "mako config", "~/.config/mako/config"));
    gtk_box_append(GTK_BOX(c1), make_setting_row("Notification Controls", "Test, clear, or customize Mako/Dunst styling", nb));
    gtk_box_append(GTK_BOX(page), c1);

    gtk_box_append(GTK_BOX(page), make_section_title("CUSTOM APPS & UTILITIES"));
    GtkWidget *c2 = make_card();

    GtkWidget *ab = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(ab), make_launch_btn(st, "TG Lectures GUI", "~/.local/bin/chrysalis-tg-lectures", false));
    gtk_box_append(GTK_BOX(ab), make_launch_btn(st, "TG Lectures TUI", "~/.local/bin/tg-tui", true));
    gtk_box_append(GTK_BOX(ab), make_launch_btn(st, "btop", "/usr/bin/btop", true));
    gtk_box_append(GTK_BOX(ab), make_launch_btn(st, "Nautilus", "/usr/bin/nautilus", false));
    gtk_box_append(GTK_BOX(c2), make_setting_row("Quick Launch", "Open your installed Chrysalis / Iris tools", ab));
    gtk_box_append(GTK_BOX(page), c2);

    return make_scrolled_page(page);
}

/* ── Page 8: About & Keybindings (Native uname(2) + /proc reads, zero spawns!) ── */
static void read_proc_uptime(char *out, size_t sz) {
    snprintf(out, sz, "Unknown");
    FILE *fp = fopen("/proc/uptime", "r");
    if (!fp) return;
    double secs = 0;
    if (fscanf(fp, "%lf", &secs) == 1) {
        long s = (long)secs;
        long d = s / 86400;
        long h = (s % 86400) / 3600;
        long m = (s % 3600) / 60;
        if (d > 0) snprintf(out, sz, "%ldd %ldh %ldm", d, h, m);
        else snprintf(out, sz, "%ldh %ldm", h, m);
    }
    fclose(fp);
}

static void read_proc_mem(char *out, size_t sz) {
    snprintf(out, sz, "Unknown");
    FILE *fp = fopen("/proc/meminfo", "r");
    if (!fp) return;
    long total_kb = 0, avail_kb = 0;
    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        if (sscanf(line, "MemTotal: %ld kB", &total_kb) == 1) continue;
        if (sscanf(line, "MemAvailable: %ld kB", &avail_kb) == 1) continue;
    }
    fclose(fp);
    if (total_kb > 0) {
        double used_gib = (double)(total_kb - avail_kb) / (1024.0 * 1024.0);
        double tot_gib = (double)total_kb / (1024.0 * 1024.0);
        snprintf(out, sz, "%.2f GiB / %.2f GiB", used_gib, tot_gib);
    }
}

GtkWidget *build_about_keybinds_page(AppState *st) {
    (void)st;
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);

    gtk_box_append(GTK_BOX(page), make_section_title("SYSTEM INFORMATION"));
    GtkWidget *c1 = make_card();

    struct utsname uts;
    char kernel[160] = "Linux";
    if (uname(&uts) == 0) snprintf(kernel, sizeof(kernel), "%s (%s)", uts.release, uts.machine);

    char uptime[64], mem[64];
    read_proc_uptime(uptime, sizeof(uptime));
    read_proc_mem(mem, sizeof(mem));

    GtkWidget *kl = gtk_label_new(kernel);
    GtkWidget *ul = gtk_label_new(uptime);
    GtkWidget *ml = gtk_label_new(mem);
    gtk_widget_add_css_class(kl, "iris-badge");
    gtk_widget_add_css_class(ul, "iris-badge");
    gtk_widget_add_css_class(ml, "iris-badge");

    gtk_box_append(GTK_BOX(c1), make_setting_row("OS & Shell", "Arch Linux · Iris / Chrysalis 0px Rice (C11 + GTK4)", kl));
    gtk_box_append(GTK_BOX(c1), make_setting_row("Uptime", "Read natively from /proc/uptime", ul));
    gtk_box_append(GTK_BOX(c1), make_setting_row("Memory", "Read natively from /proc/meminfo", ml));
    gtk_box_append(GTK_BOX(page), c1);

    gtk_box_append(GTK_BOX(page), make_section_title("KEYBINDINGS REFERENCE"));
    GtkWidget *c2 = make_card();

    const char *binds[][2] = {
        { "Super + Shift + N", "Open Iris Control Center (this app)" },
        { "Super + Space", "Rofi App Launcher (dynamic themed butterfly)" },
        { "Super + Ctrl + Space", "Wallpaper & Dynamic Material You 3 Picker" },
        { "Super + Shift + W", "Random Wallpaper + Instant Theme Sync" },
        { "Super + V", "Clipboard History Picker (cliphist)" },
        { "Super + S / Super + Shift + S", "Region / Fullscreen Screenshot -> Clipboard" },
        { "Super + Return", "Open Kitty Terminal" },
        { "Super + L", "Lock Screen (Hyprlock)" },
        { "Super + Escape", "Power Menu" },
        { "Escape (inside this app)", "Close Iris Control Center" },
    };

    for (size_t i = 0; i < sizeof(binds) / sizeof(binds[0]); i++) {
        GtkWidget *kbd = gtk_label_new(binds[i][0]);
        gtk_widget_add_css_class(kbd, "iris-badge");
        gtk_box_append(GTK_BOX(c2), make_setting_row(binds[i][1], NULL, kbd));
    }
    gtk_box_append(GTK_BOX(page), c2);

    return make_scrolled_page(page);
}
