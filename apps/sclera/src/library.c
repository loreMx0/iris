#include "sclera.h"

#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void get_path(const char *rel, char *out, size_t sz) {
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    snprintf(out, sz, "%s/%s", home, rel);
}

static void mkdir_p(const char *dir) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", dir);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

static void sanitize_tsv_field(char *s) {
    if (!s) return;
    for (char *p = s; *p; p++) {
        if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
    }
}

static int cmp_track_title(const void *a, const void *b) {
    const Track *ta = (const Track *)a;
    const Track *tb = (const Track *)b;
    return strcasecmp(ta->title, tb->title);
}

void lib_ensure_dirs(void) {
    char p[512];
    get_path(".config/sclera", p, sizeof(p));      mkdir_p(p);
    get_path(".cache/sclera/covers", p, sizeof(p)); mkdir_p(p);
    get_path("Music/Sclera", p, sizeof(p));        mkdir_p(p);
}

static bool is_audio_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    return strcasecmp(dot, ".opus") == 0 || strcasecmp(dot, ".mp3") == 0 ||
           strcasecmp(dot, ".m4a") == 0  || strcasecmp(dot, ".flac") == 0 ||
           strcasecmp(dot, ".ogg") == 0  || strcasecmp(dot, ".wav") == 0;
}

void lib_scan_offline(ScleraApp *app) {
    char dir[512];
    get_path("Music/Sclera", dir, sizeof(dir));
    DIR *dp = opendir(dir);
    if (!dp) return;

    Track tmp[MAX_TRACKS];
    int count = 0;

    struct dirent *de;
    while ((de = readdir(dp)) != NULL && count < MAX_TRACKS) {
        if (de->d_name[0] == '.' || !is_audio_ext(de->d_name)) continue;
        Track *t = &tmp[count++];
        memset(t, 0, sizeof(*t));
        snprintf(t->id, sizeof(t->id), "local");
        snprintf(t->title, sizeof(t->title), "%.159s", de->d_name);
        char *dot = strrchr(t->title, '.');
        if (dot) *dot = '\0';
        /* Extract embedded YouTube ID from "... [VIDEO_ID]" so offline tracks show cover art */
        size_t tlen = strlen(t->title);
        if (tlen > 4 && t->title[tlen - 1] == ']') {
            char *lb = strrchr(t->title, '[');
            if (lb && lb > t->title) {
                size_t idlen = (size_t)((t->title + tlen - 1) - (lb + 1));
                if (idlen >= 6 && idlen <= 20) {
                    snprintf(t->id, sizeof(t->id), "%.*s", (int)idlen, lb + 1);
                    while (lb > t->title && lb[-1] == ' ') lb--;
                    *lb = '\0';
                }
            }
        }
        sanitize_tsv_field(t->title);
        snprintf(t->artist, sizeof(t->artist), "Saved Offline");
        snprintf(t->duration, sizeof(t->duration), "LOCAL");
        snprintf(t->source, sizeof(t->source), "%.250s/%.255s", dir, de->d_name);
        t->is_local = true;
    }
    closedir(dp);

    if (count > 1) {
        qsort(tmp, (size_t)count, sizeof(Track), cmp_track_title);
    }

    pthread_mutex_lock(&app->lock);
    app->offline_count = count;
    for (int i = 0; i < count; i++) app->offline_tracks[i] = tmp[i];
    if (app->offline_cursor >= app->offline_count) {
        app->offline_cursor = app->offline_count > 0 ? app->offline_count - 1 : 0;
    }
    app->ui_dirty = true;
    pthread_mutex_unlock(&app->lock);
}

