/* SPDX-License-Identifier: MIT. Virtual worker, foreground and clock. */
#define _GNU_SOURCE
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#ifndef _WIN32
#include <sys/file.h>
#include <sys/wait.h>
#else
#define O_NOFOLLOW 0
#define O_CLOEXEC 0
#define LOCK_EX 2
#define flock(fd,flag) 0
#define WIFEXITED(status) ((status)>=0)
#define WEXITSTATUS(status) (status)
#define strtok_r strtok_s
static char *strsep(char **p,const char *sep){
    if(!*p)return NULL;
    char *start=*p,*at=strpbrk(start,sep);if(at)*at++=0;*p=at;return start;
}
#endif
#include "cJSON.h"
#define BASE "/virtual"
#define NROOT BASE
#define OFFLINE BASE
#define unlink(p) ((void)(p))
#define fork() 7
struct native_job {pid_t pid;char out[160],err[160],arg[32];};
struct playback_lease {const char *acquire,*release;int ttl,interval;};
static struct {
    bool active,clearing,waiting,buffering,download_recovering,output_resume;
    struct native_job jobs[5],stream,prefetch;
    bool art_ready;
    char lrc[128],thumb_id[24];
    unsigned art_revision,lyric_revision,thumb_revision,art_retry_at;
    uint64_t thumb_started;
} native;
static char verb[32],argument[64],reply[12288],err[128];
static int failures,cancelled,downloads;
static bool held,offline,bluetooth,stall;
static uint64_t clock_ms=100;
static uint64_t now(void){return clock_ms;}
static void playback_lease_update(struct playback_lease *l,bool on,int t){(void)t;(void)l;held=on;}
static const char *native_quality(void){return "default";}
static bool native_bluetooth(void){return bluetooth;}
static bool native_id(const char *id){size_t n=strlen(id);return n&&n<=18&&strspn(id,"0123456789")==n;}
static const char *nstr(cJSON *j,const char *key){return cJSON_GetStringValue(cJSON_GetObjectItem(j,key));}
static void native_remove_stream(char *p){*p=0;}
static void native_cancel(pid_t *pid){if(*pid)cancelled++;*pid=0;}
static void native_cancel_timeout(pid_t *pid,int attempts){assert(attempts<=2);native_cancel(pid);}
static void native_line(const char *p,char *v,size_t n){(void)p;snprintf(v,n,"%s",offline?"down":"connected");}
static void native_read(const char *p,char *v,size_t n){snprintf(v,n,"%s",strstr(p,".err")?err:reply);}
static pid_t native_spawn(const char *script,const char *cmd,const char *arg,const char *out,const char *error){
    (void)script;(void)out;(void)error;strcpy(verb,cmd);strcpy(argument,arg);return 9;
}
static int native_stream_progress(const char *p,unsigned *a,unsigned *b){(void)p;*a=*b=3;return 1;}
static int cache_open(const char *p){(void)p;return -1;}
static cJSON *cache_source_info(const char *p){(void)p;return NULL;}
static bool native_adopt_stream(const char *id,const char *quality,char *out,size_t n){(void)id;(void)quality;(void)out;(void)n;return false;}
static bool cache_directory(void){return false;}
static bool cache_commit_unlocked(int fd,cJSON *song,unsigned total){(void)fd;(void)song;(void)total;return false;}
static bool cache_ready(const char *id,char *key,size_t size){(void)key;(void)size;return !strcmp(id,"1");}
static pid_t native_poll_child(pid_t pid,int *s){
    if(stall)return 0;
#ifdef _WIN32
    *s=failures;
#else
    *s=failures<<8;
#endif
    failures=0;return pid;
}
static bool native_start_stream(struct native_job *job,char *p,size_t n,const char *id,const char *slot){
    assert(!strcmp(slot,"batch"));downloads++;job->pid=8;snprintf(p,n,"%s",id);return true;
}
static cJSON *playing;
static cJSON *native_song(void){return playing;}
static bool art=true,lrc=true;
static bool media_cover(const char *id){(void)id;return art;}
static bool media_lyrics(const char *id,char *out,size_t size){
    if(out&&lrc)snprintf(out,size,"[00:01]track %s",id);
    return lrc;
}
static bool low_memory;
static bool native_memory_busy(void){return low_memory;}
#ifdef ZX300_RUST_LITE
static uint32_t rust_thumb_delay;
#endif
#include "cache_media.h"
#include "cache_batch.h"
static void check_memory_pause(void){
    low_memory=true;
    assert(media_thumbnail_busy());
    assert(batch_start(""));batch_tick();
    assert(!held&&batch.running&&!batch.job.pid&&!strcmp(batch.status,"memory"));
    low_memory=false;batch_tick();
    assert(held&&batch.stage==CACHE_PAGE);
    strcpy(reply,"page\t0\t2\n5\t90\tFive\tArtist\n6\t90\tSix\tArtist\n");
    low_memory=true;batch_tick();
    assert(!batch.job.pid&&batch.loaded&&!batch.at&&!downloads);
    low_memory=false;batch_tick();assert(batch.stage==CACHE_AUDIO&&downloads==1);
    low_memory=stall=true;batch_tick();assert(batch.job.pid&&held&&!cancelled);
    stall=false;batch_tick();assert(batch.stage==CACHE_PUBLISH);
    art=false;batch_tick();media_tick();batch_tick();
    assert(batch.saved==1&&batch.stage==CACHE_MEDIA&&!media.pid&&!held);
    low_memory=false;media_tick();assert(media.pid);
    low_memory=art=true;media_tick();batch_tick();
    assert(!media.pid&&batch.at==1&&downloads==1&&!strcmp(batch.status,"memory"));
    batch_stop();assert(!held&&!batch.running&&!batch.page);
    low_memory=false;downloads=0;native.thumb_revision=0;
}
static void check_companions(void){
    art=false;
    assert(media_offer("77",MEDIA_PLAY)&&media_offer("77",MEDIA_BATCH)&&media.count==1);
    native.jobs[4].pid=12;strcpy(native.jobs[4].arg,"78");
    media_tick();assert(!media.pid&&media_waiting("77",MEDIA_ART));
    native.jobs[4].pid=0;native.jobs[1].pid=42;
    media_tick();assert(!media.pid&&media_waiting("77",MEDIA_ART));
    native.jobs[1].pid=0;
    art=true;media_notify("77",MEDIA_ART);media_tick();
    assert(!media.pid&&!media.count&&native.thumb_revision==1);
    native.thumb_revision=0;
#ifdef ZX300_RUST_LITE
    rust_thumb_delay=4000;native.thumb_started=clock_ms;
    clock_ms+=3999;assert(media_thumbnail_deferred());
    clock_ms++;assert(!media_thumbnail_deferred());
    rust_thumb_delay=UINT32_MAX;assert(media_thumbnail_deferred());
    /* A real playlist entry still makes progress in the thumbnail pause. */
    art=false;assert(media_offer("77",MEDIA_BATCH));media_tick();
    assert(media_writing("77",MEDIA_ART));
    art=true;media_tick();assert(!media.count);
    native.thumb_revision=0;rust_thumb_delay=0;
#else
    assert(!media_thumbnail_deferred());
#endif
    /* A cover requested while the radio was idle must give the radio back
     * when buffering, streaming or next-track prefetch starts. */
    native.jobs[4].pid=42;native.buffering=true;media_tick();
    assert(!native.jobs[4].pid);native.buffering=false;
    native.jobs[4].pid=43;native.stream.pid=8;media_tick();
    assert(!native.jobs[4].pid);native.stream.pid=0;
    native.jobs[4].pid=44;native.prefetch.pid=8;media_tick();
    assert(!native.jobs[4].pid);native.prefetch.pid=0;
    playing=cJSON_Parse("{\"id\":\"1\"}");
    assert(!media_offer("../1",MEDIA_PLAY)&&!media_offer("1",MEDIA_PLAY));
    /* Existing audio, both files missing. Do not advance past the final song
     * until both files have been attempted, even if publication was skipped. */
    int before=downloads;
    art=lrc=false;
    assert(batch_start(""));batch_tick();
    strcpy(reply,"page\t0\t1\n1\t12000\tExisting\tArtist\n");batch_tick();
    assert(batch.stage==CACHE_MEDIA&&batch.skipped==1&&downloads==before);
    assert(!strcmp(batch.status,"media"));
    assert(media_offer("1",MEDIA_PLAY)&&media.count==1);
    native.jobs[4].pid=12;strcpy(native.jobs[4].arg,"1");
    media_tick();assert(!media.pid);native.jobs[4].pid=0;
    native.stream.pid=88;media_tick();assert(!media.pid);native.stream.pid=0;
    media_tick();assert(media_writing("1",MEDIA_ART)&&!strcmp(verb,"ui-art")&&!strcmp(argument,"1"));
    batch_tick();assert(batch.running&&held);
    art=true;media_tick();
    assert(native.art_ready&&native.art_revision==1&&native.thumb_revision==1);
    assert(media_writing("1",MEDIA_LRC)&&!strcmp(verb,"ui-lyrics"));
    batch_tick();assert(batch.running&&held);
    lrc=true;media_tick();batch_tick();
    assert(!batch.running&&!held&&!media.count&&native.lyric_revision==1&&!strcmp(native.lrc,"[00:01]track 1"));
    /* Newly published audio, art already cached. A missing lyric never
     * increments the playlist audio failure count or retries forever. */
    lrc=false;
    assert(batch_start(""));batch_tick();
    strcpy(reply,"page\t0\t1\n9\t12000\tFresh\tArtist\n");batch_tick();batch_tick();batch_tick();
    assert(batch.stage==CACHE_MEDIA&&batch.saved==1);
    media_tick();assert(media_writing("9",MEDIA_LRC)&&!strcmp(argument,"9"));
    failures=1;media_tick();batch_tick();
    assert(!media.count&&batch.saved==1&&!batch.failed&&!strcmp(batch.status,"done"));
    /* A late prefetch completion must not change the current cover or LRC. */
    art=false;native.art_ready=false;native.lrc[0]=0;
    assert(media_offer("9",MEDIA_PLAY));media_tick();
    art=true;media_tick();lrc=true;media_tick();
    assert(!native.art_ready&&!*native.lrc&&native.lyric_revision==1&&native.art_revision==1);
    assert(native.thumb_revision==2&&!strcmp(native.thumb_id,"9"));
    /* Foreground fetch wins. Cancel only the playlist's ownership. */
    lrc=false;assert(media_offer("1",MEDIA_BATCH)&&media_offer("1",MEDIA_PLAY));
    native.jobs[2].pid=30;strcpy(native.jobs[2].arg,"1");media_tick();assert(!media.pid);
    media_stop(MEDIA_BATCH);assert(media.count==1);
    native.jobs[2].pid=0;lrc=true;media_tick();assert(!media.pid&&!media.count&&native.lyric_revision==2);
    art=false;
    assert(batch_start(""));batch_tick();
    strcpy(reply,"page\t0\t1\n1\t12000\tExisting\tArtist\n");batch_tick();media_tick();
    assert(media_writing("1",MEDIA_ART));batch_stop();
    assert(!media.pid&&!media.count&&!held&&!strcmp(batch.status,"cancelled"));
    bluetooth=true;assert(!media_offer("1",MEDIA_PLAY));bluetooth=false;
    offline=true;assert(media_offer("1",MEDIA_PLAY));media_tick();assert(!media.count&&!media.pid);offline=false;
    assert(media_offer("1",MEDIA_PLAY));media_tick();stall=true;
    clock_ms+=45001;media_tick();assert(!media.pid&&!media.count);stall=false;
    /* Skipping more tracks than the bounded queue must still prioritize the
     * last selection, and playback preemption must resume a missing part. */
    assert(media_offer("100",MEDIA_BATCH));
    for(int i=10;i<25;i++){char id[12];snprintf(id,sizeof(id),"%d",i);assert(media_offer(id,MEDIA_PLAY));}
    assert(media_offer("1",MEDIA_PLAY)&&media_waiting("100",MEDIA_ART));
    media_tick();assert(media_writing("1",MEDIA_ART));
    stall=true;native.buffering=true;media_tick();
    assert(!media.pid&&media_waiting("1",MEDIA_ART));
    stall=false;native.buffering=false;media_tick();assert(media_writing("1",MEDIA_ART));
    media_stop(MEDIA_PLAY|MEDIA_BATCH);assert(!media.count&&!media.pid);
    cJSON_Delete(playing);playing=NULL;
    puts("Companions: cache hit, final song, missing LRC, prefetch isolation, foreground dedup, stop, offline, timeout passed.");
}
int main(void){
    native.active=true;
    check_memory_pause();
    assert(!batch_start("../a"));assert(batch_start("91234"));assert(!batch_start("5"));
    batch_tick();assert(held&&!strcmp(verb,"ui-playlist")&&!strcmp(argument,"91234:0"));
    strcpy(reply,"page\t0\t22\n");
    for(int i=1;i<=20;i++)snprintf(reply+strlen(reply),sizeof(reply)-strlen(reply),"%d\t301\tSong\tArtist\n",i);
    batch_tick();assert(batch.skipped==1&&batch.total==22);
    batch_tick();assert(batch.stage==CACHE_AUDIO&&downloads==1);
    native.stream.pid=33;batch_tick();assert(cancelled==1&&!batch.job.pid&&batch.at==1);
    native.stream.pid=0;batch_tick();assert(downloads==2&&batch.stage==CACHE_AUDIO);
    failures=1;strcpy(err,"unavailable");batch_tick();assert(batch.failed==1);
    for(int i=0;i<80&&batch.offset<20;i++)batch_tick();
    assert(batch.saved==18&&!strcmp(argument,"91234:20"));
    strcpy(reply,"page\t20\t22\n21\t250\tTrack\tArtist\n");
    for(int i=0;i<8&&batch.running;i++)batch_tick();
    assert(!batch.running&&!held&&!strcmp(batch.status,"done")&&batch.saved==19&&batch.failed==2);
    cJSON *state=cJSON_CreateObject();batch_state(state);assert(cJSON_GetObjectItem(state,"batch"));cJSON_Delete(state);
    assert(batch_start(""));batch_tick();assert(!strcmp(verb,"ui-favorites")&&!strcmp(argument,"0"));
    strcpy(reply,"page\t0\t1\n../1\t90\tbad\tid\n");batch_tick();assert(!batch.running&&!strcmp(batch.status,"list-error"));
    assert(batch_start(""));batch_tick();strcpy(reply,"page\t0\t1\n55\t1\tvalid\tid\n");batch_tick();
    batch_tick();assert(batch.stage==CACHE_PUBLISH);batch_stop();assert(batch.stopping);
    batch_tick();assert(!batch.running&&batch.saved==1&&!strcmp(batch.status,"cancelled"));
    assert(batch_start(""));batch_tick();batch_tick();failures=1;strcpy(err,"insufficient_cache_space");batch_tick();
    assert(!batch.running&&!strcmp(batch.status,"space")&&!held);
    puts("All-page batch, skip, preemption, partial failure, invalid IDs, stop and disk-full passed.");
    check_companions();
    return 0;
}
