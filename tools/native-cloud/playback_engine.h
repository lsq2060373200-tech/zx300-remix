/* SPDX-License-Identifier: MIT. Service-thread owner of the worker, decoder,
 * retry timers and output handoff. Never advance a queue on EOF alone. */
static bool native_should_wake(void){
    if(decoder_power_pending())return decoder_power_hold();
    bool pause_pending=native.player>0&&((native.session.pending&(1u<<PB_PAUSE))||
                                      native.pause_deadline||native.pcm4_open);
    return native.active&&native_playback_pending()&&(!native.paused||pause_pending);
}
static enum playback_phase native_phase(void){
    if(!native.active)return PB_IDLE;
    if(native.download_recovering)return PB_RECOVERING;
    if(native.output_resume)return PB_SWITCHING;
    if(native.paused&&(native.player||native.waiting))return PB_PAUSED;
    if(native.waiting)return PB_STARTING;
    if(native.player)return native.buffering?PB_BUFFERING:PB_PLAYING;
    if(native.decoder_error||native.stream_failed)return PB_FAILED;
    return native.ended?PB_ENDED:PB_IDLE;
}
static const char *native_phase_name(void){
    static const char *const names[]={"idle","starting","playing","buffering","paused",
                                      "recovering","switching","failed","ended"};
    return names[native_phase()];
}

static void native_decoder_failure(const char *message){
    native.start_seek=native.elapsed;
    native.waiting=native.ended=native.transport_lost=false;
    native.decoder_error=true;
    native_stop_decoder();
    snprintf(native.message,sizeof(native.message),"%s",message);
}
static void native_stream_failure(const char *reason){
    native.stream_failed=true;
    native.output_resume=false;
    native_decoder_failure(native_error(reason));
    native_schedule_download_retry(reason);
}
static void native_poll_download(void){
    if(native.stream.pid<=0)return;
    int status;
    pid_t p=native_poll_child(native.stream.pid,&status);
    if(!p)return;
    native.stream.pid=0;
    if(p<0||!WIFEXITED(status)||WEXITSTATUS(status)!=0){
        char err[2048];native_read(native.stream.err,err,sizeof(err));
        native_stream_failure(err);
    }else{
        native.download_attempt=0;
        native.download_deadline=0;
    }
}

/* A worker is allowed to announce only the exact path assigned at spawn.
 * Never interpret an empty offline announcement as a pointer into a string. */
