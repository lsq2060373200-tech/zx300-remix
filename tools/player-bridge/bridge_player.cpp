// SPDX-License-Identifier: MIT
// cloud-player-compatible child that drives the in-process PlayerService bridge
// inside HgrmMediaPlayerApp. Falls back to the original PCM helper if the bridge
// is not present, so the cloud UI keeps working when the bridge is disabled.
#include <alsa/asoundlib.h>
#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <strings.h>
#include <thread>
#include <time.h>
#include <unistd.h>

static const char *SOCKET_PATH = "/tmp/zx300-walkman-player.sock";
static const char *PCM_PLAYER = "/system/vendor/rockbox-zx300/network/cloud-player.pcm";
static const char *LOG_PATH = "/data/player-bridge-guard/player.log";

static volatile sig_atomic_t g_stop = 0;
static bool g_paused = false;
static bool g_active = false;
static bool g_restore_needed = false;
static int g_volume = 31;
static unsigned g_seek = 0;
static char *g_argv_path = nullptr;
static char *g_argv_volume = nullptr;
static char *g_argv_route = nullptr;

static snd_ctl_t *g_ctl = nullptr;
static bool g_ctl_tried = false;
static char g_stream_file[700];
static unsigned long g_stream_total = 0;
static int g_stream_port = 0;
static char g_stream_type[32] = "audio/mpeg";

static void nap_ms(int ms) { usleep((useconds_t)ms * 1000); }
static uint64_t now_ms() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}
static void on_signal(int) { g_stop = 1; }
static void logf_(const char *fmt, ...) {
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    FILE *f = fopen(LOG_PATH, "ae");
    if (!f) return;
    fputs(b, f);
    fputc('\n', f);
    fclose(f);
}

static int master_open() {
    if (g_ctl) return 0;
    if (g_ctl_tried) return -1;
    g_ctl_tried = true;
    if (snd_ctl_open(&g_ctl, "hw:0", 0) < 0) { g_ctl = nullptr; return -1; }
    return 0;
}
static int master_apply(int level) {
    if (level < 0) level = 0;
    if (level > 120) level = 120;
    if (master_open() < 0) return -1;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_value_t *value;
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&value);
    snd_ctl_elem_info_set_interface(info, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_info_set_name(info, "master volume");
    if (snd_ctl_elem_info(g_ctl, info) < 0) return -1;
    if (snd_ctl_elem_info_get_count(info) != 1 ||
        snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_INTEGER) return -1;
    long lo = snd_ctl_elem_info_get_min(info), hi = snd_ctl_elem_info_get_max(info);
    if (level < lo || level > hi) return -1;
    snd_ctl_elem_value_set_interface(value, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_value_set_name(value, "master volume");
    snd_ctl_elem_value_set_integer(value, 0, level);
    if (snd_ctl_elem_write(g_ctl, value) < 0 || snd_ctl_elem_read(g_ctl, value) < 0) return -1;
    return snd_ctl_elem_value_get_integer(value, 0) == level ? 0 : -1;
}
static void master_close() {
    if (g_ctl) snd_ctl_close(g_ctl);
    g_ctl = nullptr;
}

static void emit_line(const char *line) {
    fputs(line, stdout);
    fputc('\n', stdout);
    fflush(stdout);
}
static void emit_status(int cur, int total, bool buffering) {
    char b[512];
    snprintf(b, sizeof b,
             "{\"elapsed\":%d,\"paused\":%s,\"volume\":%d,\"buffering\":%s,"
             "\"tailReady\":%s,\"received\":%d,\"total\":%d}",
             cur, g_paused ? "true" : "false", g_volume,
             buffering ? "true" : "false", buffering ? "false" : "true", total, total);
    emit_line(b);
}

static int bridge_request(const char *cmd, char *reply, size_t cap, int retries, int delay_ms) {
    for (int attempt = 0; attempt <= retries; attempt++) {
        if (attempt && delay_ms) nap_ms(delay_ms);
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) continue;
        struct sockaddr_un a;
        memset(&a, 0, sizeof a);
        a.sun_family = AF_UNIX;
        strncpy(a.sun_path, SOCKET_PATH, sizeof(a.sun_path) - 1);
        if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) {
            char line[1400];
            int n = snprintf(line, sizeof line, "%s\n", cmd);
            if (n > 0 && send(fd, line, (size_t)n, 0) == n) {
                size_t used = 0;
                while (used + 1 < cap) {
                    ssize_t r = recv(fd, reply + used, cap - 1 - used, 0);
                    if (r <= 0) break;
                    used += (size_t)r;
                    if (memchr(reply, '\n', used)) break;
                }
                reply[used] = 0;
                close(fd);
                if (used) {
                    while (used && (reply[used - 1] == '\n' || reply[used - 1] == '\r')) reply[--used] = 0;
                    return 0;
                }
            }
        }
        close(fd);
    }
    if (cap) reply[0] = 0;
    return -1;
}

