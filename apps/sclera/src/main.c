#include "sclera.h"

#include <curl/curl.h>
#include <locale.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

static struct termios g_orig_term;
static bool g_in_raw = false;
static volatile sig_atomic_t g_resized = 0;
static volatile sig_atomic_t g_quit = 0;

static void on_winch(int sig) { (void)sig; g_resized = 1; }
static void on_quit_sig(int sig) { (void)sig; g_quit = 1; }

void app_set_status(ScleraApp *app, bool is_error, const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    pthread_mutex_lock(&app->lock);
    snprintf(app->status, sizeof(app->status), "%s", buf);
    app->status_is_error = is_error;
    app->ui_dirty = true;
    pthread_mutex_unlock(&app->lock);
}

static void term_enter_raw(void) {
    tcgetattr(STDIN_FILENO, &g_orig_term);
    struct termios raw = g_orig_term;
    raw.c_lflag &= (tcflag_t)~(ECHO | ICANON);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    tcflush(STDIN_FILENO, TCIFLUSH);
    g_in_raw = true;
    fputs("\033[?1049h\033[?25l\033[2J\033[H", stdout);
    fflush(stdout);
}

static void term_leave_raw(ScleraApp *app) {
    if (!g_in_raw) return;
    cover_clear_kitty(app);
    fputs("\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig_term);
    g_in_raw = false;
}

static void update_term_size(ScleraApp *app) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        app->term_w = ws.ws_col;
        app->term_h = ws.ws_row;
    } else {
        app->term_w = 110;
        app->term_h = 34;
    }
}

static void run_tarang_splash(void) {
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    char fx_bin[512];
    snprintf(fx_bin, sizeof(fx_bin), "%s/.local/bin/sclera-fx", home);
    if (access(fx_bin, X_OK) != 0) return;

    pid_t pid = fork();
    if (pid == 0) {
        execl(fx_bin, "sclera-fx", "splash", (char *)NULL);
        _exit(127);
    }
    if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
    }
}

/* Must be called with app->lock held */
static Track *get_selected_track_locked(ScleraApp *app, int *out_idx) {
    if (out_idx) *out_idx = -1;
    if (app->tab == TAB_SEARCH && app->search_count > 0) {
        if (out_idx) *out_idx = app->search_cursor;
        return &app->search_results[app->search_cursor];
    }
    if (app->tab == TAB_PLAYLISTS && app->playlist_count > 0) {
        Playlist *pl = &app->playlists[app->pl_index];
        if (pl->count > 0) {
            if (out_idx) *out_idx = app->pl_cursor;
            return &pl->tracks[app->pl_cursor];
        }
    }
    if (app->tab == TAB_OFFLINE && app->offline_count > 0) {
        if (out_idx) *out_idx = app->offline_cursor;
        return &app->offline_tracks[app->offline_cursor];
    }
    if (app->tab == TAB_QUEUE && app->queue_count > 0) {
        if (out_idx) *out_idx = app->queue_cursor;
        return &app->queue[app->queue_cursor];
    }
    return NULL;
}

static void move_cursor(ScleraApp *app, int delta) {
    pthread_mutex_lock(&app->lock);
    int *cur = NULL;
    int max_n = 0;
    if (app->tab == TAB_SEARCH)         { cur = &app->search_cursor;  max_n = app->search_count; }
    else if (app->tab == TAB_PLAYLISTS && app->playlist_count > 0) {
        cur = &app->pl_cursor; max_n = app->playlists[app->pl_index].count;
    }
    else if (app->tab == TAB_OFFLINE)   { cur = &app->offline_cursor; max_n = app->offline_count; }
    else if (app->tab == TAB_QUEUE)     { cur = &app->queue_cursor;   max_n = app->queue_count; }

    if (cur && max_n > 0) {
        *cur += delta;
        if (*cur < 0) *cur = 0;
        if (*cur >= max_n) *cur = max_n - 1;
        app->ui_dirty = true;
    }
    pthread_mutex_unlock(&app->lock);
}

