#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "util.h"

#include <ctype.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

void app_set_status(AppState *st, const char *fmt, ...) {
    if (!st || !st->status_label) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    gtk_label_set_text(st->status_label, buf);
}

bool run_argv_sync(const char *const *argv, char *out_buf, size_t out_sz) {
    gchar *std_out = NULL;
    gint exit_status = 0;
    GError *err = NULL;

    gboolean ok = g_spawn_sync(
        NULL,
        (gchar **)argv,
        NULL,
        G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
        NULL, NULL,
        &std_out,
        NULL,
        &exit_status,
        &err
    );
    if (err) g_error_free(err);

    bool success = ok && (exit_status == 0);
    if (success && std_out && out_buf && out_sz > 0) {
        g_strstrip(std_out);
        if (std_out[0] != '\0') {
            snprintf(out_buf, out_sz, "%s", std_out);
        }
    }
    g_free(std_out);
    return success;
}

bool run_argv_async(const char *const *argv) {
    GError *err = NULL;
    gboolean ok = g_spawn_async(
        NULL,
        (gchar **)argv,
        NULL,
        G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
        NULL, NULL,
        NULL,
        &err
    );
    if (err) g_error_free(err);
    return ok;
}

void open_in_kitty_nvim(const char *path) {
    const char *argv[] = { "kitty", "--title", "Iris Config Editor", "-e", "nvim", path, NULL };
    run_argv_async(argv);
}

void expand_home(const char *rel, char *out, size_t out_sz) {
    const char *home = g_get_home_dir();
    if (!home) home = "/home/btw";
    if (rel[0] == '~' && rel[1] == '/') {
        snprintf(out, out_sz, "%s/%s", home, rel + 2);
    } else if (rel[0] == '/') {
        snprintf(out, out_sz, "%s", rel);
    } else {
        snprintf(out, out_sz, "%s/%s", home, rel);
    }
}

bool read_file_trimmed(const char *path, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return false;
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char tmp[1024];
    size_t max_read = out_sz - 1 < sizeof(tmp) - 1 ? out_sz - 1 : sizeof(tmp) - 1;
    size_t n = fread(tmp, 1, max_read, fp);
    fclose(fp);
    tmp[n] = '\0';
    while (n > 0 && (tmp[n - 1] == '\n' || tmp[n - 1] == '\r' || tmp[n - 1] == ' ' || tmp[n - 1] == '\t')) {
        tmp[--n] = '\0';
    }
    if (n == 0) return false;
    memcpy(out, tmp, n + 1);
    return true;
}

static bool key_matches_boundary(const char *line_trimmed, const char *key) {
    size_t klen = strlen(key);
    if (strncmp(line_trimmed, key, klen) != 0) return false;
    /* If caller already included trailing delimiter (like ' ' or '=' or ':'), accept directly */
    if (klen > 0 && (key[klen - 1] == ' ' || key[klen - 1] == '=' || key[klen - 1] == ':')) {
        return true;
    }
    char next = line_trimmed[klen];
    return next == ' ' || next == '\t' || next == '=' || next == ':' || next == '\0';
}

bool read_config_int(const char *path, const char *key, int *out_val) {
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char line[1024];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (key_matches_boundary(p, key)) {
            p += strlen(key);
            while (*p == ' ' || *p == '\t' || *p == '=' || *p == ':') p++;
            char *endp = NULL;
            long v = strtol(p, &endp, 10);
            if (endp != p) {
                *out_val = (int)v;
                found = true;
                break;
            }
        }
    }
    fclose(fp);
    return found;
}

bool read_config_double(const char *path, const char *key, double *out_val) {
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char line[1024];
    bool found = false;
    while (fgets(line, sizeof(line), fp)) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (key_matches_boundary(p, key)) {
            p += strlen(key);
            while (*p == ' ' || *p == '\t' || *p == '=' || *p == ':') p++;
            char *endp = NULL;
            double v = strtod(p, &endp);
            if (endp != p) {
                *out_val = v;
                found = true;
                break;
            }
        }
    }
    fclose(fp);
    return found;
}

bool read_lua_section_bool(const char *path, const char *section_prefix, bool *out_val) {
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char line[1024];
    bool in_sec = false;
    bool found = false;
    size_t slen = strlen(section_prefix);

    while (fgets(line, sizeof(line), fp)) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!in_sec) {
            if (strncmp(p, section_prefix, slen) == 0 && strchr(p, '{') != NULL) {
                in_sec = true;
            }
        } else {
            if (p[0] == '}') {
                in_sec = false;
            } else if (key_matches_boundary(p, "enabled")) {
                if (strstr(p, "true") != NULL) {
                    *out_val = true;
                    found = true;
                    break;
                } else if (strstr(p, "false") != NULL) {
                    *out_val = false;
                    found = true;
                    break;
                }
            }
        }
    }
    fclose(fp);
    return found;
}

