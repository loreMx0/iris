#define _POSIX_C_SOURCE 200809L

#include "pages.h"
#include "theme.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *IRIS_CSS =
    "* { font-family: \"Inter\", sans-serif; border-radius: 0px; box-shadow: none; }\n"
    "window { border-radius: 0px; }\n"
    "headerbar { border-bottom: 1px solid alpha(@window_fg_color, 0.12); padding: 0 12px; min-height: 40px; }\n"
    ".iris-sidebar { border-right: 1px solid alpha(@window_fg_color, 0.12); padding: 6px 0; }\n"
    ".iris-nav-row { padding: 7px 14px; border-left: 2px solid transparent; }\n"
    "row:selected .iris-nav-row { border-left: 2px solid @accent_color; background-color: alpha(@window_fg_color, 0.06); }\n"
    ".iris-nav-label { font-weight: 500; font-size: 12.5px; }\n"
    "row:selected .iris-nav-label { font-weight: 600; }\n"
    ".iris-section-title { font-weight: 600; font-size: 11px; letter-spacing: 0.6px; opacity: 0.68; margin-top: 4px; }\n"
    ".iris-card { border: 1px solid alpha(@window_fg_color, 0.12); background-color: alpha(@window_fg_color, 0.025); }\n"
    ".iris-row { padding: 9px 12px; border-bottom: 1px solid alpha(@window_fg_color, 0.08); }\n"
    ".iris-row-title { font-weight: 500; font-size: 12.5px; }\n"
    ".iris-row-sub { font-weight: 400; opacity: 0.65; font-size: 11.5px; }\n"
    ".iris-badge { font-size: 11px; font-weight: 500; padding: 2px 7px; border: 1px solid alpha(@window_fg_color, 0.18); background-color: alpha(@window_fg_color, 0.04); color: @window_fg_color; }\n"
    ".iris-btn { padding: 4px 10px; border: 1px solid alpha(@window_fg_color, 0.16); background-color: alpha(@window_fg_color, 0.04); font-weight: 500; font-size: 12px; }\n"
    ".iris-btn:hover { background-color: alpha(@window_fg_color, 0.10); }\n"
    ".iris-btn-accent { padding: 4px 11px; border: 1px solid @accent_color; background-color: @accent_color; color: @accent_fg_color; font-weight: 600; font-size: 12px; }\n"
    ".iris-btn-danger { padding: 4px 10px; border: 1px solid alpha(@error_color, 0.50); color: @error_color; background-color: alpha(@error_color, 0.08); font-weight: 500; font-size: 12px; }\n"
    ".iris-wall-btn { padding: 5px; border: 1px solid alpha(@window_fg_color, 0.12); background-color: alpha(@window_fg_color, 0.025); }\n"
    ".iris-wall-btn:hover { border-color: @accent_color; background-color: alpha(@window_fg_color, 0.06); }\n"
    ".iris-wall-caption { font-size: 10.5px; font-weight: 400; opacity: 0.72; }\n"
    ".iris-statusbar { border-top: 1px solid alpha(@window_fg_color, 0.12); padding: 5px 12px; background-color: alpha(@window_fg_color, 0.02); }\n"
    ".iris-status-text { font-size: 11px; font-weight: 400; opacity: 0.72; }\n";

typedef struct {
    const char *id;
    const char *title;
    GtkWidget *(*builder)(AppState *st);
} NavItem;

static const NavItem NAV_ITEMS[] = {
    { "theming",    "Theming & Wallpapers", build_theming_page },
    { "compositor", "Compositor & WM",      build_compositor_page },
    { "bar",        "Bar, Rofi & Kitty",    build_bar_launcher_page },
    { "audio",      "Audio & Display",      build_audio_display_page },
    { "network",    "Network & Firewall",   build_network_page },
    { "power",      "Power, ZRAM & Boot",   build_power_boot_page },
    { "notifs",     "Notifications & Apps", build_notifications_apps_page },
    { "about",      "About & Keybinds",     build_about_keybinds_page },
};

static void ensure_page_built(AppState *st, int idx) {
    if (idx < 0 || (size_t)idx >= sizeof(NAV_ITEMS) / sizeof(NAV_ITEMS[0])) return;
    if (st->page_built[idx]) return;
    st->page_built[idx] = true;
    gtk_stack_add_named(st->stack, NAV_ITEMS[idx].builder(st), NAV_ITEMS[idx].id);
}