static void handle_prompt_bytes(ScleraApp *app, const unsigned char *buf, ssize_t n) {
    if (n >= 1 && buf[0] == 27) { /* Esc or escape sequence */
        app->prompt = PROMPT_NONE;
        app->input[0] = '\0';
        app->ui_dirty = true;
        return;
    }

    for (ssize_t i = 0; i < n; i++) {
        unsigned char ch = buf[i];
        size_t len = strlen(app->input);

        if (ch == '\r' || ch == '\n') {
            char submitted[MAX_INPUT_LEN];
            snprintf(submitted, sizeof(submitted), "%s", app->input);
            PromptMode mode = app->prompt;
            app->prompt = PROMPT_NONE;
            app->input[0] = '\0';
            app->ui_dirty = true;

            if (submitted[0]) {
                if (mode == PROMPT_SEARCH) {
                    app->tab = TAB_SEARCH;
                    lib_search_async(app, submitted);
                } else if (mode == PROMPT_NEW_PLAYLIST) {
                    app->tab = TAB_PLAYLISTS;
                    lib_create_playlist(app, submitted);
                }
            }
            return;
        }
        if (ch == 127 || ch == 8) { /* UTF-8 aware Backspace */
            while (len > 0) {
                unsigned char prev = (unsigned char)app->input[len - 1];
                app->input[--len] = '\0';
                /* Stop once we remove the leading byte (not a 10xxxxxx continuation byte) */
                if ((prev & 0xC0) != 0x80) break;
            }
            app->ui_dirty = true;
            continue;
        }
        /* Accept printable ASCII and valid multi-byte UTF-8 bytes */
        if ((ch >= 32 && ch != 127) && len + 1 < MAX_INPUT_LEN) {
            app->input[len] = (char)ch;
            app->input[len + 1] = '\0';
            app->ui_dirty = true;
        }
    }
}

