#define _POSIX_C_SOURCE 200809L

#include "theme.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *SCHEME_NAMES[] = {
    "tonal-spot",
    "vibrant",
    "expressive",
    "fidelity",
    "content",
    "neutral",
    NULL
};

static const char *KITTY_THEMES[] = {
    "chrysalis-colors.conf",
    "catppuccin-mocha.conf",
    "silksong.conf",
    "death-stranding.conf",
    "red-white-light.conf",
    NULL
};

typedef struct {
    AppState   *st;
    GtkFlowBox *flow;
    GtkWidget  *load_more_btn;
    GtkLabel   *count_label;
    GtkWidget  *search_entry;
    GPtrArray  *all_paths;     /* owned gchar* full paths, sorted */
    GPtrArray  *filtered;      /* borrowed gchar* pointers */
    guint       shown_count;
    guint       batch_end;
    guint       idle_id;
} GalleryState;

static bool is_image_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    return strcasecmp(dot, ".jpg") == 0 ||
           strcasecmp(dot, ".jpeg") == 0 ||
           strcasecmp(dot, ".png") == 0 ||
           strcasecmp(dot, ".webp") == 0;
}

static void update_mode_button_styles(AppState *st) {
    const char *modes[] = { "dark", "light", "auto", "toggle" };
    for (int i = 0; i < 4; i++) {
        if (!st->mode_btns[i]) continue;
        if (strcmp(st->selected_mode, modes[i]) == 0) {
            gtk_widget_remove_css_class(st->mode_btns[i], "iris-btn");
            gtk_widget_add_css_class(st->mode_btns[i], "iris-btn-accent");
        } else {
            gtk_widget_remove_css_class(st->mode_btns[i], "iris-btn-accent");
            gtk_widget_add_css_class(st->mode_btns[i], "iris-btn");
        }
    }
}

static void run_theme_sync(AppState *st, const char *wallpaper_opt, const char *mode_opt, const char *scheme_opt, bool random_wall) {
    char bin_path[512];
    expand_home("~/.local/bin/theme-sync", bin_path, sizeof(bin_path));

    const char *argv[10];
    int idx = 0;
    argv[idx++] = bin_path;
    if (random_wall) {
        argv[idx++] = "--random";
    } else if (!wallpaper_opt) {
        argv[idx++] = "--auto";
    }
    if (mode_opt && mode_opt[0]) {
        argv[idx++] = "--mode";
        argv[idx++] = mode_opt;
    }
    if (scheme_opt && scheme_opt[0]) {
        argv[idx++] = "--scheme";
        argv[idx++] = scheme_opt;
    }
    if (wallpaper_opt && wallpaper_opt[0]) {
        argv[idx++] = wallpaper_opt;
    }
    argv[idx] = NULL;

    run_argv_async(argv);
    if (wallpaper_opt) {
        const char *base = strrchr(wallpaper_opt, '/');
        app_set_status(st, "Applying wallpaper & syncing palette: %s", base ? base + 1 : wallpaper_opt);
        if (st->current_wall_label) {
            gtk_label_set_text(st->current_wall_label, base ? base + 1 : wallpaper_opt);
        }
    } else if (random_wall) {
        app_set_status(st, "Applying random wallpaper & re-syncing all surfaces...");
    } else {
        app_set_status(st, "Re-syncing Material You 3 theme (%s / %s)...",
                       st->selected_mode[0] ? st->selected_mode : "dark",
                       st->selected_scheme[0] ? st->selected_scheme : "tonal-spot");
    }
}

typedef struct {
    AppState *st;
    char      mode[16];
} ModeBtnData;