static int bridge_status(int *cur, int *total, int *cloud, int *bpaused) {
    char reply[512];
    if (bridge_request("STATUS", reply, sizeof reply, 0, 0) < 0) return -1;
    unsigned state = 0;
    void *target = nullptr;
    int have = 0, c = -1, t = -1, cl = 0, ps = 0;
    if (sscanf(reply, "OK cur=%d total=%d state=%u cloud=%d paused=%d target=%p have_stock=%d",
               &c, &t, &state, &cl, &ps, &target, &have) != 7) return -1;
    if (cur) *cur = c;
    if (total) *total = t;
    if (cloud) *cloud = cl;
    if (bpaused) *bpaused = ps;
    return 0;
}

static int bridge_command(const char *cmd, const char *ok_prefix) {
    char reply[512];
    if (bridge_request(cmd, reply, sizeof reply, 1, 80) < 0) return -1;
    return ok_prefix && strncmp(reply, ok_prefix, strlen(ok_prefix)) == 0 ? 0 : -1;
}

static void restore_bridge() {
    if (g_restore_needed) {
        bridge_command("RESTORE", "OK");
        g_restore_needed = false;
        g_active = false;
    }
}

static void trim_eol(char *s) {
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}

/* The public NetEase cache is keyed by an offline/<id>.mp3 path. On the
 * NETEASE_MUSIC_ROOT build the real audio is published into the Walkman music
 * library; the completed state record carries the published filename and
 * folder ("<bytes> <bytes> 1", "<name>", "RX3", "<folder>"). Resolve that
 * key before handing a local path to the stock PlayerService. */
static bool resolve_audio_path(const char *path, char *out, size_t outsz) {
    struct stat st;
    if (!stat(path, &st) && S_ISREG(st.st_mode) && st.st_size > 0) {
        snprintf(out, outsz, "%s", path);
        return true;
    }
    char state[700];
    snprintf(state, sizeof state, "%s.state", path);
    FILE *f = fopen(state, "r");
    if (!f) return false;
    char progress[160], name[520], marker[32], folder[520];
    bool ok = fgets(progress, sizeof progress, f) &&
              fgets(name, sizeof name, f) &&
              fgets(marker, sizeof marker, f) &&
              fgets(folder, sizeof folder, f);
    fclose(f);
    if (!ok) return false;
    trim_eol(progress); trim_eol(name); trim_eol(marker); trim_eol(folder);
    if (strcmp(marker, "RX3") || !*name) return false;
    const char *base = nullptr, *rel = "";
    if (!strncmp(folder, "i:", 2)) { base = "/contents/MUSIC"; rel = folder + 2; }
    else if (!strncmp(folder, "sd:", 3)) { base = "/contents_ext/MUSIC"; rel = folder + 3; }
    else if (*folder == '/') { base = ""; rel = folder; }
    else return false;
    while (*rel == '/') rel++;
    const char *nm = name;
    while (*nm == '/') nm++;
    if (strstr(rel, "..") || strstr(nm, "..")) return false;
    char candidate[900];
    if (*rel) snprintf(candidate, sizeof candidate, "%s/%s/%s", base, rel, nm);
    else snprintf(candidate, sizeof candidate, "%s/%s", base, nm);
    if (!stat(candidate, &st) && S_ISREG(st.st_mode) && st.st_size > 0) {
        snprintf(out, outsz, "%s", candidate);
        return true;
    }
    logf_("offline resolve miss path=%s candidate=%s", path, candidate);
    return false;
}