static void handle_key(ScleraApp *app) {
    unsigned char buf[64];
    ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
    if (n <= 0) return;

    if (app->prompt != PROMPT_NONE) {
        handle_prompt_bytes(app, buf, n);
        return;
    }

    /* Escape sequences (Arrow keys) */
    if (n >= 3 && buf[0] == 27 && buf[1] == '[') {
        if (buf[2] == 'A') move_cursor(app, -1);
        else if (buf[2] == 'B') move_cursor(app, 1);
        else if (buf[2] == 'C') audio_seek(app, 10.0);
        else if (buf[2] == 'D') audio_seek(app, -10.0);
        return;
    }

    unsigned char k = buf[0];
    switch (k) {
        case 'q': case 'Q': app->running = false; break;
        case '1': app->tab = TAB_SEARCH; app->ui_dirty = true; break;
        case '2': app->tab = TAB_PLAYLISTS; app->ui_dirty = true; break;
        case '3': app->tab = TAB_OFFLINE; lib_scan_offline(app); app->ui_dirty = true; break;
        case '4': app->tab = TAB_QUEUE; app->ui_dirty = true; break;
        case 'j': move_cursor(app, 1); break;
        case 'k': move_cursor(app, -1); break;
        case 'l': audio_seek(app, 10.0); break;
        case 'h': audio_seek(app, -10.0); break;
        case '>': audio_seek(app, 30.0); break;
        case '<': audio_seek(app, -30.0); break;
        case ' ': audio_toggle_pause(app); break;
        case 'r': audio_cycle_loop(app); break;
        case '+': case '=': audio_set_volume(app, 5.0); break;
        case '-': audio_set_volume(app, -5.0); break;
        case 'm': audio_toggle_mute(app); break;
        case '/':
            app->prompt = PROMPT_SEARCH;
            app->input[0] = '\0';
            app->ui_dirty = true;
            break;
        case 'c':
            app->prompt = PROMPT_NEW_PLAYLIST;
            app->input[0] = '\0';
            app->ui_dirty = true;
            break;
        case '[':
            if (app->tab == TAB_PLAYLISTS && app->playlist_count > 1) {
                app->pl_index = (app->pl_index - 1 + app->playlist_count) % app->playlist_count;
                app->pl_cursor = 0;
                app->ui_dirty = true;
            }
            break;
        case ']':
            if (app->tab == TAB_PLAYLISTS && app->playlist_count > 1) {
                app->pl_index = (app->pl_index + 1) % app->playlist_count;
                app->pl_cursor = 0;
                app->ui_dirty = true;
            }
            break;
        case '\r': case '\n': {
            /* Safely snapshot list into app->queue while holding app->lock */
            Track play_copy;
            int play_idx = -1;
            bool ok = false;

            pthread_mutex_lock(&app->lock);
            Track *sel = get_selected_track_locked(app, &play_idx);
            if (sel && play_idx >= 0) {
                if (app->tab == TAB_SEARCH) {
                    app->queue_count = app->search_count < MAX_TRACKS ? app->search_count : MAX_TRACKS;
                    for (int i = 0; i < app->queue_count; i++) app->queue[i] = app->search_results[i];
                    app->queue_cursor = play_idx;
                } else if (app->tab == TAB_PLAYLISTS && app->playlist_count > 0) {
                    Playlist *pl = &app->playlists[app->pl_index];
                    app->queue_count = pl->count < MAX_TRACKS ? pl->count : MAX_TRACKS;
                    for (int i = 0; i < app->queue_count; i++) app->queue[i] = pl->tracks[i];
                    app->queue_cursor = play_idx;
                } else if (app->tab == TAB_OFFLINE) {
                    app->queue_count = app->offline_count < MAX_TRACKS ? app->offline_count : MAX_TRACKS;
                    for (int i = 0; i < app->queue_count; i++) app->queue[i] = app->offline_tracks[i];
                    app->queue_cursor = play_idx;
                }
                if (play_idx < app->queue_count) {
                    play_copy = app->queue[play_idx];
                    ok = true;
                }
            }
            pthread_mutex_unlock(&app->lock);

            if (ok) audio_play_track(app, &play_copy, play_idx);
            break;
        }
        case 'n':
            if (app->queue_count > 0) {
                int nxt = (app->queue_playing_idx + 1) % app->queue_count;
                Track copy = app->queue[nxt];
                audio_play_track(app, &copy, nxt);
            }
            break;
        case 'N':
            if (app->queue_count > 0) {
                int prv = (app->queue_playing_idx - 1 + app->queue_count) % app->queue_count;
                Track copy = app->queue[prv];
                audio_play_track(app, &copy, prv);
            }
            break;
        case 'e': {
            char title_copy[160] = "";
            bool added = false;
            pthread_mutex_lock(&app->lock);
            Track *sel = get_selected_track_locked(app, NULL);
            if (sel && app->queue_count < MAX_TRACKS) {
                app->queue[app->queue_count++] = *sel;
                snprintf(title_copy, sizeof(title_copy), "%s", sel->title);
                added = true;
            }
            pthread_mutex_unlock(&app->lock);
            if (added) app_set_status(app, false, "Queued: %.140s", title_copy);
            break;
        }
        case 'a': {
            Track copy;
            bool ok = false;
            pthread_mutex_lock(&app->lock);
            Track *sel = get_selected_track_locked(app, NULL);
            if (sel && app->playlist_count > 0) {
                copy = *sel;
                ok = true;
            }
            pthread_mutex_unlock(&app->lock);
            if (ok) lib_add_to_playlist(app, app->pl_index, &copy);
            break;
        }
        case 'd':
            if (app->tab == TAB_PLAYLISTS && app->playlist_count > 0) {
                lib_remove_from_playlist(app, app->pl_index, app->pl_cursor);
            } else if (app->tab == TAB_OFFLINE && app->offline_count > 0) {
                lib_delete_offline(app, app->offline_cursor);
            } else if (app->tab == TAB_QUEUE && app->queue_count > 0) {
                pthread_mutex_lock(&app->lock);
                int idx = app->queue_cursor;
                if (idx >= 0 && idx < app->queue_count) {
                    for (int i = idx; i < app->queue_count - 1; i++) {
                        app->queue[i] = app->queue[i + 1];
                    }
                    app->queue_count--;
                    if (app->queue_playing_idx == idx) app->queue_playing_idx = -1;
                    else if (app->queue_playing_idx > idx) app->queue_playing_idx--;
                    if (app->queue_cursor >= app->queue_count && app->queue_cursor > 0) {
                        app->queue_cursor--;
                    }
                }
                pthread_mutex_unlock(&app->lock);
                app_set_status(app, false, "Removed track from queue");
            }
            break;
        case 'C':
            if (app->tab == TAB_QUEUE && app->queue_count > 0) {
                pthread_mutex_lock(&app->lock);
                app->queue_count = 0;
                app->queue_cursor = 0;
                app->queue_playing_idx = -1;
                pthread_mutex_unlock(&app->lock);
                app_set_status(app, false, "Cleared playback queue");
            }
            break;
        case 's': {
            Track copy;
            bool ok = false;
            pthread_mutex_lock(&app->lock);
            Track *sel = get_selected_track_locked(app, NULL);
            if (sel && !sel->is_local) { copy = *sel; ok = true; }
            else if (app->has_track && !app->now_playing.is_local) { copy = app->now_playing; ok = true; }
            pthread_mutex_unlock(&app->lock);
            if (ok) lib_download_async(app, &copy);
            break;
        }
        default: break;
    }
}

