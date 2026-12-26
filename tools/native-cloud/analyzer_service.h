/* SPDX-License-Identifier: MIT
 * Consumer runs on the launcher thread. No PCM is stored in the filesystem.
 * Age, generation and sequence checks prevent a queued prior track appearing.
 */
#include <stdbool.h>
#include "analyzer_dsp.h"
static struct az_meter az;
static struct az_packet az_last;
static uint64_t az_until,az_seen,az_render;
static unsigned az_seen_generation,az_series;
/* Packet loss invalidates DSP integration but is not a track change. Keep
 * the identity across short UI lease expirations without retaining PCM. */
static unsigned az_source_generation,az_source_rate,az_source_epoch;
static bool az_dark,az_critical,az_water_only;
/* PCM4 exposes a period at a time (125 ms for 44.1 kHz MP3). Keep the
 * datagram sequence for loss detection, and publish a distinct sequence for
 * FFT windows. This clock is local to the analyzer, never the audio clock. */
enum { AZ_FIFO_FRAMES=23040, AZ_CHUNKS=128, AZ_WORK=12288, AZ_MAX_AGE=350 };
static struct az_fifo {
    int32_t pcm[AZ_FIFO_FRAMES][2];
    struct {uint64_t sent;unsigned frames;} chunks[AZ_CHUNKS];
    unsigned head,count,first,used,fraction;
    uint64_t tick,consumed_at;
    bool dirty;
} az_q;
static uint64_t az_lease_start,az_display_stamp;
static unsigned az_display_seq;
/* A ZX300 wired MP3 trace groups 11-12 packets at intervals of 244-381 ms.
 * The capture age check stays at 350 ms. Only already admitted samples get
 * a longer display window, below the 550 ms UI lease. No audio buffering. */
