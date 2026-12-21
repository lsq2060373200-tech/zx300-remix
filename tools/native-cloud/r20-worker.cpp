/*
 * Local-DSEE worker for the R25.7 cloud-player transport.
 *
 * The worker speaks the r20-worker ABI used by cloud_ai.h:
 *   op=1: 232-byte config request, 40-byte reply
 *   op=2: 4328-byte 512-frame stereo float block, 16424-byte 4x reply
 *
 * It drives the device's own libSoundServiceFw DseeHxCustom effect
 * ("dseehxcustom", the device's DSEE AI type in the Walkman UI).  No
 * DMP-Z1 core, worker, model, or configuration is used.  The local
 * effect has a fixed 276-high-rate-frame latency; the first reply is
 * padded with that many silent frames and reports delay=276*8, so the
 * R25.7 C transport removes exactly the same 276 frames.
 */
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <memory>
#include <string>
#include <functional>
#include <thread>
#include <map>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/stat.h>

/* Local Sony framework/DMP service.  The standalone worker needs the
 * framework to make the filters' DmpConfig Get/Set calls work; Wampy's
 * pstserver starts the same framework in the device's local context. */
namespace pst { namespace core {
using myfunc = std::function<void()>;
class Framework {
public:
    static Framework *GetReference();
    void StartForApplication(myfunc, bool);
    void Stop();
    void Pump(bool);
    void UpdateCurrentContextHangTimeout(unsigned long long);
};
} }
namespace pst { namespace dmpconfig {
class DmpConfigData;
class Key {
public:
    unsigned value = 0, v2 = 0, v3 = 0;
};
class DmpConfig {
public:
    DmpConfigData *configData;
    std::map<int, int> m1{};
    std::map<int, int> m2{};
    int v1;
    DmpConfig();
    ~DmpConfig();
    void Get(const Key &, int &);
    void Set(const Key &, int const &, bool);
};
} }

/* ---------- Sony SoundServiceFw ABI (local Walkman One library) ---------- */
namespace pst { namespace services { namespace sound {
class TrackParam {
public:
    unsigned char data[100];
};

class DataPacket {
public:
    DataPacket(unsigned int max_payload);
    ~DataPacket();
    int AllocateMemory();
    int SetPacketAudio(const TrackParam &info, void *payload, unsigned int size);
    const TrackParam *GetAudioInfo() const;
    void *GetAudioPayload() const;
    unsigned int GetWrittenPayloadSize() const;

private:
    void *vptr;
    int refcount;
    void *header;
    void *payload;
    unsigned int max_payload;
};
static_assert(sizeof(TrackParam) == 100, "TrackParam ABI");
static_assert(sizeof(DataPacket) == 20, "DataPacket ABI");

namespace mobile {
class DseeHxCustom {
public:
    ~DseeHxCustom();
    int Init();
    int Config(TrackParam &in, TrackParam &out);
    int ConfigureEffect();
    int UpdateProcCond(bool a, bool b);
    int ProcessAudioPacket(DataPacket *packet);
    int GetOutputFs(int fs);
    int CheckAudioInfo(const TrackParam &info);
    int SetParam(const std::string &param);
};
class DynamicNormalizer {
public:
    char data[0x10];
    bool is_proc;
    char data2[0x39];
    ~DynamicNormalizer();
    int Init();
    int Config(TrackParam &in);
    int CheckAudioInfo(const TrackParam &info);
    int SetParam(const std::string &param);
    int UpdateProcCond(bool a, bool b);
    int ConfigureEffect();
    int ProcessAudioPacket(DataPacket *packet);
};
class Eq10band {
public:
    char data[0x10];
    bool is_proc;
    char data2[0x39];
    ~Eq10band();
    int Init();
    int Config(TrackParam &in);
    int CheckAudioInfo(const TrackParam &info);
    int SetParam(const std::string &param);
    int UpdateProcCond(bool a, bool b);
    int ConfigureEffect(bool a);
    int ProcessAudioPacket(DataPacket *packet);
};
class Vpt {
public:
    ~Vpt();
    int Init();
    int Config(TrackParam &in);
    int CheckAudioInfo(const TrackParam &info);
    int SetParam(const std::string &param);
    int UpdateProcCond(bool a, bool b);
    int ConfigureEffect();
    int ProcessAudioPacket(DataPacket *packet);
};
class DcPhaseLinearizer {
public:
    ~DcPhaseLinearizer();
    int Init();
    int Config(TrackParam &in);
    int CheckAudioInfo(const TrackParam &info);
    int SetParam(const std::string &param);
    int UpdateProcCond(bool a, bool b);
    int ConfigureEffect();
    int ProcessAudioPacket(DataPacket *packet);
};
class Vinylizer {
public:
    ~Vinylizer();
    int Init();
    int Config(TrackParam &in);
    int CheckAudioInfo(const TrackParam &info);
    int SetParam(const std::string &param);
    int ConfigureEffect();
    int ProcessAudioPacket(DataPacket *packet);
};
std::unique_ptr<DseeHxCustom> CreateDseeHxCustom(const std::string &name);
std::unique_ptr<DynamicNormalizer> CreateDynamicNormalizer(const std::string &name);
std::unique_ptr<Eq10band> CreateEq10band(const std::string &name);
std::unique_ptr<Vpt> CreateVpt(const std::string &name);
std::unique_ptr<DcPhaseLinearizer> CreateDcPhaseLinearizer(const std::string &name);
std::unique_ptr<Vinylizer> CreateVinylizer(const std::string &name);
} } } }
using namespace pst::services::sound;
using namespace pst::services::sound::mobile;