static bool file_complete(const char *path, unsigned long *received, unsigned long *total) {
    char state[600];
    snprintf(state, sizeof state, "%s.state", path);
    FILE *f = fopen(state, "r");
    if (f) {
        unsigned long a = 0, b = 0;
        int st = -1, n = fscanf(f, "%lu %lu %d", &a, &b, &st);
        fclose(f);
        if (received) *received = a;
        if (total) *total = b;
        if (n == 3) return st == 1 && a == b;
    } else if (strstr(path, "/contents/.astrapod-zx300/cloud/")) {
        return false;
    }
    struct stat st{};
    if (lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) return false;
    if (received) *received = (unsigned long)st.st_size;
    if (total) *total = (unsigned long)st.st_size;
    return true;
}

static int read_stream_state(const char *path, unsigned long *received, unsigned long *total) {
    char state[700];
    snprintf(state, sizeof state, "%s.state", path);
    FILE *f = fopen(state, "r");
    if (!f) return -2;
    unsigned long a = 0, b = 0;
    int st = -1;
    int n = fscanf(f, "%lu %lu %d", &a, &b, &st);
    fclose(f);
    if (received) *received = a;
    if (total) *total = b;
    return n == 3 ? st : -2;
}

static bool is_stream_path(const char *path) {
    static const char prefix[] = "/contents/.astrapod-zx300/cloud/stream-";
    return path && !strncmp(path, prefix, sizeof prefix - 1);
}

static const char *stream_content_type(const char *path) {
    const char *d = strrchr(path, '.');
    if (d && !strcmp(d, ".flac")) return "audio/flac";
    if (d && !strcmp(d, ".wav")) return "audio/wav";
    if (d && !strcmp(d, ".m4a")) return "audio/mp4";
    return "audio/mpeg";
}