void lib_delete_offline(ScleraApp *app, int idx) {
    char source[512] = "";
    char title[160] = "";
    bool stop_current = false;

    pthread_mutex_lock(&app->lock);
    if (idx < 0 || idx >= app->offline_count) {
        pthread_mutex_unlock(&app->lock);
        return;
    }
    snprintf(source, sizeof(source), "%s", app->offline_tracks[idx].source);
    snprintf(title, sizeof(title), "%s", app->offline_tracks[idx].title);
    if (app->has_track && strcmp(app->now_playing.source, source) == 0) {
        stop_current = true;
        app->has_track = false;
        app->playing = false;
        app->paused = false;
        app->cover_path[0] = '\0';
        app->cover_dirty = true;
        app->ui_dirty = true;
    }
    pthread_mutex_unlock(&app->lock);

    if (stop_current && app->mpv) {
        const char *cmd[] = { "stop", NULL };
        mpv_command(app->mpv, cmd);
    }

    if (unlink(source) == 0) {
        /* Clean up any legacy thumbnail sidecars next to the deleted file */
        char base[512];
        snprintf(base, sizeof(base), "%s", source);
        char *dot = strrchr(base, '.');
        if (dot) {
            *dot = '\0';
            const char *exts[] = { ".png", ".webp", ".jpg" };
            for (int i = 0; i < 3; i++) {
                char sidecar[528];
                snprintf(sidecar, sizeof(sidecar), "%.511s%s", base, exts[i]);
                unlink(sidecar);
            }
        }
        lib_scan_offline(app);
        app_set_status(app, false, "Deleted offline: %.140s", title);
    } else {
        app_set_status(app, true, "Failed to delete: %.140s", title);
    }
}

void lib_load_playlists(ScleraApp *app) {
    char path[512];
    get_path(".config/sclera/playlists.tsv", path, sizeof(path));

    app->playlist_count = 0;
    FILE *fp = fopen(path, "r");
    if (!fp) {
        snprintf(app->playlists[0].name, sizeof(app->playlists[0].name), "Favorites");
        app->playlists[0].count = 0;
        app->playlist_count = 1;
        return;
    }

    char line[1024];
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (len == 0) continue;

        if (strncmp(line, "PLAYLIST\t", 9) == 0 && app->playlist_count < MAX_PLAYLISTS) {
            Playlist *pl = &app->playlists[app->playlist_count++];
            memset(pl, 0, sizeof(*pl));
            snprintf(pl->name, sizeof(pl->name), "%.63s", line + 9);
            sanitize_tsv_field(pl->name);
        } else if (app->playlist_count > 0) {
            Playlist *pl = &app->playlists[app->playlist_count - 1];
            if (pl->count >= MAX_TRACKS) continue;
            char *f1 = line;
            char *f2 = strchr(f1, '\t'); if (!f2) continue; *f2++ = '\0';
            char *f3 = strchr(f2, '\t'); if (!f3) continue; *f3++ = '\0';
            char *f4 = strchr(f3, '\t'); if (!f4) continue; *f4++ = '\0';
            char *f5 = strchr(f4, '\t'); if (!f5) continue; *f5++ = '\0';

            Track *t = &pl->tracks[pl->count++];
            memset(t, 0, sizeof(*t));
            snprintf(t->id, sizeof(t->id), "%.31s", f1);
            snprintf(t->title, sizeof(t->title), "%.159s", f2);
            snprintf(t->artist, sizeof(t->artist), "%.95s", f3);
            snprintf(t->duration, sizeof(t->duration), "%.15s", f4);
            snprintf(t->source, sizeof(t->source), "%.511s", f5);
            t->is_local = (strcmp(t->id, "local") == 0);
        }
    }
    fclose(fp);

    if (app->playlist_count == 0) {
        snprintf(app->playlists[0].name, sizeof(app->playlists[0].name), "Favorites");
        app->playlists[0].count = 0;
        app->playlist_count = 1;
    }
}

