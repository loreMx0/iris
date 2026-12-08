#include "sclera.h"

#include <ctype.h>
#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    ScleraApp *app;
    char       video_id[32];
    uint64_t   seq;
} CoverJob;

static bool is_valid_video_id(const char *id) {
    if (!id || !id[0]) return false;
    size_t len = strlen(id);
    if (len < 1 || len > 20) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)id[i];
        if (!isalnum(c) && c != '_' && c != '-') return false;
    }
    return true;
}

static size_t write_cb(void *ptr, size_t size, size_t nmemb, void *stream) {
    return fwrite(ptr, size, nmemb, (FILE *)stream);
}

static void *cover_thread(void *arg) {
    CoverJob *job = (CoverJob *)arg;
    ScleraApp *app = job->app;

    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";

    char dst[512], tmp[560], url[256];
    snprintf(dst, sizeof(dst), "%.440s/.cache/sclera/covers/%.20s.jpg", home, job->video_id);
    snprintf(tmp, sizeof(tmp), "%.511s.part.%llu", dst, (unsigned long long)job->seq);
    snprintf(url, sizeof(url), "https://i.ytimg.com/vi/%.20s/hqdefault.jpg", job->video_id);

    struct stat st;
    bool have = (stat(dst, &st) == 0 && st.st_size > 1000);

    if (!have && app->running) {
        CURL *curl = curl_easy_init();
        if (curl) {
            FILE *fp = fopen(tmp, "wb");
            if (fp) {
                curl_easy_setopt(curl, CURLOPT_URL, url);
                curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
                curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
                curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
                curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
                curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 4L);
                curl_easy_setopt(curl, CURLOPT_TIMEOUT, 6L);
                CURLcode res = curl_easy_perform(curl);
                long http_code = 0;
                curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
                int cerr = ferror(fp);
                if (fclose(fp) != 0) cerr = 1;
                if (res == CURLE_OK && http_code == 200 && cerr == 0) {
                    if (rename(tmp, dst) == 0) have = true;
                    else remove(tmp);
                } else {
                    remove(tmp);
                }
            }
            curl_easy_cleanup(curl);
        }
    }

    if (have && app->running) {
        pthread_mutex_lock(&app->lock);
        if (strcmp(app->now_playing.id, job->video_id) == 0) {
            snprintf(app->cover_path, sizeof(app->cover_path), "%s", dst);
            app->cover_dirty = true;
            app->ui_dirty = true;
        }
        pthread_mutex_unlock(&app->lock);
    }

    free(job);
    return NULL;
}

void cover_cache_sync(const char *video_id) {
    if (!is_valid_video_id(video_id)) return;
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";

    char dst[512], tmp[560], url[256];
    snprintf(dst, sizeof(dst), "%.440s/.cache/sclera/covers/%.20s.jpg", home, video_id);
    struct stat st;
    if (stat(dst, &st) == 0 && st.st_size > 1000) return;

    snprintf(tmp, sizeof(tmp), "%.511s.part.dl", dst);
    snprintf(url, sizeof(url), "https://i.ytimg.com/vi/%.20s/hqdefault.jpg", video_id);

    CURL *curl = curl_easy_init();
    if (!curl) return;
    FILE *fp = fopen(tmp, "wb");
    if (fp) {
        curl_easy_setopt(curl, CURLOPT_URL, url);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 4L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 6L);
        CURLcode res = curl_easy_perform(curl);
        long http_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
        int cerr = ferror(fp);
        if (fclose(fp) != 0) cerr = 1;
        if (res == CURLE_OK && http_code == 200 && cerr == 0) {
            if (rename(tmp, dst) != 0) remove(tmp);
        } else {
            remove(tmp);
        }
    }
    curl_easy_cleanup(curl);
}

void cover_shutdown_worker(ScleraApp *app) {
    if (app->has_cover_thread) {
        pthread_join(app->cover_tid, NULL);
        app->has_cover_thread = false;
    }
}

void cover_fetch_async(ScleraApp *app, const char *video_id) {
    if (!is_valid_video_id(video_id)) return;

    /* Join previous cover fetch cleanly before spawning a new one */
    cover_shutdown_worker(app);

    CoverJob *job = calloc(1, sizeof(CoverJob));
    if (!job) return;
    job->app = app;
    job->seq = ++app->cover_req_seq;
    snprintf(job->video_id, sizeof(job->video_id), "%.20s", video_id);

    if (pthread_create(&app->cover_tid, NULL, cover_thread, job) == 0) {
        app->has_cover_thread = true;
    } else {
        free(job);
    }
}

void cover_clear_kitty(ScleraApp *app) {
    if (!app->in_kitty) return;
    fputs("\033_Ga=d,d=A,q=2;\033\\", stdout);
    fflush(stdout);
    app->last_drawn_cover[0] = '\0';
}

void cover_draw_kitty(ScleraApp *app, int col, int row, int w, int h) {
    if (!app->in_kitty || w < 4 || h < 3) return;

    char path[512];
    bool dirty = false;
    pthread_mutex_lock(&app->lock);
    snprintf(path, sizeof(path), "%s", app->cover_path);
    dirty = app->cover_dirty || (strcmp(path, app->last_drawn_cover) != 0) ||
            (app->last_cover_w != w) || (app->last_cover_h != h);
    app->cover_dirty = false;
    pthread_mutex_unlock(&app->lock);

    if (!dirty) return;

    cover_clear_kitty(app);
    if (!path[0]) return;

    char place[64];
    snprintf(place, sizeof(place), "%dx%d@%dx%d", w, h, col, row);

    pid_t pid = fork();
    if (pid == 0) {
        FILE *devnull = fopen("/dev/null", "w");
        if (devnull) { dup2(fileno(devnull), STDERR_FILENO); fclose(devnull); }
        execlp("kitten", "kitten", "icat",
               "--transfer-mode=memory",
               "--stdin=no",
               "--scale-up",
               "--align=center",
               "--place", place,
               "--", path,
               (char *)NULL);
        _exit(127);
    }
    if (pid > 0) {
        int st = 0;
        if (waitpid(pid, &st, 0) > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0) {
            snprintf(app->last_drawn_cover, sizeof(app->last_drawn_cover), "%s", path);
            app->last_cover_w = w;
            app->last_cover_h = h;
        }
    }
}
