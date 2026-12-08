#include <ctype.h>
#include <fcntl.h>
#include <locale.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define MAX_NOTIFS 256

typedef struct { uint8_t r, g, b; } RGB;
typedef struct {
    RGB fg, muted, accent, accent_fg, sel_bg, sel_fg, border, green, yellow, red;
    time_t last_mtime;
} Palette;

typedef struct {
    char ts[24];
    char app[48];
    char summary[160];
    char body[256];
} Notif;

static struct termios g_orig;
static bool g_in_raw = false;
static volatile sig_atomic_t g_quit = 0;
static volatile sig_atomic_t g_resized = 0;

static void on_quit(int s) { (void)s; g_quit = 1; }
static void on_winch(int s) { (void)s; g_resized = 1; }

static bool parse_hex(const char *s, RGB *out) {
    if (!s || s[0] != '#' || strlen(s) < 7) return false;
    unsigned int r = 0, g = 0, b = 0;
    if (sscanf(s + 1, "%2x%2x%2x", &r, &g, &b) != 3) return false;
    out->r = (uint8_t)r; out->g = (uint8_t)g; out->b = (uint8_t)b;
    return true;
}

static void palette_load(Palette *p) {
    p->fg        = (RGB){ 249, 220, 217 };
    p->muted     = (RGB){ 160, 130, 126 };
    p->accent    = (RGB){ 255, 180, 172 };
    p->accent_fg = (RGB){ 24, 11, 9 };
    p->sel_bg    = (RGB){ 85, 50, 48 };
    p->sel_fg    = (RGB){ 255, 240, 238 };
    p->border    = (RGB){ 85, 66, 64 };
    p->green     = (RGB){ 152, 224, 168 };
    p->yellow    = (RGB){ 242, 208, 138 };
    p->red       = (RGB){ 255, 138, 138 };

    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    char path[512];
    snprintf(path, sizeof(path), "%.440s/.config/kitty/chrysalis-colors.conf", home);
    struct stat st;
    if (stat(path, &st) == 0) p->last_mtime = st.st_mtime;

    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[256], k[64], v[64];
    while (fgets(line, sizeof(line), fp)) {
        if (sscanf(line, "%63s %63s", k, v) == 2) {
            RGB c;
            if (!parse_hex(v, &c)) continue;
            if (strcmp(k, "foreground") == 0) p->fg = c;
            else if (strcmp(k, "color8") == 0) p->muted = c;
            else if (strcmp(k, "cursor") == 0) p->accent = c;
            else if (strcmp(k, "cursor_text_color") == 0) p->accent_fg = c;
            else if (strcmp(k, "selection_background") == 0) p->sel_bg = c;
            else if (strcmp(k, "selection_foreground") == 0) p->sel_fg = c;
            else if (strcmp(k, "inactive_border_color") == 0) p->border = c;
            else if (strcmp(k, "color2") == 0) p->green = c;
            else if (strcmp(k, "color3") == 0) p->yellow = c;
            else if (strcmp(k, "color1") == 0) p->red = c;
        }
    }
    fclose(fp);
}

static bool palette_check_reload(Palette *p) {
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    char path[512];
    snprintf(path, sizeof(path), "%.440s/.config/kitty/chrysalis-colors.conf", home);
    struct stat st;
    if (stat(path, &st) == 0 && st.st_mtime != p->last_mtime) {
        palette_load(p);
        return true;
    }
    return false;
}

static void get_hist_path(char *out, size_t sz) {
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    snprintf(out, sz, "%.440s/.cache/retina/history.tsv", home);
}

static int acquire_hist_lock(void) {
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    char lpath[512];
    snprintf(lpath, sizeof(lpath), "%.440s/.cache/retina/history.lock", home);
    int fd = open(lpath, O_CREAT | O_RDWR, 0644);
    if (fd >= 0) flock(fd, LOCK_EX);
    return fd;
}

static void release_hist_lock(int fd) {
    if (fd >= 0) { flock(fd, LOCK_UN); close(fd); }
}

