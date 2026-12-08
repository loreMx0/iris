#include <ctype.h>
#include <locale.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define MAX_BINDS 128

typedef struct { uint8_t r, g, b; } RGB;
typedef struct {
    RGB fg, muted, accent, accent_fg, sel_bg, sel_fg, border, green, yellow;
    time_t last_mtime;
} Palette;

typedef struct {
    char key[48];
    char desc[160];
} Keybind;

typedef struct {
    const char *name;
    const char *desc;
    const char *cmd;
    bool        close_after;
} ActionItem;

static const ActionItem ACTIONS[] = {
    { "Iris Control Center",        "System themes, Waybar, Hyprland & wallpaper",       "~/.local/bin/iris-settings", true },
    { "Sclera Music Player",        "Ad-free YouTube Music TUI + Kitty cover art",       "kitty --title 'Sclera Music' -e ~/.local/bin/sclera", true },
    { "Cornea Dashboard (TUI)",     "Live CPU/RAM/ZRAM, Pomodoro & Retina feed",         "kitty --title 'Cornea' -e ~/.local/bin/cornea", true },
    { "Cornea on Vivo Y91 (Phone)", "Offloaded phone dashboard (uses Vivo Y91 CPU/GPU)", "kitty --title 'Cornea Phone' -e ~/.local/bin/cornea --phone", true },
    { "Retina Notification Center", "Browse notification history & Do Not Disturb",      "kitty --title 'Retina' -e ~/.local/bin/retina", true },
    { "Toggle Do Not Disturb",      "Mute / unmute Mako desktop popups",                 "~/.local/bin/retina --dnd", false },
    { "Phone Monitor ON (USB)",     "Enable Vivo Y91 second screen (Workspace 10)",      "~/.local/bin/phone-monitor on", false },
    { "Phone Monitor OFF",          "Disable Vivo Y91 virtual screen & USB tunnel",      "~/.local/bin/phone-monitor off", false },
    { "Dark Souls (Optimized)",     "Launch PTDE with DXVK 1.10.3 + 240p gaming mode",   "~/.local/bin/play-dark-souls", true },
    { "Random Wallpaper + Sync",    "Switch wallpaper & live-sync all Chrysalis colors", "~/.local/bin/theme-sync --random", false },
    { "Cycle Waybar Style",         "Switch between pills / strip / island / centered",  "~/.local/bin/iris-waybar-style --cycle", false },
};
#define NUM_ACTIONS ((int)(sizeof(ACTIONS) / sizeof(ACTIONS[0])))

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

static void parse_lua_binds(const char *rel_path, Keybind *binds, int *count) {
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    char path[512];
    snprintf(path, sizeof(path), "%.400s/%s", home, rel_path);
    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char line[512], last_comment[160] = "";
    while (fgets(line, sizeof(line), fp) && *count < MAX_BINDS) {
        line[strcspn(line, "\r\n")] = '\0';
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) { last_comment[0] = '\0'; continue; }
        if (strncmp(p, "--", 2) == 0) {
            p += 2;
            while (*p == ' ' || *p == '\t') p++;
            snprintf(last_comment, sizeof(last_comment), "%.155s", p);
            continue;
        }
        char *b = strstr(p, "hl.bind(");
        if (!b) continue;
        char *q1 = strchr(b, '"');
        if (!q1) continue;
        char *q2 = strchr(q1 + 1, '"');
        if (!q2) continue;

        char key[48] = "";
        if (strstr(b, "mainMod")) {
            snprintf(key, sizeof(key), "SUPER%.*s", (int)(q2 - q1 - 1), q1 + 1);
        } else {
            snprintf(key, sizeof(key), "%.*s", (int)(q2 - q1 - 1), q1 + 1);
        }

        Keybind *kb = &binds[(*count)++];
        snprintf(kb->key, sizeof(kb->key), "%.47s", key);
        if (last_comment[0]) {
            snprintf(kb->desc, sizeof(kb->desc), "%.155s", last_comment);
            last_comment[0] = '\0';
        } else {
            char *comma = strchr(q2 + 1, ',');
            if (comma) {
                comma++;
                while (*comma == ' ') comma++;
                snprintf(kb->desc, sizeof(kb->desc), "%.155s", comma);
            } else {
                snprintf(kb->desc, sizeof(kb->desc), "Hyprland action");
            }
        }
    }
    fclose(fp);
}

