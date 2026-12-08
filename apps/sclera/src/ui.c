#include "sclera.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* Truncate UTF-8 string safely by BOTH byte capacity (dst_sz) AND terminal columns (max_cols) */
static void trunc_cols(const char *src, char *dst, size_t dst_sz, int max_cols, int *out_cols) {
    if (out_cols) *out_cols = 0;
    if (!dst || dst_sz == 0) return;
    dst[0] = '\0';
    if (!src || max_cols <= 0) return;

    mbstate_t st;
    memset(&st, 0, sizeof(st));
    const char *p = src;
    size_t out_len = 0;
    int cols = 0;

    while (*p && out_len + 1 < dst_sz && cols < max_cols) {
        if (*p == '\n' || *p == '\r' || *p == '\t') {
            dst[out_len++] = ' ';
            cols++;
            p++;
            continue;
        }
        wchar_t wc = 0;
        size_t n = mbrtowc(&wc, p, strlen(p), &st);
        if (n == (size_t)-1 || n == (size_t)-2) {
            /* Invalid byte sequence: replace with space and reset shift state */
            memset(&st, 0, sizeof(st));
            dst[out_len++] = ' ';
            cols++;
            p++;
            continue;
        }
        if (n == 0) break;

        int cw = wcwidth(wc);
        if (cw < 0) cw = 0;
        if (cols + cw > max_cols) break;
        if (out_len + n >= dst_sz) break;

        memcpy(dst + out_len, p, n);
        out_len += n;
        cols += cw;
        p += n;
    }

    dst[out_len] = '\0';
    if (out_cols) *out_cols = cols;
}

static void print_padded(const char *str, int rendered_cols, int target_cols) {
    fputs(str, stdout);
    int pad = target_cols - rendered_cols;
    while (pad-- > 0) fputc(' ', stdout);
}

static void fmt_time(double sec, char *buf, size_t sz) {
    if (sec < 0) sec = 0;
    int s = (int)sec;
    int m = s / 60;
    s %= 60;
    snprintf(buf, sz, "%02d:%02d", m, s);
}

void ui_update_visualizer(ScleraApp *app) {
    app->frame_tick++;
    double t = (double)app->frame_tick * 0.22;
    bool all_settled = true;

    for (int i = 0; i < 16; i++) {
        if (app->playing && !app->paused) {
            double wave = 0.45 + 0.30 * sin(t + i * 0.55) + 0.25 * cos(t * 1.7 - i * 0.85);
            if (wave < 0.08) wave = 0.08;
            if (wave > 1.0) wave = 1.0;
            app->viz_bars[i] = app->viz_bars[i] * 0.45f + (float)wave * 0.55f;
            all_settled = false;
        } else {
            if (app->viz_bars[i] > 0.055f) {
                app->viz_bars[i] *= 0.72f;
                if (app->viz_bars[i] < 0.05f) app->viz_bars[i] = 0.05f;
                all_settled = false;
            } else {
                app->viz_bars[i] = 0.05f;
            }
        }
    }
    app->viz_settled = all_settled;
}

static void move_to(int row, int col) {
    printf("\033[%d;%dH", row, col);
}

