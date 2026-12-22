// Diagnostic: can we observe stock playback by interposing the controller
// callback methods instead of replacing the app's PlayEventListener?
#include "playerservice_abi.hpp"
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <memory>
#include <unistd.h>

namespace pl = pst::playservice;
namespace ps = pst::services::playerservice;

static void *g_ctrl = nullptr;
static std::shared_ptr<pl::TrackSequence> g_seq;
static std::atomic<int> g_cur{-1}, g_total{-1};
static std::atomic<unsigned> g_state{0};
static std::atomic<long> g_events{0};

static void logline(const char *fmt, ...) {
    char b[500];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    FILE *f = fopen("/data/player-bridge-guard/hooktest.log", "ae");
    if (!f) return;
    fputs(b, f); fputc('\n', f); fclose(f);
}

using SetSeqFn = int (*)(void *, const std::shared_ptr<pl::TrackSequence> &);
using TimeFn = void (*)(void *, int, int);
using StatusFn = void (*)(void *, unsigned, const pl::PlayStatus &);
static SetSeqFn real_setseq;
static TimeFn real_time;
static StatusFn real_status;

extern "C" int test_setseq(void *, const std::shared_ptr<pl::TrackSequence> &)
    __asm__("_ZN3pst8services13playerservice14PlayController16SetTrackSequenceERKNSt3__110shared_ptrINS_11playservice13TrackSequenceEEE");
extern "C" int test_setseq(void *self, const std::shared_ptr<pl::TrackSequence> &seq) {
    if (!real_setseq)
        real_setseq = (SetSeqFn)dlsym(RTLD_NEXT, "_ZN3pst8services13playerservice14PlayController16SetTrackSequenceERKNSt3__110shared_ptrINS_11playservice13TrackSequenceEEE");
    g_ctrl = self; g_seq = seq;
    logline("setseq pid=%d ctrl=%p", (int)getpid(), self);
    return real_setseq ? real_setseq(self, seq) : -1;
}

extern "C" void test_time(void *, int, int)
    __asm__("_ZN3pst8services13playerservice14PlayController17OnPlayTimeUpdatedEii");
extern "C" void test_time(void *self, int cur, int total) {
    if (!real_time)
        real_time = (TimeFn)dlsym(RTLD_NEXT, "_ZN3pst8services13playerservice14PlayController17OnPlayTimeUpdatedEii");
    g_cur.store(cur); g_total.store(total);
    long n = g_events.fetch_add(1);
    if (n < 5 || cur == 0 || cur == total)
        logline("time pid=%d self=%p cur=%d total=%d n=%ld", (int)getpid(), self, cur, total, n);
    if (real_time) real_time(self, cur, total);
}

extern "C" void test_status(void *, unsigned, const pl::PlayStatus &)
    __asm__("_ZN3pst8services13playerservice14PlayController19OnPlayStatusUpdatedEjRKNS_11playservice10PlayStatusE");
extern "C" void test_status(void *self, unsigned state, const pl::PlayStatus &status) {
    if (!real_status)
        real_status = (StatusFn)dlsym(RTLD_NEXT, "_ZN3pst8services13playerservice14PlayController19OnPlayStatusUpdatedEjRKNS_11playservice10PlayStatusE");
    g_state.store(state);
    logline("status pid=%d self=%p state=%u target=%p", (int)getpid(), self, state, g_ctrl);
    if (real_status) real_status(self, state, status);
}

__attribute__((constructor)) static void load(void) {
    logline("loaded pid=%d uid=%d", (int)getpid(), (int)getuid());
}