static void setup_signals(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_quit_sig;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* No SA_RESTART so select() wakes immediately on SIGTERM/SIGINT */
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    sa.sa_handler = on_winch;
    sigaction(SIGWINCH, &sa, NULL);
}

int main(int argc, char **argv) {
    setlocale(LC_ALL, "");
    curl_global_init(CURL_GLOBAL_DEFAULT);
    lib_ensure_dirs();

    ScleraApp app;
    memset(&app, 0, sizeof(app));
    pthread_mutex_init(&app.lock, NULL);
    app.running = true;
    app.ui_dirty = true;
    app.viz_settled = true;
    app.queue_playing_idx = -1;
    app.in_kitty = (getenv("KITTY_WINDOW_ID") != NULL);
    snprintf(app.status, sizeof(app.status), "Welcome to Sclera · Press '/' to search YouTube Music ad-free");

    theme_load(&app.theme);
    lib_load_playlists(&app);
    lib_scan_offline(&app);

    if (!audio_init(&app)) {
        fprintf(stderr, "Sclera: failed to initialize libmpv\n");
        pthread_mutex_destroy(&app.lock);
        curl_global_cleanup();
        return 1;
    }

    bool no_splash = false;
    char initial_query[MAX_INPUT_LEN] = "";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--no-splash") == 0) {
            no_splash = true;
        } else {
            if (initial_query[0]) strncat(initial_query, " ", sizeof(initial_query) - strlen(initial_query) - 1);
            strncat(initial_query, argv[i], sizeof(initial_query) - strlen(initial_query) - 1);
        }
    }
    if (initial_query[0]) {
        lib_search_async(&app, initial_query);
    }

    setup_signals();

    if (!no_splash) {
        run_tarang_splash();
    }

    term_enter_raw();
    update_term_size(&app);

    while (app.running && !g_quit) {
        if (g_resized) {
            g_resized = 0;
            update_term_size(&app);
            fputs("\033[2J\033[H", stdout);
            pthread_mutex_lock(&app.lock);
            app.cover_dirty = true;
            app.ui_dirty = true;
            pthread_mutex_unlock(&app.lock);
        }

        /* Live wallpaper theme hot-reload every 2 seconds */
        time_t now = time(NULL);
        if (now - app.last_theme_check >= 2) {
            app.last_theme_check = now;
            if (theme_check_reload(&app.theme)) {
                app_set_status(&app, false, "Synced live wallpaper colors!");
            }
        }

        audio_poll(&app);

        bool animating = (app.playing && !app.paused) || !app.viz_settled;
        if (animating) {
            ui_update_visualizer(&app);
            app.ui_dirty = true;
        }

        pthread_mutex_lock(&app.lock);
        bool need_render = app.ui_dirty || app.cover_dirty;
        app.ui_dirty = false;
        pthread_mutex_unlock(&app.lock);

        if (need_render) {
            ui_render(&app);
        }

        /* ~12 FPS when playing/animating, ultra-low-CPU 1Hz idle sleep on Celeron N3350 */
        struct timeval tv;
        if (animating) {
            tv.tv_sec = 0;
            tv.tv_usec = 80000;
        } else {
            tv.tv_sec = 1;
            tv.tv_usec = 0;
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        if (select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv) > 0) {
            handle_key(&app);
        }
    }

    app.running = false;
    term_leave_raw(&app);
    audio_shutdown(&app);
    lib_shutdown_workers(&app);
    cover_shutdown_worker(&app);
    pthread_mutex_destroy(&app.lock);
    curl_global_cleanup();
    return 0;
}
