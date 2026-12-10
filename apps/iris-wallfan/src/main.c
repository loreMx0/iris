/*
 * iris-wallfan — Ultra-fast, memory-efficient native C + GTK3 + gtk-layer-shell + Cairo
 * Fan-blade wallpaper switcher (inspired by skwd-wall / dhrruvsharma/shell).
 *
 * - 0 MB RAM when closed (on-demand Wayland OVERLAY layer toggle via flock)
 * - Right-anchored 980px Wayland surface + cached vignette (half pixel bandwidth, zero per-frame radial gradient)
 * - Wayland VSync-paced tick callback + adaptive CAIRO_FILTER_FAST/BILINEAR for smooth 60fps on Celeron N3350
 * - Bounded 15-surface LRU Cairo cache + fast JPEG disk thumbnails (~/Pictures/wallpapers + live-wallpapers)
 * - Auto-syncs accent/surface colors and active wallpaper from ~/.cache/chrysalis/palette.json
 * - Controls: Scroll / Up / Down / Left / Right / j / k, Enter / Click, Tab (filter), r (random), Esc / q
 */

#include <cairo.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <gdk/gdkkeysyms.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib-unix.h>
#include <gtk-layer-shell.h>
#include <gtk/gtk.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define PANEL_WIDTH         680
#define THUMB_W             360
#define THUMB_H             202
#define MAX_CACHED_SURFACES 15
#define VISIBLE_HALF        3
#define DEG2RAD(d)          ((d) * M_PI / 180.0)

typedef enum {
    FILTER_ALL = 0,
    FILTER_STATIC = 1,
    FILTER_LIVE = 2
} FilterMode;

typedef struct {
    char *path;
    char *label;
    char *thumb_path;
    bool is_live;
    cairo_surface_t *surface;
    bool loading;
    bool failed;
    uint64_t last_used;
} WallItem;

typedef struct {
    double r, g, b;
} RGB;

typedef struct {
    GtkWidget *win;
    GtkWidget *area;

    WallItem *all_items;
    size_t all_count;
    size_t all_cap;

    size_t *view_idx;
    size_t view_count;
    FilterMode filter;

    int target_pos;
    double cur_pos;
    double open_anim;       /* 0.0 -> 1.0 fan-open animation */
    int hover_offset;       /* -99 = none, else -VISIBLE_HALF..+VISIBLE_HALF */
    bool animating;
    guint tick_id;
    gint64 last_frame_us;
    uint64_t use_tick;
    double scroll_accum;

    /* Geometry cached on draw for hit-testing */
    double hub_cx, hub_cy;
    double hub_r;
    double r_inner, r_outer, r_outer_active;
    double blade_step_deg, blade_span_deg;
    double cap_x, cap_y, cap_w, cap_h;

    /* Cached pre-rendered vignette & Pango resources */
    cairo_surface_t *vig_surface;
    int vig_w, vig_h;
    PangoFontDescription *font_live;
    PangoFontDescription *font_cap;
    PangoFontDescription *font_hub_num;
    PangoFontDescription *font_hub_tot;
    PangoFontDescription *font_hub_filter;

    /* Dynamic Chrysalis palette & active wallpaper */
    RGB col_surface;
    RGB col_primary;
    RGB col_fg;
    RGB col_muted;
    char active_wallpaper[600];

    char cache_dir[512];
    char home_dir[512];

    /* Async thumbnail loader */
    pthread_t loader_thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    bool stop_loader;
    bool loader_started;
    pid_t active_ffmpeg_pid;

    /* Instance lock */
    int lock_fd;
    char lock_path[512];
} App;

typedef struct {
    App *app;
    size_t item_idx;
    GdkPixbuf *pixbuf;
} ThumbDoneMsg;

static App g_app;

/* ── Utilities ─────────────────────────────────────────────────────────── */

static uint64_t fnv1a64(const char *s) {
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h;
}