static void launch_detached(const char *cmd) {
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        pid_t p2 = fork();
        if (p2 == 0) {
            FILE *dn = fopen("/dev/null", "w");
            if (dn) { dup2(fileno(dn), STDOUT_FILENO); dup2(fileno(dn), STDERR_FILENO); fclose(dn); }
            execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    if (pid > 0) { int st = 0; waitpid(pid, &st, 0); }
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

int main(void) {
    setlocale(LC_ALL, "");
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

    Keybind binds[MAX_BINDS];
    int bind_count = 0;
    parse_lua_binds(".config/hypr/rofi.lua", binds, &bind_count);
    parse_lua_binds(".config/hypr/hyprland.lua", binds, &bind_count);

    int tab = 0;
    int cur0 = 0, cur1 = 0;
    bool searching = false;
    bool dirty = true;
    char filter[96] = "";
    char status[160] = "Tab/1-2:Switch  Enter:Launch  /:Filter  j/k:Move  q:Quit";

    term_enter();
    while (!g_quit) {
        if (g_resized) { g_resized = 0; fputs("\033[2J\033[H", stdout); dirty = true; }
        if (palette_check_reload(&pal)) dirty = true;

        int match[MAX_BINDS], mcount = 0;
        if (tab == 0) {
            for (int i = 0; i < NUM_ACTIONS; i++) {
                if (contains_ci(ACTIONS[i].name, filter) || contains_ci(ACTIONS[i].desc, filter)) match[mcount++] = i;
            }
            if (cur0 >= mcount) cur0 = mcount > 0 ? mcount - 1 : 0;
        } else {
            for (int i = 0; i < bind_count; i++) {
                if (contains_ci(binds[i].key, filter) || contains_ci(binds[i].desc, filter)) match[mcount++] = i;
            }
            if (cur1 >= mcount) cur1 = mcount > 0 ? mcount - 1 : 0;
        }
        int cur = (tab == 0) ? cur0 : cur1;

        if (dirty) {
            dirty = false;
            struct winsize ws;
            int w = 96, h = 26;
            if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 40) { w = ws.ws_col; h = ws.ws_row; }

            char c_acc[32], c_abg[32], c_afg[32], c_fg[32], c_mut[32], c_sbg[32], c_sfg[32], c_brd[32], c_ylw[32];
            snprintf(c_acc, sizeof(c_acc), "\033[38;2;%u;%u;%um", pal.accent.r, pal.accent.g, pal.accent.b);
            snprintf(c_abg, sizeof(c_abg), "\033[48;2;%u;%u;%um", pal.accent.r, pal.accent.g, pal.accent.b);
            snprintf(c_afg, sizeof(c_afg), "\033[38;2;%u;%u;%um", pal.accent_fg.r, pal.accent_fg.g, pal.accent_fg.b);
            snprintf(c_fg,  sizeof(c_fg),  "\033[38;2;%u;%u;%um", pal.fg.r, pal.fg.g, pal.fg.b);
            snprintf(c_mut, sizeof(c_mut), "\033[38;2;%u;%u;%um", pal.muted.r, pal.muted.g, pal.muted.b);
            snprintf(c_sbg, sizeof(c_sbg), "\033[48;2;%u;%u;%um", pal.sel_bg.r, pal.sel_bg.g, pal.sel_bg.b);
            snprintf(c_sfg, sizeof(c_sfg), "\033[38;2;%u;%u;%um", pal.sel_fg.r, pal.sel_fg.g, pal.sel_fg.b);
            snprintf(c_brd, sizeof(c_brd), "\033[38;2;%u;%u;%um", pal.border.r, pal.border.g, pal.border.b);
            snprintf(c_ylw, sizeof(c_ylw), "\033[38;2;%u;%u;%um", pal.yellow.r, pal.yellow.g, pal.yellow.b);

            fputs("\033[?2026h\033[H", stdout);
            printf("\033[2K%s%s\033[1m IRIS HUB %s  ", c_abg, c_afg, "\033[0m");
            printf("%s%s\033[1m [1] Quick Launch %s  %s%s\033[1m [2] Live Keybinds (%d) %s\n",
                   tab == 0 ? c_sbg : "", tab == 0 ? c_sfg : c_mut, "\033[0m",
                   tab == 1 ? c_sbg : "", tab == 1 ? c_sfg : c_mut, bind_count, "\033[0m");
            printf("%s", c_brd); for (int i = 0; i < w; i++) fputs("─", stdout); fputs("\033[0m\n", stdout);

            int rows = h - 5;
            if (rows < 3) rows = 3;
            int start = cur - rows / 2;
            if (start < 0) start = 0;
            if (start + rows > mcount) start = mcount - rows;
            if (start < 0) start = 0;

            for (int i = 0; i < rows; i++) {
                printf("\033[2K");
                int idx = start + i;
                if (idx < mcount) {
                    char row[320];
                    if (tab == 0) {
                        const ActionItem *a = &ACTIONS[match[idx]];
                        snprintf(row, sizeof(row), "%-28.28s  %s", a->name, a->desc);
                    } else {
                        const Keybind *kb = &binds[match[idx]];
                        snprintf(row, sizeof(row), "%-24.24s  %s", kb->key, kb->desc);
                    }
                    if (idx == cur) {
                        printf("%s%s\033[1m %.*s %s\n", c_sbg, c_sfg, w - 3, row, "\033[0m");
                    } else {
                        printf("%s %.*s%s\n", c_fg, w - 2, row, "\033[0m");
                    }
                } else {
                    putchar('\n');
                }
            }

            printf("\033[2K%s", c_brd); for (int i = 0; i < w; i++) fputs("─", stdout); fputs("\033[0m\n", stdout);
            printf("\033[2K");
            if (searching) {
                printf(" %s\033[1mFILTER:%s %s%s▌%s  %s(Enter/Esc)%s", c_acc, "\033[0m", c_fg, filter, "\033[0m", c_mut, "\033[0m");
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
                if (buf[2] == 'A' && cur > 0) { if (tab == 0) cur0--; else cur1--; }
                else if (buf[2] == 'B' && cur + 1 < mcount) { if (tab == 0) cur0++; else cur1++; }
                continue;
            }
            switch (buf[0]) {
                case 'q': case 'Q': case 27: g_quit = 1; break;
                case '\t': tab = 1 - tab; break;
                case '1': tab = 0; break;
                case '2': tab = 1; break;
                case 'j': if (cur + 1 < mcount) { if (tab == 0) cur0++; else cur1++; } break;
                case 'k': if (cur > 0) { if (tab == 0) cur0--; else cur1--; } break;
                case '/': searching = true; break;
                case '\r': case '\n':
                    if (tab == 0 && mcount > 0) {
                        const ActionItem *a = &ACTIONS[match[cur0]];
                        launch_detached(a->cmd);
                        snprintf(status, sizeof(status), "Launched: %s", a->name);
                        if (a->close_after) g_quit = 1;
                    }
                    break;
                default: break;
            }
        }
    }
    term_leave();
    return 0;
}
