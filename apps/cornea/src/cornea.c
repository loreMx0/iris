#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

typedef struct { uint8_t r, g, b; } RGB;

typedef struct {
    RGB bg, surface, fg, muted, accent, accent_fg, border, green, yellow, red, purple;
    char hex_bg[12], hex_surf[12], hex_fg[12], hex_mut[12], hex_acc[12], hex_brd[12], hex_grn[12], hex_ylw[12], hex_red[12];
    time_t last_mtime;
} Palette;

typedef struct {
    double cpu_pct;
    double ram_used_mb, ram_total_mb;
    double swap_used_mb, swap_total_mb;
    int    temp_c;
    int    bat_pct;
    char   bat_status[24];
    char   media_title[160];
    char   media_artist[96];
    char   media_status[24];
    char   notif_lines[6][160];
    int    notif_count;
} Telemetry;

static struct termios g_orig_term;
static bool g_in_raw = false;
static volatile sig_atomic_t g_quit = 0;
static volatile sig_atomic_t g_resized = 0;
static unsigned long long g_prev_idle = 0, g_prev_total = 0;
static time_t g_last_media_poll = 0;

static void on_quit(int s) { (void)s; g_quit = 1; }
static void on_winch(int s) { (void)s; g_resized = 1; }

static bool parse_hex(const char *s, RGB *out) {
    if (!s || s[0] != '#' || strlen(s) < 7) return false;
    unsigned int r = 0, g = 0, b = 0;
    if (sscanf(s + 1, "%2x%2x%2x", &r, &g, &b) != 3) return false;
    out->r = (uint8_t)r; out->g = (uint8_t)g; out->b = (uint8_t)b;
    return true;
}

static void rgb_to_hex(RGB c, char *buf, size_t sz) {
    snprintf(buf, sz, "#%02x%02x%02x", c.r, c.g, c.b);
}