bool read_config_str_after(const char *path, const char *key_prefix, char *out, size_t out_sz) {
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char line[1024];
    bool found = false;
    size_t klen = strlen(key_prefix);
    while (fgets(line, sizeof(line), fp)) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, key_prefix, klen) == 0) {
            p += klen;
            while (*p == ' ' || *p == '\t') p++;
            snprintf(out, out_sz, "%s", p);
            size_t n = strlen(out);
            while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' ' || out[n - 1] == '\t')) {
                out[--n] = '\0';
            }
            found = n > 0;
            break;
        }
    }
    fclose(fp);
    return found;
}

bool update_config_key_line(const char *path, const char *key_prefix, const char *new_line) {
    char resolved[1024];
    const char *target = realpath(path, resolved) ? resolved : path;

    struct stat st;
    bool has_stat = (stat(target, &st) == 0);

    FILE *fp = fopen(target, "r");
    if (!fp) return false;

    char tmp_path[1100];
    snprintf(tmp_path, sizeof(tmp_path), "%s.iris.tmp", target);
    FILE *out = fopen(tmp_path, "w");
    if (!out) {
        fclose(fp);
        return false;
    }

    char line[2048];
    bool replaced = false;

    while (fgets(line, sizeof(line), fp)) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!replaced && key_matches_boundary(p, key_prefix)) {
            size_t indent = (size_t)(p - line);
            if (indent > 0) fwrite(line, 1, indent, out);
            fprintf(out, "%s\n", new_line);
            replaced = true;
        } else {
            fputs(line, out);
        }
    }

    fclose(fp);
    fclose(out);

    if (!replaced) {
        remove(tmp_path);
        return false;
    }
    if (has_stat) chmod(tmp_path, st.st_mode & 0777);
    return rename(tmp_path, target) == 0;
}

bool update_lua_section_bool(const char *path, const char *section_prefix, bool enabled) {
    char resolved[1024];
    const char *target = realpath(path, resolved) ? resolved : path;

    struct stat st;
    bool has_stat = (stat(target, &st) == 0);

    FILE *fp = fopen(target, "r");
    if (!fp) return false;

    char tmp_path[1100];
    snprintf(tmp_path, sizeof(tmp_path), "%s.iris.tmp", target);
    FILE *out = fopen(tmp_path, "w");
    if (!out) {
        fclose(fp);
        return false;
    }

    char line[2048];
    bool in_sec = false;
    bool replaced = false;
    size_t slen = strlen(section_prefix);

    while (fgets(line, sizeof(line), fp)) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!replaced && !in_sec && strncmp(p, section_prefix, slen) == 0 && strchr(p, '{') != NULL) {
            in_sec = true;
            fputs(line, out);
        } else if (in_sec) {
            if (p[0] == '}') {
                in_sec = false;
                fputs(line, out);
            } else if (!replaced && key_matches_boundary(p, "enabled")) {
                size_t indent = (size_t)(p - line);
                if (indent > 0) fwrite(line, 1, indent, out);
                fprintf(out, "enabled = %s,\n", enabled ? "true" : "false");
                replaced = true;
            } else {
                fputs(line, out);
            }
        } else {
            fputs(line, out);
        }
    }

    fclose(fp);
    fclose(out);

    if (!replaced) {
        remove(tmp_path);
        return false;
    }
    if (has_stat) chmod(tmp_path, st.st_mode & 0777);
    return rename(tmp_path, target) == 0;
}

static GdkTexture *texture_from_tight_pixbuf(GdkPixbuf *pb) {
    /* Copy into a freshly allocated tight buffer so rowstride * height is 100% bounds-safe */
    GdkPixbuf *copy = gdk_pixbuf_copy(pb);
    if (!copy) return NULL;

    int w = gdk_pixbuf_get_width(copy);
    int h = gdk_pixbuf_get_height(copy);
    int rowstride = gdk_pixbuf_get_rowstride(copy);
    int n_ch = gdk_pixbuf_get_n_channels(copy);
    gsize byte_len = gdk_pixbuf_get_byte_length(copy);

    GdkMemoryFormat fmt = (n_ch == 4) ? GDK_MEMORY_R8G8B8A8 : GDK_MEMORY_R8G8B8;
    GBytes *bytes = g_bytes_new(gdk_pixbuf_get_pixels(copy), byte_len);
    GdkTexture *tex = gdk_memory_texture_new(w, h, fmt, bytes, (gsize)rowstride);
    g_bytes_unref(bytes);
    g_object_unref(copy);
    return tex;
}

