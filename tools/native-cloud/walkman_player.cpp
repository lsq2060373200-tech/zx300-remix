// Walkman PlayerService-backed replacement for the NetEase cloud-player helper.
// It preserves the helper's stdin/stdout control protocol while delegating
// compressed-audio decoding and the SoundService effects chain to Sony's main
// PlayerService.  The C launcher still owns download, queue, UI and artwork.
#include "playerservice_abi.hpp"

#include <alsa/asoundlib.h>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <memory>
#include <string>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>

namespace pl = pst::playservice;
namespace ps = pst::services::playerservice;
namespace psu = pst::services::playerservice::util;

extern "C" void _ZN3pst8services13playerservice4util4NodeINS2_7UriInfoEED2Ev(void *);
extern "C" void _ZN3pst8services13playerservice4util4NodeINS2_7UriInfoEED1Ev(void *p) {
    _ZN3pst8services13playerservice4util4NodeINS2_7UriInfoEED2Ev(p);
}

namespace pst { namespace core {
class Framework {
  public:
    static Framework &GetReference();
    int StartForApplication(std::function<void()> job, bool flag);
    bool Pump(bool short_timeout);
};
} }

static volatile sig_atomic_t g_stop = 0;
static uint64_t g_start = 0;
static uint64_t g_boot = 0;

static uint64_t clock_ms() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}
static void nap_ms(int ms) { usleep((useconds_t)ms * 1000); }
static void signal_stop(int) { g_stop = 1; }

class WatchListener {
  public:
    virtual ~WatchListener() {}
    virtual void onPlayStatusUpdated(unsigned state, const pl::PlayStatus &) {
        last_state.store(state);
        status_events.fetch_add(1);
    }
    virtual void onPlayTimeUpdated(int current_ms, int total_ms) {
        last_cur.store(current_ms);
        last_total.store(total_ms);
        time_events.fetch_add(1);
        last_event = clock_ms();
    }
    virtual void onUnmapped4() {}
    virtual void onNextTrack(int) { next_events.fetch_add(1); }
    virtual void onPrevTrack(int) { prev_events.fetch_add(1); }
    virtual void pad7() {}
    virtual void pad8() {}
    virtual void pad9() {}
    virtual void pad10() {}

    std::atomic<unsigned> last_state{0};
    std::atomic<unsigned> status_events{0};
    std::atomic<unsigned> time_events{0};
    std::atomic<unsigned> next_events{0};
    std::atomic<unsigned> prev_events{0};
    std::atomic<int> last_cur{-1};
    std::atomic<int> last_total{-1};
    std::atomic<uint64_t> last_event{0};
};

static WatchListener g_listener;
static std::atomic<bool> g_pump_run{false};
static std::thread g_pump_thread;
static pst::core::Framework *g_fw = nullptr;
static std::shared_ptr<ps::PlayController> g_ctrl;
static std::shared_ptr<psu::NodeTrackSequence<psu::UriInfo>> g_nts;
static std::shared_ptr<pl::TrackSequence> g_seq;
static bool g_pump_started = false;
static bool g_prepared = false;
static bool g_paused = false;
static int g_state = 0;
static int g_volume = 31;
static unsigned g_seek = 0;
static uint64_t g_end_since = 0;

static bool g_volume_ctl_tried = false;
static snd_ctl_t *g_volume_ctl = nullptr;

static void emit_line(const char *line) {
    fputs(line, stdout);
    fputc('\n', stdout);
    fflush(stdout);
}
static void emit_status(bool buffering, bool tail, const char *extra = nullptr) {
    char b[512];
    int n = snprintf(b, sizeof b,
                     "{\"elapsed\":%d,\"paused\":%s,\"volume\":%d,"
                     "\"buffering\":%s,\"tailReady\":%s%s%s}",
                     g_listener.last_cur.load(), g_paused ? "true" : "false", g_volume,
                     buffering ? "true" : "false", tail ? "true" : "false",
                     extra ? "," : "", extra ? extra : "");
    if (n > 0 && (size_t)n < sizeof b) emit_line(b);
}