/* ---------- R25.7 worker protocol ---------- */
#define CA_MAGIC 0x52323031u
#define CA_N 512u
/* All four R25.7 input cases (44.1/48 kHz, 16/32-bit) measure 276
 * high-rate frames of latency on this DseeHxCustom build. */
#define CA_DELAY_FRAMES 276u
#define CA_VPT_DELAY_FRAMES (3u * 2048u)
#define CA_FX_DN "/contents/zx300-dsee-cloud/r257/dn"
#define CA_FX_EQ "/contents/zx300-dsee-cloud/r257/eq"
#define CA_FX_VPT "/contents/zx300-dsee-cloud/r257/vpt"
#define CA_FX_DC "/contents/zx300-dsee-cloud/r257/dc"
#define CA_FX_VINYL "/contents/zx300-dsee-cloud/r257/vinyl"
#define CA_FX_VPTMODE "/contents/zx300-dsee-cloud/r257/vpt_mode"
#define CA_FX_DCTYPE "/contents/zx300-dsee-cloud/r257/dc_type"
#define CA_FX_VINYLTYPE "/contents/zx300-dsee-cloud/r257/vinyl_type"
#define CA_FX_DSEEMODE "/contents/zx300-dsee-cloud/r257/dsee_mode"
#define CA_FX_EQBANDS "/contents/zx300-dsee-cloud/r257/eq_bands"
#define CA_DSEE_ENABLED "/contents/zx300-dsee-cloud/r257/enabled"
#define CA_DMP_SAVED "/contents/zx300-dsee-cloud/r257/dmp_session_saved"

struct ca_request {
    uint32_t magic, seq, op;
    unsigned char track[100], output[100], format[20];
    float pcm[1024];
};
struct ca_response {
    uint32_t magic, seq, op;
    int32_t result;
    uint32_t delay;
    unsigned char format[20];
    float pcm[4096];
};
static_assert(sizeof(struct ca_request) == 4328, "request ABI");
static_assert(sizeof(struct ca_response) == 16424, "response ABI");

