/* SPDX-License-Identifier: MIT. Included by the single-owner playback service. */
#ifdef NETEASE_KEEP_SONGS
/* The API worker holds the account lock while fetching a response. Keep the
 * first audio URL ahead of art, lyric and whole-liked-list requests. Only
 * retain an ID, never a pointer into the mutable queue or catalog window. */
static struct {
    char id[20];
    bool art,lyrics,like;
} companion;
static void native_companion_reset(void){memset(&companion,0,sizeof(companion));}
static bool native_song_local(void){
    const cJSON *s=native_song();
    return s&&*nstr(s,"localPath");
}
static void native_companion_begin(const char *id){
    native_companion_reset();
    snprintf(companion.id,sizeof(companion.id),"%s",id);
    companion.art=!native.art_ready;
    companion.lyrics=!*native.lrc;
    companion.like=true;
}
static bool native_companion_art_pending(void){
    return companion.art&&!native.art_ready&&!strcmp(companion.id,nstr(native_song(),"id"));
}
static void native_companion_liked(const char *id,bool liked){
    if(strcmp(id,nstr(native_song(),"id")))return;
    if(!strcmp(companion.id,id))companion.like=false;
    /* Jobs are reaped in slot order. A slow automatic read must never
     * overwrite a successful manual edit, even on the same service tick. */
    native_cancel(&native.jobs[3].pid);
    native.liked=liked;
}
static bool native_companion_ready(void){
    if(!native.active||native.clearing||native.waiting||native.buffering||
       native.download_recovering||native.output_resume||native.stream_failed||
       native.prefetch.pid||media.pid)return false;
    for(int i=0;i<5;i++)if(native.jobs[i].pid)return false;
    if(!native.player||!native.total||native_memory_busy())return false;
    if(!native.stream.pid)return native.received==native.total;
    int duration=nint(native_song(),"duration");
    if(duration<=0||native.elapsed>=(unsigned)duration)return false;
    /* Use published contiguous audio, never the sparse file's size. Leave
     * at least 8 s and 128 KiB to absorb a slow request or a bitrate spike. */
    uint64_t consumed=(uint64_t)native.total*native.elapsed/(unsigned)duration;
    uint64_t horizon=(uint64_t)native.received*(unsigned)duration/native.total;
    return native.received>=consumed+128u*1024u&&horizon>=native.elapsed+8000u;
}
#endif
static uint64_t native_art_retry_at(bool spawn_failure){
#ifdef ZX300_RUST_LITE
 unsigned delay=zx_cover_retry_ms(native.art_attempts,spawn_failure);
#else
 unsigned n=native.art_attempts;
 unsigned delay=n==0||n>=3?0:spawn_failure?3000:n==1?1500:5000;
#endif
 return delay?now()+delay:0;
}
static bool native_art_start(void){
 const char*id=nstr(native_song(),"id");
 if(native_song_local())return false;
 if(!native.active||!native_id(id)||native.jobs[1].pid||native.art_attempts>=3||native.art_ready)return false;
#ifdef NETEASE_KEEP_SONGS
 if(native_bluetooth()||media_waiting(id,MEDIA_ART)||native_memory_busy())return false;
 if(native.offline_only){
  char net[64];native_line("/tmp/zx300-pan-r22/status",net,sizeof(net));
  if(strcmp(net,"connected"))return false;
 }
#endif
 if(native.art_retry_at && now()<native.art_retry_at)return false;
#ifdef NETEASE_KEEP_SONGS
 /* Online requests already wait for the shared worker below. If a cached
  * track needs a repair, join its existing media queue instead of racing. */
 if(native.offline&&(media.pid||native.jobs[4].pid)){
  media_offer(id,MEDIA_PLAY);return false;
 }
 /* UI retries and the service retry timer must obey the same admission rule. */
 if(!native.offline&&!native_companion_ready()){
  if(!strcmp(id,companion.id)){companion.art=true;native.art_retry_at=0;}
  return false;
 }
 companion.art=false;
#endif
 native.art_attempts++;native.art_retry_at=0;native.art_last_attempt=now();
 bool ok=native_job_start(1,"art","ui-art",id,false);
 if(!ok)native.art_retry_at=native_art_retry_at(true);
 return ok;
}
#ifdef NETEASE_KEEP_SONGS
static void native_companion_tick(void){
    if(!companion.art&&!companion.lyrics&&!companion.like)return;
    const char *id=nstr(native_song(),"id");
    if(!native.active||native.clearing||native.offline||native.offline_only||
       strcmp(id,companion.id)){
        native_companion_reset();return;
    }
    if(!native_companion_ready()||native_bluetooth())return;
    if(companion.art){
        companion.art=false;
        if(!native.art_ready&&native_art_start())return;
    }
    if(companion.lyrics){
        companion.lyrics=false;
        if(!*native.lrc&&native_job_start(2,"lyrics","ui-lyrics",id,false))return;
    }
    if(companion.like){companion.like=false;native_lookup_like(id);}
}
#endif