static bool az_batched(const struct az_packet *p){
    return !p->flac&&!native_bluetooth();
}
static unsigned az_window(void){return az_batched(&az_last)?500u:AZ_MAX_AGE;}
static void az_forget_meter(void){
    if(az.rate)memset(&az,0,sizeof(az));
    az_render=az_display_stamp=az_q.tick=az_q.consumed_at=az_q.fraction=0;
    az_q.dirty=false;
}
static void az_forget(void){
    az_forget_meter();
    if(az_last.rate){
        memset(&az_q,0,sizeof(az_q));
        memset(&az_last,0,sizeof(az_last));
    }
    az_seen=0;
}
static void az_expire(void){
    az_forget();az_seen_generation=az_generation;az_lease_start=az_until=0;
}
static void az_pop(unsigned n){
    az_q.count-=n;
    az_q.head=(az_q.head+n)%AZ_FIFO_FRAMES;
    while(n){
        unsigned *left=&az_q.chunks[az_q.first].frames;
        if(n<*left){*left-=n;break;}
        n-=*left;az_q.first=(az_q.first+1)%AZ_CHUNKS;az_q.used--;
    }
}
static void az_store(const struct az_packet *p){
    /* Cap time, bytes and the number of tiny chunks independently.
     * Excess prefill is not listener time. Lose only analysis and restart
     * all integrated measurements after a discontinuity. */
    unsigned limit=p->rate*(az_batched(p)?500u:260u)/1000;
    if(limit>AZ_FIFO_FRAMES)limit=AZ_FIFO_FRAMES;
    if(az_q.used==AZ_CHUNKS){
        az_pop(az_q.chunks[az_q.first].frames);az_forget_meter();
    }
    if(az_q.count+p->frames>limit){
        az_pop(az_q.count+p->frames-limit);az_forget_meter();
    }
    unsigned tail=(az_q.head+az_q.count)%AZ_FIFO_FRAMES;
    unsigned n=AZ_FIFO_FRAMES-tail;
    if(n>p->frames)n=p->frames;
    memcpy(az_q.pcm[tail],p->data,n*sizeof(az_q.pcm[0]));
    if(n<p->frames)memcpy(az_q.pcm,p->data+n*2,(p->frames-n)*sizeof(az_q.pcm[0]));
    unsigned idx=(az_q.first+az_q.used)%AZ_CHUNKS;
    az_q.chunks[idx].sent=p->sent_ms;az_q.chunks[idx].frames=p->frames;
    az_q.used++;az_q.count+=p->frames;
}
static void az_consume(uint64_t t){
    if(!az_last.rate)return;
    unsigned window=az_window();
    if(t<az_seen||t-az_seen>window||t<az_q.tick){az_forget();return;}
    while(az_q.used && t-az_q.chunks[az_q.first].sent>window){
        az_pop(az_q.chunks[az_q.first].frames);az_forget_meter();
    }
    unsigned budget;
    bool batched=az_batched(&az_last);
    if(!az.rate){
        if(az_q.count<AZ_N)return;
        /* 11 packets cover only 287 ms, including a 46 ms FFT window.
         * Leave enough for a 381 ms first inter-burst gap. Start early
         * when already primed; late polls count from the input timestamp. */
        unsigned age=(unsigned)(t-az_q.chunks[az_q.first].sent);
        unsigned reserve=az_last.rate*(batched?350u:az_last.flac?35u:100u)/1000;
        if(batched&&age<145&&az_q.count<AZ_N+reserve)return;
        az_init(&az,az_last.rate);
        budget=az_q.count>reserve+AZ_N?az_q.count-reserve:AZ_N;
        if(batched&&age>145){
            unsigned due=AZ_N+(age-145)*az.rate/1000;
            if(budget<due)budget=due;
        }
    }else{
        uint64_t frames=(t-az_q.tick)*az.rate+az_q.fraction;
        budget=(unsigned)(frames/1000);az_q.fraction=(unsigned)(frames%1000);
    }
    /* Keep headroom when two batches are only 244 ms apart. Account for
     * launcher polling latency, advancing through real samples only. */
    if(batched&&t-az_seen<100){
        unsigned cap=(390u-(unsigned)(t-az_seen))*az.rate/1000;
        if(az_q.count>cap+budget)budget=az_q.count-cap;
    }
    az_q.tick=t;
    if(budget>AZ_WORK)budget=AZ_WORK;
    if(budget>az_q.count)budget=az_q.count;
    if(!budget)return; /* no interpolation, fabricated silence or catch-up debt */
    for(unsigned i=0;i<budget;i++){
        const int32_t *pair=az_q.pcm[(az_q.head+i)%AZ_FIFO_FRAMES];
        float l=pair[0]/2147483648.f,r=pair[1]/2147483648.f;
        if(az_water_only){
            /* No loudness, true-peak or tempo work on the lite path. */
            az.wave[0][az.head]=l;az.wave[1][az.head]=r;
            az.head=(az.head+1)%AZ_N;
            if(az.filled<AZ_N)az.filled++;
        }else az_push(&az,l,r,az_last.channels);
    }
    az_pop(budget);az_q.dirty=true;az_q.consumed_at=t;
}
static bool az_screen_off(void){
    FILE *fp=fopen("/sys/class/leds/lcd-backlight/brightness","r");
    if(!fp)return false;
    int light=-1;
    int n=fscanf(fp,"%d",&light);
    fclose(fp);
    return n==1&&light==0;
}
static void az_drain(void){
    uint64_t t=now();
    if(az_generation!=az_seen_generation||t>=az_until||t<az_lease_start||t<az_q.tick||
       !native.active||az_fd<0||native.player<=0||native.waiting||native.paused||
       native.buffering||(native.session.pending&(1u<<PB_SEEK))){
        az_expire();
        return;
    }
    if(az_water_only!=(az_dark||az_critical)){
        az_water_only=az_dark||az_critical;az_forget();
    }
    for(int i=0;i<64;i++){
        struct az_packet packet;
        ssize_t len=recv(az_fd,&packet,sizeof(packet),MSG_DONTWAIT);
        if(len<=0)break;
        if(len<(ssize_t)offsetof(struct az_packet,data)||packet.frames>AZ_BLOCK||!packet.frames||
           packet.rate<8000||packet.rate>384000||packet.channels<1||packet.channels>8||
           (size_t)len!=offsetof(struct az_packet,data)+packet.frames*2*sizeof(int32_t))continue;
        uint64_t received=now();
        if(packet.sent_ms<az_lease_start||packet.sent_ms>received||received-packet.sent_ms>AZ_MAX_AGE)continue;
        if(az_source_generation!=az_generation||az_source_rate!=packet.rate||az_source_epoch!=packet.epoch){
            az_source_generation=az_generation;az_source_rate=packet.rate;az_source_epoch=packet.epoch;
            az_series++;
        }
        if(az_last.rate&&(packet.rate!=az_last.rate||packet.epoch!=az_last.epoch||
           packet.seq!=az_last.seq+1||packet.drops!=az_last.drops||packet.channels!=az_last.channels||
           packet.sent_ms<az_seen||packet.sent_ms-az_seen>az_window()))az_forget();
        az_store(&packet);
        memcpy(&az_last,&packet,offsetof(struct az_packet,data));az_seen=packet.sent_ms;
    }
    az_consume(now());
}
/* Whole-device CPU, not a claim about decoder-specific usage. */
static int az_cpu(void){
    static unsigned long long prev,busy_prev;
    unsigned long long u,n,s,idle,wait,irq,soft;
    FILE *fp=fopen("/proc/stat","r");if(!fp)return -1;
    int r=fscanf(fp,"cpu %llu %llu %llu %llu %llu %llu %llu",&u,&n,&s,&idle,&wait,&irq,&soft);
    fclose(fp);if(r!=7)return -1;
    unsigned long long busy=u+n+s+irq+soft,total=busy+idle+wait;
    int percent=prev&&total>prev&&busy>=busy_prev?(int)((busy-busy_prev)*100/(total-prev)):-1;
    prev=total;busy_prev=busy;return percent;
}
/* Small authenticated health response is also usable in Sony-only mode.
 * Older kernels lack MemAvailable. Exclude shared pages from file cache. */