static void stream_http_connection(int c) {
    struct timeval tv{2, 0};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char req[4096];
    size_t used = 0;
    while (used + 1 < sizeof req) {
        ssize_t n = recv(c, req + used, sizeof req - 1 - used, 0);
        if (n <= 0) break;
        used += (size_t)n;
        req[used] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    if (!used) { close(c); return; }
    char first[256] = {0};
    sscanf(req, "%255[^\r\n]", first);
    logf_("http %s", first);
    int head = !strncmp(first, "HEAD ", 5);
    long long total = (long long)g_stream_total;
    long long start = 0, end = total - 1;
    const char *rp = strstr(req, "Range: bytes=");
    if (!rp) rp = strstr(req, "range: bytes=");
    if (rp) {
        rp += 13;
        char *dash = nullptr;
        long long a = strtoll(rp, &dash, 10);
        if (dash && *dash == '-') {
            start = a;
            if (dash[1] >= '0' && dash[1] <= '9') end = strtoll(dash + 1, nullptr, 10);
        }
    }
    if (start < 0) start = 0;
    if (end >= total) end = total - 1;
    if (total <= 0 || start > end || start >= total) {
        const char *b = "HTTP/1.0 416 Range Not Satisfiable\r\nConnection: close\r\n\r\n";
        send(c, b, strlen(b), MSG_NOSIGNAL);
        close(c);
        return;
    }
    bool partial = (start > 0 || end != total - 1);
    char hdr[512];
    int hn;
    if (partial)
        hn = snprintf(hdr, sizeof hdr,
                      "HTTP/1.0 206 Partial Content\r\nContent-Type: %s\r\nContent-Length: %lld\r\n"
                      "Content-Range: bytes %lld-%lld/%lld\r\nAccept-Ranges: bytes\r\nConnection: close\r\n\r\n",
                      g_stream_type, end - start + 1, start, end, total);
    else
        hn = snprintf(hdr, sizeof hdr,
                      "HTTP/1.0 200 OK\r\nContent-Type: %s\r\nContent-Length: %lld\r\n"
                      "Accept-Ranges: bytes\r\nConnection: close\r\n\r\n",
                      g_stream_type, total);
    if (hn > 0) send(c, hdr, (size_t)hn, MSG_NOSIGNAL);
    if (head) { close(c); return; }
    int fd = open(g_stream_file, O_RDONLY);
    if (fd < 0) { close(c); return; }
    char buf[65536];
    long long off = start;
    while (off <= end && !g_stop) {
        struct stat st;
        if (fstat(fd, &st)) break;
        long long avail = (long long)st.st_size;
        if (avail <= off) { nap_ms(20); continue; }
        long long want = end + 1 - off;
        if (want > avail - off) want = avail - off;
        if (want > (long long)sizeof buf) want = (long long)sizeof buf;
        ssize_t n = pread(fd, buf, (size_t)want, (off_t)off);
        if (n <= 0) { nap_ms(20); continue; }
        ssize_t sent = 0;
        while (sent < n) {
            ssize_t w = send(c, buf + sent, (size_t)(n - sent), MSG_NOSIGNAL);
            if (w <= 0) { close(fd); close(c); return; }
            sent += w;
        }
        off += n;
    }
    close(fd);
    close(c);
}

static void map_stream_format(const char *fmt, char *ext, size_t extsz, char *type, size_t typesz) {
    if (!strcasecmp(fmt, "flac") || !strcasecmp(fmt, "alac")) snprintf(ext, extsz, ".flac"), snprintf(type, typesz, "audio/flac");
    else if (!strcasecmp(fmt, "wav")) snprintf(ext, extsz, ".wav"), snprintf(type, typesz, "audio/wav");
    else if (!strcasecmp(fmt, "m4a") || !strcasecmp(fmt, "aac") || !strcasecmp(fmt, "mp4")) snprintf(ext, extsz, ".m4a"), snprintf(type, typesz, "audio/mp4");
    else if (!strcasecmp(fmt, "ogg") || !strcasecmp(fmt, "opus")) snprintf(ext, extsz, ".ogg"), snprintf(type, typesz, "audio/ogg");
    else snprintf(ext, extsz, ".mp3"), snprintf(type, typesz, "audio/mpeg");
}

static void detect_stream_format(const char *path, char *ext, size_t extsz,
                                 char *type, size_t typesz, unsigned long *bitrate) {
    snprintf(ext, extsz, ".mp3");
    snprintf(type, typesz, "audio/mpeg");
    if (bitrate) *bitrate = 0;
    char qp[720];
    snprintf(qp, sizeof qp, "%s.quality", path);
    FILE *f = fopen(qp, "r");
    if (f) {
        char q[2048];
        size_t n = fread(q, 1, sizeof q - 1, f);
        fclose(f);
        q[n] = 0;
        char *p = strstr(q, "\"format\"");
        if (p && (p = strchr(p, ':')) && *p) {
            p++;
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '"') {
                p++;
                char fmt[16];
                int i = 0;
                while (*p && *p != '"' && i < (int)sizeof fmt - 1) fmt[i++] = *p++;
                fmt[i] = 0;
                map_stream_format(fmt, ext, extsz, type, typesz);
            }
        }
        p = strstr(q, "\"br\"");
        if (p && (p = strchr(p, ':')) && *p && bitrate) {
            p++;
            while (*p == ' ' || *p == '\t') p++;
            *bitrate = strtoul(p, nullptr, 10);
        }
    } else {
        unsigned char hdr[12] = {0};
        int fd = open(path, O_RDONLY);
        ssize_t n = fd >= 0 ? read(fd, hdr, sizeof hdr) : -1;
        if (fd >= 0) close(fd);
        if (n >= 8 && !memcmp(hdr, "fLaC", 4)) map_stream_format("flac", ext, extsz, type, typesz);
        else if (n >= 12 && !memcmp(hdr, "RIFF", 4)) map_stream_format("wav", ext, extsz, type, typesz);
        else if (n >= 12 && !memcmp(hdr + 4, "ftyp", 4)) map_stream_format("m4a", ext, extsz, type, typesz);
        else if (n >= 4 && !memcmp(hdr, "OggS", 4)) map_stream_format("ogg", ext, extsz, type, typesz);
    }
}