static void palette_load(Palette *p) {
    p->bg        = (RGB){ 24, 11, 9 };
    p->surface   = (RGB){ 36, 20, 18 };
    p->fg        = (RGB){ 249, 220, 217 };
    p->muted     = (RGB){ 160, 130, 126 };
    p->accent    = (RGB){ 255, 180, 172 };
    p->accent_fg = (RGB){ 24, 11, 9 };
    p->border    = (RGB){ 85, 66, 64 };
    p->green     = (RGB){ 152, 224, 168 };
    p->yellow    = (RGB){ 242, 208, 138 };
    p->red       = (RGB){ 255, 138, 138 };
    p->purple    = (RGB){ 210, 170, 245 };

    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    char path[512];
    snprintf(path, sizeof(path), "%.440s/.config/kitty/chrysalis-colors.conf", home);

    struct stat st;
    if (stat(path, &st) == 0) p->last_mtime = st.st_mtime;

    FILE *fp = fopen(path, "r");
    if (fp) {
        char line[256], key[64], val[64];
        while (fgets(line, sizeof(line), fp)) {
            if (line[0] == '#' || line[0] == '\n') continue;
            if (sscanf(line, "%63s %63s", key, val) == 2) {
                RGB c;
                if (!parse_hex(val, &c)) continue;
                if (strcmp(key, "background") == 0) p->bg = c;
                else if (strcmp(key, "inactive_tab_background") == 0) p->surface = c;
                else if (strcmp(key, "foreground") == 0) p->fg = c;
                else if (strcmp(key, "color8") == 0) p->muted = c;
                else if (strcmp(key, "cursor") == 0) p->accent = c;
                else if (strcmp(key, "cursor_text_color") == 0) p->accent_fg = c;
                else if (strcmp(key, "inactive_border_color") == 0) p->border = c;
                else if (strcmp(key, "color2") == 0) p->green = c;
                else if (strcmp(key, "color3") == 0) p->yellow = c;
                else if (strcmp(key, "color1") == 0) p->red = c;
                else if (strcmp(key, "color5") == 0) p->purple = c;
            }
        }
        fclose(fp);
    }

    rgb_to_hex(p->bg, p->hex_bg, sizeof(p->hex_bg));
    rgb_to_hex(p->surface, p->hex_surf, sizeof(p->hex_surf));
    rgb_to_hex(p->fg, p->hex_fg, sizeof(p->hex_fg));
    rgb_to_hex(p->muted, p->hex_mut, sizeof(p->hex_mut));
    rgb_to_hex(p->accent, p->hex_acc, sizeof(p->hex_acc));
    rgb_to_hex(p->border, p->hex_brd, sizeof(p->hex_brd));
    rgb_to_hex(p->green, p->hex_grn, sizeof(p->hex_grn));
    rgb_to_hex(p->yellow, p->hex_ylw, sizeof(p->hex_ylw));
    rgb_to_hex(p->red, p->hex_red, sizeof(p->hex_red));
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

static void read_cpu(Telemetry *t) {
    FILE *fp = fopen("/proc/stat", "r");
    if (!fp) return;
    unsigned long long u = 0, n = 0, s = 0, idle = 0, iow = 0, irq = 0, sirq = 0, st = 0;
    if (fscanf(fp, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
               &u, &n, &s, &idle, &iow, &irq, &sirq, &st) >= 4) {
        unsigned long long idle_all = idle + iow;
        unsigned long long total = u + n + s + idle_all + irq + sirq + st;
        if (g_prev_total > 0 && total > g_prev_total) {
            unsigned long long dt = total - g_prev_total;
            unsigned long long di = (idle_all > g_prev_idle) ? (idle_all - g_prev_idle) : 0;
            unsigned long long busy = (dt > di) ? (dt - di) : 0;
            t->cpu_pct = 100.0 * (double)busy / (double)dt;
        }
        g_prev_idle = idle_all;
        g_prev_total = total;
    }
    fclose(fp);
}

static void read_mem(Telemetry *t) {
    FILE *fp = fopen("/proc/meminfo", "r");
    if (!fp) return;
    unsigned long mt = 0, ma = 0, st = 0, sf = 0;
    char line[128];
    while (fgets(line, sizeof(line), fp)) {
        if (sscanf(line, "MemTotal: %lu kB", &mt) == 1) continue;
        if (sscanf(line, "MemAvailable: %lu kB", &ma) == 1) continue;
        if (sscanf(line, "SwapTotal: %lu kB", &st) == 1) continue;
        if (sscanf(line, "SwapFree: %lu kB", &sf) == 1) continue;
    }
    fclose(fp);
    t->ram_total_mb = (double)mt / 1024.0;
    t->ram_used_mb  = (double)(mt > ma ? mt - ma : 0) / 1024.0;
    t->swap_total_mb = (double)st / 1024.0;
    t->swap_used_mb  = (double)(st > sf ? st - sf : 0) / 1024.0;
}

static void read_temp_bat(Telemetry *t) {
    t->temp_c = 0;
    for (int i = 0; i < 6; i++) {
        char p[96];
        snprintf(p, sizeof(p), "/sys/class/thermal/thermal_zone%d/temp", i);
        FILE *fp = fopen(p, "r");
        if (fp) {
            int mc = 0;
            if (fscanf(fp, "%d", &mc) == 1 && mc > 10000 && mc < 120000) {
                t->temp_c = mc / 1000;
                fclose(fp);
                break;
            }
            fclose(fp);
        }
    }

    t->bat_pct = -1;
    snprintf(t->bat_status, sizeof(t->bat_status), "AC");
    const char *bats[] = { "BAT0", "BAT1" };
    for (int i = 0; i < 2; i++) {
        char p[96];
        snprintf(p, sizeof(p), "/sys/class/power_supply/%s/capacity", bats[i]);
        FILE *fp = fopen(p, "r");
        if (fp) {
            if (fscanf(fp, "%d", &t->bat_pct) == 1) {
                fclose(fp);
                snprintf(p, sizeof(p), "/sys/class/power_supply/%s/status", bats[i]);
                FILE *fs = fopen(p, "r");
                if (fs) {
                    if (fgets(t->bat_status, sizeof(t->bat_status), fs)) {
                        t->bat_status[strcspn(t->bat_status, "\r\n")] = '\0';
                    }
                    fclose(fs);
                }
                break;
            }
            fclose(fp);
        }
    }
}

static void read_media(Telemetry *t) {
    time_t now = time(NULL);
    if (g_last_media_poll != 0 && (now - g_last_media_poll) < 4) return;
    g_last_media_poll = now;

    snprintf(t->media_title, sizeof(t->media_title), "Nothing playing");
    t->media_artist[0] = '\0';
    snprintf(t->media_status, sizeof(t->media_status), "IDLE");

    int pfd[2];
    if (pipe(pfd) != 0) return;
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); return; }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        FILE *dn = fopen("/dev/null", "w");
        if (dn) { dup2(fileno(dn), STDERR_FILENO); fclose(dn); }
        execlp("playerctl", "playerctl", "metadata", "--format", "{{status}}\t{{title}}\t{{artist}}", (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    FILE *fp = fdopen(pfd[0], "r");
    if (fp) {
        char line[320];
        if (fgets(line, sizeof(line), fp)) {
            line[strcspn(line, "\r\n")] = '\0';
            char *f1 = line;
            char *f2 = strchr(f1, '\t');
            if (f2) {
                *f2++ = '\0';
                char *f3 = strchr(f2, '\t');
                if (f3) *f3++ = '\0';
                snprintf(t->media_status, sizeof(t->media_status), "%.20s", f1);
                if (f2[0]) snprintf(t->media_title, sizeof(t->media_title), "%.155s", f2);
                if (f3 && f3[0]) snprintf(t->media_artist, sizeof(t->media_artist), "%.90s", f3);
            }
        }
        fclose(fp);
    } else {
        close(pfd[0]);
    }
    int st = 0;
    waitpid(pid, &st, 0);
}

static void read_notifs(Telemetry *t) {
    t->notif_count = 0;
    const char *home = getenv("HOME");
    if (!home) home = "/home/btw";
    char path[512];
    snprintf(path, sizeof(path), "%.440s/.cache/retina/history.tsv", home);
    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char lines[6][160];
    int total = 0;
    char buf[512];
    while (fgets(buf, sizeof(buf), fp)) {
        buf[strcspn(buf, "\r\n")] = '\0';
        if (!buf[0]) continue;
        char *f1 = buf;
        char *f2 = strchr(f1, '\t'); if (!f2) continue; *f2++ = '\0';
        char *f3 = strchr(f2, '\t'); if (!f3) continue; *f3++ = '\0';
        char *f4 = strchr(f3, '\t'); if (f4) *f4++ = '\0';
        snprintf(lines[total % 6], sizeof(lines[0]), "[%.5s] %.20s: %.120s", f1, f2, f3);
        total++;
    }
    fclose(fp);

    int n = total < 6 ? total : 6;
    for (int i = 0; i < n; i++) {
        int idx = (total - 1 - i) % 6;
        snprintf(t->notif_lines[i], sizeof(t->notif_lines[i]), "%s", lines[idx]);
    }
    t->notif_count = n;
}

static void collect_all(Telemetry *t) {
    read_cpu(t);
    read_mem(t);
    read_temp_bat(t);
    read_media(t);
    read_notifs(t);
}

/* ── Phone-Offloaded HTTP/JSON Mode (Vivo Y91 renders UI on its own CPU/GPU!) ── */
static void json_escape(const char *src, char *dst, size_t sz) {
    size_t o = 0;
    for (size_t i = 0; src[i] && o + 2 < sz; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') { dst[o++] = '\\'; dst[o++] = (char)c; }
        else if (c < 0x20) { dst[o++] = ' '; }
        else { dst[o++] = (char)c; }
    }
    dst[o] = '\0';
}

static void send_all(int fd, const char *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = send(fd, buf + off, len - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        off += (size_t)n;
    }
}

static void run_adb_cmd(char *const argv[]) {
    pid_t pid = fork();
    if (pid == 0) {
        FILE *dn = fopen("/dev/null", "w");
        if (dn) { dup2(fileno(dn), STDOUT_FILENO); dup2(fileno(dn), STDERR_FILENO); fclose(dn); }
        execvp(argv[0], argv);
        _exit(127);
    }
    if (pid > 0) { int st = 0; waitpid(pid, &st, 0); }
}

static void run_phone_server(Palette *p) {
    char *rev_on[] = { "adb", "reverse", "tcp:8766", "tcp:8766", NULL };
    run_adb_cmd(rev_on);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return; }
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(8766);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(srv, 8) < 0) {
        perror("bind/listen 127.0.0.1:8766");
        close(srv);
        return;
    }

    char *open_phone[] = { "adb", "shell", "am", "start", "-a", "android.intent.action.VIEW", "-d", "http://127.0.0.1:8766", NULL };
    run_adb_cmd(open_phone);

    printf("Cornea Phone-Offloaded Dashboard running on http://127.0.0.1:8766 (USB ADB)\n");
    printf("Vivo Y91 CPU/GPU renders the UI; laptop sends ~300B JSON telemetry.\n");
    printf("Press Ctrl+C to stop.\n");
    fflush(stdout);

    Telemetry tel;
    memset(&tel, 0, sizeof(tel));
    collect_all(&tel);
    time_t last_poll = time(NULL);

    while (!g_quit) {
        struct timeval tv = { 1, 0 };
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(srv, &rfds);
        if (select(srv + 1, &rfds, NULL, NULL, &tv) <= 0) continue;

        int cli = accept(srv, NULL, NULL);
        if (cli < 0) continue;

        struct timeval io_tv = { 2, 0 };
        setsockopt(cli, SOL_SOCKET, SO_RCVTIMEO, &io_tv, sizeof(io_tv));
        setsockopt(cli, SOL_SOCKET, SO_SNDTIMEO, &io_tv, sizeof(io_tv));

        char req[1024];
        ssize_t rn = recv(cli, req, sizeof(req) - 1, 0);
        if (rn <= 0) { close(cli); continue; }
        req[rn] = '\0';

        time_t now = time(NULL);
        if (now - last_poll >= 1) {
            palette_check_reload(p);
            collect_all(&tel);
            last_poll = now;
        }

        if (strncmp(req, "GET /api/stats", 14) == 0) {
            char mt[256], ma[192], notifs_json[1536], body[4096];
            json_escape(tel.media_title, mt, sizeof(mt));
            json_escape(tel.media_artist, ma, sizeof(ma));

            size_t npos = 0;
            notifs_json[npos++] = '[';
            for (int i = 0; i < tel.notif_count; i++) {
                char ne[256];
                json_escape(tel.notif_lines[i], ne, sizeof(ne));
                size_t need = strlen(ne) + 3 + (i > 0 ? 1 : 0);
                if (npos + need >= sizeof(notifs_json) - 2) break;
                if (i > 0) notifs_json[npos++] = ',';
                notifs_json[npos++] = '"';
                memcpy(notifs_json + npos, ne, strlen(ne));
                npos += strlen(ne);
                notifs_json[npos++] = '"';
            }
            notifs_json[npos++] = ']';
            notifs_json[npos] = '\0';

            int blen = snprintf(body, sizeof(body),
                "{\"cpu\":%.1f,\"ram_u\":%.0f,\"ram_t\":%.0f,\"swp_u\":%.0f,\"swp_t\":%.0f,"
                "\"temp\":%d,\"bat\":%d,\"bat_st\":\"%s\",\"media_st\":\"%s\","
                "\"title\":\"%s\",\"artist\":\"%s\",\"notifs\":%s,"
                "\"bg\":\"%s\",\"surf\":\"%s\",\"fg\":\"%s\",\"mut\":\"%s\",\"acc\":\"%s\",\"brd\":\"%s\",\"grn\":\"%s\"}",
                tel.cpu_pct, tel.ram_used_mb, tel.ram_total_mb, tel.swap_used_mb, tel.swap_total_mb,
                tel.temp_c, tel.bat_pct, tel.bat_status, tel.media_status, mt, ma, notifs_json,
                p->hex_bg, p->hex_surf, p->hex_fg, p->hex_mut, p->hex_acc, p->hex_brd, p->hex_grn);
            size_t send_len = (blen < 0) ? 0 : ((size_t)blen >= sizeof(body) ? sizeof(body) - 1 : (size_t)blen);

            char hdr[256];
            int hlen = snprintf(hdr, sizeof(hdr),
                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                send_len);
            if (hlen > 0 && (size_t)hlen < sizeof(hdr)) {
                send_all(cli, hdr, (size_t)hlen);
                send_all(cli, body, send_len);
            }
        } else {
            static const char html[] =
                "<!DOCTYPE html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
                "<title>CORNEA</title><style>"
                ":root{--bg:#180b09;--surf:#241412;--fg:#f9dcd9;--mut:#a0827e;--acc:#ffb4ac;--brd:#554240;--grn:#98e0a8}"
                "*{box-sizing:border-box;border-radius:0!important;margin:0;padding:0;font-family:monospace}"
                "body{background:var(--bg);color:var(--fg);padding:12px;height:100vh;display:grid;grid-template-columns:1.2fr 1fr;gap:10px}"
                ".card{background:var(--surf);border:1px solid var(--brd);padding:12px;display:flex;flex-direction:column;gap:8px}"
                "h2{font-size:12px;letter-spacing:2px;color:var(--acc);border-bottom:1px solid var(--brd);padding-bottom:6px}"
                ".bar{height:10px;background:var(--bg);border:1px solid var(--brd);width:100%}.fill{height:100%;background:var(--acc);transition:width .4s}"
                ".row{display:flex;justify-content:space-between;font-size:13px}.big{font-size:34px;font-weight:700;color:var(--acc);text-align:center;margin:6px 0}"
                ".btns{display:flex;gap:6px}button{flex:1;background:var(--bg);color:var(--fg);border:1px solid var(--acc);padding:8px;font-weight:700}"
                "ul{list-style:none;font-size:12px;color:var(--mut);overflow:hidden}li{padding:4px 0;border-bottom:1px solid var(--brd);white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
                "</style></head><body>"
                "<div class=card><h2>CORNEA · SYSTEM TELEMETRY (PHONE OFFLOAD)</h2>"
                "<div class=row><span>CPU</span><span id=cpu>--%</span></div><div class=bar><div id=cpub class=fill style=width:0></div></div>"
                "<div class=row><span>RAM</span><span id=ram>--</span></div><div class=bar><div id=ramb class=fill style=width:0></div></div>"
                "<div class=row><span>ZRAM</span><span id=swp>--</span></div><div class=bar><div id=swpb class=fill style=width:0></div></div>"
                "<div class=row><span>THERMAL / BATTERY</span><span id=tb>--</span></div>"
                "<h2 style=margin-top:6px>NOW PLAYING</h2><div id=np style='font-size:14px;color:var(--grn)'>--</div>"
                "<div id=na style='font-size:12px;color:var(--mut)'></div></div>"
                "<div class=card><h2>POMODORO (RUNS ON PHONE CPU)</h2>"
                "<div class=big id=tm>25:00</div><div class=btns><button onclick=tog()>START / PAUSE</button><button onclick=rst()>RESET</button><button onclick=sw()>MODE</button></div>"
                "<h2 style=margin-top:8px>RETINA NOTIFICATIONS</h2><ul id=nf><li>No recent notifications</li></ul></div>"
                "<script>let sec=1500,run=false,brk=false;function fmt(s){return String(Math.floor(s/60)).padStart(2,'0')+':'+String(s%60).padStart(2,'0')}"
                "function tog(){run=!run}function rst(){run=false;sec=brk?300:1500;tm.textContent=fmt(sec)}"
                "function sw(){brk=!brk;rst()}setInterval(()=>{if(run&&sec>0){sec--;tm.textContent=fmt(sec)}},1000);"
                "async function poll(){try{let d=await(await fetch('/api/stats')).json();let r=document.documentElement.style;"
                "r.setProperty('--bg',d.bg);r.setProperty('--surf',d.surf);r.setProperty('--fg',d.fg);r.setProperty('--mut',d.mut);r.setProperty('--acc',d.acc);r.setProperty('--brd',d.brd);r.setProperty('--grn',d.grn);"
                "cpu.textContent=d.cpu.toFixed(0)+'%';cpub.style.width=Math.min(100,d.cpu)+'%';"
                "ram.textContent=d.ram_u+' / '+d.ram_t+' MB';ramb.style.width=(d.ram_t?100*d.ram_u/d.ram_t:0)+'%';"
                "swp.textContent=d.swp_u+' / '+d.swp_t+' MB';swpb.style.width=(d.swp_t?100*d.swp_u/d.swp_t:0)+'%';"
                "tb.textContent=(d.temp?d.temp+'°C':'--')+' · '+(d.bat>=0?d.bat+'% '+d.bat_st:'AC');"
                "np.textContent='['+d.media_st+'] '+d.title;na.textContent=d.artist;"
                "nf.replaceChildren();let list=d.notifs.length?d.notifs:['No recent notifications'];"
                "for(const x of list){let li=document.createElement('li');li.textContent=x;nf.appendChild(li);}"
                "}catch(e){}}poll();setInterval(poll,1500);</script></body></html>";
            char hdr[256];
            int hlen = snprintf(hdr, sizeof(hdr),
                "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                sizeof(html) - 1);
            if (hlen > 0 && (size_t)hlen < sizeof(hdr)) {
                send_all(cli, hdr, (size_t)hlen);
                send_all(cli, html, sizeof(html) - 1);
            }
        }
        close(cli);
    }
    close(srv);
    char *rev_off[] = { "adb", "reverse", "--remove", "tcp:8766", NULL };
    run_adb_cmd(rev_off);
}

