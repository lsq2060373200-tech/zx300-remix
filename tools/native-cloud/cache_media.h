/* SPDX-License-Identifier: MIT. NetEase companion files. The audio publisher
 * never waits for HTTP or holds its library lock while fetching artwork/LRC. */
enum media_part { MEDIA_ART=1, MEDIA_LRC=2 };
enum media_owner { MEDIA_PLAY=1, MEDIA_BATCH=2 };
struct media_request {char id[20];unsigned missing,owners;};
static struct {
    struct media_request queue[8];
    unsigned count,part;
    pid_t pid;
    uint64_t started;
} media;

static bool media_present(const char *id,unsigned part){
    return part==MEDIA_ART?media_cover(id):media_lyrics(id,NULL,0);
}
static inline bool media_writing(const char *id,unsigned part){
    return media.pid&&media.part==part&&!strcmp(media.queue[0].id,id);
}
static bool media_waiting(const char *id,unsigned part){
    for(unsigned i=0;i<media.count;i++)
        if(!strcmp(media.queue[i].id,id))return (media.queue[i].missing&part)!=0;
    return false;
}
static void media_remove(unsigned i);
static bool media_current(const char *id){
    cJSON *song=native_song();
    return song&&!strcmp(id,nstr(song,"id"));
}
static bool media_offer(const char *id,unsigned owner){
    if(!native.active||native.clearing||!native_id(id))return false;
    for(unsigned i=0;i<media.count;i++)if(!strcmp(media.queue[i].id,id)){
        media.queue[i].owners|=owner;
        return true;
    }
    unsigned missing=(media_cover(id)?0:MEDIA_ART)|(media_lyrics(id,NULL,0)?0:MEDIA_LRC);
    if(!missing)return false;
    /* Leave a slot for the single in-progress playlist entry. Under rapid
     * skipping discard only an unstarted, non-current opportunistic entry. */
    if(media.count>=sizeof(media.queue)/sizeof(media.queue[0])-(owner!=MEDIA_BATCH)){
        unsigned i=1;
        while(i<media.count&&(media.queue[i].owners!=MEDIA_PLAY||media_current(media.queue[i].id)))i++;
        if(i>=media.count)return false;
        media_remove(i);
    }
    struct media_request *r=&media.queue[media.count++];
    snprintf(r->id,sizeof(r->id),"%s",id);
    r->missing=missing;r->owners=owner;
    return true;
}
static void media_release_worker(void){
    if(media.pid)native_cancel_timeout(&media.pid,2);
    unlink(NROOT "/media.out");unlink(NROOT "/media.err");
    media.part=0;
}
static void media_remove(unsigned i){
    if(!i&&media.pid)media_release_worker();
    media.count--;
    memmove(media.queue+i,media.queue+i+1,(media.count-i)*sizeof(media.queue[0]));
}
static void media_stop(unsigned owners){
    for(unsigned i=media.count;i>0;i--){
        media.queue[i-1].owners&=~owners;
        if(!media.queue[i-1].owners)media_remove(i-1);
    }
}
static void media_notify(const char *id,unsigned part){
    bool current=media_current(id);
    if(part==MEDIA_ART){
        /* A thumbnail may finish after the same song joined the playlist.
         * Its one verified publication satisfies both owners. */
        for(unsigned i=0;i<media.count;i++)
            if(!strcmp(media.queue[i].id,id))media.queue[i].missing&=~MEDIA_ART;
        snprintf(native.thumb_id,sizeof(native.thumb_id),"%s",id);native.thumb_revision++;
        if(current&&!native.art_ready){
            native.art_ready=true;native.art_retry_at=0;native.art_revision++;
        }
    }else if(current&&!*native.lrc&&media_lyrics(id,native.lrc,sizeof(native.lrc))){
        native.lyric_revision++;
    }
}
static bool media_foreground(const char *id,unsigned part){
    /* Slot 4 may predate the media offer. Serialize across different IDs,
     * too, without delaying a lyrics-only request for another song. */
    if(part==MEDIA_ART)return native.jobs[1].pid||native.jobs[4].pid;
    return native.jobs[2].pid&&!strcmp(native.jobs[2].arg,id);
}
/* One low-priority image transfer, even when a large catalog has no covers
 * yet. Do not let a previously accepted thumbnail stall a later audio read. */
static bool media_audio_busy(void){
    return native.waiting||native.buffering||native.stream.pid||native.prefetch.pid||
           native.download_recovering||native.output_resume||native.jobs[0].pid;
}
static bool media_thumbnail_busy(void){
    return native.jobs[4].pid||native.jobs[1].pid||native.jobs[2].pid||media.count||
           native.clearing||media_audio_busy()||native_memory_busy();
}
/* Called after media_thumbnail_busy has refreshed the shared sample. A
 * local hit needs no downloader, and is never subject to this timer. */
static inline bool media_thumbnail_deferred(void){
#ifdef ZX300_RUST_LITE
    return rust_thumb_delay==UINT32_MAX||
           (native.thumb_started&&now()-native.thumb_started<rust_thumb_delay);
#else
    return false;
#endif
}
static void media_tick(void){
    bool yield=media_audio_busy();
    if(native.jobs[4].pid&&(yield||native.clearing||!native.active))
        native_cancel_timeout(&native.jobs[4].pid,2);
    if(!media.count)return;
    if(!native.active||native.clearing){
        media_stop(MEDIA_PLAY|MEDIA_BATCH);return;
    }
    struct media_request *r=media.queue;
    if(media.pid){
        int status=0;
        pid_t done=native_poll_child(media.pid,&status);
        if(!done&&now()-media.started<45000){
            if(yield)media_release_worker();
            return;
        }
        unsigned part=media.part;
        if(done)media.pid=0;
        media_release_worker();
        /* A missing lyric or a bad image never invalidates the audio. Limit
         * each part to one attempt per offer, even when the worker times out. */
        if(media_present(r->id,part))media_notify(r->id,part);
        r->missing&=~part;
    }
    if(!r->missing){media_remove(0);return;}
    if(yield||native_memory_busy())return;
    /* A quick skip through the cached list should service the audible track
     * first. A preempted request keeps its unfinished parts in the queue. */
    for(unsigned i=1;i<media.count;i++)if(media_current(r[i].id)){
        struct media_request next=r[i];
        memmove(r+1,r,i*sizeof(*r));*r=next;break;
    }
    char net[64];native_line("/tmp/zx300-pan-r22/status",net,sizeof(net));
    if(strcmp(net,"connected")){media_stop(MEDIA_PLAY|MEDIA_BATCH);return;}
    /* Recheck after any foreground worker. The existing verbs publish by
     * rename and use the same per-song .new names, so writers must not race. */
    for(unsigned part=MEDIA_ART;part<=MEDIA_LRC;part<<=1){
        if(!(r->missing&part))continue;
        if(media_foreground(r->id,part))return;
        if(media_present(r->id,part)){
            media_notify(r->id,part);r->missing&=~part;continue;
        }
        pid_t p=native_spawn(BASE "/network/worker.sh",part==MEDIA_ART?"ui-art":"ui-lyrics",
                             r->id,NROOT "/media.out",NROOT "/media.err");
        if(p>0){media.pid=p;media.started=now();media.part=part;return;}
        r->missing&=~part;
    }
    media_remove(0);
}