static void on_nav_selected(GtkListBox *lb, GtkListBoxRow *row, gpointer user_data) {
    (void)lb;
    if (!row) return;
    AppState *st = (AppState *)user_data;
    int idx = gtk_list_box_row_get_index(row);
    if (idx >= 0 && (size_t)idx < sizeof(NAV_ITEMS) / sizeof(NAV_ITEMS[0])) {
        ensure_page_built(st, idx);
        gtk_stack_set_visible_child_name(st->stack, NAV_ITEMS[idx].id);
        app_set_status(st, "%s", NAV_ITEMS[idx].title);
    }
}

static gboolean on_key_pressed(GtkEventControllerKey *ctrl, guint keyval, guint keycode, GdkModifierType mods, gpointer user_data) {
    (void)ctrl;
    (void)keycode;
    (void)mods;
    if (keyval == GDK_KEY_Escape) {
        AppState *st = (AppState *)user_data;
        gtk_window_close(st->win);
        return TRUE;
    }
    return FALSE;
}

static void on_activate(GtkApplication *app, gpointer user_data) {
    AppState *st = (AppState *)user_data;
    GtkWindow *existing = gtk_application_get_active_window(app);
    if (existing) {
        gtk_window_present(existing);
        return;
    }

    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, IRIS_CSS);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION
    );
    g_object_unref(css);

    GtkWidget *win = gtk_application_window_new(app);
    st->win = GTK_WINDOW(win);
    gtk_window_set_title(GTK_WINDOW(win), "Iris Control Center");
    gtk_window_set_default_size(GTK_WINDOW(win), 1060, 680);

    GtkEventController *key_ctrl = gtk_event_controller_key_new();
    g_signal_connect(key_ctrl, "key-pressed", G_CALLBACK(on_key_pressed), st);
    gtk_widget_add_controller(win, key_ctrl);

    GtkWidget *header = gtk_header_bar_new();
    GtkWidget *brand = gtk_label_new("IRIS CONTROL CENTER");
    gtk_widget_add_css_class(brand, "iris-section-title");
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(header), brand);
    gtk_window_set_titlebar(GTK_WINDOW(win), header);

    GtkWidget *root_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *body_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_vexpand(body_hbox, TRUE);

    /* Left Sidebar */
    GtkWidget *sidebar = gtk_list_box_new();
    gtk_widget_set_size_request(sidebar, 224, -1);
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(sidebar), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(sidebar, "iris-sidebar");

    for (size_t i = 0; i < sizeof(NAV_ITEMS) / sizeof(NAV_ITEMS[0]); i++) {
        GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_add_css_class(row_box, "iris-nav-row");
        GtkWidget *lbl = gtk_label_new(NAV_ITEMS[i].title);
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_widget_add_css_class(lbl, "iris-nav-label");
        gtk_box_append(GTK_BOX(row_box), lbl);
        gtk_list_box_append(GTK_LIST_BOX(sidebar), row_box);
    }

    gtk_box_append(GTK_BOX(body_hbox), sidebar);

    /* Right Content Stack — pages 1..7 built lazily on first selection for <50ms startup */
    GtkWidget *stack = gtk_stack_new();
    st->stack = GTK_STACK(stack);
    gtk_widget_set_hexpand(stack, TRUE);
    gtk_widget_set_vexpand(stack, TRUE);
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_NONE);

    ensure_page_built(st, 0);

    gtk_box_append(GTK_BOX(body_hbox), stack);
    gtk_box_append(GTK_BOX(root_vbox), body_hbox);

    /* Status Bar */
    GtkWidget *sbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(sbar, "iris-statusbar");
    GtkWidget *slbl = gtk_label_new("Ready · Press Esc to close · Super+Shift+N to launch");
    gtk_label_set_xalign(GTK_LABEL(slbl), 0.0f);
    gtk_widget_add_css_class(slbl, "iris-status-text");
    st->status_label = GTK_LABEL(slbl);
    gtk_box_append(GTK_BOX(sbar), slbl);
    gtk_box_append(GTK_BOX(root_vbox), sbar);

    g_signal_connect(sidebar, "row-selected", G_CALLBACK(on_nav_selected), st);
    gtk_list_box_select_row(GTK_LIST_BOX(sidebar), gtk_list_box_get_row_at_index(GTK_LIST_BOX(sidebar), 0));

    gtk_window_set_child(GTK_WINDOW(win), root_vbox);
    gtk_window_present(GTK_WINDOW(win));
}

int main(int argc, char **argv) {
    AppState *st = g_new0(AppState, 1);
    snprintf(st->selected_mode, sizeof(st->selected_mode), "dark");
    snprintf(st->selected_scheme, sizeof(st->selected_scheme), "tonal-spot");

    GtkApplication *app = gtk_application_new("dev.iris.settings", G_APPLICATION_DEFAULT_FLAGS);
    st->app = app;
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), st);

    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    g_free(st);
    return status;
}