/* ── Native C11 Sharp-0px TUI Mode ── */
static void term_enter(void) {
    tcgetattr(STDIN_FILENO, &g_orig_term);
    struct termios raw = g_orig_term;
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
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig_term);
    g_in_raw = false;
}

static void draw_bar(double pct, int width, const char *c_fill, const char *c_empty) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int f = (int)((pct / 100.0) * width + 0.5);
    fputs(c_fill, stdout);
    for (int i = 0; i < width; i++) {
        if (i == f) fputs(c_empty, stdout);
        fputs(i < f ? "█" : "░", stdout);
    }
    fputs("\033[0m", stdout);
}

static void notify_done(const char *msg) {
    pid_t pid = fork();
    if (pid == 0) {
        execlp("notify-send", "notify-send", "-a", "Cornea", "Pomodoro Complete", msg, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) { int st = 0; waitpid(pid, &st, 0); }
}

int main(int argc, char **argv) {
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

    if (argc > 1 && strcmp(argv[1], "--phone") == 0) {
        run_phone_server(&pal);
        return 0;
    }

    term_enter();
    Telemetry tel;
    memset(&tel, 0, sizeof(tel));
    int pomo_sec = 25 * 60;
    bool pomo_run = false, pomo_break = false;
    time_t last_tick = 0;

    while (!g_quit) {
        struct winsize ws;
        int w = 90, h = 24;
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 40) {
            w = ws.ws_col; h = ws.ws_row;
        }
        if (g_resized) { g_resized = 0; fputs("\033[2J\033[H", stdout); }

        time_t now = time(NULL);
        if (now != last_tick) {
            last_tick = now;
            palette_check_reload(&pal);
            collect_all(&tel);
            if (pomo_run && pomo_sec > 0) {
                pomo_sec--;
                if (pomo_sec == 0) {
                    pomo_run = false;
                    notify_done(pomo_break ? "Break over! Ready to focus." : "Focus session complete! Take a 5m break.");
                }
            }
        }

        char c_acc[32], c_acc_bg[32], c_acc_fg[32], c_fg[32], c_mut[32], c_brd[32], c_grn[32], c_ylw[32];
        snprintf(c_acc, sizeof(c_acc), "\033[38;2;%u;%u;%um", pal.accent.r, pal.accent.g, pal.accent.b);
        snprintf(c_acc_bg, sizeof(c_acc_bg), "\033[48;2;%u;%u;%um", pal.accent.r, pal.accent.g, pal.accent.b);
        snprintf(c_acc_fg, sizeof(c_acc_fg), "\033[38;2;%u;%u;%um", pal.accent_fg.r, pal.accent_fg.g, pal.accent_fg.b);
        snprintf(c_fg, sizeof(c_fg), "\033[38;2;%u;%u;%um", pal.fg.r, pal.fg.g, pal.fg.b);
        snprintf(c_mut, sizeof(c_mut), "\033[38;2;%u;%u;%um", pal.muted.r, pal.muted.g, pal.muted.b);
        snprintf(c_brd, sizeof(c_brd), "\033[38;2;%u;%u;%um", pal.border.r, pal.border.g, pal.border.b);
        snprintf(c_grn, sizeof(c_grn), "\033[38;2;%u;%u;%um", pal.green.r, pal.green.g, pal.green.b);
        snprintf(c_ylw, sizeof(c_ylw), "\033[38;2;%u;%u;%um", pal.yellow.r, pal.yellow.g, pal.yellow.b);

        struct tm *tm = localtime(&now);
        char clk[16];
        strftime(clk, sizeof(clk), "%H:%M:%S", tm);

        int bw = w > 72 ? 32 : 18;
        double ram_pct = tel.ram_total_mb > 1 ? 100.0 * tel.ram_used_mb / tel.ram_total_mb : 0;
        double swp_pct = tel.swap_total_mb > 1 ? 100.0 * tel.swap_used_mb / tel.swap_total_mb : 0;
        char bat_str[48];
        if (tel.bat_pct >= 0) snprintf(bat_str, sizeof(bat_str), "BAT: %d%% (%.20s)", tel.bat_pct, tel.bat_status);
        else snprintf(bat_str, sizeof(bat_str), "PWR: AC");

        fputs("\033[?2026h\033[H", stdout);
        printf("\033[2K%s%s\033[1m CORNEA %s  %sCOMPANION DASHBOARD%s  %s%s%s\n",
               c_acc_bg, c_acc_fg, "\033[0m", c_mut, "\033[0m", c_acc, clk, "\033[0m");
        printf("%s", c_brd); for (int i = 0; i < w; i++) fputs("─", stdout); fputs("\033[0m\n", stdout);

        printf("\033[2K %sCPU   %s ", c_acc, "\033[0m"); draw_bar(tel.cpu_pct, bw, c_acc, c_brd);
        printf(" %s%5.1f%%   TEMP: %d°C%s\n", c_fg, tel.cpu_pct, tel.temp_c, "\033[0m");

        printf("\033[2K %sRAM   %s ", c_grn, "\033[0m"); draw_bar(ram_pct, bw, c_grn, c_brd);
        printf(" %s%4.0f / %.0f MB%s\n", c_fg, tel.ram_used_mb, tel.ram_total_mb, "\033[0m");

        printf("\033[2K %sZRAM  %s ", c_ylw, "\033[0m"); draw_bar(swp_pct, bw, c_ylw, c_brd);
        printf(" %s%4.0f / %.0f MB   %s%s\n", c_fg, tel.swap_used_mb, tel.swap_total_mb, bat_str, "\033[0m");

        printf("\033[2K%s", c_brd); for (int i = 0; i < w; i++) fputs("─", stdout); fputs("\033[0m\n", stdout);
        printf("\033[2K %s\033[1mNOW PLAYING [%s]:%s %s%.60s%s %s%.30s%s\n",
               c_grn, tel.media_status, "\033[0m", c_fg, tel.media_title, "\033[0m", c_mut, tel.media_artist, "\033[0m");
        printf("\033[2K %s\033[1mPOMODORO [%s · %s]:%s %s\033[1m%02d:%02d%s  %s(Space: Start/Pause · r: Reset · b: Break/Focus)%s\n",
               c_acc, pomo_break ? "BREAK" : "FOCUS", pomo_run ? "RUNNING" : "PAUSED", "\033[0m",
               c_ylw, pomo_sec / 60, pomo_sec % 60, "\033[0m", c_mut, "\033[0m");

        printf("\033[2K%s", c_brd); for (int i = 0; i < w; i++) fputs("─", stdout); fputs("\033[0m\n", stdout);
        printf("\033[2K %s\033[1mRECENT RETINA NOTIFICATIONS%s\n", c_acc, "\033[0m");
        int max_n = h - 12;
        if (max_n < 1) max_n = 1;
        if (max_n > 6) max_n = 6;
        if (tel.notif_count == 0) {
            printf("\033[2K %sNo notifications logged yet.%s\n", c_mut, "\033[0m");
        } else {
            for (int i = 0; i < tel.notif_count && i < max_n; i++) {
                printf("\033[2K %s• %.*s%s\n", c_fg, w - 4, tel.notif_lines[i], "\033[0m");
            }
        }
        const char *ftr = "Space:Pomodoro  r:Reset  b:Break/Focus  q:Quit  |  cornea --phone: offload to Vivo Y91";
        printf("\033[J\033[%d;1H\033[2K %s%.*s%s", h, c_mut, w - 2, ftr, "\033[0m");
        fputs("\033[?2026l", stdout);
        fflush(stdout);

        struct timeval tv = { 1, 0 };
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(STDIN_FILENO, &rfds);
        if (select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv) > 0) {
            char ch = 0;
            if (read(STDIN_FILENO, &ch, 1) == 1) {
                if (ch == 'q' || ch == 'Q') g_quit = 1;
                else if (ch == ' ') pomo_run = !pomo_run;
                else if (ch == 'r') { pomo_run = false; pomo_sec = pomo_break ? 5 * 60 : 25 * 60; }
                else if (ch == 'b') { pomo_break = !pomo_break; pomo_run = false; pomo_sec = pomo_break ? 5 * 60 : 25 * 60; }
            }
        }
    }
    term_leave();
    return 0;
}