static int master_volume_open() {
    if (g_volume_ctl) return 0;
    if (g_volume_ctl_tried) return -1;
    g_volume_ctl_tried = true;
    if (snd_ctl_open(&g_volume_ctl, "hw:0", 0) < 0) {
        g_volume_ctl = nullptr;
        return -1;
    }
    return 0;
}
static int master_volume_apply(int level) {
    if (level < 0) level = 0;
    if (level > 120) level = 120;
    if (master_volume_open() < 0) return -1;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_value_t *value;
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&value);
    snd_ctl_elem_info_set_interface(info, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_info_set_name(info, "master volume");
    if (snd_ctl_elem_info(g_volume_ctl, info) < 0) return -1;
    if (snd_ctl_elem_info_get_count(info) != 1 ||
        snd_ctl_elem_info_get_type(info) != SND_CTL_ELEM_TYPE_INTEGER) return -1;
    long lo = snd_ctl_elem_info_get_min(info), hi = snd_ctl_elem_info_get_max(info);
    if (level < lo || level > hi) return -1;
    snd_ctl_elem_value_set_interface(value, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_value_set_name(value, "master volume");
    snd_ctl_elem_value_set_integer(value, 0, level);
    if (snd_ctl_elem_write(g_volume_ctl, value) < 0) return -1;
    if (snd_ctl_elem_read(g_volume_ctl, value) < 0) return -1;
    return snd_ctl_elem_value_get_integer(value, 0) == level ? 0 : -1;
}
static void master_volume_close() {
    if (g_volume_ctl) snd_ctl_close(g_volume_ctl);
    g_volume_ctl = nullptr;
}

static bool cloud_path(const char *p) {
    return strstr(p, "/contents/.astrapod-zx300/cloud/") != nullptr;
}
static bool file_complete(const char *path, unsigned long *received, unsigned long *total) {
    char state[600];
    snprintf(state, sizeof state, "%s.state", path);
    FILE *f = fopen(state, "r");
    if (f) {
        unsigned long a = 0, b = 0;
        int status = -1;
        int n = fscanf(f, "%lu %lu %d", &a, &b, &status);
        fclose(f);
        if (received) *received = a;
        if (total) *total = b;
        if (n == 3) return status == 1 && a == b;
        if (cloud_path(path)) return false;
    } else if (cloud_path(path)) {
        return false;
    }
    struct stat st{};
    if (lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) return false;
    if (received) *received = (unsigned long)st.st_size;
    if (total) *total = (unsigned long)st.st_size;
    return true;
}

static std::string json_escape(const std::string &in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c; break;
        }
    }
    return out;
}
static std::string uri_extension(const std::string &uri) {
    size_t q = uri.find_first_of("?#");
    std::string base = q == std::string::npos ? uri : uri.substr(0, q);
    size_t slash = base.find_last_of('/');
    std::string name = slash == std::string::npos ? base : base.substr(slash + 1);
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? std::string() : name.substr(dot);
}

static void start_pump() {
    if (g_pump_started || !g_fw) return;
    g_pump_run.store(true);
    g_pump_thread = std::thread([]() {
        while (g_pump_run.load()) {
            g_fw->Pump(true);
            nap_ms(20);
        }
    });
    g_pump_started = true;
}
static void stop_pump() {
    if (!g_pump_started) return;
    g_pump_run.store(false);
    if (g_pump_thread.joinable()) g_pump_thread.join();
    g_pump_started = false;
}
static bool init_service() {
    g_fw = &pst::core::Framework::GetReference();
    int frc = g_fw->StartForApplication(std::function<void()>([]() {}), true);
    if (frc != 0) {
        std::fprintf(stderr, "[walkman] StartForApplication rc=%d\n", frc);
        return false;
    }
    start_pump();
    nap_ms(250);
    auto *svc = ps::PlayerService::GetInstance();
    if (!svc) {
        std::fprintf(stderr, "[walkman] PlayerService unavailable\n");
        return false;
    }
    g_ctrl = svc->getPlayController("cloud-walkman");
    if (!g_ctrl) {
        std::fprintf(stderr, "[walkman] PlayController unavailable\n");
        return false;
    }
    int crc = -1;
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (attempt) nap_ms(200);
        crc = g_ctrl->Connect(reinterpret_cast<pl::PlayEventListener *>(&g_listener));
        if (crc == 0) break;
    }
    if (crc != 0) {
        std::fprintf(stderr, "[walkman] Connect failed rc=%d connected=%d\n", crc,
                     (int)g_ctrl->IsConnected());
        return false;
    }
    std::fprintf(stderr, "[walkman] PlayerService connected\n");
    int preclose = g_ctrl->ClosePlayer();
    std::fprintf(stderr, "[walkman] pre-close existing player rc=%d\n", preclose);
    return true;
}

