#ifndef IRIS_UTIL_H
#define IRIS_UTIL_H

#include <gtk/gtk.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    GtkApplication *app;
    GtkWindow      *win;
    GtkLabel       *status_label;
    GtkStack       *stack;
    GtkWidget      *wallpaper_flow;
    GtkLabel       *current_wall_label;
    GtkWidget      *mode_btns[4];
    char            selected_mode[32];
    char            selected_scheme[32];
    bool            page_built[8];
} AppState;

/* Status bar helper */
void app_set_status(AppState *st, const char *fmt, ...);

/* Safe subprocess helpers (argv-based, preserves caller fallback on failure) */
bool run_argv_sync(const char *const *argv, char *out_buf, size_t out_sz);
bool run_argv_async(const char *const *argv);
void open_in_kitty_nvim(const char *path);

/* Path & file helpers */
void expand_home(const char *rel, char *out, size_t out_sz);
bool read_file_trimmed(const char *path, char *out, size_t out_sz);
bool read_config_int(const char *path, const char *key, int *out_val);
bool read_config_double(const char *path, const char *key, double *out_val);
bool read_lua_section_bool(const char *path, const char *section_prefix, bool *out_val);
bool read_config_str_after(const char *path, const char *key_prefix, char *out, size_t out_sz);
bool update_config_key_line(const char *path, const char *key_prefix, const char *new_line);
bool update_lua_section_bool(const char *path, const char *section_prefix, bool enabled);

/* Safe memory-tight cached thumbnail loader (zero OOB reads) */
GdkTexture *load_cached_thumb_texture(const char *src_path, int target_w, int target_h);
void free_closure_data(gpointer data, GClosure *closure);

/* UI layout helpers */
GtkWidget *make_section_title(const char *text);
GtkWidget *make_card(void);
GtkWidget *make_setting_row(const char *title, const char *subtitle, GtkWidget *control);
GtkWidget *make_scrolled_page(GtkWidget *content);

#endif /* IRIS_UTIL_H */