static void mkdir_p(const char *path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    if (len == 0) return;
    if (tmp[len - 1] == '/') tmp[len - 1] = '\0';
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

static bool parse_hex_color(const char *hex, RGB *out) {
    if (!hex) return false;
    if (*hex == '#') hex++;
    if (strlen(hex) < 6) return false;
    char buf[7];
    memcpy(buf, hex, 6);
    buf[6] = '\0';
    char *end = NULL;
    unsigned long v = strtoul(buf, &end, 16);
    if (!end || *end != '\0') return false;
    out->r = ((v >> 16) & 0xFF) / 255.0;
    out->g = ((v >> 8) & 0xFF) / 255.0;
    out->b = (v & 0xFF) / 255.0;
    return true;
}

static void load_chrysalis_palette(App *app) {
    app->col_surface = (RGB){ 0.075, 0.078, 0.086 };
    app->col_primary = (RGB){ 0.722, 0.796, 0.745 };
    app->col_fg      = (RGB){ 0.945, 0.945, 0.955 };
    app->col_muted   = (RGB){ 0.620, 0.640, 0.660 };
    app->active_wallpaper[0] = '\0';

    char ppath[600];
    snprintf(ppath, sizeof(ppath), "%s/.cache/chrysalis/palette.json", app->home_dir);
    FILE *f = fopen(ppath, "r");
    if (!f) return;

    char *buf = malloc(32768);
    if (!buf) {
        fclose(f);
        return;
    }
    size_t n = fread(buf, 1, 32767, f);
    fclose(f);
    buf[n] = '\0';

    const char *keys[] = { "\"primary\"", "\"surface\"" };
    RGB *targets[] = { &app->col_primary, &app->col_surface };
    for (int i = 0; i < 2; i++) {
        char *pos = strstr(buf, keys[i]);
        if (!pos) continue;
        char *hash = strchr(pos, '#');
        if (hash && (hash - pos) < 40) {
            parse_hex_color(hash, targets[i]);
        }
    }

    char *wpos = strstr(buf, "\"wallpaper\"");
    if (wpos) {
        char *colon = strchr(wpos, ':');
        if (colon) {
            char *q1 = strchr(colon, '"');
            if (q1) {
                char *q2 = strchr(q1 + 1, '"');
                if (q2 && q2 > q1 + 1) {
                    size_t wlen = (size_t)(q2 - (q1 + 1));
                    if (wlen >= sizeof(app->active_wallpaper)) {
                        wlen = sizeof(app->active_wallpaper) - 1;
                    }
                    memcpy(app->active_wallpaper, q1 + 1, wlen);
                    app->active_wallpaper[wlen] = '\0';
                }
            }
        }
    }
    free(buf);
}

static bool has_ext(const char *name, const char *const *exts) {
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    for (int i = 0; exts[i]; i++) {
        if (strcasecmp(dot, exts[i]) == 0) return true;
    }
    return false;
}

static char *clean_label(const char *filename) {
    const char *dot = strrchr(filename, '.');
    size_t len = dot ? (size_t)(dot - filename) : strlen(filename);
    if (len > 48) len = 48;
    char *out = malloc(len + 1);
    if (!out) return NULL;
    for (size_t i = 0; i < len; i++) {
        char c = filename[i];
        out[i] = (c == '_' || c == '-') ? ' ' : c;
    }
    out[len] = '\0';
    return out;
}

static int cmp_wall_items(const void *a, const void *b) {
    const WallItem *wa = (const WallItem *)a;
    const WallItem *wb = (const WallItem *)b;
    if (wa->is_live != wb->is_live) return wa->is_live ? -1 : 1; /* Live wallpapers first */
    return strcasecmp(wa->label, wb->label);
}

static void add_wall_item(App *app, const char *fullpath, const char *fname, bool is_live) {
    struct stat st;
    if (stat(fullpath, &st) != 0 || !S_ISREG(st.st_mode)) return;

    if (app->all_count >= app->all_cap) {
        size_t ncap = app->all_cap ? app->all_cap * 2 : 64;
        WallItem *ni = realloc(app->all_items, ncap * sizeof(WallItem));
        if (!ni) return;
        app->all_items = ni;
        app->all_cap = ncap;
    }

    char keysrc[768];
    snprintf(keysrc, sizeof(keysrc), "%s:%lld", fullpath, (long long)st.st_mtime);
    uint64_t h = fnv1a64(keysrc);

    char tpath[640];
    snprintf(tpath, sizeof(tpath), "%s/%016llx.jpg", app->cache_dir, (unsigned long long)h);

    char *p_dup = strdup(fullpath);
    char *l_dup = clean_label(fname);
    char *t_dup = strdup(tpath);
    if (!p_dup || !l_dup || !t_dup) {
        free(p_dup);
        free(l_dup);
        free(t_dup);
        return;
    }

    WallItem *it = &app->all_items[app->all_count++];
    memset(it, 0, sizeof(*it));
    it->path = p_dup;
    it->label = l_dup;
    it->thumb_path = t_dup;
    it->is_live = is_live;
}

static void scan_dir(App *app, const char *dir, const char *const *exts, bool is_live, int depth) {
    if (depth > 2) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char full[700];
        snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            scan_dir(app, full, exts, is_live, depth + 1);
        } else if (S_ISREG(st.st_mode) && has_ext(ent->d_name, exts)) {
            add_wall_item(app, full, ent->d_name, is_live);
        }
    }
    closedir(d);
}

static bool scan_wallpapers(App *app) {
    static const char *const IMG_EXTS[] = { ".jpg", ".jpeg", ".png", ".webp", NULL };
    static const char *const VID_EXTS[] = { ".mp4", ".webm", ".mkv", ".mov", ".gif", NULL };

    char static_dir[600], live_dir[600];
    snprintf(static_dir, sizeof(static_dir), "%s/Pictures/wallpapers", app->home_dir);
    snprintf(live_dir, sizeof(live_dir), "%s/Pictures/live-wallpapers", app->home_dir);

    scan_dir(app, live_dir, VID_EXTS, true, 0);
    scan_dir(app, static_dir, IMG_EXTS, false, 0);

    if (app->all_count > 1) {
        qsort(app->all_items, app->all_count, sizeof(WallItem), cmp_wall_items);
    }
    app->view_idx = calloc(app->all_count ? app->all_count : 1, sizeof(size_t));
    return app->view_idx != NULL;
}

static void rebuild_filter(App *app, bool match_active) {
    if (!app->view_idx) return;
    pthread_mutex_lock(&app->lock);
    app->view_count = 0;
    for (size_t i = 0; i < app->all_count; i++) {
        bool ok = (app->filter == FILTER_ALL) ||
                  (app->filter == FILTER_STATIC && !app->all_items[i].is_live) ||
                  (app->filter == FILTER_LIVE && app->all_items[i].is_live);
        if (ok) app->view_idx[app->view_count++] = i;
    }
    if (app->view_count == 0 && app->filter != FILTER_ALL) {
        app->filter = FILTER_ALL;
        for (size_t i = 0; i < app->all_count; i++) app->view_idx[app->view_count++] = i;
    }

    int start_pos = 0;
    if (match_active && app->active_wallpaper[0] != '\0') {
        for (size_t i = 0; i < app->view_count; i++) {
            if (strcmp(app->all_items[app->view_idx[i]].path, app->active_wallpaper) == 0) {
                start_pos = (int)i;
                break;
            }
        }
    }

    app->target_pos = start_pos;
    app->cur_pos = (double)start_pos;
    pthread_cond_signal(&app->cond);
    pthread_mutex_unlock(&app->lock);
}

static int wrap_index(int idx, int count) {
    if (count <= 0) return 0;
    int r = idx % count;
    return r < 0 ? r + count : r;
}

static void visible_blade_bounds(int vc, int *min_off, int *max_off) {
    if (vc <= 1) {
        *min_off = 0;
        *max_off = 0;
    } else if (vc >= 2 * VISIBLE_HALF + 1) {
        *min_off = -VISIBLE_HALF;
        *max_off = VISIBLE_HALF;
    } else {
        *min_off = -(vc / 2);
        *max_off = (vc - 1) / 2;
    }
}

/* ── Bounded LRU Cairo Surface Cache ───────────────────────────────────── */