void ui_render(ScleraApp *app) {
    int w = app->term_w > 70 ? app->term_w : 70;
    int h = app->term_h > 20 ? app->term_h : 20;

    ThemePalette *th = &app->theme;
    char c_fg[32], c_mut[32], c_acc[32], c_acc_fg[32], c_acc_bg[32];
    char c_sel_bg[32], c_sel_fg[32], c_brd[32], c_grn[32], c_ylw[32], c_red[32], c_pur[32], c_surf[32];
    ansi_fg(c_fg, sizeof(c_fg), th->fg);
    ansi_fg(c_mut, sizeof(c_mut), th->muted);
    ansi_fg(c_acc, sizeof(c_acc), th->accent);
    ansi_fg(c_acc_fg, sizeof(c_acc_fg), th->accent_fg);
    ansi_bg(c_acc_bg, sizeof(c_acc_bg), th->accent);
    ansi_bg(c_sel_bg, sizeof(c_sel_bg), th->sel_bg);
    ansi_fg(c_sel_fg, sizeof(c_sel_fg), th->sel_fg);
    ansi_fg(c_brd, sizeof(c_brd), th->border);
    ansi_fg(c_grn, sizeof(c_grn), th->green);
    ansi_fg(c_ylw, sizeof(c_ylw), th->yellow);
    ansi_fg(c_red, sizeof(c_red), th->red);
    ansi_fg(c_pur, sizeof(c_pur), th->purple);
    ansi_bg(c_surf, sizeof(c_surf), th->surface);

    const char *rst = "\033[0m";

    /* Begin Kitty Synchronized Output to prevent tearing/flicker */
    fputs("\033[?2026h", stdout);

    /* Snapshot shared cover & now-playing state under lock */
    pthread_mutex_lock(&app->lock);
    bool has_cover_img = app->has_track && app->in_kitty && app->cover_path[0] != '\0';
    Track np_copy = app->now_playing;
    bool has_track = app->has_track;
    pthread_mutex_unlock(&app->lock);

    /* 1. Top Header Bar */
    move_to(1, 1);
    printf("\033[2K%s%s\033[1m SCLERA %s ", c_acc_bg, c_acc_fg, rst);

    const char *tabs[] = { "[1] Search", "[2] Playlists", "[3] Offline", "[4] Queue" };
    for (int i = 0; i < 4; i++) {
        if ((int)app->tab == i) {
            printf("%s%s\033[1m %s %s ", c_sel_bg, c_sel_fg, tabs[i], rst);
        } else {
            printf("%s %s %s ", c_mut, tabs[i], rst);
        }
    }

    const char *loop_str[] = { "OFF", "ONE", "ALL" };
    const char *play_badge = !has_track ? "IDLE" : (app->paused ? "PAUSED" : (app->playing ? "PLAYING" : "STOPPED"));
    printf(" %s[%s]%s %sLOOP:%s%s %sVOL:%.0f%%%s%s",
           app->playing && !app->paused ? c_grn : c_ylw, play_badge, rst,
           c_pur, loop_str[app->loop_mode], rst,
           c_acc, app->muted ? 0.0 : app->volume, app->muted ? " (M)" : "", rst);

    /* Top horizontal divider */
    move_to(2, 1);
    printf("%s", c_brd);
    for (int x = 0; x < w; x++) fputs("─", stdout);
    fputs(rst, stdout);

    /* Layout split: Left Now-Playing Card (36 cols) | Right Track Browser */
    int left_w = 36;
    if (w < 96) left_w = 30;
    int right_x = left_w + 2;
    int right_w = w - right_x;
    if (right_w < 20) right_w = 20;
    int body_top = 3;
    int body_bot = h - 3;

    /* Draw vertical divider */
    for (int r = body_top; r <= body_bot; r++) {
        move_to(r, left_w + 1);
        printf("%s│%s", c_brd, rst);
    }

    /* 2. Left Panel — Sharp 0px Cover Art Frame + Now Playing + Visualizer + Progress */
    int cov_w = left_w - 4;
    int cov_h = (body_bot - body_top) - 9;
    if (cov_h > 13) cov_h = 13;
    if (cov_h < 6) cov_h = 6;

    move_to(body_top, 2);
    printf("%s┌", c_brd);
    for (int i = 0; i < cov_w; i++) fputs("─", stdout);
    printf("┐%s", rst);
    for (int r = 1; r <= cov_h; r++) {
        move_to(body_top + r, 2);
        if (!has_cover_img) {
            /* Only fill interior when no Kitty cover art is active */
            printf("%s│%s%*s%s│%s", c_brd, rst, cov_w, "", c_brd, rst);
        } else {
            /* Draw left & right borders only so Kitty image cells stay untouched */
            printf("%s│%s", c_brd, rst);
            move_to(body_top + r, 2 + cov_w + 1);
            printf("%s│%s", c_brd, rst);
        }
    }
    move_to(body_top + cov_h + 1, 2);
    printf("%s└", c_brd);
    for (int i = 0; i < cov_w; i++) fputs("─", stdout);
    printf("┘%s", rst);

    if (!has_cover_img) {
        const char *ph = has_track ? "♪  LOADING COVER ART..." : "♪  NO TRACK PLAYING";
        char ph_buf[128];
        int ph_cols = 0;
        trunc_cols(ph, ph_buf, sizeof(ph_buf), cov_w - 2, &ph_cols);
        move_to(body_top + cov_h / 2, 4);
        printf("%s", c_mut);
        print_padded(ph_buf, ph_cols, cov_w - 2);
        fputs(rst, stdout);
    }

    int info_row = body_top + cov_h + 3;
    char tbuf[256], abuf[256];
    int tcols = 0, acols = 0;
    trunc_cols(has_track ? np_copy.title : "Press / to search YT Music", tbuf, sizeof(tbuf), left_w - 3, &tcols);
    trunc_cols(has_track ? np_copy.artist : "Ad-free · Wallpaper synced", abuf, sizeof(abuf), left_w - 3, &acols);

    move_to(info_row, 2);
    printf("%s\033[1m", c_acc);
    print_padded(tbuf, tcols, left_w - 2);
    fputs(rst, stdout);

    move_to(info_row + 1, 2);
    printf("%s", c_mut);
    print_padded(abuf, acols, left_w - 2);
    fputs(rst, stdout);

    /* 16-bar Live Equalizer Visualizer */
    const char *blocks[] = { "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█" };
    move_to(info_row + 3, 2);
    for (int i = 0; i < 16 && (i * 2) < left_w - 3; i++) {
        int lvl = (int)(app->viz_bars[i] * 7.99f);
        if (lvl < 0) lvl = 0;
        if (lvl > 7) lvl = 7;
        printf("%s%s %s", (i % 3 == 0) ? c_acc : ((i % 3 == 1) ? c_pur : c_grn), blocks[lvl], rst);
    }

    /* Progress Bar */
    char p_str[16], d_str[16];
    fmt_time(app->time_pos, p_str, sizeof(p_str));
    fmt_time(app->duration, d_str, sizeof(d_str));
    int bar_w = left_w - 15;
    if (bar_w < 8) bar_w = 8;
    double frac = (app->duration > 0.1) ? (app->time_pos / app->duration) : 0.0;
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    int filled = (int)(frac * bar_w);

    move_to(info_row + 5, 2);
    printf("%s%s %s", c_fg, p_str, c_acc);
    for (int i = 0; i < bar_w; i++) {
        if (i < filled) fputs("━", stdout);
        else if (i == filled) fputs("●", stdout);
        else printf("%s─%s", c_brd, c_acc);
    }
    printf("%s %s%s", c_mut, d_str, rst);

    /* 3. Right Panel — Active Tab Content (Locked) */
    pthread_mutex_lock(&app->lock);
    Track *list = NULL;
    int count = 0;
    int cursor = 0;
    char hdr[192] = "";

    if (app->tab == TAB_SEARCH) {
        list = app->search_results;
        count = app->search_count;
        cursor = app->search_cursor;
        snprintf(hdr, sizeof(hdr), "ONLINE YT MUSIC SEARCH (%d)%s", count, app->busy_search ? " · SEARCHING..." : "");
    } else if (app->tab == TAB_PLAYLISTS) {
        if (app->playlist_count > 0) {
            Playlist *pl = &app->playlists[app->pl_index];
            list = pl->tracks;
            count = pl->count;
            cursor = app->pl_cursor;
            snprintf(hdr, sizeof(hdr), "PLAYLIST [%d/%d]: %.48s (%d) · [ / ]: Switch · c: New · d: Del",
                     app->pl_index + 1, app->playlist_count, pl->name, count);
        }
    } else if (app->tab == TAB_OFFLINE) {
        list = app->offline_tracks;
        count = app->offline_count;
        cursor = app->offline_cursor;
        snprintf(hdr, sizeof(hdr), "SAVED OFFLINE (~/Music/Sclera — %d files) · d: Delete", count);
    } else {
        list = app->queue;
        count = app->queue_count;
        cursor = app->queue_cursor;
        snprintf(hdr, sizeof(hdr), "PLAYBACK QUEUE (%d tracks) · d: Remove · C: Clear", count);
    }

    char hdr_t[384];
    int hdr_cols = 0;
    trunc_cols(hdr, hdr_t, sizeof(hdr_t), right_w - 1, &hdr_cols);
    move_to(body_top, right_x + 1);
    printf("\033[K%s\033[1m%s%s", c_acc, hdr_t, rst);

    int list_rows = (body_bot - body_top) - 1;
    int start = cursor - list_rows / 2;
    if (start < 0) start = 0;
    if (start + list_rows > count) start = count - list_rows;
    if (start < 0) start = 0;

    int row_max_cols = right_w - 3;
    if (row_max_cols < 10) row_max_cols = 10;

    for (int i = 0; i < list_rows; i++) {
        move_to(body_top + 2 + i, right_x + 1);
        printf("\033[K");
        int idx = start + i;
        if (idx < count && list) {
            Track *tr = &list[idx];
            bool is_cur = (idx == cursor);
            bool is_now = has_track && strcmp(np_copy.source, tr->source) == 0;

            char row_txt[512], row_trunc[512];
            int rcols = 0;
            snprintf(row_txt, sizeof(row_txt), "%s %2d. %.150s  —  %.90s  [%.12s]",
                     is_now ? "▶" : " ", idx + 1, tr->title, tr->artist, tr->duration);
            trunc_cols(row_txt, row_trunc, sizeof(row_trunc), row_max_cols, &rcols);

            if (is_cur) {
                printf("%s%s\033[1m ", c_sel_bg, c_sel_fg);
                print_padded(row_trunc, rcols, row_max_cols);
                printf(" %s", rst);
            } else if (is_now) {
                printf("%s\033[1m %s%s", c_grn, row_trunc, rst);
            } else {
                printf("%s %s%s", c_fg, row_trunc, rst);
            }
        } else if (i == 0 && count == 0) {
            const char *empty_msg =
                app->tab == TAB_SEARCH ? "Press '/' to search any song, artist, or album on YouTube Music." :
                (app->tab == TAB_OFFLINE ? "No saved songs yet. Press 's' on any track to save locally." :
                 "Empty list. Press 'a' on a track to add to playlist or 'e' to enqueue.");
            char ebuf[256];
            trunc_cols(empty_msg, ebuf, sizeof(ebuf), row_max_cols, NULL);
            printf("%s  %s%s", c_mut, ebuf, rst);
        }
    }

    /* 4. Status / Prompt Bar & Footer */
    move_to(h - 2, 1);
    printf("%s", c_brd);
    for (int x = 0; x < w; x++) fputs("─", stdout);
    fputs(rst, stdout);

    move_to(h - 1, 1);
    printf("\033[2K");
    if (app->prompt == PROMPT_SEARCH) {
        printf(" %s\033[1mSEARCH YT MUSIC:%s %s%s▌%s  %s(Enter: Search · Esc: Cancel)%s",
               c_acc, rst, c_fg, app->input, rst, c_mut, rst);
    } else if (app->prompt == PROMPT_NEW_PLAYLIST) {
        printf(" %s\033[1mNEW PLAYLIST:%s %s%s▌%s  %s(Enter: Create · Esc: Cancel)%s",
               c_acc, rst, c_fg, app->input, rst, c_mut, rst);
    } else {
        char st_t[512];
        trunc_cols(app->status, st_t, sizeof(st_t), w - 3, NULL);
        printf(" %s%s%s", app->status_is_error ? c_red : c_ylw, st_t, rst);
    }

    move_to(h, 1);
    printf("\033[2K");
    char ftr[512];
    int ftr_cols = 0;
    trunc_cols(" /:Search  Enter:Play  Space:Pause  ←/→:±10s  r:Loop  +/-:Vol  s:Save  a:AddPL  e:Queue  n/N:Next/Prev  1-4:Tabs  q:Quit",
               ftr, sizeof(ftr), w - 1, &ftr_cols);
    printf("%s%s", c_surf, c_mut);
    print_padded(ftr, ftr_cols, w - 1);
    fputs(rst, stdout);

    pthread_mutex_unlock(&app->lock);

    /* End Kitty Synchronized Output */
    fputs("\033[?2026l", stdout);
    fflush(stdout);

    /* 5. Draw Kitty Cover Art inside the left frame (only redraws when cover/size changes) */
    if (has_track && app->in_kitty) {
        cover_draw_kitty(app, 2, body_top, cov_w, cov_h);
    }
}