static void w32(void *base, unsigned off, uint32_t v) { memcpy((char *)base + off, &v, 4); }
static unsigned char r8(const void *base, unsigned off) { return ((const unsigned char *)base)[off]; }
static void set_byte(void *base, unsigned off, unsigned char v) { ((unsigned char *)base)[off] = v; }
static void set_u16(void *base, unsigned off, uint16_t v) { memcpy((char *)base + off, &v, 2); }

/* Keep the worker's stderr quiet in production: the local library logs
 * hundreds of harmless DmpConfig failures when no Sony configuration
 * service is present.  Touch /tmp/dsee-worker-debug to keep diagnostics. */
static void dmp_healthcheck(void) {}
static void start_local_dmp(void) {
    auto *fw = pst::core::Framework::GetReference();
    if (!fw) return;
    fw->StartForApplication(dmp_healthcheck, true);
    std::thread([fw]() {
        for (;;) { fw->Pump(true); usleep(1000); }
    }).detach();
    usleep(250000);
}

static int read_type_value(const char *path, int def) {
    FILE *f = fopen(path, "r");
    if (!f) return def;
    int v = def;
    if (fscanf(f, "%d", &v) != 1) v = def;
    fclose(f);
    return v;
}
static void read_eq_gains(int *gains) {
    for (int i = 0; i < 10; i++) gains[i] = 0;
    FILE *f = fopen(CA_FX_EQBANDS, "r");
    if (!f) return;
    for (int i = 0; i < 10; i++) {
        int v = 0;
        if (fscanf(f, "%d", &v) != 1) break;
        if (v < -10) v = -10;
        if (v > 10) v = 10;
        gains[i] = v;
    }
    fclose(f);
}
static pst::dmpconfig::DmpConfig *local_dmp(void) {
    static pst::dmpconfig::DmpConfig *d = nullptr;
    if (!d) d = new pst::dmpconfig::DmpConfig();
    return d;
}
static void set_dmp_key(unsigned key, int value) {
    pst::dmpconfig::Key k;
    k.value = key;
    local_dmp()->Set(k, value, false);
}
static int get_dmp_key(unsigned key) {
    pst::dmpconfig::Key k;
    k.value = key;
    int value = -1;
    local_dmp()->Get(k, value);
    return value;
}
static const unsigned dmp_save_keys[] = {
    60, 11, 12, 13, 251, 14, 15, 16, 17, 8, 37,
    39, 40, 41, 42, 43, 44, 45, 46, 47, 48,
    49, 56, 57, 58, 252, 253
};
static void save_dmp_state(void) {
    if (access(CA_DMP_SAVED, F_OK) == 0) return;
    FILE *f = fopen(CA_DMP_SAVED, "w");
    if (!f) return;
    for (unsigned k : dmp_save_keys) fprintf(f, "%u %d\n", k, get_dmp_key(k));
    fclose(f);
}
static void restore_dmp_state(void) {
    FILE *f = fopen(CA_DMP_SAVED, "r");
    if (!f) return;
    unsigned k; int v;
    while (fscanf(f, "%u %d", &k, &v) == 2) set_dmp_key(k, v);
    fclose(f);
    unlink(CA_DMP_SAVED);
}

static void quiet_stdio(void) {
    if (access("/tmp/dsee-worker-debug", F_OK) == 0) return;
    int fd = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    (void)dup2(fd, STDOUT_FILENO);
    (void)dup2(fd, STDERR_FILENO);
    if (fd > 2) close(fd);
}

struct Worker {
    std::unique_ptr<DseeHxCustom> fx;
    std::unique_ptr<DataPacket> packet;
    std::unique_ptr<DynamicNormalizer> dn;
    std::unique_ptr<Eq10band> eq;
    std::unique_ptr<Vpt> vpt;
    std::unique_ptr<DcPhaseLinearizer> dc;
    std::unique_ptr<Vinylizer> vinyl;
    std::unique_ptr<DataPacket> fx_packet;
    TrackParam fx_track{};
    bool dn_on = false;
    bool eq_on = false;
    bool vpt_on = false;
    bool dc_on = false;
    bool vinyl_on = false;
    TrackParam track{};
    unsigned char format[20]{};
    bool configured = false;
    float outq[8192 * 2]{};
    unsigned qlen = 0;
    float preq[8192 * 2]{};
    unsigned preq_len = 0;
    unsigned zero_frames = CA_DELAY_FRAMES;
    unsigned total_delay = CA_DELAY_FRAMES;
    unsigned long got_blocks = 0;