GdkTexture *load_cached_thumb_texture(const char *src_path, int target_w, int target_h) {
    /* Persistent thumbnail cache at ~/.cache/iris-settings/thumbs/<hash>_WxH.jpg */
    char cache_dir[512];
    expand_home("~/.cache/iris-settings/thumbs", cache_dir, sizeof(cache_dir));
    g_mkdir_with_parents(cache_dir, 0755);

    gchar *hash = g_compute_checksum_for_string(G_CHECKSUM_MD5, src_path, -1);
    char thumb_path[1024];
    snprintf(thumb_path, sizeof(thumb_path), "%s/%s_%dx%d.jpg", cache_dir, hash, target_w, target_h);
    g_free(hash);

    struct stat st_src, st_th;
    if (stat(thumb_path, &st_th) == 0 && stat(src_path, &st_src) == 0 && st_th.st_mtime >= st_src.st_mtime) {
        GError *err = NULL;
        GdkPixbuf *cached = gdk_pixbuf_new_from_file(thumb_path, &err);
        if (err) g_error_free(err);
        if (cached) {
            GdkTexture *tex = texture_from_tight_pixbuf(cached);
            g_object_unref(cached);
            return tex;
        }
    }

    /* Decode prescaled near target size to avoid full 4K RAM spike on Celeron N3350 */
    GError *err = NULL;
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_scale(src_path, target_w * 2, target_h * 2, TRUE, &err);
    if (!pb) {
        if (err) g_error_free(err);
        return NULL;
    }

    int sw = gdk_pixbuf_get_width(pb);
    int sh = gdk_pixbuf_get_height(pb);
    if (sw <= 0 || sh <= 0) {
        g_object_unref(pb);
        return NULL;
    }

    double sx = (double)target_w / (double)sw;
    double sy = (double)target_h / (double)sh;
    double scale = sx > sy ? sx : sy;
    int nw = (int)(sw * scale + 0.5);
    int nh = (int)(sh * scale + 0.5);
    if (nw < target_w) nw = target_w;
    if (nh < target_h) nh = target_h;

    GdkPixbuf *scaled = gdk_pixbuf_scale_simple(pb, nw, nh, GDK_INTERP_BILINEAR);
    g_object_unref(pb);
    if (!scaled) return NULL;

    int ox = (nw - target_w) / 2;
    int oy = (nh - target_h) / 2;
    if (ox < 0) ox = 0;
    if (oy < 0) oy = 0;

    GdkPixbuf *cropped = gdk_pixbuf_new_subpixbuf(scaled, ox, oy, target_w, target_h);
    GdkPixbuf *tight = gdk_pixbuf_copy(cropped);
    g_object_unref(cropped);
    g_object_unref(scaled);
    if (!tight) return NULL;

    /* Save JPEG thumbnail to disk cache (ignore errors) */
    GError *save_err = NULL;
    gdk_pixbuf_save(tight, thumb_path, "jpeg", &save_err, "quality", "82", NULL);
    if (save_err) g_error_free(save_err);

    GdkTexture *tex = texture_from_tight_pixbuf(tight);
    g_object_unref(tight);
    return tex;
}

void free_closure_data(gpointer data, GClosure *closure) {
    (void)closure;
    g_free(data);
}

GtkWidget *make_section_title(const char *text) {
    GtkWidget *lbl = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    gtk_widget_add_css_class(lbl, "iris-section-title");
    return lbl;
}

GtkWidget *make_card(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(box, "iris-card");
    return box;
}

GtkWidget *make_setting_row(const char *title, const char *subtitle, GtkWidget *control) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_add_css_class(row, "iris-row");

    GtkWidget *text_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(text_box, TRUE);
    gtk_widget_set_valign(text_box, GTK_ALIGN_CENTER);

    GtkWidget *t = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(t), 0.0f);
    gtk_widget_add_css_class(t, "iris-row-title");
    gtk_box_append(GTK_BOX(text_box), t);

    if (subtitle && subtitle[0] != '\0') {
        GtkWidget *s = gtk_label_new(subtitle);
        gtk_label_set_xalign(GTK_LABEL(s), 0.0f);
        gtk_label_set_wrap(GTK_LABEL(s), TRUE);
        gtk_widget_add_css_class(s, "iris-row-sub");
        gtk_box_append(GTK_BOX(text_box), s);
    }

    gtk_box_append(GTK_BOX(row), text_box);

    if (control) {
        gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
        gtk_box_append(GTK_BOX(row), control);
    }
    return row;
}

GtkWidget *make_scrolled_page(GtkWidget *content) {
    gtk_widget_set_margin_top(content, 18);
    gtk_widget_set_margin_bottom(content, 24);
    gtk_widget_set_margin_start(content, 22);
    gtk_widget_set_margin_end(content, 22);

    GtkWidget *sw = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), content);
    return sw;
}
