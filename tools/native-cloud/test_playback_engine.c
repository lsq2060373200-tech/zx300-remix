/* SPDX-License-Identifier: MIT. Drive production lifecycle and pipe logic
 * with a virtual clock, synthetic child status and counted descriptors. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include "cJSON.h"
#define KEY_MAX 767
#define BASE "/fake"
#define NCACHE "/fake/cache"
#include "playback_state.h"
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef F_SETFL
#define F_SETFL 1
#define F_GETFL 2
#define F_SETFD 3
#define O_NONBLOCK 4
#endif
#ifdef _WIN32
#define WIFEXITED(s) ((s)>=0)
#define WEXITSTATUS(s) (s)
#else
#include <sys/wait.h>
#endif

static uint64_t tick;
static unsigned descriptors, advances, reconnects;
static int fault, pipes, finished, worker_done, missing, tampered, sink_blocked;
static unsigned published,stream_length,progress_reads;
static const char *incoming;
static bool pan, online;
static char command[128];
static uint64_t now(void){return tick;}
static const char *native_output(void){return pan?"pan-bluetooth":"balanced";}
static bool native_bluetooth(void){return false;}
static bool native_pan_owned(void){return pan;}
static bool native_pan_audio(void){return pan;}
static bool native_wireless_audio(void){return pan;}
static bool power_write(bool hold,const char *key){(void)hold;(void)key;return true;}
static void native_cancel_timeout(pid_t *p,int n){(void)n;*p=0;}
static void native_cancel(pid_t *p){*p=0;}
static void native_save_audio(const char *p,const cJSON *j,int n){(void)p;(void)j;(void)n;}
static void native_remove_stream(char *p){p[0]=0;}
static const char *native_error(const char *s){return s;}
static cJSON *native_song(void){return cJSON_GetArrayItem(native.queue,0);}
static int nint(cJSON *j,const char*k){cJSON *v=cJSON_GetObjectItem(j,k);return v?v->valueint:0;}
static const char *nstr(cJSON *j,const char*k){return cJSON_GetObjectItem(j,k)->valuestring;}
static void native_play(int n){assert(n==1);advances++;}
static void native_play_next(void){native_play(1);}
static void native_line(const char *path,char *dst,size_t n){
    const char *line=tampered?"/CloudMusic/stream-7-999.mp3":"/CloudMusic/stream-7-42.mp3";
    if(strstr(path,"audio-status"))line="ready";
    else if(strstr(path,"status"))line=online?"connected":"offline";
    snprintf(dst,n,"%s",line);
}
static void native_read(const char *p,char *out,size_t n){
    (void)p;snprintf(out,n,"download_retryable=1");
}
static bool native_start_stream(struct native_job *j,char *path,size_t n,const char *id,const char *slot){
    (void)id;(void)slot;snprintf(path,n,NCACHE "/stream-7-42.mp3");
    native.announced=false;j->pid=42;reconnects++;return true;
}
static int native_stream_progress(const char *p,unsigned *a,unsigned *b){
    progress_reads++;
    (void)p;*a=worker_done==1?100000:65536;*b=100000;
    if(stream_length){*a=published;*b=stream_length;}
    return missing?-2:(worker_done==1?1:0);
}
static pid_t native_poll_child(pid_t p,int *status){
    *status=0;
    if(p==42){if(worker_done==2)*status=257;return worker_done?p:0;}
    assert(p==43);return finished?p:0;
}
static int fake_pipe(int *pair){
    if(++pipes==fault)return -1;
    pair[0]=2*pipes+4;pair[1]=pair[0]+1;descriptors+=2;
    return 0;
}
enum { TRACE_FD=999 };
static char trace[256];
static int fake_close(int fd){if(fd==TRACE_FD)return 0;assert(fd>=6&&descriptors);descriptors--;return 0;}
static int fake_write(int fd,const void *data,size_t n){
    if(fd==TRACE_FD){assert(n<sizeof(trace));memcpy(trace,data,n);trace[n]=0;return (int)n;}
    if(sink_blocked){errno=EAGAIN;return -1;}
    if(fault==4){errno=EPIPE;return -1;}
    assert(n<sizeof(command));memcpy(command,data,n);command[n]=0;return (int)n;
}
static int fake_read(int fd,void *data,size_t n){
    (void)fd;
    if(!incoming||!*incoming){errno=EAGAIN;return -1;}
    size_t count=strlen(incoming);if(count>n)count=n;
    memcpy(data,incoming,count);incoming+=count;return (int)count;
}
static int fake_stat(struct stat *st){st->st_mode=S_IFREG;st->st_size=100000;return 0;}
static int fake_trace_stat(struct stat *st){
    memset(st,0,sizeof(*st));st->st_mode=S_IFREG|0600;st->st_nlink=1;return 0;
}
#define pipe2(p,flags) fake_pipe(p)
#define fork() (fault==5?-1:43)
#define fcntl(fd,...) ((void)(fd),fault==3?-1:0)
#define execl(path,name,file,vol,route,end) ((void)(route))
#define close fake_close
#define read fake_read
#define write fake_write
#define lstat(p,st) fake_stat(st)
#include "playback_power.h"
#define open(path,flags) TRACE_FD
#define fstat(fd,st) fake_trace_stat(st)
#define geteuid() 0
#include "stream_trace.h"
#undef geteuid
#undef fstat
#undef open
static unsigned restores;
static bool lp_idle_restore(int before){assert(before==1);restores++;return true;}
static int power_mode_value,power_idle_value=1,power_writes,power_inventory_reads;
static bool power_ports_closed=true,power_reject;
static bool lp_idle_load(const char *path,char *text,size_t cap){
    assert(!strcmp(path,"/sys/power/dpidle_state"));
    return snprintf(text,cap,"dpidle_mode=%d\n",power_mode_value)>0;
}
static int lp_idle_read(void){return power_idle_value;}
static bool lp_idle_all_closed(void){power_inventory_reads++;return power_ports_closed;}
static bool pcm4_mode_write(const char *text){
    assert(power_ports_closed);power_writes++;
    if(power_reject)return false;
    if(!strcmp(text,"mode 0\n"))power_mode_value=0;
    else if(!strcmp(text,"mode 1\n"))power_mode_value=1;
    else if(!strcmp(text,"0\n"))power_idle_value=0;
    else if(!strcmp(text,"1\n"))power_idle_value=1;
    else assert(!"invalid power write");
    return true;
}
#define ZX_PCM4_MODE_TEST
#include "decoder_transport.h"
#include "playback_recovery.h"
static bool simulated_flac;
static bool native_flac_prefix(const char *path){assert(!strcmp(path,native.stream_path));return simulated_flac;}
#include "playback_engine.h"

static void prepare(void){
    native_stop_audio();assert(!descriptors&&!native_playback_wake&&!native_stream_wake);
    tick+=100;finished=worker_done=missing=tampered=fault=pipes=sink_blocked=0;
    pan=false;online=true;incoming=NULL;simulated_flac=false;
    native.active=native.waiting=true;
    native.elapsed=native.start_seek=42000;
    strcpy(native.stream_path,NCACHE "/stream-7-42.mp3");
    strcpy(native.stream.out,"current");native.stream.pid=42;
}
static void check_prefetch_policy(void){
    const unsigned flac=50507983, duration=257909;
    /* A published success may precede worker exit. Reap it before starting
     * early, and never infer completion from a sparse file or byte count. */
    assert(native_prefetch_ready(1,flac,flac,12000,duration,false,false));
    assert(native_prefetch_ready(1,flac,flac,12000,0,false,false));
    assert(!native_prefetch_ready(1,flac,flac,12000,duration,true,true));
    assert(!native_prefetch_ready(1,flac-1,flac,12000,duration,false,false));
    assert(!native_prefetch_ready(0,flac,flac,12000,duration,true,true));
    assert(!native_prefetch_ready(1,flac,flac,duration,duration,false,false));
    assert(!native_prefetch_ready(-1,flac,flac,232000,duration,true,true));
    assert(!native_prefetch_ready(-2,flac,flac,232000,duration,true,true));
    assert(!native_prefetch_ready(0,49500000,flac,227908,duration,true,false));
    assert(native_prefetch_ready(0,49500000,flac,227909,duration,true,false));
    assert(!native_prefetch_ready(0,49500000,flac,227909,duration,false,false));
    assert(!native_prefetch_ready(0,45000000,flac,227909,duration,true,false));
    assert(!native_prefetch_ready(0,65536,flac,227909,duration,true,false));
    assert(native_prefetch_ready(0,65536,flac,227909,duration,true,true));
    assert(!native_prefetch_ready(0,980000,1000000,100000,120000,true,false));
    assert(native_prefix_reserve(46000000,flac,227909,duration,4000,96u*1024u));
    assert(!native_prefix_reserve(44800000,flac,227909,duration,4000,96u*1024u));
}
static void check_progress_reads(void){
    prepare();
    /* A producer still owns .state even when the last byte has arrived. */
    published=stream_length=100000;
    progress_reads=0;
    native_playback_tick();native_playback_tick();
    assert(native.player&&native.stream.pid&&progress_reads==2);
    worker_done=1;native_playback_tick();
    assert(!native.stream.pid&&progress_reads==3);
    published=stream_length=0;
    progress_reads=0;
    for(unsigned i=0;i<6000;i++){
        tick+=50;native.elapsed+=50;native_playback_tick();
        assert(native.player&&!native.waiting&&!native.stream_failed);
    }
    fprintf(stderr,"Completed stream: %u progress reads in 6000 steady ticks\n",progress_reads);
    assert(!progress_reads);
    /* A handoff must revalidate even the same path and previously complete size. */
    native_suspend_output();missing=1;native_playback_tick();
    assert(progress_reads==1&&!native.player&&native.stream_failed);
    prepare();native.offline=true;native.stream.pid=0;worker_done=1;
    progress_reads=0;native_playback_tick();native_playback_tick();
    assert(progress_reads==1&&native.player&&native.received==100000);
    prepare();native_playback_tick();
    assert(progress_reads==2&&native.player&&native.received==65536);
    worker_done=1;native.prefetch.pid=91;
    progress_reads=0;native_refresh_prefetch(false);native_refresh_prefetch(false);
    assert(progress_reads==2&&!native_prefetch_complete());
    native.prefetch.pid=0;native_refresh_prefetch(true);
    for(unsigned i=0;i<6000;i++)native_refresh_prefetch(false);
    assert(progress_reads==3&&native_prefetch_complete());
    missing=1;native_refresh_prefetch(true);
    assert(progress_reads==4&&native.prefetch_status==-2&&!native_prefetch_complete());
    missing=0;native_refresh_prefetch(false);
    assert(progress_reads==5&&native_prefetch_complete());
    native.prefetch_status=-2;native.prefetch_received=native.prefetch_total=0;
}
static void check_live_progress_reads(void){
    /* 20 Hz launcher, healthy 400 s stream. Decoder reports position and
     * continues running even when the launcher skips a sidecar read. */
    prepare();native.elapsed=native.start_seek=1;
    cJSON *song=native_song();cJSON_AddNumberToObject(song,"duration",400000);
    stream_length=40000000;published=5000000;
    native_playback_tick();assert(native.player&&native.received==published);
    progress_reads=0;
    char update[64];
    for(unsigned i=1;i<=6000;i++){
        tick+=50;published+=5000;
        snprintf(update,sizeof(update),"{\"elapsed\":%u}\n",i*50);
        incoming=update;native_playback_tick();
        assert(native.player&&native.elapsed==i*50&&!native.buffering);
        assert(native.received<=published&&published-native.received<=15000);
    }
    fprintf(stderr,"Live healthy stream: %u progress reads in 6000 steady ticks\n",progress_reads);
#ifdef ZX300_RUST_LITE
    assert(progress_reads==1500);
#else
    assert(progress_reads==6000);
#endif
    progress_reads=0;
    native.buffering=true;tick++;native_playback_tick();
    assert(progress_reads==1);
    native.buffering=false;native.elapsed=399000;tick++;native_playback_tick();
    assert(progress_reads==2);
    tick++;native_playback_tick();assert(progress_reads==3);
    native.elapsed=123000;tick++;native_playback_tick();assert(progress_reads==4);
    worker_done=1;published=stream_length;tick++;native_playback_tick();
    assert(progress_reads==5&&!native.stream.pid&&native.received==stream_length);
    /* Identical path and pid in this harness. Never reuse the old prefix. */
    prepare();published=65536;progress_reads=0;native_playback_tick();
    assert(progress_reads==1&&native.received==published);
    published=stream_length=0;cJSON_DeleteItemFromObject(song,"duration");
}
static void check_slow_start(void){
    /* 240 s at 1 Mbit/s on a 25 kB/s PAN. Only the contiguous prefix
     * advances, in 64 KiB publications, even if the file is preallocated. */
    prepare();native.elapsed=native.start_seek=0;
    cJSON *song=native_song();cJSON_AddNumberToObject(song,"duration",240000);
    stream_length=30000000;published=0;native_playback_tick();
    for(unsigned sec=1;sec<=6&&!native.player;sec++){
        tick+=1000;published=sec*25000/65536*65536;
        native_playback_tick();
        assert(native.stream.pid==42&&!native.download_recovering);
        if(sec<6)assert(native.waiting&&!native.player);
    }
    assert(native.player&&published<stream_length);
    prepare();native.elapsed=native.start_seek=0;published=0;native_playback_tick();
    simulated_flac=true;
    tick+=3000;published=65536;native_playback_tick();
    assert(native.player&&!native.waiting&&!native.start.holding);
    prepare();native.elapsed=native.start_seek=0;published=0;native_playback_tick();
    tick+=PB_START_TIMEOUT;native_playback_tick();
    assert(native.download_recovering&&!native.player);
    prepare();native.elapsed=native.start_seek=0;published=0;native_playback_tick();
    for(unsigned sec=1;sec<=6&&!native.player;sec++){
        tick+=1000;published=sec*200000/65536*65536;native_playback_tick();
    }
    assert(native.player);
    prepare();native.elapsed=native.start_seek=0;published=65536;native_playback_tick();
    assert(native.waiting&&!native.player);
    native.start_seek=native.elapsed=60000;native_playback_tick();
    assert(native.player);
    stream_length=published=0;cJSON_DeleteItemFromObject(song,"duration");
}
static void check_pcm_power(void){
    const char *report="{\"pcmBufferMs\":240,\"pcmXruns\":2,\"pcmSuspends\":1,\"pcmLatency\":1}\n";
    prepare();native_trace_after=0;incoming=report;native_playback_tick();
    assert(native_pcm_live()&&native.pcm_latency);
    char expected[256];
    snprintf(expected,sizeof(expected),"%llu balanced 42000 65536 0 0 1 0 -1 -1 -1 -1 -1 240 2 1 1 -1 -1\n",
             (unsigned long long)tick);
    assert(!strcmp(trace,expected));
    incoming="{\"pcmBufferMs\":240,\"pcmLatency\":1.5}\n";
    native_playback_tick();assert(!native.pcm_latency);
    incoming=report;native_playback_tick();
    native.paused=true;decoder_control(PB_PAUSE,1);incoming=report;tick+=1000;native_playback_tick();
    assert(!native_pcm_live()&&!native.pcm_latency);
    assert(strstr(trace," 240 2 1 0 -1 -1\n"));
    native.paused=false;decoder_control(PB_PAUSE,0);native_playback_tick();
    assert(native_pcm_live()&&!native.pcm_latency);
    incoming=report;native_playback_tick();
    assert(native.pcm_latency);
    decoder_control(PB_SEEK,4000);incoming=report;native_playback_tick();
    assert(!native.pcm_latency);
    incoming=report;native_playback_tick();native_suspend_output();
    assert(!native_pcm_live()&&!native.pcm_latency);
    assert(native.pcm_xruns==2&&native.pcm_suspends==1);
    prepare();native_playback_tick();
    assert(!native.pcm_latency&&!native.pcm_xruns);
    incoming=report;native_playback_tick();
    incoming="{\"pcmBufferMs\":240}\n";native_playback_tick();
    assert(!native.pcm_latency);
}
static void check_pause_confirmation(void){
    /* Pause can be queued before the first PCM-open record arrives. */
    prepare();native_playback_tick();
    native.paused=true;decoder_control(PB_PAUSE,1);native_playback_tick();
    assert(!strcmp(command,"pause 1\npause-confirm 1\n")&&native_playback_wake);
    assert(!native.session.pending&&native.pause_deadline);
    incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n";native_playback_tick();
    assert(native_playback_wake&&native.pcm4_open);
    incoming="{\"pcm4Closed\":true}\n";native_playback_tick();
    assert(native_playback_wake&&!native.pcm4_open);
    incoming="{\"paused\":true}\n{\"pauseAck\":2,\"pauseReady\":true}\n";
    native_playback_tick();assert(native_playback_wake&&native.pause_deadline);
    incoming="{\"pauseAck\":1,\"pauseReady\":false}\n";
    native_playback_tick();assert(native_playback_wake);
    incoming="{\"pauseAck\":1,\"pauseReady\":true}\n";native_playback_tick();
    assert(!native_playback_wake&&!native_stream_wake&&!native.pause_deadline);
    /* Resume then pause again cannot consume a stale first-pause receipt. */
    native.paused=false;decoder_control(PB_PAUSE,0);native_playback_tick();
    native.paused=true;decoder_control(PB_PAUSE,1);native_playback_tick();
    incoming="{\"pauseAck\":1,\"pauseReady\":true}\n";native_playback_tick();
    assert(native_playback_wake&&native.pause_generation==3);
    incoming="{\"pauseAck\":3,\"pauseReady\":true}\n";native_playback_tick();
    assert(!native_playback_wake&&!native.pause_deadline);
    /* A child launched paused never needs to open PCM to acknowledge. */
    prepare();native.paused=true;native_playback_tick();
    assert(native_playback_wake&&strstr(command,"pause 1\npause-confirm 1\n"));
    incoming="{\"pauseAck\":1,\"pauseReady\":true}\n";native_playback_tick();
    assert(!native_playback_wake&&!native.pcm4_open);
    /* Missing acknowledgement has a bounded, owner-reaped failure path. */
    prepare();native_playback_tick();native.paused=true;decoder_control(PB_PAUSE,1);
    incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n";native_playback_tick();
    incoming="{\"pauseAck\":1,\"pauseReady\":true}\n";native_playback_tick();
    assert(native_playback_wake&&native.pause_deadline&&native.pcm4_open);
    tick+=PB_CONTROL_TIMEOUT;native_playback_tick();
    assert(!native.player&&!native.pause_deadline&&!native_playback_wake&&native.decoder_error);
    assert(!descriptors&&native.start_seek==42000);
    prepare();native_playback_tick();native.paused=true;decoder_control(PB_PAUSE,1);
    native_playback_tick();finished=1;native_playback_tick();
    assert(!native.player&&!native.pause_deadline&&!native_playback_wake);
}
static void check_mode_lease(void){
    const char *claim="{\"pcm4PowerLease\":1,\"modeBefore\":0,\"idleBefore\":1}\n";
    prepare();native_playback_tick();incoming=claim;native_playback_tick();
    assert(decoder_mode_lease.active&&decoder_mode_lease.generation==1);
    native.paused=true;decoder_control(PB_PAUSE,1);
    incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n";native_playback_tick();
    assert(!native.pcm4_restore_idle);
    incoming="{\"pcm4Closed\":true}\n{\"pauseAck\":1,\"pauseReady\":true}\n";
    native_playback_tick();assert(native_playback_wake&&native.pause_deadline&&decoder_mode_lease.active);
    incoming="{\"pcm4PowerReleased\":2}\n";native_playback_tick();assert(decoder_mode_lease.active);
    incoming="{\"pcm4PowerReleased\":1}\n{\"pauseAck\":1,\"pauseReady\":true}\n";
    native_playback_tick();assert(!decoder_mode_lease.active&&!native_playback_wake);
    native.paused=false;decoder_control(PB_PAUSE,0);
    incoming="{\"pcm4PowerLease\":2,\"modeBefore\":0,\"idleBefore\":1}\n{\"pcm4PowerReleased\":1}\n";
    native_playback_tick();assert(decoder_mode_lease.active&&decoder_mode_lease.generation==2);
    native_stop_decoder();assert(!decoder_mode_lease.active);
    /* Reap a child killed between mode mutation and PCM-open. */
    prepare();native_playback_tick();incoming=claim;native_playback_tick();
    power_mode_value=1;power_idle_value=0;power_writes=0;finished=1;native_playback_tick();
    assert(!decoder_mode_lease.active&&power_writes==2&&power_mode_value==0&&power_idle_value==1);
    /* A competing Sony PCM forbids cleanup, including on a full stop. */
    prepare();native_playback_tick();incoming=claim;native_playback_tick();
    power_mode_value=1;power_idle_value=0;power_writes=0;power_ports_closed=false;
    finished=1;native_playback_tick();
    assert(decoder_mode_lease.active&&decoder_mode_blocked&&native.decoder_error&&!power_writes);
    assert(!decoder_launch()&&native_playback_wake);
    native_stop_audio();assert(decoder_mode_lease.active&&native_playback_wake&&!power_writes);
    power_ports_closed=true;tick+=DECODER_POWER_RETRY_MS;native_playback_tick();
    assert(!decoder_mode_lease.active&&!decoder_mode_blocked&&power_writes==2);
    /* A failed mode restore remains owned; a later successful reconcile clears it. */
    prepare();native_playback_tick();incoming=claim;native_playback_tick();
    power_mode_value=1;power_idle_value=0;power_reject=true;finished=1;native_playback_tick();
    assert(decoder_mode_lease.active&&decoder_mode_blocked&&!decoder_launch());
    power_reject=false;assert(decoder_power_retry());assert(!decoder_mode_lease.active&&!decoder_mode_blocked);
    /* Closing the UI cannot indefinitely renew a wake lock. Automatic checks
     * are rate limited, stop at the deadline, and retain ownership on failure. */
    prepare();native_playback_tick();incoming=claim;native_playback_tick();
    power_mode_value=1;power_idle_value=0;power_ports_closed=false;power_writes=0;
    finished=1;native_playback_tick();native.active=false;
    int reads=power_inventory_reads;
    for(int i=0;i<99;i++){tick+=10;native_playback_tick();}
    assert(power_inventory_reads==reads&&native_playback_wake&&!power_writes);
    tick+=10;native_playback_tick();assert(power_inventory_reads==reads+1);
    tick=decoder_power_deadline;native_playback_tick();
    assert(decoder_mode_lease.active&&decoder_mode_blocked&&!native_playback_wake);
    reads=power_inventory_reads;
    tick+=60000;native_playback_tick();native_stop_audio();
    assert(decoder_mode_lease.active&&!native_playback_wake&&power_inventory_reads==reads);
    assert(!decoder_launch()&&!power_writes);
    /* A user retry opens one new finite recovery window and attempts now. */
    assert(!decoder_power_retry()&&decoder_power_hold());
    assert(strstr(native.message,"Sony"));
    power_ports_closed=true;assert(decoder_power_retry());
    assert(!decoder_mode_lease.active&&!decoder_mode_blocked&&power_writes==2);
    native_wake(native_should_wake());assert(!native_playback_wake);
    /* An unleased legacy Open must never restore switch=1 in ULP mode. */
    prepare();native_playback_tick();incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n";
    native_playback_tick();power_mode_value=1;power_idle_value=0;
    unsigned old_restores=restores;finished=1;native_playback_tick();
    assert(native.pcm4_restore_idle&&decoder_mode_blocked&&restores==old_restores);
    tick=decoder_power_deadline;native_playback_tick();
    assert(!native_playback_wake&&!decoder_launch());
    power_mode_value=0;power_idle_value=1;assert(decoder_power_retry());
    assert(!native.pcm4_restore_idle&&!decoder_mode_blocked&&restores==old_restores+1);
}
int main(void){
    native.queue=cJSON_Parse("[{\"id\":\"7\"},{\"id\":\"8\"}]");assert(native.queue);
    check_slow_start();
    check_prefetch_policy();
    check_progress_reads();
    check_live_progress_reads();
    check_pcm_power();
    prepare();native_playback_tick();
    incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n";native_playback_tick();
    assert(native.pcm4_open&&native.pcm4_restore_idle);
    incoming="{\"pcm4Closed\":true}\n";native_playback_tick();
    assert(!native.pcm4_open&&!native.pcm4_restore_idle);
    incoming="{\"pcm4Open\":true,\"idleBefore\":0}\n";native_playback_tick();
    native_stop_decoder();assert(!restores&&!native.pcm4_open);
    prepare();native_playback_tick();
    incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n{\"jackLost\":true}\n{\"ended\":true,\"error\":true}\n";
    finished=1;native_playback_tick();
    assert(restores==1&&!native.pcm4_open&&!advances&&native.start_seek==42000);
    assert(native.decoder_error&&!strcmp(native.message,"请插入耳机"));
    prepare();native_playback_tick();assert(!native.jack_lost);
    incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n{\"pcm4Stalled\":true}\n{\"pcm4Closed\":true}\n{\"ended\":true,\"error\":true}\n";
    finished=1;native_playback_tick();
    assert(native.decoder_error&&!advances&&native.start_seek==42000&&!native.pcm4_open);
    assert(strstr(native.message,"有线音频")&&restores==1);
    prepare();native_playback_tick();assert(!native.pcm4_stalled);
    incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n";native_playback_tick();
    incoming="{\"pcm4Closed\":true}\n{\"elapsed\":666,\"ended\":true}\n";
    native_stop_decoder();assert(restores==1&&native.elapsed==42000&&!native.ended);
    prepare();native_playback_tick();
    incoming="{\"pcm4Open\":true,\"idleBefore\":1}\n";
    native_stop_decoder();assert(restores==2&&!native.pcm4_open);
    for(int i=1;i<=5;i++){
        prepare();fault=i;native_playback_tick();
        assert(!descriptors&&!native.player&&native.player_in==-1&&native.player_out==-1);
        assert(native_phase()==PB_FAILED&&!native_playback_wake);
    }
    prepare();tampered=1;worker_done=1;native_playback_tick();
    assert(!descriptors&&native_phase()==PB_FAILED);
    prepare();missing=1;native_playback_tick();assert(native_phase()==PB_STARTING);
    tick+=PB_START_TIMEOUT;native_playback_tick();
    assert(native_phase()==PB_RECOVERING&&native.start_seek==42000&&!native.stream.pid);
    tick+=2100;missing=0;native_playback_tick();
    assert(reconnects==1&&native.player==43&&descriptors==2);
    assert(!strcmp(command,"seek 42000\npause 0\n"));
    incoming="{\"pcmBufferMs\":240,\"pcmXruns\":2,\"pcmSuspends\":1,\"pcmLatency\":1}\n{\"elapsed\":44000}\n{\"end";native_playback_tick();
    assert(native.pcm_buffer_ms==240&&native.pcm_xruns==2&&native.pcm_suspends==1&&native.pcm_latency);
    assert(native.elapsed==44000);
    native_suspend_output();assert(!descriptors&&native.output_resume&&native_playback_wake);
    pan=true;native_playback_tick();assert(descriptors==2&&native.player==43);
    incoming="{\"elapsed\":45000}\n{\"transportError\":true}\n{\"ended\":true,\"error\":true}\n";
    finished=1;native_playback_tick();
    assert(!descriptors&&native_phase()==PB_SWITCHING&&native.start_seek==45000&&!advances);
    tick+=1001;finished=0;native_playback_tick();
    assert(!strcmp(command,"seek 45000\npause 0\n"));
    decoder_control(PB_VOLUME,51);sink_blocked=1;native_playback_tick();
    assert(native.session.pending);sink_blocked=0;native_playback_tick();
    assert(!strcmp(command,"volume 51\n"));
    incoming="{\"ended\":true,\"error\":true}\n";finished=1;native_playback_tick();
    assert(!advances&&native_phase()==PB_FAILED&&!descriptors);
    prepare();native_playback_tick();finished=1;native_playback_tick();
    assert(!advances&&native_phase()==PB_FAILED&&!descriptors);
    prepare();native_playback_tick();incoming="{\"elapsed\":88000}\n{\"ended\":true,\"error\":false}\n";
    finished=1;native_playback_tick();assert(advances==1&&!descriptors&&native.elapsed==88000);
    prepare();native_playback_tick();worker_done=2;native_playback_tick();
    assert(native_phase()==PB_RECOVERING&&!descriptors&&!native.stream.pid);
    online=false;tick+=180001;native_playback_tick();assert(native_phase()==PB_FAILED&&!native_playback_wake);
    prepare();native_playback_tick();tick+=PB_OUTPUT_TIMEOUT;native_playback_tick();
    assert(native_phase()==PB_FAILED&&!descriptors&&native.start_seek==42000);
    prepare();native_playback_tick();native.pipe_error_at=1;native_suspend_output();
    assert(!native.pipe_error_at);
    prepare();native_playback_tick();decoder_control(PB_PAUSE,1);native.paused=true;
    sink_blocked=1;native_playback_tick();assert(native_playback_wake);
    sink_blocked=0;native_playback_tick();assert(native_playback_wake);
    incoming="{\"pauseAck\":1,\"pauseReady\":true}\n";native_playback_tick();
    assert(!native_playback_wake&&!native_stream_wake);
    prepare();native_playback_tick();native_suspend_output();
    native.jobs[0].pid=45;tick+=60001;native_playback_tick();
    assert(!native.output_resume&&!native_playback_wake&&native_phase()==PB_FAILED);
    native.jobs[0].pid=0;
    check_pause_confirmation();
    check_mode_lease();
    /* A sparse range can finish without increasing the published prefix.
     * Buffering ends before PCM4 reopens and reports its first progress. */
    prepare();native_playback_tick();
    incoming="{\"buffering\":true}\n";native_playback_tick();
    assert(native_phase()==PB_BUFFERING&&!native.paused);
    tick+=45000;incoming="{\"buffering\":false}\n";native_playback_tick();
    assert(native_phase()==PB_PLAYING&&native.player==43&&!native.decoder_error);
    tick+=1000;incoming="{\"elapsed\":42250}\n";native_playback_tick();
    assert(native_phase()==PB_PLAYING&&native.elapsed==42250);
    tick+=PB_OUTPUT_TIMEOUT;native_playback_tick();
    assert(native_phase()==PB_FAILED&&!native.player&&native.start_seek==42250);
    prepare();native_playback_tick();
    incoming="{\"buffering\":true}\n{\"elapsed\":46000}\n{\"bufferTimeout\":true}\n";
    native_playback_tick();assert(native.session.buffer_timeout);
    finished=1;incoming="{\"ended\":true,\"error\":true}\n";native_playback_tick();
    assert(!native.stream.pid&&!native.player&&!descriptors&&!native.session.buffer_timeout);
    assert(native_phase()==PB_RECOVERING&&native.download_attempt==1&&native.start_seek==46000);
    tick+=2100;finished=0;native_playback_tick();
    assert(native.player==43&&!strcmp(command,"seek 46000\npause 0\n"));
    incoming="{\"cacheError\":true}\n{\"ended\":true,\"error\":true}\n";finished=1;
    native_playback_tick();assert(native_phase()==PB_FAILED&&!native.download_recovering);
    prepare();native_playback_tick();
    incoming="{\"bufferTimeout\":true}\n";native_stop_audio();native_playback_tick();
    assert(!native.download_recovering&&!native.session.buffer_timeout);
    for(int i=0;i<10000;i++){
        prepare();native_playback_tick();assert(descriptors==2);
        native_suspend_output();assert(!descriptors&&native.output_resume);
    }
    native_stop_audio();assert(!strcmp(native_phase_name(),"idle")&&!descriptors);
    cJSON_Delete(native.queue);
    puts("PASS: PCM power and trace, allocation failures, malformed path, retry, handoff, EOF race, deadlines, 10000 switches");
    return 0;
}