static void on_mode_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    ModeBtnData *d = (ModeBtnData *)user_data;
    if (strcmp(d->mode, "toggle") == 0) {
        /* Flip between dark and light without ever persisting literal "toggle" */
        if (strcmp(d->st->selected_mode, "light") == 0) {
            snprintf(d->st->selected_mode, sizeof(d->st->selected_mode), "dark");
        } else {
            snprintf(d->st->selected_mode, sizeof(d->st->selected_mode), "light");
        }
    } else {
        snprintf(d->st->selected_mode, sizeof(d->st->selected_mode), "%s", d->mode);
    }
    update_mode_button_styles(d->st);
    run_theme_sync(d->st, NULL, d->st->selected_mode, d->st->selected_scheme, false);
}

static void on_scheme_changed(GtkDropDown *dd, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    AppState *st = (AppState *)user_data;
    guint sel = gtk_drop_down_get_selected(dd);
    if (sel < 6) {
        snprintf(st->selected_scheme, sizeof(st->selected_scheme), "%s", SCHEME_NAMES[sel]);
        run_theme_sync(st, NULL, st->selected_mode, st->selected_scheme, false);
    }
}

static void on_random_wall_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *st = (AppState *)user_data;
    run_theme_sync(st, NULL, st->selected_mode, st->selected_scheme, true);
}

static void on_resync_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *st = (AppState *)user_data;
    run_theme_sync(st, NULL, st->selected_mode, st->selected_scheme, false);
}

static void on_open_wall_dir(GtkButton *btn, gpointer user_data) {
    (void)btn;
    (void)user_data;
    char dir[512];
    expand_home("~/Pictures/wallpapers", dir, sizeof(dir));
    const char *argv[] = { "xdg-open", dir, NULL };
    run_argv_async(argv);
}

typedef struct {
    AppState *st;
    char     *path;
} WallClickData;

static void wall_click_data_free(gpointer data, GClosure *closure) {
    (void)closure;
    WallClickData *d = (WallClickData *)data;
    g_free(d->path);
    g_free(d);
}

static void on_wall_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    WallClickData *d = (WallClickData *)user_data;
    run_theme_sync(d->st, d->path, d->st->selected_mode, d->st->selected_scheme, false);
}

static void on_kitty_theme_changed(GtkDropDown *dd, GParamSpec *pspec, gpointer user_data) {
    (void)pspec;
    AppState *st = (AppState *)user_data;
    guint sel = gtk_drop_down_get_selected(dd);
    if (sel >= 5) return;

    char conf_path[512];
    expand_home("~/.config/kitty/kitty.conf", conf_path, sizeof(conf_path));
    char new_line[256];
    snprintf(new_line, sizeof(new_line), "include %s", KITTY_THEMES[sel]);

    if (update_config_key_line(conf_path, "include ", new_line)) {
        const char *argv[] = { "pkill", "-USR1", "-x", "kitty", NULL };
        run_argv_async(argv);
        app_set_status(st, "Switched Kitty theme -> %s (reloaded live)", KITTY_THEMES[sel]);
    } else {
        app_set_status(st, "Could not find include line in kitty.conf");
    }
}

/* ── Incremental Non-Blocking Wallpaper Gallery (1 thumbnail per idle tick + disk cache) ── */
static gint cmp_gstr_ptr(gconstpointer a, gconstpointer b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    const char *ba = strrchr(sa, '/');
    const char *bb = strrchr(sb, '/');
    return g_ascii_strcasecmp(ba ? ba + 1 : sa, bb ? bb + 1 : sb);
}

static bool contains_icase(const char *hay, const char *needle) {
    if (!needle || needle[0] == '\0') return true;
    gchar *lh = g_utf8_strdown(hay, -1);
    gchar *ln = g_utf8_strdown(needle, -1);
    bool match = (strstr(lh, ln) != NULL);
    g_free(lh);
    g_free(ln);
    return match;
}