static int run_cmd_quiet(char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        FILE *dn = fopen("/dev/null", "w");
        if (dn) { dup2(fileno(dn), STDOUT_FILENO); dup2(fileno(dn), STDERR_FILENO); fclose(dn); }
        execvp(argv[0], argv);
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static bool is_dnd_active(void) {
    int pfd[2];
    if (pipe(pfd) != 0) return false;
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); return false; }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        FILE *dn = fopen("/dev/null", "w");
        if (dn) { dup2(fileno(dn), STDERR_FILENO); fclose(dn); }
        execlp("makoctl", "makoctl", "mode", (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    bool dnd = false;
    FILE *fp = fdopen(pfd[0], "r");
    if (fp) {
        char line[128];
        while (fgets(line, sizeof(line), fp)) {
            if (strstr(line, "do-not-disturb")) { dnd = true; break; }
        }
        fclose(fp);
    } else close(pfd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return dnd;
}

static bool toggle_dnd(void) {
    char *argv[] = { "makoctl", "mode", "-t", "do-not-disturb", NULL };
    run_cmd_quiet(argv);
    return is_dnd_active();
}

static int load_notifs(Notif *arr, int max_n, time_t *out_mtime) {
    char path[512];
    get_hist_path(path, sizeof(path));

    int lfd = acquire_hist_lock();
    struct stat st;
    if (stat(path, &st) == 0 && out_mtime) *out_mtime = st.st_mtime;

    FILE *fp = fopen(path, "r");
    if (!fp) { release_hist_lock(lfd); return 0; }

    Notif tmp[MAX_NOTIFS];
    int total = 0;
    char line[600];
    while (fgets(line, sizeof(line), fp)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!line[0]) continue;
        char *f1 = line;
        char *f2 = strchr(f1, '\t'); if (!f2) continue; *f2++ = '\0';
        char *f3 = strchr(f2, '\t'); if (!f3) continue; *f3++ = '\0';
        char *f4 = strchr(f3, '\t'); if (f4) *f4++ = '\0';

        Notif *n = &tmp[total % MAX_NOTIFS];
        memset(n, 0, sizeof(*n));
        snprintf(n->ts, sizeof(n->ts), "%.20s", f1);
        snprintf(n->app, sizeof(n->app), "%.44s", f2);
        snprintf(n->summary, sizeof(n->summary), "%.155s", f3);
        snprintf(n->body, sizeof(n->body), "%.250s", f4 ? f4 : "");
        total++;
    }
    fclose(fp);
    release_hist_lock(lfd);

    int count = total < max_n ? total : max_n;
    for (int i = 0; i < count; i++) {
        arr[i] = tmp[(total - 1 - i) % MAX_NOTIFS];
    }
    return count;
}

static void save_notifs(const Notif *arr, int count, time_t *out_mtime) {
    char path[512], tmp[560];
    get_hist_path(path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%.511s.tmp.%ld", path, (long)getpid());

    int lfd = acquire_hist_lock();
    FILE *fp = fopen(tmp, "w");
    if (!fp) { release_hist_lock(lfd); return; }
    for (int i = count - 1; i >= 0; i--) {
        fprintf(fp, "%s\t%s\t%s\t%s\n", arr[i].ts, arr[i].app, arr[i].summary, arr[i].body);
    }
    int err = ferror(fp);
    if (fclose(fp) != 0) err = 1;
    if (err == 0) {
        rename(tmp, path);
        struct stat st;
        if (stat(path, &st) == 0 && out_mtime) *out_mtime = st.st_mtime;
    } else {
        remove(tmp);
    }
    release_hist_lock(lfd);
}

static bool contains_ci(const char *hay, const char *needle) {
    if (!needle || !needle[0]) return true;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        if (strncasecmp(p, needle, nlen) == 0) return true;
    }
    return false;
}

static void term_enter(void) {
    tcgetattr(STDIN_FILENO, &g_orig);
    struct termios raw = g_orig;
    raw.c_lflag &= (tcflag_t)~(ECHO | ICANON);
    raw.c_cc[VMIN] = 0; raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    tcflush(STDIN_FILENO, TCIFLUSH);
    g_in_raw = true;
    fputs("\033[?1049h\033[?25l\033[2J\033[H", stdout);
    fflush(stdout);
}

static void term_leave(void) {
    if (!g_in_raw) return;
    fputs("\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig);
    g_in_raw = false;
}

int main(int argc, char **argv) {
    setlocale(LC_ALL, "");
    if (argc > 1 && strcmp(argv[1], "--dnd") == 0) {
        bool on = toggle_dnd();
        printf("Retina Do Not Disturb: %s\n", on ? "ON" : "OFF");
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "--clear") == 0) {
        save_notifs(NULL, 0, NULL);
        printf("Retina notification history cleared.\n");
        return 0;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_quit;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    sa.sa_handler = on_winch;
    sigaction(SIGWINCH, &sa, NULL);

    Palette pal;
    palette_load(&pal);
    Notif items[MAX_NOTIFS];
    time_t hist_mtime = 0;
    int count = load_notifs(items, MAX_NOTIFS, &hist_mtime);
    bool dnd = is_dnd_active();
    int cursor = 0;
    bool searching = false;
    bool dirty = true;
    char filter[96] = "";
    char status[160] = "Retina · /:Filter  m:Toggle DND  x:Dismiss Popups  d:Delete  C:Clear  t:Test  q:Quit";

    char hist_path[512];
    get_hist_path(hist_path, sizeof(hist_path));

    term_enter();
    time_t last_check = time(NULL);
    time_t last_dnd_check = last_check;

    while (!g_quit) {
        if (g_resized) { g_resized = 0; fputs("\033[2J\033[H", stdout); dirty = true; }

        time_t now = time(NULL);
        if (now - last_check >= 2) {
            last_check = now;
            if (palette_check_reload(&pal)) dirty = true;
            struct stat st;
            if (stat(hist_path, &st) == 0 && st.st_mtime != hist_mtime) {
                count = load_notifs(items, MAX_NOTIFS, &hist_mtime);
                dirty = true;
            }
            if (now - last_dnd_check >= 10) {
                last_dnd_check = now;
                bool ndnd = is_dnd_active();
                if (ndnd != dnd) { dnd = ndnd; dirty = true; }
            }
        }

        int match_idx[MAX_NOTIFS];
        int mcount = 0;
        for (int i = 0; i < count; i++) {
            if (contains_ci(items[i].app, filter) || contains_ci(items[i].summary, filter) || contains_ci(items[i].body, filter)) {
                match_idx[mcount++] = i;
            }
        }
        if (cursor >= mcount) cursor = mcount > 0 ? mcount - 1 : 0;

        if (dirty) {
            dirty = false;
            struct winsize ws;
            int w = 96, h = 26;
            if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 40) { w = ws.ws_col; h = ws.ws_row; }

            char c_acc[32], c_abg[32], c_afg[32], c_fg[32], c_mut[32], c_sbg[32], c_sfg[32], c_brd[32], c_grn[32], c_red[32], c_ylw[32];
            snprintf(c_acc, sizeof(c_acc), "\033[38;2;%u;%u;%um", pal.accent.r, pal.accent.g, pal.accent.b);
            snprintf(c_abg, sizeof(c_abg), "\033[48;2;%u;%u;%um", pal.accent.r, pal.accent.g, pal.accent.b);
            snprintf(c_afg, sizeof(c_afg), "\033[38;2;%u;%u;%um", pal.accent_fg.r, pal.accent_fg.g, pal.accent_fg.b);
            snprintf(c_fg,  sizeof(c_fg),  "\033[38;2;%u;%u;%um", pal.fg.r, pal.fg.g, pal.fg.b);
            snprintf(c_mut, sizeof(c_mut), "\033[38;2;%u;%u;%um", pal.muted.r, pal.muted.g, pal.muted.b);
            snprintf(c_sbg, sizeof(c_sbg), "\033[48;2;%u;%u;%um", pal.sel_bg.r, pal.sel_bg.g, pal.sel_bg.b);
            snprintf(c_sfg, sizeof(c_sfg), "\033[38;2;%u;%u;%um", pal.sel_fg.r, pal.sel_fg.g, pal.sel_fg.b);
            snprintf(c_brd, sizeof(c_brd), "\033[38;2;%u;%u;%um", pal.border.r, pal.border.g, pal.border.b);
            snprintf(c_grn, sizeof(c_grn), "\033[38;2;%u;%u;%um", pal.green.r, pal.green.g, pal.green.b);
            snprintf(c_red, sizeof(c_red), "\033[38;2;%u;%u;%um", pal.red.r, pal.red.g, pal.red.b);
            snprintf(c_ylw, sizeof(c_ylw), "\033[38;2;%u;%u;%um", pal.yellow.r, pal.yellow.g, pal.yellow.b);

            fputs("\033[?2026h\033[H", stdout);
            printf("\033[2K%s%s\033[1m RETINA %s  %sNOTIFICATION CENTER (%d)%s  %s[%s]%s\n",
                   c_abg, c_afg, "\033[0m", c_fg, mcount, "\033[0m",
                   dnd ? c_red : c_grn, dnd ? "DND ON" : "ACTIVE", "\033[0m");
            printf("%s", c_brd); for (int i = 0; i < w; i++) fputs("─", stdout); fputs("\033[0m\n", stdout);

            int rows = h - 5;
            if (rows < 3) rows = 3;
            int start = cursor - rows / 2;
            if (start < 0) start = 0;
            if (start + rows > mcount) start = mcount - rows;
            if (start < 0) start = 0;

            for (int i = 0; i < rows; i++) {
                printf("\033[2K");
                int idx = start + i;
                if (idx < mcount) {
                    Notif *n = &items[match_idx[idx]];
                    char row[512];
                    if (n->body[0]) snprintf(row, sizeof(row), "[%s] %-14.14s  %s — %s", n->ts, n->app, n->summary, n->body);
                    else snprintf(row, sizeof(row), "[%s] %-14.14s  %s", n->ts, n->app, n->summary);
                    if (idx == cursor) {
                        printf("%s%s\033[1m %.*s %s\n", c_sbg, c_sfg, w - 3, row, "\033[0m");
                    } else {
                        printf("%s %.*s%s\n", c_fg, w - 2, row, "\033[0m");
                    }
                } else if (i == 0 && mcount == 0) {
                    printf(" %sNo notifications logged yet. Press 't' to send a test notification.%s\n", c_mut, "\033[0m");
                } else {
                    putchar('\n');
                }
            }

            printf("\033[2K%s", c_brd); for (int i = 0; i < w; i++) fputs("─", stdout); fputs("\033[0m\n", stdout);
            printf("\033[2K");
            if (searching) {
                printf(" %s\033[1mFILTER:%s %s%s▌%s  %s(Enter/Esc to close)%s", c_acc, "\033[0m", c_fg, filter, "\033[0m", c_mut, "\033[0m");
            } else {
                printf(" %s%.*s%s", c_ylw, w - 2, status, "\033[0m");
            }
            fputs("\033[?2026l", stdout);
            fflush(stdout);
        }

        struct timeval tv = { 2, 0 };
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        if (select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv) > 0) {
            unsigned char buf[16];
            ssize_t rn = read(STDIN_FILENO, buf, sizeof(buf));
            if (rn <= 0) continue;
            dirty = true;

            if (searching) {
                if (buf[0] == 27 || buf[0] == '\r' || buf[0] == '\n') { searching = false; continue; }
                if (buf[0] == 127 || buf[0] == 8) {
                    size_t l = strlen(filter);
                    if (l > 0) filter[l - 1] = '\0';
                } else if (buf[0] >= 32 && buf[0] < 127 && strlen(filter) + 1 < sizeof(filter)) {
                    size_t l = strlen(filter);
                    filter[l] = (char)buf[0]; filter[l + 1] = '\0';
                }
                continue;
            }

            if (rn >= 3 && buf[0] == 27 && buf[1] == '[') {
                if (buf[2] == 'A' && cursor > 0) cursor--;
                else if (buf[2] == 'B' && cursor + 1 < mcount) cursor++;
                continue;
            }
            switch (buf[0]) {
                case 'q': case 'Q': g_quit = 1; break;
                case 'j': if (cursor + 1 < mcount) cursor++; break;
                case 'k': if (cursor > 0) cursor--; break;
                case '/': searching = true; break;
                case 'm':
                    dnd = toggle_dnd();
                    last_dnd_check = time(NULL);
                    snprintf(status, sizeof(status), "Do Not Disturb: %s", dnd ? "ON (notifications muted)" : "OFF (active)");
                    break;
                case 'x': {
                    char *cmd[] = { "makoctl", "dismiss", "-a", NULL };
                    run_cmd_quiet(cmd);
                    snprintf(status, sizeof(status), "Dismissed all active popups");
                    break;
                }
                case 't': {
                    char *cmd[] = { "notify-send", "-a", "Retina", "Retina Active", "Notification logging & DND ready.", NULL };
                    run_cmd_quiet(cmd);
                    snprintf(status, sizeof(status), "Sent test notification");
                    break;
                }
                case 'd':
                    if (mcount > 0) {
                        int del = match_idx[cursor];
                        for (int i = del; i < count - 1; i++) items[i] = items[i + 1];
                        count--;
                        save_notifs(items, count, &hist_mtime);
                        snprintf(status, sizeof(status), "Deleted notification");
                    }
                    break;
                case 'C':
                    count = 0; cursor = 0;
                    save_notifs(items, 0, &hist_mtime);
                    snprintf(status, sizeof(status), "Cleared notification history");
                    break;
                default: break;
            }
        }
    }
    term_leave();
    return 0;
}