static bool native_announced(void){
    if(native.offline||native.announced)return true;
    if(strncmp(native.stream_path,NCACHE "/stream-",strlen(NCACHE "/stream-")))return false;
    char out[512];
    native_line(native.stream.out,out,sizeof(out));
    return !strncmp(out,"/CloudMusic/",12)&&
           !strcmp(out+12,native.stream_path+strlen(NCACHE "/"))&&
           !strchr(out+12,'/')&&!strstr(out+12,"..");
}
static void native_try_decoder(int progress){
    struct stat st;
    bool ready=progress>=0&&native.received&&(native.stream.pid||progress==1)&&native_announced();
#ifdef NETEASE_MUSIC_ROOT
    if(ready&&native.offline){
        int fd=library_local_path_valid(native.stream_path)?open(native.stream_path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC):library_open(native.stream_path);
        ready=fd>=0;
        if(fd>=0)close(fd);
    }else
#endif
    if(ready)ready=!lstat(native.stream_path,&st)&&S_ISREG(st.st_mode)&&st.st_size>0;
    if(!ready){
        if(native.stream.pid>0)return; /* producer may still be publishing */
        native.waiting=false;
        native.stream_failed=true;
        native_decoder_failure("音频文件未就绪，进度已保留，请重试");
        return;
    }
    native.waiting=false;
    native.announced=true;
    /* Even an initially paused child must run far enough to acknowledge
     * that it has released audio, before the system can suspend. */
    native_wake(native.active);
    if(!decoder_launch())native_decoder_failure("无法启动音频通道，进度已保留，请重试");
}
static void native_poll_decoder(void){
    if(native.player<=0)return;
    int status;
    pid_t p=native_poll_child(native.player,&status);
    /* Reap before draining so the final record cannot race a close. */
    decoder_drain();
    if(!p){
        if(decoder_mode_blocked){
            native_decoder_failure("音频电源租约不一致，已停止播放并保留进度");
            return;
        }
        if(native.player_in>=0&&playback_flush(&native.session,decoder_send,now())==PB_BROKEN){
            /* A decoder can close stdin just before publishing its final
             * status. Defer a broken pipe one turn until waitpid confirms. */
            if(!native.pipe_error_at)native.pipe_error_at=now()+250;
            if(now()>=native.pipe_error_at)
                native_decoder_failure("播放控制通道中断，进度已保留，请重试");
        }else native.pipe_error_at=0;
        return;
    }
    bool timed_out=native.session.buffer_timeout;
    decoder_detach();
    if(decoder_mode_blocked||decoder_mode_lease.active){
        native.waiting=native.ended=native.output_resume=false;
        native.decoder_error=true;native.start_seek=native.elapsed;
        snprintf(native.message,sizeof(native.message),"音频电源状态尚未恢复，请停止其他播放后重试");
        return;
    }
    if(native.stream_failed){
        native.transport_lost=false;native.start_seek=native.elapsed;native.ended=false;
        if(!native.download_recovering)
            snprintf(native.message,sizeof(native.message),"歌曲下载中断，进度已保留，请联网后继续");
    }else if(native.pcm4_stalled){
        native_decoder_failure("有线音频停止响应，已停止播放并保留进度");
    }else if(native.jack_lost){
        native_decoder_failure("请插入耳机");
    }else if(timed_out&&native.stream.pid>0&&!native.offline){
        /* FLAC may exhaust its read deadline before the service watchdog.
         * Reap the old producer before refreshing the URL. A bad checksum,
         * a local file or a retired decoder never takes this branch. */
        native_cancel(&native.stream.pid);
        native_stream_failure("audio_download_timeout\ndownload_retryable=1");
    }else if(native.transport_lost&&native_wireless_audio()){
        native_reconnect_audio();
    }else if(p<0||!WIFEXITED(status)||WEXITSTATUS(status)||!native.ended||native.decoder_error||native.transport_lost){
        native_decoder_failure("音频输出中断，进度已保留，请重试");
    }else if(native.index+1<cJSON_GetArraySize(native.queue)){
        native_play(native.index+1);
    }
}
static bool native_prefetch_due(unsigned elapsed,int duration){
    if(duration<=0||elapsed>=(unsigned)duration)return false;
    unsigned lead=(unsigned)duration/4;if(lead>30000)lead=30000;
    return (unsigned)duration-elapsed<=lead;
}
/* Only the published contiguous prefix is playable. Leave a time AND a
 * byte reserve for variable bitrate files. Use a lower stop threshold so
 * one small dip does not throw away an in-flight download. */
static bool native_prefix_reserve(unsigned received,unsigned total,unsigned elapsed,int duration,
                                  unsigned ms,unsigned bytes){
    if(!total||received>total||duration<=0||elapsed>=(unsigned)duration)return false;
    unsigned reserve=(unsigned)duration-elapsed;if(reserve>ms)reserve=ms;
    uint64_t horizon=(uint64_t)received*(unsigned)duration/total;
    uint64_t consumed=(uint64_t)total*elapsed/(unsigned)duration;
    return received>=consumed+bytes&&horizon>=elapsed+reserve;
}
static bool native_prefetch_buffered(int status,unsigned received,unsigned total,unsigned elapsed,int duration){
    if(status==1)return total&&received==total;
    return status==0&&native_prefix_reserve(received,total,elapsed,duration,10000,256u*1024u);
}
/* The first of two events wins: verified completion, or a safely buffered
 * final quarter (at most 30 s). A seek can leave the prefix behind while
 * the decoder has confirmed the whole remaining tail via its range map. */