static void cleanup_and_exit(int code) {
    if (g_ctrl) {
        if (g_state != 0) g_ctrl->ChangePlayState(pl::playstate_t::Stop);
        g_ctrl->ClosePlayer();
        g_ctrl->Disconnect();
    }
    g_seq.reset();
    g_nts.reset();
    g_ctrl.reset();
    stop_pump();
    master_volume_close();
    _exit(code);
}
static void fail_and_exit(const char *why) {
    std::fprintf(stderr, "[walkman] failing: %s\n", why ? why : "?");
    emit_line("{\"transportError\":true}");
    emit_line("{\"ended\":true,\"error\":true}");
    cleanup_and_exit(1);
}

static void apply_pause_state() {
    if (!g_prepared || !g_ctrl) return;
    int want = g_paused ? 1 : 2;
    if (g_state == want) return;
    int rc = g_ctrl->ChangePlayState(g_paused ? pl::playstate_t::Pause
                                              : pl::playstate_t::Play);
    if (rc != 0) {
        std::fprintf(stderr, "[walkman] ChangePlayState(%d) rc=%d\n", want, rc);
        return;
    }
    g_state = want;
}
static void apply_seek(unsigned ms) {
    if (!g_prepared || !g_ctrl) return;
    /* Sony's streaming player rejects SeekTime while Executing. Pause the
     * transport first, seek the paused graph, then resume only if we were
     * playing. Cinder measured this path on-device. */
    bool resume = !g_paused;
    if (resume) {
        int rc = g_ctrl->ChangePlayState(pl::playstate_t::Pause);
        if (rc == 0) g_state = 1;
        else std::fprintf(stderr, "[walkman] seek pause rc=%d\n", rc);
    }
    g_ctrl->SeekTime(pl::media_origin_t::Begin, (int)ms);
    if (resume) {
        int rc = g_ctrl->ChangePlayState(pl::playstate_t::Play);
        if (rc == 0) g_state = 2;
        else std::fprintf(stderr, "[walkman] seek resume rc=%d\n", rc);
    }
    g_end_since = 0;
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
        apply_pause_state();
        g_end_since = 0;
        emit_status(false, true);
    } else if (sscanf(line, "seek %u", &v) == 1) {
        g_seek = v;
        apply_seek(v);
    } else if (sscanf(line, "volume %u", &v) == 1) {
        if (v <= 120) {
            g_volume = (int)v;
            master_volume_apply(g_volume);
        }
    }
}