static gboolean gallery_idle_step(gpointer user_data) {
    GalleryState *gs = (GalleryState *)user_data;
    if (gs->shown_count >= gs->batch_end || gs->shown_count >= gs->filtered->len) {
        gs->idle_id = 0;
        bool has_more = gs->shown_count < gs->filtered->len;
        gtk_widget_set_visible(gs->load_more_btn, has_more);
        char cbuf[128];
        snprintf(cbuf, sizeof(cbuf), "Showing %u of %u wallpapers", gs->shown_count, gs->filtered->len);
        gtk_label_set_text(gs->count_label, cbuf);
        return G_SOURCE_REMOVE;
    }

    const char *full = (const char *)g_ptr_array_index(gs->filtered, gs->shown_count);
    const char *base = strrchr(full, '/');
    const char *name = base ? base + 1 : full;

    GtkWidget *btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "iris-wall-btn");

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GdkTexture *tex = load_cached_thumb_texture(full, 176, 99);
    if (tex) {
        GtkWidget *pic = gtk_picture_new_for_paintable(GDK_PAINTABLE(tex));
        gtk_widget_set_size_request(pic, 176, 99);
        gtk_picture_set_can_shrink(GTK_PICTURE(pic), TRUE);
        gtk_box_append(GTK_BOX(vbox), pic);
        g_object_unref(tex);
    }

    GtkWidget *lbl = gtk_label_new(name);
    gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(lbl), 22);
    gtk_widget_add_css_class(lbl, "iris-wall-caption");
    gtk_box_append(GTK_BOX(vbox), lbl);

    gtk_button_set_child(GTK_BUTTON(btn), vbox);

    WallClickData *wd = g_new0(WallClickData, 1);
    wd->st = gs->st;
    wd->path = g_strdup(full);
    g_signal_connect_data(btn, "clicked", G_CALLBACK(on_wall_clicked), wd, wall_click_data_free, 0);

    gtk_flow_box_append(gs->flow, btn);
    gs->shown_count++;
    return G_SOURCE_CONTINUE;
}

static void gallery_rebuild(GalleryState *gs) {
    if (gs->idle_id > 0) {
        g_source_remove(gs->idle_id);
        gs->idle_id = 0;
    }
    GtkWidget *child = gtk_widget_get_first_child(GTK_WIDGET(gs->flow));
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_flow_box_remove(gs->flow, child);
        child = next;
    }

    g_ptr_array_set_size(gs->filtered, 0);
    const char *query = gtk_editable_get_text(GTK_EDITABLE(gs->search_entry));
    for (guint i = 0; i < gs->all_paths->len; i++) {
        char *p = (char *)g_ptr_array_index(gs->all_paths, i);
        const char *base = strrchr(p, '/');
        if (contains_icase(base ? base + 1 : p, query)) {
            g_ptr_array_add(gs->filtered, p);
        }
    }

    gs->shown_count = 0;
    gs->batch_end = 24;
    gs->idle_id = g_idle_add(gallery_idle_step, gs);
}

static void on_gallery_search(GtkSearchEntry *se, gpointer user_data) {
    (void)se;
    gallery_rebuild((GalleryState *)user_data);
}

static void on_gallery_load_more(GtkButton *btn, gpointer user_data) {
    (void)btn;
    GalleryState *gs = (GalleryState *)user_data;
    gs->batch_end += 24;
    if (gs->idle_id == 0) {
        gs->idle_id = g_idle_add(gallery_idle_step, gs);
    }
}

static void gallery_state_destroy(gpointer data) {
    GalleryState *gs = (GalleryState *)data;
    if (gs->idle_id > 0) g_source_remove(gs->idle_id);
    if (gs->filtered) g_ptr_array_free(gs->filtered, TRUE);
    if (gs->all_paths) g_ptr_array_free(gs->all_paths, TRUE);
    g_free(gs);
}

static void scan_all_wallpapers(GalleryState *gs) {
    char wall_dir[512];
    expand_home("~/Pictures/wallpapers", wall_dir, sizeof(wall_dir));
    DIR *dp = opendir(wall_dir);
    if (!dp) return;

    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        if (de->d_name[0] == '.') continue;
        if (!is_image_ext(de->d_name)) continue;
        char full[1024];
        snprintf(full, sizeof(full), "%s/%s", wall_dir, de->d_name);
        g_ptr_array_add(gs->all_paths, g_strdup(full));
    }
    closedir(dp);
    if (gs->all_paths->len > 1) {
        g_ptr_array_sort(gs->all_paths, cmp_gstr_ptr);
    }
}