/* Must be called with app->lock held */
static void evict_lru_surfaces_locked(App *app) {
    size_t loaded = 0;
    for (size_t i = 0; i < app->all_count; i++) {
        if (app->all_items[i].surface) loaded++;
    }
    while (loaded > MAX_CACHED_SURFACES) {
        size_t victim = (size_t)-1;
        uint64_t oldest = UINT64_MAX;
        for (size_t i = 0; i < app->all_count; i++) {
            if (app->all_items[i].surface && app->all_items[i].last_used < oldest) {
                oldest = app->all_items[i].last_used;
                victim = i;
            }
        }
        if (victim == (size_t)-1) break;
        cairo_surface_destroy(app->all_items[victim].surface);
        app->all_items[victim].surface = NULL;
        loaded--;
    }
}

static gboolean on_thumb_ready(gpointer data) {
    ThumbDoneMsg *msg = (ThumbDoneMsg *)data;
    App *app = msg->app;

    cairo_surface_t *new_surf = NULL;
    if (msg->pixbuf) {
        new_surf = gdk_cairo_surface_create_from_pixbuf(msg->pixbuf, 1, NULL);
        if (new_surf && cairo_surface_status(new_surf) != CAIRO_STATUS_SUCCESS) {
            cairo_surface_destroy(new_surf);
            new_surf = NULL;
        }
        g_object_unref(msg->pixbuf);
        msg->pixbuf = NULL;
    }

    bool should_draw = false;
    pthread_mutex_lock(&app->lock);
    if (!app->stop_loader && msg->item_idx < app->all_count) {
        WallItem *it = &app->all_items[msg->item_idx];
        it->loading = false;
        if (new_surf) {
            if (it->surface) cairo_surface_destroy(it->surface);
            it->surface = new_surf;
            new_surf = NULL;
            it->last_used = ++app->use_tick;
            evict_lru_surfaces_locked(app);
        } else {
            it->failed = true;
        }
        should_draw = true;
    }
    pthread_mutex_unlock(&app->lock);

    if (new_surf) cairo_surface_destroy(new_surf);
    /* If already animating, the next VSync tick will pick up the new surface automatically */
    if (should_draw && app->area && !app->animating) {
        gtk_widget_queue_draw(app->area);
    }

    free(msg);
    return G_SOURCE_REMOVE;
}

static GdkPixbuf *fit_crop_pixbuf(GdkPixbuf *src, int tw, int th) {
    int sw = gdk_pixbuf_get_width(src);
    int sh = gdk_pixbuf_get_height(src);
    if (sw <= 0 || sh <= 0) return NULL;
    double scale = fmax((double)tw / sw, (double)th / sh);
    int nw = (int)ceil(sw * scale);
    int nh = (int)ceil(sh * scale);
    if (nw < tw) nw = tw;
    if (nh < th) nh = th;
    GdkPixbuf *scaled = gdk_pixbuf_scale_simple(src, nw, nh, GDK_INTERP_BILINEAR);
    if (!scaled) return NULL;
    int ox = (nw - tw) / 2;
    int oy = (nh - th) / 2;
    GdkPixbuf *sub = gdk_pixbuf_new_subpixbuf(scaled, ox, oy, tw, th);
    GdkPixbuf *copy = sub ? gdk_pixbuf_copy(sub) : NULL;
    if (sub) g_object_unref(sub);
    g_object_unref(scaled);
    return copy;
}

static GdkPixbuf *load_scaled_static_thumb(const char *src_path) {
    int orig_w = 0, orig_h = 0;
    if (!gdk_pixbuf_get_file_info(src_path, &orig_w, &orig_h) || orig_w <= 0 || orig_h <= 0) {
        return NULL;
    }
    /* Pre-scale during decode (leveraging libjpeg DCT downscale) to avoid 4K/8K RAM spikes */
    double scale = fmax((double)THUMB_W / orig_w, (double)THUMB_H / orig_h);
    int req_w = (int)ceil(orig_w * scale);
    int req_h = (int)ceil(orig_h * scale);
    if (req_w < THUMB_W) req_w = THUMB_W;
    if (req_h < THUMB_H) req_h = THUMB_H;

    GdkPixbuf *scaled = gdk_pixbuf_new_from_file_at_scale(src_path, req_w, req_h, TRUE, NULL);
    if (!scaled) return NULL;

    int sw = gdk_pixbuf_get_width(scaled);
    int sh = gdk_pixbuf_get_height(scaled);
    GdkPixbuf *out = NULL;
    if (sw == THUMB_W && sh == THUMB_H) {
        out = scaled;
    } else {
        out = fit_crop_pixbuf(scaled, THUMB_W, THUMB_H);
        g_object_unref(scaled);
    }
    return out;
}

static bool spawn_ffmpeg_thumb(App *app, const char *vid_path, const char *thumb_path, const char *seek_ts) {
    char vf[128];
    snprintf(vf, sizeof(vf), "scale=%d:%d:force_original_aspect_ratio=increase,crop=%d:%d",
             THUMB_W, THUMB_H, THUMB_W, THUMB_H);

    char *const argv[] = {
        "ffmpeg", "-nostdin", "-loglevel", "error", "-y",
        "-ss", (char *)seek_ts, "-i", (char *)vid_path,
        "-an", "-sn", "-dn", "-threads", "1",
        "-vframes", "1", "-q:v", "4", "-vf", vf, (char *)thumb_path, NULL
    };

    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

    pid_t pid = -1;
    int rc = posix_spawnp(&pid, "ffmpeg", &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0 || pid <= 0) return false;

    pthread_mutex_lock(&app->lock);
    if (app->stop_loader) {
        kill(pid, SIGTERM);
    } else {
        app->active_ffmpeg_pid = pid;
    }
    pthread_mutex_unlock(&app->lock);

    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}

    pthread_mutex_lock(&app->lock);
    if (app->active_ffmpeg_pid == pid) app->active_ffmpeg_pid = 0;
    pthread_mutex_unlock(&app->lock);

    struct stat tst;
    return WIFEXITED(st) && WEXITSTATUS(st) == 0 &&
           stat(thumb_path, &tst) == 0 && tst.st_size > 0;
}