static int start_stream_http(const char *path, unsigned long total, const char *ext, const char *type) {
    (void)ext;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = 0;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 8)) { close(fd); return -1; }
    socklen_t alen = sizeof a;
    if (getsockname(fd, (struct sockaddr *)&a, &alen)) { close(fd); return -1; }
    snprintf(g_stream_file, sizeof g_stream_file, "%s", path);
    snprintf(g_stream_type, sizeof g_stream_type, "%s", type);
    g_stream_total = total;
    g_stream_port = ntohs(a.sin_port);
    std::thread([fd]() {
        for (;;) {
            int c = accept(fd, nullptr, nullptr);
            if (c < 0) { if (errno == EINTR) continue; break; }
            std::thread(stream_http_connection, c).detach();
        }
    }).detach();
    logf_("streaming http port=%d total=%lu file=%s", g_stream_port, total, path);
    return g_stream_port;
}

static void handle_command(const char *line);

static char g_input[4096];
static size_t g_input_used = 0;
static void read_commands() {
    char buf[512];
    for (;;) {
        ssize_t n = read(0, buf, sizeof buf);
        if (n > 0) {
            for (ssize_t i = 0; i < n; ++i) {
                if (buf[i] == '\n') {
                    g_input[g_input_used] = 0;
                    if (g_input_used) handle_command(g_input);
                    g_input_used = 0;
                } else if (g_input_used + 1 < sizeof g_input) {
                    g_input[g_input_used++] = buf[i];
                }
            }
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else break;
    }
}

static void handle_command(const char *line) {
    unsigned v = 0;
    if (!strcmp(line, "stop")) {
        g_stop = 1;
    } else if (sscanf(line, "pause-confirm %u", &v) == 1) {
        char b[96];
        snprintf(b, sizeof b, "{\"pauseAck\":%u,\"pauseReady\":true,\"paused\":%s}",
                 v, g_paused ? "true" : "false");
        emit_line(b);
    } else if (sscanf(line, "pause %u", &v) == 1) {
        g_paused = v != 0;
        if (g_active) {
            char cmd[32];
            snprintf(cmd, sizeof cmd, "PAUSE %d", g_paused ? 1 : 0);
            if (bridge_command(cmd, "OK") < 0) logf_("pause command failed paused=%d", g_paused ? 1 : 0);
        }
    } else if (sscanf(line, "seek %u", &v) == 1) {
        g_seek = v;
        if (g_active) {
            char cmd[40];
            snprintf(cmd, sizeof cmd, "SEEK %u", v);
            if (bridge_command(cmd, "OK") < 0) logf_("seek command failed ms=%u", v);
        }
    } else if (sscanf(line, "volume %u", &v) == 1) {
        if (v <= 120) {
            g_volume = (int)v;
            master_apply(g_volume);
        }
    }
}

static void fallback_to_pcm(const char *why) {
    logf_("fallback to PCM: %s", why ? why : "");
    const char *path = g_argv_path;
    char *args[5];
    args[0] = (char *)"cloud-player";
    args[1] = (char *)path;
    args[2] = g_argv_volume;
    args[3] = g_argv_route;
    args[4] = nullptr;
    if (access(PCM_PLAYER, X_OK) == 0 && g_argv_route)
        execv(PCM_PLAYER, args);
    else if (access(PCM_PLAYER, X_OK) == 0) {
        args[2] = g_argv_volume;
        args[3] = nullptr;
        execv(PCM_PLAYER, args);
    }
    emit_line("{\"transportError\":true}");
    emit_line("{\"ended\":true,\"error\":true}");
    _exit(1);
}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 4) return 2;
    char *path = argv[1];
    char *end = nullptr;
    long vol = strtol(argv[2], &end, 10);
    if (!path || !end || *end || vol < 0 || vol > 120) return 2;
    g_argv_path = path;
    g_argv_volume = argv[2];
    g_argv_route = argc == 4 ? argv[3] : nullptr;
    g_volume = (int)vol;
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (getppid() == 1) return 1;
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    int flags = fcntl(0, F_GETFL);
    if (flags >= 0) fcntl(0, F_SETFL, flags | O_NONBLOCK);

    char reply[512];
    if (bridge_request("STATUS", reply, sizeof reply, 12, 100) < 0)
        fallback_to_pcm("bridge socket unavailable");

    master_apply(g_volume);

    uint64_t last_emit = 0;
    unsigned long received = 0, total = 0;
    bool ready = false;
    char actual[900];
    snprintf(actual, sizeof actual, "%s", path);
    while (!g_stop) {
        read_commands();
        if (g_stop) break;
        bool is_stream = is_stream_path(path);
        if (file_complete(path, &received, &total)) {
            if (is_stream) {
                char sext[8], stype[32];
                unsigned long sbr = 0;
                detect_stream_format(path, sext, sizeof sext, stype, sizeof stype, &sbr);
                const char *pext = strrchr(path, '.');
                if (!pext || strcasecmp(pext, sext)) {
                    int sport = start_stream_http(path, total, sext, stype);
                    if (sport > 0) {
                        snprintf(actual, sizeof actual, "http://127.0.0.1:%d/stream%s", sport, sext);
                        logf_("format takeover received=%lu total=%lu url=%s", received, total, actual);
                        ready = true;
                        break;
                    }
                }
            }
            if (resolve_audio_path(path, actual, sizeof actual)) { ready = true; break; }
            logf_("state complete but audio path unresolved: %s", path);
            fallback_to_pcm("offline audio unresolved");
        }
        if (is_stream) {
            unsigned long sr = 0, stotal = 0;
            int ss = read_stream_state(path, &sr, &stotal);
            if (ss == 0 && sr > 0 && stotal > 0) {
                char sext[8], stype[32];
                unsigned long sbr = 0;
                detect_stream_format(path, sext, sizeof sext, stype, sizeof stype, &sbr);
                unsigned long need = sbr ? (sbr / 8) * 6 : 512u * 1024u;
                if (need < 256u * 1024u) need = 256u * 1024u;
                if (need > 2u * 1024u * 1024u) need = 2u * 1024u * 1024u;
                if (need > stotal) need = stotal;
                if (sr >= need) {
                    int sport = start_stream_http(path, stotal, sext, stype);
                    if (sport > 0) {
                        snprintf(actual, sizeof actual, "http://127.0.0.1:%d/stream%s", sport, sext);
                        logf_("streaming takeover received=%lu need=%lu total=%lu br=%lu url=%s",
                              sr, need, stotal, sbr, actual);
                        ready = true;
                        break;
                    }
                }
            }
        }
        uint64_t t = now_ms();
        if (t - last_emit >= 250) {
            emit_status(0, (int)total, true);
            last_emit = t;
        }
        nap_ms(20);
    }
    if (!ready) {
        restore_bridge();
        return g_stop ? 0 : 1;
    }

    char take[1400];
    snprintf(take, sizeof take, "TAKEOVER %s", actual);
    int take_rc = -1;
    for (int i = 0; i < 20 && !g_stop; i++) {
        if (bridge_command(take, "OK") == 0) { take_rc = 0; break; }
        nap_ms(100);
    }
    if (take_rc != 0) fallback_to_pcm("takeover failed");
    g_active = true;
    g_restore_needed = true;
    logf_("takeover path=%s resolved=%s", path, actual);

    if (g_paused) bridge_command("PAUSE 1", "OK");
    if (g_seek) {
        char cmd[40];
        snprintf(cmd, sizeof cmd, "SEEK %u", g_seek);
        bridge_command(cmd, "OK");
    }
    emit_status(0, 0, false);

    uint64_t last_status = 0, end_since = 0;
    while (!g_stop) {
        read_commands();
        if (g_stop) break;
        int cur = 0, dur = 0, cloud = 0, bp = 0;
        if (bridge_status(&cur, &dur, &cloud, &bp) < 0) {
            logf_("status failed; restoring");
            restore_bridge();
            emit_line("{\"transportError\":true}");
            emit_line("{\"ended\":true,\"error\":true}");
            _exit(1);
        }
        uint64_t now = now_ms();
        if (now - last_status >= 250) {
            emit_status(cur, dur, false);
            last_status = now;
        }
        if (!g_paused && dur > 0 && cur >= dur - 300) {
            if (!end_since) end_since = now;
            if (now - end_since >= 1200) {
                restore_bridge();
                emit_line("{\"ended\":true,\"error\":false}");
                break;
            }
        } else end_since = 0;
        nap_ms(20);
    }
    restore_bridge();
    master_close();
    return 0;
}