void lib_save_playlists(ScleraApp *app) {
    char path[512], tmp[528];
    get_path(".config/sclera/playlists.tsv", path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    FILE *fp = fopen(tmp, "w");
    if (!fp) return;
    for (int i = 0; i < app->playlist_count; i++) {
        Playlist *pl = &app->playlists[i];
        char name_clean[64];
        snprintf(name_clean, sizeof(name_clean), "%s", pl->name);
        sanitize_tsv_field(name_clean);
        fprintf(fp, "PLAYLIST\t%s\n", name_clean);

        for (int j = 0; j < pl->count; j++) {
            Track t = pl->tracks[j];
            sanitize_tsv_field(t.id);
            sanitize_tsv_field(t.title);
            sanitize_tsv_field(t.artist);
            sanitize_tsv_field(t.duration);
            sanitize_tsv_field(t.source);
            fprintf(fp, "%s\t%s\t%s\t%s\t%s\n", t.id, t.title, t.artist, t.duration, t.source);
        }
    }
    int write_err = ferror(fp);
    if (fclose(fp) != 0) write_err = 1;
    if (write_err == 0) {
        rename(tmp, path);
    } else {
        remove(tmp);
    }
}

void lib_create_playlist(ScleraApp *app, const char *name) {
    if (!name || !name[0] || app->playlist_count >= MAX_PLAYLISTS) return;
    Playlist *pl = &app->playlists[app->playlist_count++];
    memset(pl, 0, sizeof(*pl));
    snprintf(pl->name, sizeof(pl->name), "%.63s", name);
    sanitize_tsv_field(pl->name);
    app->pl_index = app->playlist_count - 1;
    app->pl_cursor = 0;
    lib_save_playlists(app);
    app_set_status(app, false, "Created playlist: %s", pl->name);
}

void lib_add_to_playlist(ScleraApp *app, int pl_idx, const Track *tr) {
    if (pl_idx < 0 || pl_idx >= app->playlist_count || !tr) return;
    Playlist *pl = &app->playlists[pl_idx];
    if (pl->count >= MAX_TRACKS) return;
    pl->tracks[pl->count++] = *tr;
    lib_save_playlists(app);
    app_set_status(app, false, "Added '%.120s' to [%.48s]", tr->title, pl->name);
}

void lib_remove_from_playlist(ScleraApp *app, int pl_idx, int tr_idx) {
    if (pl_idx < 0 || pl_idx >= app->playlist_count) return;
    Playlist *pl = &app->playlists[pl_idx];
    if (tr_idx < 0 || tr_idx >= pl->count) return;
    for (int i = tr_idx; i < pl->count - 1; i++) {
        pl->tracks[i] = pl->tracks[i + 1];
    }
    pl->count--;
    if (app->pl_cursor >= pl->count && app->pl_cursor > 0) app->pl_cursor--;
    lib_save_playlists(app);
    app_set_status(app, false, "Removed track from [%.48s]", pl->name);
}

/* ── Safe Fork/Exec YouTube Music Search (Zero Shell Injection!) ── */
typedef struct {
    ScleraApp *app;
    char       query[MAX_INPUT_LEN];
} SearchJob;

static void *search_thread(void *arg) {
    SearchJob *job = (SearchJob *)arg;
    ScleraApp *app = job->app;

    char search_spec[256];
    snprintf(search_spec, sizeof(search_spec), "ytsearch15:%s", job->query);

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        pthread_mutex_lock(&app->lock);
        app->busy_search = false;
        pthread_mutex_unlock(&app->lock);
        app_set_status(app, true, "Search failed: pipe error");
        free(job);
        return NULL;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        pthread_mutex_lock(&app->lock);
        app->busy_search = false;
        pthread_mutex_unlock(&app->lock);
        app_set_status(app, true, "Search failed: fork error");
        free(job);
        return NULL;
    }

    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        FILE *devnull = fopen("/dev/null", "w");
        if (devnull) { dup2(fileno(devnull), STDERR_FILENO); fclose(devnull); }
        execlp("yt-dlp", "yt-dlp",
               "--ignore-config",
               "-4",
               "--flat-playlist",
               "--no-warnings",
               "--print", "%(id)s\t%(title)s\t%(channel)s\t%(duration_string)s",
               "--", search_spec,
               (char *)NULL);
        _exit(127);
    }

    pthread_mutex_lock(&app->lock);
    app->search_pid = pid;
    pthread_mutex_unlock(&app->lock);

    close(pipefd[1]);
    FILE *fp = fdopen(pipefd[0], "r");

    Track results[MAX_TRACKS];
    int count = 0;

    if (fp) {
        char line[1024];
        while (fgets(line, sizeof(line), fp) && count < MAX_TRACKS) {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
            char *f1 = line;
            char *f2 = strchr(f1, '\t'); if (!f2) continue; *f2++ = '\0';
            char *f3 = strchr(f2, '\t'); if (!f3) continue; *f3++ = '\0';
            char *f4 = strchr(f3, '\t'); if (!f4) continue; *f4++ = '\0';

            Track *t = &results[count++];
            memset(t, 0, sizeof(*t));
            snprintf(t->id, sizeof(t->id), "%.31s", f1);
            snprintf(t->title, sizeof(t->title), "%.159s", f2);
            snprintf(t->artist, sizeof(t->artist), "%.95s", (f3[0] && strcmp(f3, "NA") != 0) ? f3 : "YouTube Music");
            snprintf(t->duration, sizeof(t->duration), "%.15s", (f4[0] && strcmp(f4, "NA") != 0) ? f4 : "--:--");
            snprintf(t->source, sizeof(t->source), "https://music.youtube.com/watch?v=%.31s", f1);
            sanitize_tsv_field(t->title);
            sanitize_tsv_field(t->artist);
            t->is_local = false;
        }
        fclose(fp);
    } else {
        close(pipefd[0]);
    }

    int st = 0;
    waitpid(pid, &st, 0);

    pthread_mutex_lock(&app->lock);
    app->search_pid = 0;
    if (app->running) {
        app->search_count = count;
        for (int i = 0; i < count; i++) app->search_results[i] = results[i];
        app->search_cursor = 0;
    }
    app->busy_search = false;
    app->ui_dirty = true;
    pthread_mutex_unlock(&app->lock);

    if (app->running) {
        if (count > 0) {
            app_set_status(app, false, "Found %d tracks for '%.120s'", count, job->query);
        } else {
            app_set_status(app, true, "No tracks found for '%.120s'", job->query);
        }
    }

    free(job);
    return NULL;
}