static char g_input[4096];
static size_t g_input_used = 0;
static void read_commands() {
    char buf[512];
    for (;;) {
        ssize_t n = read(0, buf, sizeof buf);
        if (n > 0) {
            for (ssize_t i = 0; i < n; ++i) {
                char c = buf[i];
                if (c == '\n') {
                    g_input[g_input_used] = 0;
                    if (g_input_used) handle_command(g_input);
                    g_input_used = 0;
                } else if (g_input_used + 1 < sizeof g_input) {
                    g_input[g_input_used++] = c;
                }
            }
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
}

static bool prepare_sequence(const char *path, int format) {
    std::string uri(path);
    std::string json = "{\"uri\":\"/\",\"format\":-1,\"children\":[{\"uri\":\"";
    json += json_escape(uri);
    json += "\",\"format\":";
    json += std::to_string(format);
    json += "}]}";
    psu::NodeJsonUtil<psu::UriInfo, psu::UriInfoPolicy> util;
    auto node = util.ConvJsonStringToNode(json);
    if (!node) return false;
    g_nts = std::make_shared<psu::NodeTrackSequence<psu::UriInfo>>(
        std::move(node), 0,
        std::function<void(psu::UpdateReason, int)>([](psu::UpdateReason, int) {}));
    g_seq = std::shared_ptr<pl::TrackSequence>(
        g_nts, reinterpret_cast<pl::TrackSequence *>(g_nts.get()));
    int rc = g_ctrl->SetTrackSequence(g_seq);
    if (rc != 0) {
        std::fprintf(stderr, "[walkman] SetTrackSequence rc=%d\n", rc);
        return false;
    }
    rc = g_ctrl->ChangePlayState(pl::playstate_t::Pause);
    if (rc != 0) {
        std::fprintf(stderr, "[walkman] initial Pause rc=%d\n", rc);
        return false;
    }
    g_state = 1;
    g_prepared = true;
    if (g_seek) apply_seek(g_seek);
    if (!g_paused) {
        rc = g_ctrl->ChangePlayState(pl::playstate_t::Play);
        if (rc != 0) {
            std::fprintf(stderr, "[walkman] initial Play rc=%d\n", rc);
            return false;
        }
        g_state = 2;
    }
    return true;
}

static int format_for(const char *path) {
    std::string p(path);
    int fmt = psu::psk::FileUtil::GetFormatFromFilename(p);
    if (fmt < 0) {
        std::string ext = uri_extension(p);
        if (!ext.empty()) fmt = psu::psk::FileUtil::GetFormatFromFilename("/dummy" + ext);
    }
    return fmt;
}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 4) return 2;
    const char *path = argv[1];
    char *end = nullptr;
    long volume = strtol(argv[2], &end, 10);
    if (!*path || !end || *end || volume < 0 || volume > 120) return 2;
    g_volume = (int)volume;
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (getppid() == 1) return 1;
    std::signal(SIGTERM, signal_stop);
    std::signal(SIGINT, signal_stop);
    std::signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    g_boot = clock_ms();
    int flags = fcntl(0, F_GETFL);
    if (flags >= 0) fcntl(0, F_SETFL, flags | O_NONBLOCK);
    master_volume_apply(g_volume);

    if (!init_service()) fail_and_exit("service connect");

    unsigned long received = 0, total = 0;
    bool ready = false;
    uint64_t last_emit = 0;
    while (!g_stop) {
        read_commands();
        if (g_stop) break;
        if (file_complete(path, &received, &total)) {
            ready = true;
            break;
        }
        uint64_t now = clock_ms();
        if (now - last_emit >= 250) {
            char extra[160];
            snprintf(extra, sizeof extra, "\"received\":%lu,\"total\":%lu",
                     received, total);
            emit_status(true, false, extra);
            last_emit = now;
        }
        nap_ms(20);
    }
    if (!ready) {
        if (g_stop) cleanup_and_exit(0);
        fail_and_exit("download did not complete");
    }

    int fmt = format_for(path);
    if (fmt < 0) {
        std::fprintf(stderr, "[walkman] unsupported audio path=%s\n", path);
        fail_and_exit("unsupported format");
    }
    if (!prepare_sequence(path, fmt)) fail_and_exit("sequence setup");
    emit_status(false, true);
    std::fprintf(stderr, "[walkman] prepared path=%s fmt=%d bytes=%lu paused=%d seek=%u\n",
                 path, fmt, total, (int)g_paused, g_seek);

    uint64_t last_status = 0, last_end_check = 0;
    uint64_t last_time = 0;
    bool ended = false;
    while (!g_stop) {
        read_commands();
        if (g_stop) break;
        uint64_t now = clock_ms();
        if (now - last_status >= 250) {
            emit_status(false, true);
            last_status = now;
        }
        int cur = g_listener.last_cur.load();
        int dur = g_listener.last_total.load();
        if (!g_paused && dur > 0 && cur >= dur - 300) {
            if (!g_end_since) g_end_since = now;
            if (now - g_end_since >= 1200) {
                ended = true;
                break;
            }
        } else {
            g_end_since = 0;
        }
        uint64_t lv = g_listener.last_event.load();
        if (lv != last_time) last_time = lv;
        if (now - last_end_check > 4000) {
            std::fprintf(stderr,
                         "[walkman] state=%u cur=%d total=%d status=%u time=%u\n",
                         g_listener.last_state.load(), cur, dur,
                         g_listener.status_events.load(), g_listener.time_events.load());
            last_end_check = now;
        }
        nap_ms(20);
    }
    if (ended) {
        emit_status(false, true);
        emit_line("{\"ended\":true,\"error\":false}");
    }
    cleanup_and_exit(0);
}