static bool extract_video_thumb(App *app, const char *vid_path, const char *thumb_path) {
    if (spawn_ffmpeg_thumb(app, vid_path, thumb_path, "00:00:01")) return true;
    pthread_mutex_lock(&app->lock);
    bool stopping = app->stop_loader;
    pthread_mutex_unlock(&app->lock);
    if (stopping) return false;
    return spawn_ffmpeg_thumb(app, vid_path, thumb_path, "00:00:00");
}

static void *loader_thread_fn(void *arg) {
    App *app = (App *)arg;
    while (1) {
        size_t job_idx = (size_t)-1;
        char *src_path = NULL;
        char *t_path = NULL;
        bool is_live = false;

        pthread_mutex_lock(&app->lock);
        while (!app->stop_loader) {
            int vc = (int)app->view_count;
            if (vc > 0) {
                /* Prioritize center blade first, then outward ±1, ±2, ±3, ±4 */
                static const int order[] = { 0, 1, -1, 2, -2, 3, -3, 4, -4 };
                for (size_t k = 0; k < sizeof(order) / sizeof(order[0]); k++) {
                    int vi = wrap_index(app->target_pos + order[k], vc);
                    size_t idx = app->view_idx[vi];
                    WallItem *it = &app->all_items[idx];
                    if (!it->surface && !it->loading && !it->failed) {
                        char *sp = strdup(it->path);
                        char *tp = strdup(it->thumb_path);
                        if (!sp || !tp) {
                            free(sp);
                            free(tp);
                            break;
                        }
                        it->loading = true;
                        job_idx = idx;
                        src_path = sp;
                        t_path = tp;
                        is_live = it->is_live;
                        break;
                    }
                }
            }
            if (job_idx != (size_t)-1) break;
            pthread_cond_wait(&app->cond, &app->lock);
        }
        bool stopping = app->stop_loader;
        pthread_mutex_unlock(&app->lock);

        if (stopping) {
            free(src_path);
            free(t_path);
            break;
        }

        GdkPixbuf *pb = NULL;
        struct stat st;
        if (stat(t_path, &st) == 0 && st.st_size > 0) {
            pb = gdk_pixbuf_new_from_file(t_path, NULL);
        }
        if (!pb) {
            if (is_live) {
                if (extract_video_thumb(app, src_path, t_path)) {
                    pb = gdk_pixbuf_new_from_file(t_path, NULL);
                }
            } else {
                pb = load_scaled_static_thumb(src_path);
                if (pb) gdk_pixbuf_save(pb, t_path, "jpeg", NULL, "quality", "85", NULL);
            }
        }

        free(src_path);
        free(t_path);

        ThumbDoneMsg *msg = calloc(1, sizeof(*msg));
        if (msg) {
            msg->app = app;
            msg->item_idx = job_idx;
            msg->pixbuf = pb;
            g_idle_add(on_thumb_ready, msg);
        } else if (pb) {
            g_object_unref(pb);
        }
    }
    return NULL;
}

static void wake_loader(App *app) {
    pthread_mutex_lock(&app->lock);
    pthread_cond_signal(&app->cond);
    pthread_mutex_unlock(&app->lock);
}

/* ── Apply Wallpaper (clean GLib async spawn, 0 RAM / 0 zombies left) ──── */

static void apply_current_wallpaper(App *app) {
    if (app->view_count == 0) return;
    int vi = wrap_index(app->target_pos, (int)app->view_count);
    WallItem *it = &app->all_items[app->view_idx[vi]];

    char script[600];
    if (it->is_live) {
        snprintf(script, sizeof(script), "%s/.local/bin/iris-live-wallpaper", app->home_dir);
    } else {
        snprintf(script, sizeof(script), "%s/.local/bin/theme-sync", app->home_dir);
    }

    char *argv[] = { script, it->path, NULL };
    g_spawn_async(NULL, argv, NULL,
                  G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                  NULL, NULL, NULL, NULL);
    gtk_main_quit();
}

/* ── Wayland VSync-Paced Animation Loop (0% idle CPU when settled) ─────── */

static gboolean on_frame_tick(GtkWidget *widget, GdkFrameClock *clock, gpointer data) {
    App *app = (App *)data;
    gint64 now = gdk_frame_clock_get_frame_time(clock);
    double dt = 1.0 / 60.0;
    if (app->last_frame_us > 0 && now > app->last_frame_us) {
        dt = (double)(now - app->last_frame_us) / 1000000.0;
        if (dt > 0.05) dt = 0.05;
    }
    app->last_frame_us = now;

    bool need_more = false;

    if (app->open_anim < 1.0) {
        app->open_anim += dt * 5.8;
        if (app->open_anim >= 1.0) app->open_anim = 1.0;
        else need_more = true;
    }

    double diff = (double)app->target_pos - app->cur_pos;
    if (fabs(diff) > 0.008) {
        /* Frame-rate-independent exponential smoothing */
        double alpha = 1.0 - exp(-20.0 * dt);
        app->cur_pos += diff * alpha;
        need_more = true;
    } else {
        app->cur_pos = (double)app->target_pos;
    }

    if (!need_more) {
        app->animating = false;
        app->tick_id = 0;
        app->last_frame_us = 0;
        /* Queue one final crisp BILINEAR frame now that animating == false */
        gtk_widget_queue_draw(widget);
        return G_SOURCE_REMOVE;
    }

    gtk_widget_queue_draw(widget);
    return G_SOURCE_CONTINUE;
}

static void start_anim(App *app) {
    if (!app->animating && app->area) {
        app->animating = true;
        app->last_frame_us = 0;
        app->tick_id = gtk_widget_add_tick_callback(app->area, on_frame_tick, app, NULL);
    }
}

static void move_selection(App *app, int delta) {
    if (app->view_count == 0) return;
    pthread_mutex_lock(&app->lock);
    app->target_pos += delta;
    pthread_cond_signal(&app->cond);
    pthread_mutex_unlock(&app->lock);
    start_anim(app);
}

/* ── Cairo Fan-Blade Rendering ─────────────────────────────────────────── */