    ~Worker() { /* process exit owns the effect; explicit teardown can race with DSX */ }

    int configure(const struct ca_request &q) {
        if (q.magic != CA_MAGIC) return -1;
        fx.reset();
        packet.reset();
        dn.reset();
        eq.reset();
        vpt.reset();
        dc.reset();
        vinyl.reset();
        fx_packet.reset();
        dn_on = false;
        eq_on = false;
        vpt_on = false;
        dc_on = false;
        vinyl_on = false;
        configured = false;
        qlen = 0;
        preq_len = 0;
        zero_frames = CA_DELAY_FRAMES;
        total_delay = CA_DELAY_FRAMES;
        got_blocks = 0;
        memcpy(&track, q.track, sizeof(track));
        memcpy(format, q.format, 20);
        int vpt_mode = read_type_value(CA_FX_VPTMODE, 3);
        int dc_type = read_type_value(CA_FX_DCTYPE, 2);
        int vinyl_type = read_type_value(CA_FX_VINYLTYPE, 2);
        int dsee_mode = read_type_value(CA_FX_DSEEMODE, 1);
        if (vpt_mode < 1) vpt_mode = 1;
        if (vpt_mode > 4) vpt_mode = 4;
        if (dc_type < 1) dc_type = 1;
        if (dc_type > 6) dc_type = 6;
        if (vinyl_type < 1) vinyl_type = 1;
        if (vinyl_type > 4) vinyl_type = 4;
        if (dsee_mode < 1) dsee_mode = 1;
        if (dsee_mode > 5) dsee_mode = 5;
        set_dmp_key(13, dsee_mode);

        std::string name("dseehxcustom");
        fx = CreateDseeHxCustom(name);
        if (!fx) return -1;
        int rc = fx->Init();
        if (rc != 0) return -1;

        /* The standalone worker has no Sony configuration service.  Set the
         * fields the filter chain would normally supply: valid DCFG output
         * device, DSEE enabled, and is_proc.  The UI's "DSEE AI" type is
         * this dseehxcustom filter with mode 0. */
        w32((char *)fx.get(), 0xfc, 1);
        (void)fx->SetParam("dseehxcustom=on");
        set_byte(fx.get(), 0x129, 1);
        set_byte(fx.get(), 0x10, 1);

        if (!fx->CheckAudioInfo(track)) return -1;
        TrackParam out = track;
        rc = fx->Config(track, out);
        if (rc != 0) return -1;
        (void)fx->UpdateProcCond(false, true);
        rc = fx->ConfigureEffect();
        if (rc != 0) return -1;
        set_byte(fx.get(), 0x10, 1);
        set_byte(fx.get(), 0x129, 1);

        unsigned fs = 0;
        memcpy(&fs, track.data, 4);
        if (fx->GetOutputFs((int)fs) != (int)(fs * 4u)) return -1;

        /* Optional native downstream filters.  The standalone worker has
         * no Sony configuration service, so the DSEE output TrackParam is
         * promoted to the 4x rate and the filters' process gates are forced
         * after their normal Init/Config/UpdateProcCond sequence. */
        fx_track = out;
        w32(fx_track.data, 0, fs * 4u);
        w32(fx_track.data, 64, fs * 4u);
        dn_on = access(CA_FX_DN, F_OK) == 0;
        eq_on = access(CA_FX_EQ, F_OK) == 0;
        if (dn_on) {
            dn = CreateDynamicNormalizer("dynamicnormalizer");
            if (!dn || dn->Init() != 0) {
                dn_on = false;
            } else {
                (void)dn->SetParam("dynamicnormalizer=on");
                set_byte(dn.get(), 0x10, 1);
                if (!dn->CheckAudioInfo(fx_track) || dn->Config(fx_track) != 0) {
                    dn_on = false;
                } else {
                    (void)dn->UpdateProcCond(false, true);
                    (void)dn->ConfigureEffect();
                    set_byte(dn.get(), 0x10, 1);
                    set_byte(dn.get(), 0x12a, 1);
                }
            }
        }
        if (eq_on) {
            eq = CreateEq10band("eq10band");
            if (!eq || eq->Init() != 0) {
                eq_on = false;
            } else {
                (void)eq->SetParam("eq10band=on");
                set_byte(eq.get(), 0x10, 1);
                /* Match the native/probe order: give Check/Config a valid
                 * output-device table before loading the effect.  With the
                 * default 0xfc=6 the filter falls back to unity. */
                w32(eq.get(), 0xfc, 1);
                if (!eq->CheckAudioInfo(fx_track) || eq->Config(fx_track) != 0) {
                    eq_on = false;
                } else {
                    (void)eq->UpdateProcCond(false, true);
                    int eq_gains[10];
                    read_eq_gains(eq_gains);
                    for (int i = 0; i < 10; i++) memcpy((char *)eq.get() + 0x158 + i * 4, &eq_gains[i], 4);
                    /* Eq10band needs a valid output/volume table for its gains
                     * to take effect.  This table has a fixed ~1/6 output gain; the worker applies no extra gain. */
                    w32(eq.get(), 0xfc, 1);
                    w32(eq.get(), 0x100, 100);
                    w32(eq.get(), 0x108, 1);
                    w32(eq.get(), 0x10c, 0);
                    set_byte(eq.get(), 0x30, 0);
                    w32(eq.get(), 0x110, 0);
                    (void)eq->ConfigureEffect(true);
                    set_byte(eq.get(), 0x10, 1);
                    set_byte(eq.get(), 0x180, 1);
                }
            }
        }
        vpt_on = access(CA_FX_VPT, F_OK) == 0;
        if (vpt_on) {
            vpt = CreateVpt("vpt");
            if (!vpt || vpt->Init() != 0) {
                vpt_on = false;
            } else {
                (void)vpt->SetParam("vpt=on");
                (void)vpt->SetParam("vpt,mode=" + std::to_string(vpt_mode));
                set_byte(vpt.get(), 0x10, 1);
                w32(vpt.get(), 0x34, 1);
                set_u16(vpt.get(), 0x12c, (uint16_t)vpt_mode);
                if (!vpt->CheckAudioInfo(fx_track) || vpt->Config(fx_track) != 0) {
                    vpt_on = false;
                } else {
                    set_u16(vpt.get(), 0x12c, (uint16_t)vpt_mode);
                    (void)vpt->UpdateProcCond(false, true);
                    set_u16(vpt.get(), 0x12c, (uint16_t)vpt_mode);
                    (void)vpt->ConfigureEffect();
                    set_byte(vpt.get(), 0x10, 1);
                    set_byte(vpt.get(), 0x7fd28, 1);
                }
            }
        }
        dc_on = access(CA_FX_DC, F_OK) == 0;
        if (dc_on) {
            dc = CreateDcPhaseLinearizer("dcphaselinear");
            if (!dc || dc->Init() != 0) {
                dc_on = false;
            } else {
                (void)dc->SetParam("dcphaselinear=on");
                (void)dc->SetParam("dcphaselinear,filtertype=" + std::to_string(dc_type));
                set_byte(dc.get(), 0x10, 1);
                w32(dc.get(), 0x34, 1);
                if (!dc->CheckAudioInfo(fx_track) || dc->Config(fx_track) != 0) {
                    dc_on = false;
                } else {
                    (void)dc->UpdateProcCond(false, true);
                    (void)dc->ConfigureEffect();
                    set_byte(dc.get(), 0x10, 1);
                    set_byte(dc.get(), 0x134, 1);
                }
            }
        }
        vinyl_on = access(CA_FX_VINYL, F_OK) == 0;
        if (vinyl_on) {
            vinyl = CreateVinylizer("vinylizer");
            if (!vinyl || vinyl->Init() != 0) {
                vinyl_on = false;
            } else {
                (void)vinyl->SetParam("vinylizer=on");
                (void)vinyl->SetParam("vinylizer,type=" + std::to_string(vinyl_type));
                set_byte(vinyl.get(), 0x10, 1);
                w32(vinyl.get(), 0x34, 1);
                if (vinyl->Config(fx_track) != 0) {
                    vinyl_on = false;
                } else {
                    (void)vinyl->ConfigureEffect();
                    set_byte(vinyl.get(), 0x10, 1);
                    set_byte(vinyl.get(), 0x129, 1);
                }
            }
        }
        /* The Sony/Wampy sound chain and this worker share the same DMP
         * on/off keys.  Leaving VPT/DSEECUST/DC/Vinyl/EQ10 (or the other
         * native effects) on after the cloud switches are off makes Direct
         * Source=off apply them to NetEase Cloud audio: louder sound and
         * extra effects even with every cloud switch off.  Synchronize the
         * DMP keys to the cloud flags.  Native DSEE HX/AI, EQ6 and Tone are
         * never used by this worker. */
        {
            int cloud_dsee = access(CA_DSEE_ENABLED, F_OK) == 0;
            set_dmp_key(11, 0);                 /* DSEE legacy */
            set_dmp_key(251, 0);                /* DSEE AI */
            set_dmp_key(12, cloud_dsee ? 1 : 0);/* DSEECUST (cloud DSEE) */
            set_dmp_key(14, vpt_on ? 1 : 0);    /* VPT */
            set_dmp_key(16, dn_on ? 1 : 0);     /* Dynamic Normalizer */
            set_dmp_key(17, 0);                 /* EQ6 */
            set_dmp_key(8, 0);                  /* ClearPhase */
            set_dmp_key(37, eq_on ? 1 : 0);     /* EQ10 */
            set_dmp_key(49, 0);                 /* Tone */
            set_dmp_key(57, dc_on ? 1 : 0);     /* DC Phase Linearizer */
            set_dmp_key(252, vinyl_on ? 1 : 0); /* Vinylizer */
        }
        if (dn_on || eq_on || vpt_on || dc_on || vinyl_on) {
            fx_packet.reset(new DataPacket(0x20000));
            if (!fx_packet || fx_packet->AllocateMemory() != 0) {
                fx_packet.reset();
                dn_on = eq_on = vpt_on = dc_on = vinyl_on = false;
            }
        }

        if (vpt_on) {
            /* The VPT filter consumes 2048-frame blocks and returns three
             * blocks of zero output before the delayed audio.  Seed the
             * DSEE latency as 276 high-rate frames at the front of the
             * pipeline so every VPT block is exactly 2048 frames. */
            preq_len = CA_DELAY_FRAMES;
            memset(preq, 0, (size_t)preq_len * 2u * sizeof(float));
            zero_frames = 0;
            total_delay = CA_DELAY_FRAMES + CA_VPT_DELAY_FRAMES;
        } else {
            preq_len = 0;
            zero_frames = CA_DELAY_FRAMES;
            total_delay = CA_DELAY_FRAMES;
        }

        packet.reset(new DataPacket(0x20000));
        if (!packet || packet->AllocateMemory() != 0) return -1;
        configured = true;
        return 0;
    }