static long az_available(FILE *fp){
    char line[144];long avail=-1,free_k=-1,file=0,shared=0,inactive=-1,dirty=0,writeback=0;
    while(fgets(line,sizeof(line),fp)){
        if(sscanf(line,"MemAvailable: %ld",&avail)==1)break;
        if(sscanf(line,"MemFree: %ld",&free_k)==1)continue;
        if(sscanf(line,"Cached: %ld",&file)==1)continue;
        if(sscanf(line,"Inactive(file): %ld",&inactive)==1)continue;
        if(sscanf(line,"Dirty: %ld",&dirty)==1)continue;
        if(sscanf(line,"Writeback: %ld",&writeback)==1)continue;
        (void)sscanf(line,"Shmem: %ld",&shared);
    }
    if(avail>=0||free_k<0)return avail;
    /* MT8590: don't count active mappings or dirty pages as spare RAM. */
    if(inactive>=0&&inactive<file)file=inactive;
    long clean=file-shared-dirty-writeback;
    return free_k+(clean>0?clean*3/4:0);
}
static int az_pressure(int prior,long kb){
    if(kb<0)return prior;
    if(kb<(prior==2?32:22)*1024)return 2;
    return kb<(prior?46:36)*1024;
}
static char *az_health(void){
    static int mode;
    long available=-1;
    FILE *fp=fopen("/proc/meminfo","r");
    if(fp){available=az_available(fp);fclose(fp);mode=az_pressure(mode,available);}
    az_dark=az_screen_off();az_critical=mode==2;
#if defined(ZX300_RUST_LITE) && defined(ZX_SONY_UI_PID)
    static uint32_t prior;
    unsigned rss=0;
    if(ZX_SONY_UI_PID>1){
        char path[64],line[96];
        snprintf(path,sizeof(path),"/proc/%d/status",(int)ZX_SONY_UI_PID);
        FILE *s=fopen(path,"r");
        if(s){
            while(fgets(line,sizeof(line),s))if(sscanf(line,"VmRSS: %u",&rss)==1)break;
            fclose(s);
        }
    }
    struct zx_cover_budget b=zx_cover_budget(available,rss,prior);
    prior=b.level;
    char reply[160];
    snprintf(reply,sizeof(reply),"{\"pressure\":%d,\"cpu\":%d%s,\"artPressure\":%u,\"flowRadius\":%u,"
             "\"rowPixels\":%u,\"playerPixels\":%u,\"spacingMs\":%u}",
             mode,az_cpu(),az_dark?",\"dark\":true":"",b.level,b.radius,b.row_px,b.player_px,b.spacing_ms);
#else
    char reply[80];
    snprintf(reply,sizeof(reply),"{\"pressure\":%d,\"cpu\":%d%s}",mode,az_cpu(),az_dark?",\"dark\":true":"");
#endif
    return strdup(reply);
}
/* No per-bin cJSON nodes. Only bounded internally generated integers. */
static void az_array(cJSON *j,const char *key,const int *values,unsigned count){
#ifdef ZX300_RUST_LITE
    /* One call per complete row. Both endpoints use signed 32-bit samples;
     * a missing or invalid row must never publish the partially written JSON. */
    char raw[AZ_TRACE*2*5+2]={0};
    if(!zx_spectrum_array(raw,sizeof(raw),values,count))return;
#else
    char raw[AZ_TRACE*2*6+2];size_t used=1;raw[0]='[';
    for(unsigned i=0;i<count;i++){
        int n=snprintf(raw+used,sizeof(raw)-used,"%s%d",i?",":"",values[i]);
        if(n<1||(size_t)n>=sizeof(raw)-used-1)return;
        used+=(size_t)n;
    }
    raw[used++]=']';raw[used]=0;
#endif
    cJSON_AddRawToObject(j,key,raw);
}
enum az_view {AZ_ALL,AZ_SPECTRUM,AZ_STEREO,AZ_SIGNAL};
static char *az_view_report(enum az_view page){
    if(!native.active||az_fd<0||native.player<=0||native.waiting||
       (native.session.pending&(1u<<PB_SEEK))){az_expire();return strdup("{\"live\":false}");}
    bool lite=az_dark||az_critical;
    if(native.paused||native.buffering){az_expire();return strdup("{\"live\":false,\"gap\":true}");}
    if(lite&&page!=AZ_SPECTRUM)return strdup("{\"live\":false,\"gap\":true}");
    az_drain();uint64_t t=now();
    if(!az_until){
        /* Discard datagrams left at lease expiry before requesting a fresh window. */
        char drop;
        for(int i=0;i<256&&recv(az_fd,&drop,1,MSG_DONTWAIT)>0;i++){}
        az_lease_start=t;
    }
    az_until=t+550;
    (void)send(az_fd,&az_until,sizeof(az_until),MSG_DONTWAIT|MSG_NOSIGNAL);
    if(!az_seen||az_seen>t||t-az_seen>az_window()||az.filled<AZ_N)return strdup("{\"live\":false,\"gap\":true}");
    if(az_q.dirty&&(!az_render||t-az_render>=(lite?100u:40u))){
        if(lite){az_fft(&az,0,1);az_fft(&az,1,1);}
        else az_snapshot(&az);
        az_render=t;az_display_stamp=az_q.consumed_at;az_display_seq++;az_q.dirty=false;
    }
    cJSON *j=cJSON_CreateObject();if(!j)return NULL;
    cJSON_AddBoolToObject(j,"live",1);
    cJSON_AddNumberToObject(j,"series",az_series);
    cJSON_AddNumberToObject(j,"seq",az_display_seq);
    cJSON_AddNumberToObject(j,"stamp",(double)az_display_stamp);
    if(page==AZ_ALL||page==AZ_SPECTRUM)az_array(j,"water",az.water,218);
    if(lite){
        char *row=cJSON_PrintUnformatted(j);cJSON_Delete(j);return row;
    }
    cJSON_AddStringToObject(j,"format",az_last.flac?"FLAC":"MP3");
    cJSON_AddStringToObject(j,"output",native_output());
    cJSON_AddNumberToObject(j,"rate",az.rate);cJSON_AddNumberToObject(j,"bits",az_last.bits);
    if(az_last.kbps)cJSON_AddNumberToObject(j,"kbps",az_last.kbps);
    if(page==AZ_ALL||page==AZ_SIGNAL){
        int cpu=az_cpu();if(cpu>=0&&cpu<=100)cJSON_AddNumberToObject(j,"cpu",cpu);
    }
    if(!native_bluetooth())cJSON_AddNumberToObject(j,"drops",az_last.drops);
    if(!native.offline&&native.total&&native.received<=native.total){
        int duration=nint(native_song(),"duration");
        if(duration>0){
            double ahead=(double)duration*native.received/native.total-native.elapsed;
            if(ahead>=0)cJSON_AddNumberToObject(j,"buffer",ahead/1000);
        }
    }
    for(int c=0;c<2;c++){
        if(page==AZ_ALL||page==AZ_SPECTRUM){
            int bars[AZ_BANDS];
            for(int i=0;i<AZ_BANDS;i++)bars[i]=(int)roundf(az.bands[c][i]);
            az_array(j,c?"right":"left",bars,AZ_BANDS);
        }
        cJSON_AddNumberToObject(j,c?"rdb":"ldb",az.level[c]);
    }
    if(page==AZ_ALL||page==AZ_STEREO){
        int trace[AZ_TRACE*2];
        for(int i=0;i<AZ_TRACE*2;i++)trace[i]=az.trace[i];
        az_array(j,"trace",trace,AZ_TRACE*2);
    }
    if(az.valid&&az_last.channels>1){
        cJSON_AddNumberToObject(j,"corr",az.corr);cJSON_AddNumberToObject(j,"width",az.width);
    }
    if(az.ticks>=40&&az.lufs>-100)cJSON_AddNumberToObject(j,"lufs",az.lufs);
    if(az.ticks&&az.dbtp>-100)cJSON_AddNumberToObject(j,"peak",az.dbtp);
    if(az.bpm){
        cJSON_AddNumberToObject(j,"bpm",az.bpm);
        float recent=0,base=0;
        for(unsigned i=0;i<100;i++){
            float v=az.onset[(az.ticks-1-i)%AZ_TICKS];
            if(i<12&&v>recent)recent=v;
            base+=v;
        }
        cJSON_AddBoolToObject(j,"beat",recent>0.001f&&recent>base*.04f);
    }
    if(az.key>=0)cJSON_AddNumberToObject(j,"key",az.key);
    char *payload=cJSON_PrintUnformatted(j);cJSON_Delete(j);return payload;
}
static char *az_report(void){return az_view_report(AZ_ALL);}
