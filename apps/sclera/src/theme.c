#define _POSIX_C_SOURCE 200809L

#include "sclera.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static bool parse_hex_rgb(const char *hex, RGB *out) {
    if (!hex) return false;
    while (*hex == ' ' || *hex == '\t') hex++;
    if (*hex == '#') hex++;
    if (strlen(hex) < 6) return false;
    unsigned int r = 0, g = 0, b = 0;
    if (sscanf(hex, "%02x%02x%02x", &r, &g, &b) == 3) {
        out->r = (uint8_t)r;
        out->g = (uint8_t)g;
        out->b = (uint8_t)b;
        return true;
    }
    return false;
}

static void theme_set_defaults(ThemePalette *t) {
    t->bg        = (RGB){ 14,  22,  33 };
    t->surface   = (RGB){ 23,  33,  43 };
    t->fg        = (RGB){ 235, 240, 245 };
    t->muted     = (RGB){ 134, 147, 150 };
    t->accent    = (RGB){ 0,   218, 246 };
    t->accent_fg = (RGB){ 0,   54,  62 };
    t->sel_bg    = (RGB){ 0,   78,  90 };
    t->sel_fg    = (RGB){ 161, 239, 255 };
    t->border    = (RGB){ 61,  73,  76 };
    t->green     = (RGB){ 143, 213, 166 };
    t->yellow    = (RGB){ 232, 196, 122 };
    t->red       = (RGB){ 255, 180, 171 };
    t->purple    = (RGB){ 167, 128, 244 };
    t->last_mtime = 0;
}

static void get_kitty_colors_path(char *out, size_t sz) {
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    snprintf(out, sz, "%s/.config/kitty/chrysalis-colors.conf", home);
}

void theme_load(ThemePalette *t) {
    theme_set_defaults(t);
    char path[512];
    get_kitty_colors_path(path, sizeof(path));

    struct stat st;
    if (stat(path, &st) == 0) {
        t->last_mtime = st.st_mtime;
    }

    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        char key[64], val[64];
        if (sscanf(line, "%63s %63s", key, val) != 2) continue;
        if (key[0] == '#') continue;

        RGB c;
        if (!parse_hex_rgb(val, &c)) continue;

        if (strcmp(key, "background") == 0)              t->bg = c;
        else if (strcmp(key, "inactive_tab_background") == 0) t->surface = c;
        else if (strcmp(key, "foreground") == 0)         t->fg = c;
        else if (strcmp(key, "color8") == 0)             t->muted = c;
        else if (strcmp(key, "cursor") == 0)             t->accent = c;
        else if (strcmp(key, "cursor_text_color") == 0)  t->accent_fg = c;
        else if (strcmp(key, "selection_background") == 0) t->sel_bg = c;
        else if (strcmp(key, "selection_foreground") == 0) t->sel_fg = c;
        else if (strcmp(key, "inactive_border_color") == 0) t->border = c;
        else if (strcmp(key, "color2") == 0)             t->green = c;
        else if (strcmp(key, "color3") == 0)             t->yellow = c;
        else if (strcmp(key, "color1") == 0)             t->red = c;
        else if (strcmp(key, "color5") == 0)             t->purple = c;
    }
    fclose(fp);
}

bool theme_check_reload(ThemePalette *t) {
    char path[512];
    get_kitty_colors_path(path, sizeof(path));
    struct stat st;
    if (stat(path, &st) == 0 && st.st_mtime != t->last_mtime) {
        theme_load(t);
        return true;
    }
    return false;
}

void ansi_fg(char *buf, size_t sz, RGB c) {
    snprintf(buf, sz, "\033[38;2;%u;%u;%um", c.r, c.g, c.b);
}

void ansi_bg(char *buf, size_t sz, RGB c) {
    snprintf(buf, sz, "\033[48;2;%u;%u;%um", c.r, c.g, c.b);
}
