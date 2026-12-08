#ifndef SCLERA_H
#define SCLERA_H

#include <mpv/client.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

#define MAX_TRACKS      256
#define MAX_PLAYLISTS   32
#define MAX_INPUT_LEN   160

typedef struct {
    uint8_t r, g, b;
} RGB;

typedef struct {
    RGB    bg;
    RGB    surface;
    RGB    fg;
    RGB    muted;
    RGB    accent;
    RGB    accent_fg;
    RGB    sel_bg;
    RGB    sel_fg;
    RGB    border;
    RGB    green;
    RGB    yellow;
    RGB    red;
    RGB    purple;
    time_t last_mtime;
} ThemePalette;

typedef struct {
    char id[32];         /* YouTube video ID or "local" */
    char title[160];
    char artist[96];
    char duration[16];
    char source[512];    /* YouTube URL or local file path */
    bool is_local;
} Track;

typedef struct {
    char  name[64];
    Track tracks[MAX_TRACKS];
    int   count;
} Playlist;

typedef enum {
    LOOP_OFF = 0,
    LOOP_ONE = 1,
    LOOP_ALL = 2
} LoopMode;

typedef enum {
    TAB_SEARCH    = 0,
    TAB_PLAYLISTS = 1,
    TAB_OFFLINE   = 2,
    TAB_QUEUE     = 3
} ActiveTab;

typedef enum {
    PROMPT_NONE = 0,
    PROMPT_SEARCH,
    PROMPT_NEW_PLAYLIST
} PromptMode;

typedef struct {
    /* Terminal dimensions */
    int term_w;
    int term_h;

    /* Dynamic wallpaper theme */
    ThemePalette theme;
    time_t       last_theme_check;

    /* Audio engine (libmpv) */
    mpv_handle *mpv;
    bool        playing;
    bool        paused;
    bool        muted;
    double      volume;
    double      time_pos;
    double      duration;
    LoopMode    loop_mode;
    Track       now_playing;
    bool        has_track;

    /* Cover art state */
    char        cover_path[512];
    char        last_drawn_cover[512];
    int         last_cover_w;
    int         last_cover_h;
    bool        cover_dirty;
    bool        in_kitty;
    uint64_t    cover_req_seq;

    /* Tabs, lists & cursors */
    ActiveTab   tab;
    Track       search_results[MAX_TRACKS];
    int         search_count;
    int         search_cursor;

    Playlist    playlists[MAX_PLAYLISTS];
    int         playlist_count;
    int         pl_index;      /* active playlist */
    int         pl_cursor;     /* track cursor inside playlist */

    Track       offline_tracks[MAX_TRACKS];
    int         offline_count;
    int         offline_cursor;

    Track       queue[MAX_TRACKS];
    int         queue_count;
    int         queue_cursor;
    int         queue_playing_idx;

    /* Prompt & status */
    PromptMode  prompt;
    char        input[MAX_INPUT_LEN];
    char        status[256];
    bool        status_is_error;
    bool        busy_search;
    bool        busy_download;

    /* Visualizer & animation tick */
    uint64_t    frame_tick;
    float       viz_bars[16];
    bool        viz_settled;
    bool        ui_dirty;

    /* Managed background worker threads & child PIDs */
    pthread_t   search_tid;
    bool        has_search_thread;
    pid_t       search_pid;

    pthread_t   download_tid;
    bool        has_download_thread;
    pid_t       download_pid;

    pthread_t   cover_tid;
    bool        has_cover_thread;

    /* Synchronization for background worker threads */
    pthread_mutex_t lock;
    volatile bool   running;
} ScleraApp;

/* main.c helper */
void app_set_status(ScleraApp *app, bool is_error, const char *fmt, ...);

/* theme.c */
void theme_load(ThemePalette *t);
bool theme_check_reload(ThemePalette *t);
void ansi_fg(char *buf, size_t sz, RGB c);
void ansi_bg(char *buf, size_t sz, RGB c);

/* audio.c */
bool audio_init(ScleraApp *app);
void audio_shutdown(ScleraApp *app);
void audio_play_track(ScleraApp *app, const Track *tr, int queue_idx);
void audio_toggle_pause(ScleraApp *app);
void audio_seek(ScleraApp *app, double seconds);
void audio_set_volume(ScleraApp *app, double delta);
void audio_toggle_mute(ScleraApp *app);
void audio_cycle_loop(ScleraApp *app);
void audio_poll(ScleraApp *app);

/* library.c */
void lib_ensure_dirs(void);
void lib_scan_offline(ScleraApp *app);
void lib_delete_offline(ScleraApp *app, int idx);
void lib_load_playlists(ScleraApp *app);
void lib_save_playlists(ScleraApp *app);
void lib_create_playlist(ScleraApp *app, const char *name);
void lib_add_to_playlist(ScleraApp *app, int pl_idx, const Track *tr);
void lib_remove_from_playlist(ScleraApp *app, int pl_idx, int tr_idx);
void lib_search_async(ScleraApp *app, const char *query);
void lib_download_async(ScleraApp *app, const Track *tr);
void lib_shutdown_workers(ScleraApp *app);

/* cover.c */
void cover_fetch_async(ScleraApp *app, const char *video_id);
void cover_cache_sync(const char *video_id);
void cover_draw_kitty(ScleraApp *app, int col, int row, int w, int h);
void cover_clear_kitty(ScleraApp *app);
void cover_shutdown_worker(ScleraApp *app);

/* ui.c */
void ui_render(ScleraApp *app);
void ui_update_visualizer(ScleraApp *app);

#endif /* SCLERA_H */