static void ensure_vignette_surface(App *app, int W, int H, double cx, double cy) {
    if (app->vig_surface && app->vig_w == W && app->vig_h == H) return;
    if (app->vig_surface) cairo_surface_destroy(app->vig_surface);

    app->vig_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
    app->vig_w = W;
    app->vig_h = H;
    if (cairo_surface_status(app->vig_surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(app->vig_surface);
        app->vig_surface = NULL;
        return;
    }

    cairo_t *vcr = cairo_create(app->vig_surface);
    cairo_set_operator(vcr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(vcr, 0, 0, 0, 0);
    cairo_paint(vcr);

    cairo_pattern_t *vig = cairo_pattern_create_radial(cx, cy, app->hub_r * 0.5, cx, cy, app->r_outer_active * 1.25);
    cairo_pattern_add_color_stop_rgba(vig, 0.0, 0.02, 0.02, 0.03, 0.68);
    cairo_pattern_add_color_stop_rgba(vig, 0.72, 0.02, 0.02, 0.03, 0.34);
    cairo_pattern_add_color_stop_rgba(vig, 1.0, 0.02, 0.02, 0.03, 0.0);
    cairo_set_source(vcr, vig);
    cairo_paint(vcr);
    cairo_pattern_destroy(vig);
    cairo_destroy(vcr);
}

static void draw_wedge_path(cairo_t *cr, double cx, double cy,
                            double r_in, double r_out,
                            double a1, double a2) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, cx, cy, r_out, a1, a2);
    cairo_arc_negative(cr, cx, cy, r_in, a2, a1);
    cairo_close_path(cr);
}

