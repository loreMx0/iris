#include "sclera.h"

#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool audio_init(ScleraApp *app) {
    setlocale(LC_NUMERIC, "C");
    app->mpv = mpv_create();
    if (!app->mpv) return false;

    mpv_set_option_string(app->mpv, "vid", "no");
    mpv_set_option_string(app->mpv, "sid", "no");
    mpv_set_option_string(app->mpv, "audio-display", "no");
    mpv_set_option_string(app->mpv, "load-scripts", "yes");
    mpv_set_option_string(app->mpv, "ytdl", "yes");
    mpv_set_option_string(app->mpv, "ytdl-format", "bestaudio/best");
    mpv_set_option_string(app->mpv, "ytdl-raw-options", "ignore-config=,force-ipv4=,js-runtimes=node");
    mpv_set_option_string(app->mpv, "terminal", "no");
    mpv_set_option_string(app->mpv, "msg-level", "all=no");
    mpv_set_option_string(app->mpv, "cache", "yes");
    mpv_set_option_string(app->mpv, "demuxer-max-bytes", "32MiB");

    if (mpv_initialize(app->mpv) < 0) {
        mpv_terminate_destroy(app->mpv);
        app->mpv = NULL;
        return false;
    }

    app->volume = 80.0;
    mpv_set_property(app->mpv, "volume", MPV_FORMAT_DOUBLE, &app->volume);
    return true;
}

void audio_shutdown(ScleraApp *app) {
    if (app->mpv) {
        mpv_terminate_destroy(app->mpv);
        app->mpv = NULL;
    }
}

void audio_play_track(ScleraApp *app, const Track *tr, int queue_idx) {
    if (!app->mpv || !tr || !tr->source[0]) return;

    Track local_copy = *tr;

    pthread_mutex_lock(&app->lock);
    app->now_playing = local_copy;
    app->has_track = true;
    app->playing = true;
    app->paused = false;
    app->time_pos = 0.0;
    app->duration = 0.0;
    app->viz_settled = false;
    app->ui_dirty = true;
    if (queue_idx >= 0) app->queue_playing_idx = queue_idx;
    if (local_copy.id[0] == '\0' || strcmp(local_copy.id, "local") == 0) {
        app->cover_path[0] = '\0';
        app->cover_dirty = true;
    }
    pthread_mutex_unlock(&app->lock);

    int pause_flag = 0;
    mpv_set_property(app->mpv, "pause", MPV_FORMAT_FLAG, &pause_flag);

    const char *cmd[] = { "loadfile", local_copy.source, "replace", NULL };
    mpv_command(app->mpv, cmd);

    app_set_status(app, false, "%s: %.130s — %.80s",
                   local_copy.is_local ? "Playing offline" : "Streaming",
                   local_copy.title, local_copy.artist);

    if (local_copy.id[0] != '\0' && strcmp(local_copy.id, "local") != 0) {
        cover_fetch_async(app, local_copy.id);
    }
}

void audio_toggle_pause(ScleraApp *app) {
    if (!app->mpv || !app->has_track) return;
    app->paused = !app->paused;
    app->viz_settled = false;
    int flag = app->paused ? 1 : 0;
    mpv_set_property(app->mpv, "pause", MPV_FORMAT_FLAG, &flag);
    app_set_status(app, false, "%s: %.150s",
                   app->paused ? "Paused" : "Playing", app->now_playing.title);
}

void audio_seek(ScleraApp *app, double seconds) {
    if (!app->mpv || !app->has_track) return;
    char arg[32];
    snprintf(arg, sizeof(arg), "%.1f", seconds);
    const char *cmd[] = { "seek", arg, "relative", NULL };
    mpv_command(app->mpv, cmd);
    app_set_status(app, false, "Seek %+.0fs", seconds);
}

void audio_set_volume(ScleraApp *app, double delta) {
    if (!app->mpv) return;
    app->volume += delta;
    if (app->volume < 0.0) app->volume = 0.0;
    if (app->volume > 130.0) app->volume = 130.0;
    mpv_set_property(app->mpv, "volume", MPV_FORMAT_DOUBLE, &app->volume);
    app_set_status(app, false, "Volume: %.0f%%", app->volume);
}

void audio_toggle_mute(ScleraApp *app) {
    if (!app->mpv) return;
    app->muted = !app->muted;
    int flag = app->muted ? 1 : 0;
    mpv_set_property(app->mpv, "mute", MPV_FORMAT_FLAG, &flag);
    app_set_status(app, false, "%s", app->muted ? "Muted" : "Unmuted");
}

void audio_cycle_loop(ScleraApp *app) {
    app->loop_mode = (LoopMode)((app->loop_mode + 1) % 3);
    if (app->mpv) {
        const char *val = (app->loop_mode == LOOP_ONE) ? "inf" : "no";
        mpv_set_property_string(app->mpv, "loop-file", val);
    }
    const char *names[] = { "OFF", "ONE", "ALL" };
    app_set_status(app, false, "Loop mode: %s", names[app->loop_mode]);
}

void audio_poll(ScleraApp *app) {
    if (!app->mpv) return;

    while (1) {
        mpv_event *ev = mpv_wait_event(app->mpv, 0.0);
        if (ev->event_id == MPV_EVENT_NONE) break;
        if (ev->event_id == MPV_EVENT_END_FILE) {
            mpv_event_end_file *ef = (mpv_event_end_file *)ev->data;
            if (!ef) continue;
            if (ef->reason == MPV_END_FILE_REASON_EOF) {
                if (app->queue_count > 0 && app->queue_playing_idx >= 0) {
                    int next_idx = app->queue_playing_idx + 1;
                    if (next_idx < app->queue_count) {
                        Track nxt = app->queue[next_idx];
                        audio_play_track(app, &nxt, next_idx);
                    } else if (app->loop_mode == LOOP_ALL) {
                        Track first = app->queue[0];
                        audio_play_track(app, &first, 0);
                    } else {
                        app->playing = false;
                        app->viz_settled = false;
                        app_set_status(app, false, "Queue finished");
                    }
                } else {
                    app->playing = false;
                    app->viz_settled = false;
                    app->ui_dirty = true;
                }
            } else if (ef->reason == MPV_END_FILE_REASON_ERROR) {
                app->playing = false;
                app->paused = false;
                app->viz_settled = false;
                app_set_status(app, true, "Playback error: %s", mpv_error_string(ef->error));
            }
        }
    }

    if (app->has_track && app->playing) {
        double pos = 0.0, dur = 0.0;
        if (mpv_get_property(app->mpv, "time-pos", MPV_FORMAT_DOUBLE, &pos) == 0 && pos >= 0) {
            if ((int)pos != (int)app->time_pos) app->ui_dirty = true;
            app->time_pos = pos;
        }
        if (mpv_get_property(app->mpv, "duration", MPV_FORMAT_DOUBLE, &dur) == 0 && dur > 0) {
            if ((int)dur != (int)app->duration) app->ui_dirty = true;
            app->duration = dur;
        }
    }
}
