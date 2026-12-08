#ifndef IRIS_PAGES_H
#define IRIS_PAGES_H

#include "util.h"

GtkWidget *build_compositor_page(AppState *st);
GtkWidget *build_bar_launcher_page(AppState *st);
GtkWidget *build_audio_display_page(AppState *st);
GtkWidget *build_network_page(AppState *st);
GtkWidget *build_power_boot_page(AppState *st);
GtkWidget *build_notifications_apps_page(AppState *st);
GtkWidget *build_about_keybinds_page(AppState *st);

#endif /* IRIS_PAGES_H */