static void draw_text_pango(cairo_t *cr, const char *text, PangoFontDescription *desc,
                            double x, double y, double max_w, PangoAlignment align,
                            RGB col, double alpha) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    pango_layout_set_font_description(layout, desc);
    pango_layout_set_text(layout, text, -1);
    if (max_w > 0) {
        pango_layout_set_width(layout, (int)(max_w * PANGO_SCALE));
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    }
    pango_layout_set_alignment(layout, align);
    cairo_set_source_rgba(cr, col.r, col.g, col.b, alpha);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data) {
    App *app = (App *)data;
    int W = gtk_widget_get_allocated_width(widget);
    int H = gtk_widget_get_allocated_height(widget);

    cairo_set_antialias(cr, app->animating ? CAIRO_ANTIALIAS_FAST : CAIRO_ANTIALIAS_DEFAULT);

    /* Clear to fully transparent */
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);

    double ease = 1.0 - pow(1.0 - app->open_anim, 3.0);

    /* Anchor hub on right edge of the 980px panel */
    double cx = (double)W + 18.0;
    double cy = (double)H * 0.5;
    double scale_ref = (double)H;

    app->hub_cx = cx;
    app->hub_cy = cy;
    app->hub_r = scale_ref * 0.145;
    app->r_inner = app->hub_r + 16.0;
    app->r_outer = scale_ref * 0.50;
    app->r_outer_active = scale_ref * 0.585;
    app->blade_step_deg = 17.5;
    app->blade_span_deg = 15.2;

    /* Fast blit of cached radial vignette (zero per-frame gradient math) */
    ensure_vignette_surface(app, W, H, cx, cy);
    if (app->vig_surface) {
        cairo_set_source_surface(cr, app->vig_surface, 0, 0);
        if (ease >= 0.999) cairo_paint(cr);
        else cairo_paint_with_alpha(cr, ease);
    }

    cairo_filter_t img_filter = app->animating ? CAIRO_FILTER_FAST : CAIRO_FILTER_BILINEAR;

    int vc = (int)app->view_count;
    if (vc > 0) {
        int base_idx = (int)llround(app->cur_pos);
        double frac = app->cur_pos - (double)base_idx;
        int min_off = 0, max_off = 0;
        visible_blade_bounds(vc, &min_off, &max_off);

        /* Draw outer blades first, center active blade last (on top) */
        static const int draw_order[] = { -3, 3, -2, 2, -1, 1, 0 };
        for (size_t k = 0; k < sizeof(draw_order) / sizeof(draw_order[0]); k++) {
            int off = draw_order[k];
            if (off < min_off || off > max_off) continue;

            double rel = (double)off - frac;
            double dist = fabs(rel);
            if (dist > 3.6) continue;

            int vi = wrap_index(base_idx + off, vc);
            WallItem *it = &app->all_items[app->view_idx[vi]];

            double focus = fmax(0.0, 1.0 - dist); /* 1.0 at center, 0.0 at >=1 away */
            double hover_boost = (off == app->hover_offset && focus < 0.5) ? 18.0 : 0.0;

            /* Subtract rel*step so negative offsets sit above center and positive below */
            double center_deg = 180.0 - rel * app->blade_step_deg * ease;
            double half_span = (app->blade_span_deg * (0.94 + 0.14 * focus)) * 0.5 * ease;
            double a1 = DEG2RAD(center_deg - half_span);
            double a2 = DEG2RAD(center_deg + half_span);

            double r_in = app->r_inner - (6.0 * focus);
            double r_out = (app->r_outer + (app->r_outer_active - app->r_outer) * focus + hover_boost) * (0.65 + 0.35 * ease);

            cairo_save(cr);
            draw_wedge_path(cr, cx, cy, r_in, r_out, a1, a2);
            cairo_clip(cr);

            /* Base dark fill */
            cairo_set_source_rgba(cr, app->col_surface.r, app->col_surface.g, app->col_surface.b, 0.96);
            cairo_paint(cr);

            if (it->surface) {
                it->last_used = ++app->use_tick;
                /* Position thumbnail centered along the radial bisector of the blade */
                double mid_a = DEG2RAD(center_deg);
                double mid_r = (r_in + r_out) * 0.52;
                double bx = cx + cos(mid_a) * mid_r;
                double by = cy + sin(mid_a) * mid_r;

                double blade_len = (r_out - r_in) * 1.18;
                double sw = (double)cairo_image_surface_get_width(it->surface);
                double sh = (double)cairo_image_surface_get_height(it->surface);
                double sc = fmax(blade_len / sw, (r_out * (a2 - a1) * 1.15) / sh);

                cairo_save(cr);
                cairo_translate(cr, bx, by);
                cairo_rotate(cr, mid_a - M_PI);
                cairo_scale(cr, sc, sc);
                cairo_set_source_surface(cr, it->surface, -sw * 0.5, -sh * 0.5);
                cairo_pattern_set_filter(cairo_get_source(cr), img_filter);
                cairo_paint(cr);
                cairo_restore(cr);
            }

            /* Dim outer blades slightly for crisp depth separation */
            double dim = (1.0 - focus) * 0.48;
            if (off == app->hover_offset) dim *= 0.55;
            if (dim > 0.01) {
                cairo_set_source_rgba(cr, 0.04, 0.04, 0.05, dim);
                cairo_paint(cr);
            }

            /* LIVE video pill inside outer-left tip of blade */
            if (it->is_live) {
                double mid_a = DEG2RAD(center_deg);
                double tx = cx + cos(mid_a) * (r_out - 46.0);
                double ty = cy + sin(mid_a) * (r_out - 46.0);
                cairo_save(cr);
                cairo_translate(cr, tx, ty);
                cairo_rotate(cr, mid_a - M_PI);
                cairo_set_source_rgba(cr, app->col_primary.r, app->col_primary.g, app->col_primary.b, 0.94);
                cairo_rectangle(cr, -22, -10, 44, 18);
                cairo_fill(cr);
                RGB dark = { 0.06, 0.06, 0.07 };
                draw_text_pango(cr, "LIVE", app->font_live, -15, -8, 36, PANGO_ALIGN_LEFT, dark, 1.0);
                cairo_restore(cr);
            }

            cairo_restore(cr);

            /* Subtle blade edge highlight (no harsh bright border) */
            if (focus > 0.5) {
                draw_wedge_path(cr, cx, cy, r_in, r_out, a1, a2);
                cairo_set_source_rgba(cr, app->col_primary.r, app->col_primary.g, app->col_primary.b, 0.45);
                cairo_set_line_width(cr, 1.2);
                cairo_stroke(cr);
            } else if (off == app->hover_offset) {
                draw_wedge_path(cr, cx, cy, r_in, r_out, a1, a2);
                cairo_set_source_rgba(cr, app->col_primary.r, app->col_primary.g, app->col_primary.b, 0.30);
                cairo_set_line_width(cr, 1.0);
                cairo_stroke(cr);
            }
        }

        app->cap_w = 0.0; app->cap_h = 0.0;
    } else if (ease > 0.4) {
        /* Empty-state hint when no wallpapers exist */
        app->cap_w = 400.0;
        app->cap_h = 40.0;
        app->cap_x = cx - app->hub_r - app->cap_w - 24.0;
        if (app->cap_x < 16.0) app->cap_x = 16.0;
        app->cap_y = cy - app->cap_h * 0.5;

        cairo_set_source_rgba(cr, app->col_surface.r, app->col_surface.g, app->col_surface.b, 0.92 * ease);
        cairo_rectangle(cr, app->cap_x, app->cap_y, app->cap_w, app->cap_h);
        cairo_fill(cr);
        cairo_set_source_rgba(cr, app->col_primary.r, app->col_primary.g, app->col_primary.b, 0.55 * ease);
        cairo_set_line_width(cr, 1.0);
        cairo_rectangle(cr, app->cap_x + 0.5, app->cap_y + 0.5, app->cap_w - 1.0, app->cap_h - 1.0);
        cairo_stroke(cr);

        draw_text_pango(cr, "No wallpapers found in ~/Pictures/wallpapers", app->font_cap,
                        app->cap_x + 14.0, app->cap_y + 11.0, app->cap_w - 28.0, PANGO_ALIGN_LEFT,
                        app->col_muted, 0.95 * ease);
    }

    /* Right-Edge Numbered Hub */
    cairo_save(cr);
    cairo_arc(cr, cx, cy, app->hub_r * ease, 0, 2.0 * M_PI);
    cairo_set_source_rgba(cr, app->col_surface.r, app->col_surface.g, app->col_surface.b, 0.96);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, app->col_primary.r, app->col_primary.g, app->col_primary.b, 0.90);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    /* Inner subtle ring */
    cairo_arc(cr, cx, cy, (app->hub_r - 9.0) * ease, 0, 2.0 * M_PI);
    cairo_set_source_rgba(cr, app->col_primary.r, app->col_primary.g, app->col_primary.b, 0.22);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    if (ease > 0.4) {
        char num_buf[32], tot_buf[32];
        if (vc > 0) {
            int cur_num = wrap_index(app->target_pos, vc) + 1;
            snprintf(num_buf, sizeof(num_buf), "%02d", cur_num);
            snprintf(tot_buf, sizeof(tot_buf), "/ %d", vc);
        } else {
            snprintf(num_buf, sizeof(num_buf), "00");
            snprintf(tot_buf, sizeof(tot_buf), "/ 0");
        }

        const char *fstr = (app->filter == FILTER_LIVE) ? "LIVE" :
                           (app->filter == FILTER_STATIC) ? "STATIC" : "ALL";

        double tx = cx - app->hub_r + 22.0;
        draw_text_pango(cr, num_buf, app->font_hub_num, tx, cy - 30.0, 90.0, PANGO_ALIGN_LEFT, app->col_fg, ease);
        draw_text_pango(cr, tot_buf, app->font_hub_tot, tx + 2.0, cy + 4.0, 90.0, PANGO_ALIGN_LEFT, app->col_muted, ease);
        draw_text_pango(cr, fstr, app->font_hub_filter, tx + 2.0, cy + 24.0, 90.0, PANGO_ALIGN_LEFT, app->col_primary, ease);
    }
    cairo_restore(cr);

    return FALSE;
}

/* ── Polar Hit-Testing & Input Handlers ────────────────────────────────── */