    int process_one(const struct ca_request &q, float *out, unsigned *out_frames) {
        if (!configured || !packet || !fx || q.magic != CA_MAGIC) return -1;
        if (packet->SetPacketAudio(track, (void *)q.pcm, sizeof(q.pcm)) != 0) return -1;

        unsigned before = packet->GetWrittenPayloadSize();
        (void)fx->ProcessAudioPacket(packet.get());
        unsigned written = packet->GetWrittenPayloadSize();
        if (written == before) {
            /* First packet after Config may re-run Config/UpdateProcCond
             * and take the filter out of the processing state. */
            set_byte(fx.get(), 0x10, 1);
            set_byte(fx.get(), 0x129, 1);
            (void)fx->ProcessAudioPacket(packet.get());
            written = packet->GetWrittenPayloadSize();
        }
        if (written <= before || (written % 8u) != 0) return -1;
        unsigned frames = written / 8u;
        if (frames == 0 || frames > 2048u) return -1;
        const float *src = (const float *)packet->GetAudioPayload();
        if (!src) return -1;
        if (vpt_on) {
            if (preq_len + frames > 8192u) return -1;
            memcpy(preq + preq_len * 2u, src, (size_t)frames * 2u * sizeof(float));
            preq_len += frames;
            while (preq_len >= 2048u) {
                const float *block = preq;
                if (fx_packet) {
                    if (fx_packet->SetPacketAudio(fx_track, (void *)block, 2048u * 8u) != 0) return -1;
                    if (dn_on && dn && dn->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
                    if (eq_on && eq && eq->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
                    if (vpt && vpt->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
                    unsigned fxbytes = fx_packet->GetWrittenPayloadSize();
                    if (fxbytes == 0) {
                        /* VPT's three-block latency: emit a silent block.
                         * Downstream filters are not fed the empty packet. */
                        if (qlen + 2048u > 8192u) return -1;
                        memset(outq + qlen * 2u, 0, 2048u * 2u * sizeof(float));
                        qlen += 2048u;
                    } else {
                        if (dc_on && dc && dc->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
                        if (vinyl_on && vinyl && vinyl->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
                        fxbytes = fx_packet->GetWrittenPayloadSize();
                        if (fxbytes == 0) {
                            if (qlen + 2048u > 8192u) return -1;
                            memset(outq + qlen * 2u, 0, 2048u * 2u * sizeof(float));
                            qlen += 2048u;
                        } else {
                            if ((fxbytes % 8u) != 0) return -1;
                            unsigned fxframes = fxbytes / 8u;
                            if (fxframes == 0 || qlen + fxframes > 8192u) return -1;
                            const float *fxsrc = (const float *)fx_packet->GetAudioPayload();
                            if (!fxsrc) return -1;
                            memcpy(outq + qlen * 2u, fxsrc, (size_t)fxframes * 2u * sizeof(float));
                            qlen += fxframes;
                        }
                    }
                } else {
                    if (qlen + 2048u > 8192u) return -1;
                    memcpy(outq + qlen * 2u, block, 2048u * 2u * sizeof(float));
                    qlen += 2048u;
                }
                preq_len -= 2048u;
                if (preq_len) memmove(preq, preq + 2048u * 2u, (size_t)preq_len * 2u * sizeof(float));
            }
            *out_frames = 0;
            (void)out;
            got_blocks++;
            return 0;
        }
        if (fx_packet && (dn_on || eq_on || vpt_on || dc_on || vinyl_on)) {
            if (fx_packet->SetPacketAudio(fx_track, (void *)src, frames * 8u) != 0) return -1;
            if (dn_on && dn && dn->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
            if (eq_on && eq && eq->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
            if (vpt_on && vpt && vpt->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
            if (dc_on && dc && dc->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
            if (vinyl_on && vinyl && vinyl->ProcessAudioPacket(fx_packet.get()) != 0) return -1;
            unsigned fxbytes = fx_packet->GetWrittenPayloadSize();
            if (!fxbytes || (fxbytes % 8u) != 0) return -1;
            unsigned fxframes = fxbytes / 8u;
            if (fxframes == 0 || qlen + fxframes > 8192u) return -1;
            const float *fxsrc = (const float *)fx_packet->GetAudioPayload();
            if (!fxsrc) return -1;
            memcpy(outq + qlen * 2u, fxsrc, (size_t)fxframes * 2u * sizeof(float));
            qlen += fxframes;
            *out_frames = fxframes;
        } else {
            if (qlen + frames > 8192u) return -1;
            memcpy(outq + qlen * 2u, src, (size_t)frames * 2u * sizeof(float));
            qlen += frames;
            *out_frames = frames;
        }
        (void)out;
        got_blocks++;
        return 0;
    }

    /* Produce exactly 2048 high-rate stereo frames for one op=2 reply.
     * The stream begins with 276 declared-delay frames, then the local
     * effect's aligned output.  Any surplus is carried to the next reply. */
    int emit_block(float *out) {
        unsigned filled = 0;
        if (zero_frames) {
            unsigned z = zero_frames > 2048u ? 2048u : zero_frames;
            memset(out, 0, (size_t)z * 2u * sizeof(float));
            zero_frames -= z;
            filled = z;
        }
        unsigned need = 2048u - filled;
        if (need > qlen) return -1;
        if (need) {
            memcpy(out + filled * 2u, outq, (size_t)need * 2u * sizeof(float));
            qlen -= need;
            if (qlen) memmove(outq, outq + need * 2u, (size_t)qlen * 2u * sizeof(float));
        }
        return 0;
    }
};

static int send_reply(int fd, struct ca_response *r, unsigned op) {
    size_t n = op == 1 ? 40u : sizeof(*r);
    ssize_t sent = send(fd, r, n, MSG_NOSIGNAL);
    return sent == (ssize_t)n ? 0 : -1;
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    (void)signal(SIGPIPE, SIG_IGN);
    quiet_stdio();
    start_local_dmp();
    if (argc > 1 && strcmp(argv[1], "--restore-dmp") == 0) {
        restore_dmp_state();
        _exit(0);
    }
    /* Snapshot Wampy/native settings once per cloud session, then bypass the
     * Sony Direct Source chain for the cloud player.  The C atexit helper
     * restores the snapshot with --restore-dmp. */
    save_dmp_state();
    set_dmp_key(60, 0);

    Worker w;
    struct ca_request q;
    struct ca_response r;

    for (;;) {
        memset(&q, 0, sizeof(q));
        ssize_t n = recv(3, &q, sizeof(q), 0);
        if (n <= 0) return 0;
        if (n != (ssize_t)(q.op == 1 ? 232u : sizeof(q))) return 1;
        if (q.magic != CA_MAGIC) return 2;

        memset(&r, 0, sizeof(r));
        r.magic = q.magic;
        r.seq = q.seq;
        r.op = q.op;
        r.result = 0;

        if (q.op == 1) {
            if (n != 232) return 2;
            if (w.configure(q) != 0) {
                r.result = 1;
                (void)send_reply(3, &r, 1);
                return 3;
            }
            memcpy(r.format, w.format, 20);
            r.delay = w.total_delay * 8u;
            if (send_reply(3, &r, 1) != 0) return 4;
        } else if (q.op == 2) {
            if (n != (ssize_t)sizeof(q)) return 2;
            unsigned got = 0;
            if (w.process_one(q, nullptr, &got) != 0) {
                r.result = 1;
                (void)send_reply(3, &r, 2);
                return 5;
            }
            if (w.emit_block(r.pcm) != 0) {
                r.result = 1;
                (void)send_reply(3, &r, 2);
                return 6;
            }
            memcpy(r.format, w.format, 20);
            r.delay = w.total_delay * 8u;
            if (send_reply(3, &r, 2) != 0) return 7;
        } else {
            r.result = 1;
            (void)send_reply(3, &r, q.op);
            return 8;
        }
    }
}