void lib_search_async(ScleraApp *app, const char *query) {
    if (!query || !query[0]) return;
    pthread_mutex_lock(&app->lock);
    if (app->busy_search) {
        pthread_mutex_unlock(&app->lock);
        return;
    }
    app->busy_search = true;
    pthread_mutex_unlock(&app->lock);

    /* Reap any previously completed search thread cleanly */
    if (app->has_search_thread) {
        pthread_join(app->search_tid, NULL);
        app->has_search_thread = false;
    }

    SearchJob *job = calloc(1, sizeof(SearchJob));
    if (!job) {
        pthread_mutex_lock(&app->lock);
        app->busy_search = false;
        pthread_mutex_unlock(&app->lock);
        return;
    }
    job->app = app;
    snprintf(job->query, sizeof(job->query), "%s", query);

    app_set_status(app, false, "Searching YouTube Music for '%.120s'...", query);

    if (pthread_create(&app->search_tid, NULL, search_thread, job) == 0) {
        app->has_search_thread = true;
    } else {
        free(job);
        pthread_mutex_lock(&app->lock);
        app->busy_search = false;
        pthread_mutex_unlock(&app->lock);
        app_set_status(app, true, "Failed to start search thread");
    }
}

/* ── Safe Fork/Exec Offline Save to ~/Music/Sclera/ ── */
typedef struct {
    ScleraApp *app;
    Track      track;
} DownloadJob;