static int hit_test_blade(App *app, double mx, double my) {
    if (app->view_count == 0 || app->blade_step_deg <= 0.0) return -99;
    double dx = mx - app->hub_cx;
    double dy = my - app->hub_cy;
    double r = hypot(dx, dy);
    if (r < app->r_inner - 8.0 || r > app->r_outer_active + 18.0) return -99;

    double ang = atan2(dy, dx) * 180.0 / M_PI;
    if (ang < 0) ang += 360.0;
    double rel_deg = 180.0 - ang;
    int off = (int)llround(rel_deg / app->blade_step_deg);

    int min_off = 0, max_off = 0;
    visible_blade_bounds((int)app->view_count, &min_off, &max_off);
    if (off < min_off || off > max_off) return -99;

    double max_r = (off == 0) ? app->r_outer_active : app->r_outer + ((off == app->hover_offset) ? 18.0 : 0.0);
    if (r > max_r + 4.0) return -99;

    double center_deg = off * app->blade_step_deg;
    if (fabs(rel_deg - center_deg) <= app->blade_span_deg * 0.56) {
        return off;
    }
    return -99;
}

static gboolean on_motion(GtkWidget *w, GdkEventMotion *ev, gpointer data) {
    (void)w;
    App *app = (App *)data;
    int h = hit_test_blade(app, ev->x, ev->y);
    if (h != app->hover_offset) {
        app->hover_offset = h;
        if (!app->animating) gtk_widget_queue_draw(app->area);
    }
    return FALSE;
}

static gboolean on_button_press(GtkWidget *w, GdkEventButton *ev, gpointer data) {
    (void)w;
    App *app = (App *)data;
    if (ev->button == 3) {
        gtk_main_quit();
        return TRUE;
    }
    if (ev->button != 1) return FALSE;

    /* Click on hub cycles filter */
    double d_hub = hypot(ev->x - app->hub_cx, ev->y - app->hub_cy);
    if (d_hub <= app->hub_r) {
        app->filter = (FilterMode)((app->filter + 1) % 3);
        rebuild_filter(app, false);
        start_anim(app);
        return TRUE;
    }

    /* Click on caption pill applies active wallpaper */
    if (app->view_count > 0 &&
        ev->x >= app->cap_x && ev->x <= app->cap_x + app->cap_w &&
        ev->y >= app->cap_y && ev->y <= app->cap_y + app->cap_h) {
        apply_current_wallpaper(app);
        return TRUE;
    }

    int off = hit_test_blade(app, ev->x, ev->y);
    if (off == 0) {
        apply_current_wallpaper(app);
    } else if (off != -99) {
        move_selection(app, off);
    } else {
        gtk_main_quit();
    }
    return TRUE;
}

static gboolean on_scroll(GtkWidget *w, GdkEventScroll *ev, gpointer data) {
    (void)w;
    App *app = (App *)data;
    if (ev->direction == GDK_SCROLL_UP || ev->direction == GDK_SCROLL_LEFT) {
        move_selection(app, -1);
    } else if (ev->direction == GDK_SCROLL_DOWN || ev->direction == GDK_SCROLL_RIGHT) {
        move_selection(app, 1);
    } else if (ev->direction == GDK_SCROLL_SMOOTH) {
        app->scroll_accum += ev->delta_y;
        int steps = 0;
        while (app->scroll_accum <= -0.5) {
            steps--;
            app->scroll_accum += 0.5;
        }
        while (app->scroll_accum >= 0.5) {
            steps++;
            app->scroll_accum -= 0.5;
        }
        if (steps > 4) steps = 4;
        if (steps < -4) steps = -4;
        if (steps != 0) move_selection(app, steps);
    }
    return TRUE;
}

static gboolean on_key_press(GtkWidget *w, GdkEventKey *ev, gpointer data) {
    (void)w;
    App *app = (App *)data;
    switch (ev->keyval) {
        case GDK_KEY_Escape:
        case GDK_KEY_q:
        case GDK_KEY_Q:
            gtk_main_quit();
            return TRUE;
        case GDK_KEY_Up:
        case GDK_KEY_Left:
        case GDK_KEY_k:
        case GDK_KEY_K:
            move_selection(app, -1);
            return TRUE;
        case GDK_KEY_Down:
        case GDK_KEY_Right:
        case GDK_KEY_j:
        case GDK_KEY_J:
            move_selection(app, 1);
            return TRUE;
        case GDK_KEY_Page_Up:
            move_selection(app, -5);
            return TRUE;
        case GDK_KEY_Page_Down:
            move_selection(app, 5);
            return TRUE;
        case GDK_KEY_Tab:
            app->filter = (FilterMode)((app->filter + 1) % 3);
            rebuild_filter(app, false);
            start_anim(app);
            return TRUE;
        case GDK_KEY_r:
        case GDK_KEY_R:
            if (app->view_count > 1) {
                int vc = (int)app->view_count;
                int cur = wrap_index(app->target_pos, vc);
                int pick = rand() % (vc - 1);
                if (pick >= cur) pick++;
                pthread_mutex_lock(&app->lock);
                app->cur_pos = (double)cur;
                app->target_pos = pick;
                pthread_cond_signal(&app->cond);
                pthread_mutex_unlock(&app->lock);
                start_anim(app);
            }
            return TRUE;
        case GDK_KEY_Return:
        case GDK_KEY_KP_Enter:
        case GDK_KEY_space:
            apply_current_wallpaper(app);
            return TRUE;
        default:
            return FALSE;
    }
}

/* ── Race-Free Single-instance Toggle via flock ────────────────────────── */

static bool toggle_existing_instance(App *app) {
    const char *rdir = getenv("XDG_RUNTIME_DIR");
    if (rdir && rdir[0] != '\0') {
        snprintf(app->lock_path, sizeof(app->lock_path), "%s/iris-wallfan.pid", rdir);
    } else {
        snprintf(app->lock_path, sizeof(app->lock_path), "/tmp/iris-wallfan-%u.pid", (unsigned)getuid());
    }

    int fd = open(app->lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) return false;

    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        char buf[32] = {0};
        ssize_t n = pread(fd, buf, sizeof(buf) - 1, 0);
        if (n > 0) {
            long old_pid = strtol(buf, NULL, 10);
            if (old_pid > 1 && old_pid != (long)getpid()) {
                kill((pid_t)old_pid, SIGTERM);
            }
        }
        close(fd);
        return true;
    }

    if (ftruncate(fd, 0) == 0) {
        char buf[32];
        int len = snprintf(buf, sizeof(buf), "%ld\n", (long)getpid());
        if (len > 0) {
            ssize_t wr = pwrite(fd, buf, (size_t)len, 0);
            (void)wr;
        }
    }
    app->lock_fd = fd;
    return false;
}