GtkWidget *build_theming_page(AppState *st) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);

    gtk_box_append(GTK_BOX(page), make_section_title("DYNAMIC MATERIAL YOU 3 ENGINE (MATUGEN)"));
    GtkWidget *card1 = make_card();

    /* Current Wallpaper row (fallback preserved if file absent) */
    char cur_wall[512] = "Not set";
    char cache_file[512];
    expand_home("~/.cache/current_wallpaper", cache_file, sizeof(cache_file));
    if (!read_file_trimmed(cache_file, cur_wall, sizeof(cur_wall))) {
        expand_home("~/.cache/chrysalis/current_wallpaper", cache_file, sizeof(cache_file));
        read_file_trimmed(cache_file, cur_wall, sizeof(cur_wall));
    }
    const char *base_wall = strrchr(cur_wall, '/');
    GtkWidget *cw_lbl = gtk_label_new(base_wall ? base_wall + 1 : cur_wall);
    gtk_label_set_ellipsize(GTK_LABEL(cw_lbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(cw_lbl), 34);
    gtk_widget_add_css_class(cw_lbl, "iris-badge");
    st->current_wall_label = GTK_LABEL(cw_lbl);
    gtk_box_append(GTK_BOX(card1), make_setting_row(
        "Active Wallpaper",
        "Drives Waybar, Hyprland, Niri, Openbox, Rofi, Kitty, Mako, Dunst, Btop & GTK 3/4",
        cw_lbl
    ));

    /* Color Mode buttons with live active highlight */
    GtkWidget *mode_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    const char *modes[] = { "dark", "light", "auto", "toggle" };
    const char *labels[] = { "Dark", "Light", "Auto", "Toggle" };
    for (int i = 0; i < 4; i++) {
        GtkWidget *b = gtk_button_new_with_label(labels[i]);
        st->mode_btns[i] = b;
        ModeBtnData *md = g_new0(ModeBtnData, 1);
        md->st = st;
        snprintf(md->mode, sizeof(md->mode), "%s", modes[i]);
        g_signal_connect_data(b, "clicked", G_CALLBACK(on_mode_clicked), md, free_closure_data, 0);
        gtk_box_append(GTK_BOX(mode_box), b);
    }
    update_mode_button_styles(st);
    gtk_box_append(GTK_BOX(card1), make_setting_row(
        "Color Mode",
        "Switch Material You 3 tone polarity across all synced desktop surfaces",
        mode_box
    ));

    /* Scheme Flavor dropdown */
    GtkWidget *scheme_dd = gtk_drop_down_new_from_strings(SCHEME_NAMES);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(scheme_dd), 0);
    g_signal_connect(scheme_dd, "notify::selected", G_CALLBACK(on_scheme_changed), st);
    gtk_box_append(GTK_BOX(card1), make_setting_row(
        "Palette Scheme Flavor",
        "Matugen color extraction algorithm (tonal-spot, vibrant, expressive, fidelity, content, neutral)",
        scheme_dd
    ));

    /* Quick Actions row */
    GtkWidget *act_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *rnd_btn = gtk_button_new_with_label("Random Wallpaper");
    gtk_widget_add_css_class(rnd_btn, "iris-btn-accent");
    g_signal_connect(rnd_btn, "clicked", G_CALLBACK(on_random_wall_clicked), st);

    GtkWidget *sync_btn = gtk_button_new_with_label("Re-Sync All");
    gtk_widget_add_css_class(sync_btn, "iris-btn");
    g_signal_connect(sync_btn, "clicked", G_CALLBACK(on_resync_clicked), st);

    GtkWidget *dir_btn = gtk_button_new_with_label("Open Folder");
    gtk_widget_add_css_class(dir_btn, "iris-btn");
    g_signal_connect(dir_btn, "clicked", G_CALLBACK(on_open_wall_dir), st);

    gtk_box_append(GTK_BOX(act_box), rnd_btn);
    gtk_box_append(GTK_BOX(act_box), sync_btn);
    gtk_box_append(GTK_BOX(act_box), dir_btn);
    gtk_box_append(GTK_BOX(card1), make_setting_row(
        "Quick Theme Actions",
        "Randomize wallpaper or force-regenerate every color file",
        act_box
    ));

    /* Kitty preset override — read actual active include from kitty.conf */
    GtkWidget *kitty_dd = gtk_drop_down_new_from_strings(KITTY_THEMES);
    char kconf[512], kinc[128] = "";
    expand_home("~/.config/kitty/kitty.conf", kconf, sizeof(kconf));
    guint active_kitty = 0;
    if (read_config_str_after(kconf, "include ", kinc, sizeof(kinc))) {
        for (guint i = 0; i < 5; i++) {
            if (strcmp(kinc, KITTY_THEMES[i]) == 0) {
                active_kitty = i;
                break;
            }
        }
    }
    gtk_drop_down_set_selected(GTK_DROP_DOWN(kitty_dd), active_kitty);
    g_signal_connect(kitty_dd, "notify::selected", G_CALLBACK(on_kitty_theme_changed), st);
    gtk_box_append(GTK_BOX(card1), make_setting_row(
        "Kitty Color Preset",
        "Use dynamic Chrysalis colors or override with a static terminal palette",
        kitty_dd
    ));

    gtk_box_append(GTK_BOX(page), card1);

    /* 2. Searchable, Incrementally Loaded Wallpaper Gallery */
    GtkWidget *gal_hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *gal_title = make_section_title("WALLPAPER GALLERY (CLICK TO APPLY & RE-THEME)");
    gtk_widget_set_hexpand(gal_title, TRUE);
    gtk_widget_set_valign(gal_title, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(gal_hdr), gal_title);

    GtkWidget *search = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(search), "Filter wallpapers...");
    gtk_widget_set_size_request(search, 220, -1);
    gtk_box_append(GTK_BOX(gal_hdr), search);
    gtk_box_append(GTK_BOX(page), gal_hdr);

    GtkWidget *flow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 10);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 4);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 2);
    st->wallpaper_flow = flow;
    gtk_box_append(GTK_BOX(page), flow);

    GtkWidget *gal_ftr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *cnt_lbl = gtk_label_new("Scanning wallpapers...");
    gtk_widget_add_css_class(cnt_lbl, "iris-row-sub");
    gtk_widget_set_hexpand(cnt_lbl, TRUE);
    gtk_label_set_xalign(GTK_LABEL(cnt_lbl), 0.0f);
    gtk_box_append(GTK_BOX(gal_ftr), cnt_lbl);

    GtkWidget *more_btn = gtk_button_new_with_label("Load More (+24)");
    gtk_widget_add_css_class(more_btn, "iris-btn");
    gtk_widget_set_visible(more_btn, FALSE);
    gtk_box_append(GTK_BOX(gal_ftr), more_btn);
    gtk_box_append(GTK_BOX(page), gal_ftr);

    GalleryState *gs = g_new0(GalleryState, 1);
    gs->st = st;
    gs->flow = GTK_FLOW_BOX(flow);
    gs->load_more_btn = more_btn;
    gs->count_label = GTK_LABEL(cnt_lbl);
    gs->search_entry = search;
    gs->all_paths = g_ptr_array_new_with_free_func(g_free);
    gs->filtered = g_ptr_array_new();

    g_object_set_data_full(G_OBJECT(page), "gallery-state", gs, gallery_state_destroy);
    g_signal_connect(search, "search-changed", G_CALLBACK(on_gallery_search), gs);
    g_signal_connect(more_btn, "clicked", G_CALLBACK(on_gallery_load_more), gs);

    scan_all_wallpapers(gs);
    gallery_rebuild(gs);

    return make_scrolled_page(page);
}