static void *download_thread(void *arg) {
    DownloadJob *job = (DownloadJob *)arg;
    ScleraApp *app = job->app;

    char out_tmpl[512];
    get_path("Music/Sclera/%(title).85B [%(id)s].%(ext)s", out_tmpl, sizeof(out_tmpl));

    char exact_url[128];
    if (job->track.id[0] && strcmp(job->track.id, "local") != 0) {
        snprintf(exact_url, sizeof(exact_url), "https://www.youtube.com/watch?v=%.31s", job->track.id);
    } else {
        snprintf(exact_url, sizeof(exact_url), "%.127s", job->track.source);
    }

    pid_t pid = fork();
    if (pid < 0) {
        pthread_mutex_lock(&app->lock);
        app->busy_download = false;
        pthread_mutex_unlock(&app->lock);
        app_set_status(app, true, "Save failed: fork error");
        free(job);
        return NULL;
    }

    if (pid == 0) {
        FILE *devnull = fopen("/dev/null", "w");
        if (devnull) {
            dup2(fileno(devnull), STDOUT_FILENO);
            dup2(fileno(devnull), STDERR_FILENO);
            fclose(devnull);
        }
        execlp("yt-dlp", "yt-dlp",
               "--ignore-config",
               "-4",
               "--js-runtimes", "node",
               "-x",
               "--audio-format", "opus",
               "--audio-quality", "0",
               "--add-metadata",
               "--no-playlist",
               "-o", out_tmpl,
               "--", exact_url,
               (char *)NULL);
        _exit(127);
    }

    pthread_mutex_lock(&app->lock);
    app->download_pid = pid;
    pthread_mutex_unlock(&app->lock);

    int st = 0;
    waitpid(pid, &st, 0);
    bool ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;

    pthread_mutex_lock(&app->lock);
    app->download_pid = 0;
    app->busy_download = false;
    app->ui_dirty = true;
    pthread_mutex_unlock(&app->lock);

    if (app->running) {
        if (ok) {
            cover_cache_sync(job->track.id);
            lib_scan_offline(app);
            app_set_status(app, false, "Saved offline -> ~/Music/Sclera/: %.130s", job->track.title);
        } else {
            app_set_status(app, true, "Save failed for: %.140s", job->track.title);
        }
    }

    free(job);
    return NULL;
}

void lib_download_async(ScleraApp *app, const Track *tr) {
    if (!tr || tr->is_local || !tr->source[0]) return;
    pthread_mutex_lock(&app->lock);
    if (app->busy_download) {
        pthread_mutex_unlock(&app->lock);
        app_set_status(app, false, "A download is already in progress...");
        return;
    }
    app->busy_download = true;
    pthread_mutex_unlock(&app->lock);

    if (app->has_download_thread) {
        pthread_join(app->download_tid, NULL);
        app->has_download_thread = false;
    }

    DownloadJob *job = calloc(1, sizeof(DownloadJob));
    if (!job) {
        pthread_mutex_lock(&app->lock);
        app->busy_download = false;
        pthread_mutex_unlock(&app->lock);
        return;
    }
    job->app = app;
    job->track = *tr;

    app_set_status(app, false, "Saving offline: %.140s...", tr->title);

    if (pthread_create(&app->download_tid, NULL, download_thread, job) == 0) {
        app->has_download_thread = true;
    } else {
        free(job);
        pthread_mutex_lock(&app->lock);
        app->busy_download = false;
        pthread_mutex_unlock(&app->lock);
        app_set_status(app, true, "Failed to start download thread");
    }
}

void lib_shutdown_workers(ScleraApp *app) {
    pthread_mutex_lock(&app->lock);
    pid_t sp = app->search_pid;
    pid_t dp = app->download_pid;
    pthread_mutex_unlock(&app->lock);

    if (sp > 0) kill(sp, SIGTERM);
    if (dp > 0) kill(dp, SIGTERM);

    if (app->has_search_thread) {
        pthread_join(app->search_tid, NULL);
        app->has_search_thread = false;
    }
    if (app->has_download_thread) {
        pthread_join(app->download_tid, NULL);
        app->has_download_thread = false;
    }
}