static gboolean on_unix_signal(gpointer data) {
    (void)data;
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

int main(int argc, char **argv) {
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";

    memset(&g_app, 0, sizeof(g_app));
    g_app.lock_fd = -1;
    if (toggle_existing_instance(&g_app)) {
        return 0;
    }

    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    gtk_init(&argc, &argv);

    g_unix_signal_add(SIGTERM, on_unix_signal, NULL);
    g_unix_signal_add(SIGINT, on_unix_signal, NULL);

    snprintf(g_app.home_dir, sizeof(g_app.home_dir), "%s", home);
    snprintf(g_app.cache_dir, sizeof(g_app.cache_dir), "%s/.cache/chrysalis/fan-thumbs", home);
    mkdir_p(g_app.cache_dir);
    g_app.hover_offset = -99;

    g_app.font_live       = pango_font_description_from_string("Inter SemiBold 8.5");
    g_app.font_cap        = pango_font_description_from_string("Inter Medium 10.5");
    g_app.font_hub_num    = pango_font_description_from_string("IBM Plex Mono SemiBold 22");
    g_app.font_hub_tot    = pango_font_description_from_string("IBM Plex Mono 9.5");
    g_app.font_hub_filter = pango_font_description_from_string("Inter SemiBold 8.5");

    pthread_mutex_init(&g_app.lock, NULL);
    pthread_cond_init(&g_app.cond, NULL);

    load_chrysalis_palette(&g_app);
    if (!scan_wallpapers(&g_app)) {
        fprintf(stderr, "iris-wallfan: failed to allocate wallpaper index\n");
        if (g_app.lock_fd >= 0) close(g_app.lock_fd);
        return 1;
    }
    rebuild_filter(&g_app, true);

    g_app.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(g_app.win), "iris-wallfan");
    gtk_widget_set_app_paintable(g_app.win, TRUE);
    gtk_widget_set_size_request(g_app.win, PANEL_WIDTH, -1);

    GdkScreen *screen = gtk_widget_get_screen(g_app.win);
    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    if (visual) gtk_widget_set_visual(g_app.win, visual);

    /* Right-anchored 980px Wayland overlay (halves buffer & compositor bandwidth vs full-screen) */
    gtk_layer_init_for_window(GTK_WINDOW(g_app.win));
    gtk_layer_set_layer(GTK_WINDOW(g_app.win), GTK_LAYER_SHELL_LAYER_OVERLAY);
    gtk_layer_set_namespace(GTK_WINDOW(g_app.win), "iris-wallfan");
    gtk_layer_set_keyboard_mode(GTK_WINDOW(g_app.win), GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
    gtk_layer_set_anchor(GTK_WINDOW(g_app.win), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(g_app.win), GTK_LAYER_SHELL_EDGE_BOTTOM, TRUE);
    gtk_layer_set_anchor(GTK_WINDOW(g_app.win), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_set_exclusive_zone(GTK_WINDOW(g_app.win), -1);

    g_app.area = gtk_drawing_area_new();
    gtk_widget_add_events(g_app.area,
        GDK_BUTTON_PRESS_MASK | GDK_POINTER_MOTION_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
    gtk_container_add(GTK_CONTAINER(g_app.win), g_app.area);

    g_signal_connect(g_app.area, "draw", G_CALLBACK(on_draw), &g_app);
    g_signal_connect(g_app.area, "motion-notify-event", G_CALLBACK(on_motion), &g_app);
    g_signal_connect(g_app.area, "button-press-event", G_CALLBACK(on_button_press), &g_app);
    g_signal_connect(g_app.area, "scroll-event", G_CALLBACK(on_scroll), &g_app);
    g_signal_connect(g_app.win, "key-press-event", G_CALLBACK(on_key_press), &g_app);
    g_signal_connect(g_app.win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    g_app.loader_started = (pthread_create(&g_app.loader_thread, NULL, loader_thread_fn, &g_app) == 0);
    wake_loader(&g_app);

    gtk_widget_show_all(g_app.win);
    start_anim(&g_app);

    gtk_main();

    /* Clean shutdown */
    if (g_app.tick_id && g_app.area) {
        gtk_widget_remove_tick_callback(g_app.area, g_app.tick_id);
        g_app.tick_id = 0;
    }
    pthread_mutex_lock(&g_app.lock);
    g_app.stop_loader = true;
    if (g_app.active_ffmpeg_pid > 0) kill(g_app.active_ffmpeg_pid, SIGTERM);
    pthread_cond_broadcast(&g_app.cond);
    pthread_mutex_unlock(&g_app.lock);
    if (g_app.loader_started) pthread_join(g_app.loader_thread, NULL);

    if (g_app.vig_surface) cairo_surface_destroy(g_app.vig_surface);
    for (size_t i = 0; i < g_app.all_count; i++) {
        if (g_app.all_items[i].surface) cairo_surface_destroy(g_app.all_items[i].surface);
        free(g_app.all_items[i].path);
        free(g_app.all_items[i].label);
        free(g_app.all_items[i].thumb_path);
    }
    free(g_app.all_items);
    free(g_app.view_idx);
    pango_font_description_free(g_app.font_live);
    pango_font_description_free(g_app.font_cap);
    pango_font_description_free(g_app.font_hub_num);
    pango_font_description_free(g_app.font_hub_tot);
    pango_font_description_free(g_app.font_hub_filter);
    pthread_cond_destroy(&g_app.cond);
    pthread_mutex_destroy(&g_app.lock);
    if (g_app.lock_fd >= 0) close(g_app.lock_fd);
    return 0;
}
