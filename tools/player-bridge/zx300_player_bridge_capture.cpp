// SPDX-License-Identifier: MIT
// In-process bridge prototype for HgrmMediaPlayerApp.
//
// Loaded with LD_PRELOAD into Sony's Qt Home app. Interposes the PlayerService
// Connect/SetTrackSequence calls so the stock player's already-owned
// SoundService "Music" track can be observed (and later shared) without
// creating a second track.
#include "playerservice_abi.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <unistd.h>

namespace pl = pst::playservice;
namespace ps = pst::services::playerservice;

// The public vtable of pst::playservice::PlayEventListener, mapped by Cinder's
// on-device analysis. Keep this layout synchronized with the ABI header.
namespace pst { namespace playservice {
class PlayEventListener {
  public:
    virtual ~PlayEventListener() {}
    virtual void onPlayStatusUpdated(unsigned, const PlayStatus&) = 0;
    virtual void onPlayTimeUpdated(int, int) = 0;
    virtual void onUnmapped4() = 0;
    virtual void onNextTrack(int) = 0;
    virtual void onPrevTrack(int) = 0;
    virtual void pad7() = 0;
    virtual void pad8() = 0;
    virtual void pad9() = 0;
    virtual void pad10() = 0;
};
} }

static std::atomic<int> g_cur{-1};
static std::atomic<int> g_total{-1};
static std::atomic<unsigned> g_state{0};
static std::atomic<uint64_t> g_last_time_write{0};
static std::atomic<int> g_callback_count{0};
static void *g_stock_ctrl = nullptr;
static pl::PlayEventListener *g_stock_listener = nullptr;
static std::shared_ptr<pl::TrackSequence> g_stock_sequence;
static std::mutex g_lock;

static uint64_t now_ms() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void log_line(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    FILE *f = fopen("/data/player-bridge-guard/bridge.log", "ae");
    if (!f) return;
    fputs(line, f);
    fputc('\n', f);
    fclose(f);
}

class BridgeListener : public pl::PlayEventListener {
  public:
    void onPlayStatusUpdated(unsigned state, const pl::PlayStatus &status) override {
        g_state.store(state);
        g_callback_count.fetch_add(1);
        if (g_stock_listener) g_stock_listener->onPlayStatusUpdated(state, status);
    }
    void onPlayTimeUpdated(int current_ms, int total_ms) override {
        g_cur.store(current_ms);
        g_total.store(total_ms);
        uint64_t t = now_ms();
        uint64_t last = g_last_time_write.load();
        if (t - last > 1000 && g_last_time_write.compare_exchange_strong(last, t))
            log_line("time cur=%d total=%d state=%u callbacks=%d",
                     current_ms, total_ms, g_state.load(), g_callback_count.load());
        if (g_stock_listener) g_stock_listener->onPlayTimeUpdated(current_ms, total_ms);
    }
    void onUnmapped4() override { if (g_stock_listener) g_stock_listener->onUnmapped4(); }
    void onNextTrack(int v) override { if (g_stock_listener) g_stock_listener->onNextTrack(v); }
    void onPrevTrack(int v) override { if (g_stock_listener) g_stock_listener->onPrevTrack(v); }
    void pad7() override { if (g_stock_listener) g_stock_listener->pad7(); }
    void pad8() override { if (g_stock_listener) g_stock_listener->pad8(); }
    void pad9() override { if (g_stock_listener) g_stock_listener->pad9(); }
    void pad10() override { if (g_stock_listener) g_stock_listener->pad10(); }
};
static BridgeListener g_bridge;

using ConnectFn = int (*)(void *, pl::PlayEventListener *);
using SetSeqFn = int (*)(void *, const std::shared_ptr<pl::TrackSequence> &);
static ConnectFn g_real_connect = nullptr;
static SetSeqFn g_real_setseq = nullptr;

extern "C" int bridge_connect(void *, pl::PlayEventListener *)
    __asm__("_ZN3pst8services13playerservice14PlayController7ConnectEPNS_11playservice17PlayEventListenerE");
extern "C" int bridge_connect(void *self, pl::PlayEventListener *listener) {
    if (!g_real_connect) {
        g_real_connect = reinterpret_cast<ConnectFn>(
            dlsym(RTLD_NEXT, "_ZN3pst8services13playerservice14PlayController7ConnectEPNS_11playservice17PlayEventListenerE"));
    }
    if (!g_real_connect) {
        log_line("missing original Connect");
        return -1;
    }
    {
        std::lock_guard<std::mutex> lk(g_lock);
        g_stock_ctrl = self;
        if (listener != &g_bridge) g_stock_listener = listener;
        log_line("Connect ctrl=%p listener=%p", self, (void *)listener);
    }
    return g_real_connect(self, &g_bridge);
}

extern "C" int bridge_setseq(void *, const std::shared_ptr<pl::TrackSequence> &)
    __asm__("_ZN3pst8services13playerservice14PlayController16SetTrackSequenceERKNSt3__110shared_ptrINS_11playservice13TrackSequenceEEE");
extern "C" int bridge_setseq(void *self, const std::shared_ptr<pl::TrackSequence> &seq) {
    if (!g_real_setseq) {
        g_real_setseq = reinterpret_cast<SetSeqFn>(
            dlsym(RTLD_NEXT, "_ZN3pst8services13playerservice14PlayController16SetTrackSequenceERKNSt3__110shared_ptrINS_11playservice13TrackSequenceEEE"));
    }
    if (!g_real_setseq) {
        log_line("missing original SetTrackSequence");
        return -1;
    }
    {
        std::lock_guard<std::mutex> lk(g_lock);
        g_stock_sequence = seq;
        log_line("SetTrackSequence ctrl=%p seq=%p use=%ld", self, (void *)seq.get(),
                 (long)seq.use_count());
    }
    return g_real_setseq(self, seq);
}

__attribute__((constructor)) static void bridge_load(void) {
    log_line("bridge loaded pid=%d uid=%d", (int)getpid(), (int)getuid());
}