static bool native_prefetch_ready(int status,unsigned received,unsigned total,unsigned elapsed,
                                  int duration,bool producer,bool tail_ready){
    if(!total||received>total||(duration>0&&elapsed>=(unsigned)duration))return false;
    if(status==1)return !producer&&native_prefetch_buffered(status,received,total,elapsed,duration);
    return status==0&&producer&&native_prefetch_due(elapsed,duration)&&
           (tail_ready||native_prefetch_buffered(status,received,total,elapsed,duration));
}
/* A completed, reaped prefetch has no writer. Recheck at point of use
 * (UI, stall, save, queue handoff), not at the keyboard polling rate. */
static bool native_prefetch_complete(void){
    return !native.prefetch.pid&&!native.prefetch_failed&&native.prefetch_status==1&&
           native.prefetch_total&&native.prefetch_received==native.prefetch_total;
}
static void native_refresh_prefetch(bool inspect){
    if(!inspect&&native_prefetch_complete())return;
    native.prefetch_status=native_stream_progress(native.prefetch_path,&native.prefetch_received,
                                                  &native.prefetch_total);
    if(native.prefetch_status==-1)native.prefetch_failed=true;
}
#ifdef ZX300_RUST_LITE
#include "rust-lite/policy.h"
/* Reuse only the UI counters during healthy playback. Reaping, watchdogs,
 * decoder range checks and explicit progress/commit requests stay live. */
static bool native_defer_progress(void){
    if(!native.start.polled_at||native.stream.pid<=0||!native_pcm_live()||
       native.waiting||native.buffering||native.offline||native.stream_failed||
       native.download_recovering||native.output_resume||native.session.pending||
       native.prefetch.pid||native.session.elapsed!=native.elapsed)return false;
    uint64_t age=now()-native.start.polled_at;
    if(age>=200)return false;
    return age<zx_stream_poll_ms(native.received,native.total,native.elapsed,nint(native_song(),"duration"));
}
#endif
static void native_playback_tick(void){
    decoder_power_tick();
    bool producer=native.stream.pid>0;
    native_poll_download();
    native_resume_output();
    native_download_recovery_tick();
    /* Read once more on producer exit, even if the previous publication
     * already reported every byte. A decoder launch (including a retry or
     * output switch) always checks the actual file. Never infer status 1
     * from a byte count. Save and UI paths perform their own checks. */
    int progress=-2;
    bool sample_progress=producer||native.stream.pid>0||native.waiting||native.stream_failed||
                         !native.total||native.received!=native.total;
#ifdef ZX300_RUST_LITE
    if(sample_progress&&native_defer_progress())sample_progress=false;
    else native.start.polled_at=0;
#endif
    if(sample_progress)
        progress=native_stream_progress(native.stream_path,&native.received,&native.total);
    native.start.holding=false;
    if(!native.offline&&native.stream.pid>0&&progress==0&&native.total){
        uint64_t sample=now();
        stream_measure(&native.start,sample,native.received);
#ifdef ZX300_RUST_LITE
        native.start.polled_at=sample;
#endif
        if(native.waiting&&!native.start_seek&&!native.elapsed&&native.received&&native_announced()){
            native.announced=true;
            if(!native.start.timing){
                native.start.timing=true;
                native.start.playable_at=sample;
                native.start.flac=native_flac_prefix(native.stream_path);
            }
            native.start.holding=stream_hold(&native.start,sample,native.received,native.total,
                                              nint(native_song(),"duration"));
        }
    }
    if(native.waiting&&!native.start.holding)native_try_decoder(progress);
    native_poll_decoder();
    if(native.player>0&&native.paused&&native.pause_deadline&&now()>=native.pause_deadline)
        native_decoder_failure("暂停未能完成，已停止音频通道并保留进度");
    enum playback_phase phase=native_phase();
    if(playback_stalled(&native.session,now(),phase,native.elapsed,native.received)){
        if((phase==PB_STARTING||phase==PB_BUFFERING)&&native.stream.pid>0){
            native_cancel(&native.stream.pid);
            native_stream_failure("audio_download_timeout\ndownload_retryable=1");
        }else native_decoder_failure("播放长时间无进度，已停止并保留位置");
    }
    native_wake(native_should_wake());
    native_trace_tick();
}
