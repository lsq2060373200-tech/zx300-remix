/* SPDX-License-Identifier: MIT. POSIX adapter for one owned decoder.
 * Only publish a PID and descriptors after all setup has succeeded. */
#include "pcm4_mode_lease.h"
static struct pcm4_mode_lease decoder_mode_lease;
static unsigned decoder_mode_last;
static bool decoder_mode_blocked;
static bool decoder_mode_restored(unsigned generation){(void)generation;return true;}
static uint64_t decoder_power_deadline,decoder_power_next;
enum { DECODER_POWER_RECOVERY_MS=6000,DECODER_POWER_RETRY_MS=1000 };
static bool decoder_power_pending(void){
    return decoder_mode_lease.active||decoder_mode_blocked||native.pcm4_restore_idle;
}
static bool decoder_power_detached(void){
    return native.player<=0&&native.player_in<0&&native.player_out<0;
}
static bool decoder_power_hold(void){
    return decoder_power_pending()&&(!decoder_power_detached()||
           (decoder_power_deadline&&now()<decoder_power_deadline));
}
/* Only the reaped owner's controls may be reconciled. A competing PCM makes
 * this read-only. Failure keeps the lease but cannot keep the machine awake
 * forever: the automatic window is finite and only an explicit play retries. */
static bool decoder_power_attempt(void){
    if(!decoder_power_detached())return false;
    bool ok=true;
    if(decoder_mode_lease.active)
        ok=pcm4_mode_release(&decoder_mode_lease,decoder_mode_restored);
    if(ok&&native.pcm4_restore_idle){
        ok=!decoder_mode_lease.active&&pcm4_mode_read()==0&&lp_idle_all_closed()&&lp_idle_restore(1);
        if(ok)native.pcm4_restore_idle=false;
    }
    if(ok&&decoder_mode_blocked)ok=pcm4_mode_matches(0,1);
    decoder_mode_blocked=!ok;
    if(ok)decoder_power_deadline=decoder_power_next=0;
    else native.decoder_error=true;
    return ok;
}
static void decoder_power_tick(void){
    if(!decoder_power_pending()||!decoder_power_detached()||!decoder_power_deadline||
       now()>=decoder_power_deadline||now()<decoder_power_next)return;
    decoder_power_next=now()+DECODER_POWER_RETRY_MS;
    decoder_power_attempt();
}
static bool decoder_power_retry(void){
    if(!decoder_power_pending())return true;
    if(!decoder_power_detached())return false;
    decoder_power_deadline=now()+DECODER_POWER_RECOVERY_MS;
    decoder_power_next=now()+DECODER_POWER_RETRY_MS;
    bool ok=decoder_power_attempt();
    if(!ok)snprintf(native.message,sizeof(native.message),"音频电源状态尚未恢复，请停止 Sony 播放后再次点击播放");
    return ok;
}
static int decoder_send(const char *data,size_t size){
    if(!(native.session.pending&(1u<<PB_PAUSE))||!native.pause_generation)
        return (int)write(native.player_in,data,size);
    /* The barrier shares the atomic pipe write with pause. A late PCM open
     * or old status line cannot acknowledge this command generation. */
    char packet[160];
    if(size>=sizeof(packet)){errno=EMSGSIZE;return -1;}
    memcpy(packet,data,size);
    int n=snprintf(packet+size,sizeof(packet)-size,"pause-confirm %u\n",native.pause_generation);
    if(n<0||(size_t)n>=sizeof(packet)-size){errno=EMSGSIZE;return -1;}
    ssize_t sent=write(native.player_in,packet,size+(size_t)n);
    if(sent<0)return (int)sent;
    if((size_t)sent!=size+(size_t)n){errno=EIO;return -1;}
    return (int)size;
}
/* Keep fault counters for diagnosis, but never carry a power claim over a
 * PCM drop. Resume/seek must publish a fresh report from the decoder. */
static void decoder_clear_pcm_power(void){
    native.pcm_latency=0;
}
static void decoder_control(enum playback_command op,unsigned value){
    if(native.player<=0||native.player_in<0)return;
    if(playback_queue(&native.session,op,value)){
        if(op==PB_PAUSE||op==PB_SEEK)decoder_clear_pcm_power();
        if(op==PB_PAUSE){
            if(!++native.pause_generation)++native.pause_generation;
            native.pause_deadline=value?now()+PB_CONTROL_TIMEOUT:0;
        }
    }
}
/* The decoder normally restores its own idle state. If it died after
 * announcing PCM4, the parent may retry only after reaping that decoder. */
static void decoder_detach(void){
    native.pcm4_open=false;
#ifdef ZX_ANALYZER
    az_detach();
#endif
    if(native.player_in>=0)close(native.player_in);
    if(native.player_out>=0)close(native.player_out);
    native.player_in=native.player_out=-1;
    native.player=0;
    if(decoder_power_pending()){
        if(!decoder_power_deadline){
            decoder_power_deadline=now()+DECODER_POWER_RECOVERY_MS;
            decoder_power_next=now();
        }
        decoder_power_tick();
        if(decoder_power_pending())fprintf(stderr,"decoder_cleanup=pcm4_mode_unconfirmed\n");
    }
    decoder_clear_pcm_power();
    native.pipe_error_at=0;
    native.pause_generation=0;native.pause_deadline=0;
    native.buffering=false;
    native.tail_ready=false;
    playback_reset(&native.session);
}
static void decoder_retired_event(const char *line);
static void decoder_read_events(void (*consume)(const char *));
static void native_stop_decoder(void){
    /* SIGTERM wakes the decoder even when the command pipe is full. */
    native_cancel_timeout(&native.player,400);
    /* A cancelled decoder can still have a final close acknowledgement.
     * Consume only ownership records, never an old track's position/EOF. */
    decoder_read_events(decoder_retired_event);
    decoder_detach();
}
static bool native_prime_player(int fd){
    char command[96];
    int n=snprintf(command,sizeof(command),"seek %u\npause %d\n%s",native.start_seek,native.paused?1:0,
                   native.paused?"pause-confirm 1\n":"");
    if(n<=0||(size_t)n>=sizeof(command))return false;
    ssize_t sent;
    do {sent=write(fd,command,(size_t)n);} while(sent<0&&errno==EINTR);
    return sent==n;
}
static bool decoder_nonblocking(int fd){
    int flags=fcntl(fd,F_GETFL);
    return flags>=0&&fcntl(fd,F_SETFL,flags|O_NONBLOCK)==0;
}
static bool decoder_launch(void){
    if(native.player||native.player_in>=0||native.player_out>=0||
       decoder_mode_lease.active||decoder_mode_blocked)return false;
    int in[2]={-1,-1},out[2]={-1,-1};
    char volume[12];snprintf(volume,sizeof(volume),"%d",native.volume);
    if(pipe2(in,O_CLOEXEC)<0||pipe2(out,O_CLOEXEC)<0||
       !decoder_nonblocking(out[0])||!decoder_nonblocking(in[1])||!native_prime_player(in[1]))goto fail;
#ifdef ZX_ANALYZER
    int tap[2];az_pair(tap);
#endif
    pid_t pid=fork();
#ifdef ZX_ANALYZER
    if(!pid)az_pass(tap[1]);
    else{
        if(tap[1]>=0)close(tap[1]);
        if(pid<0){if(tap[0]>=0)close(tap[0]);}
        else{az_detach();az_fd=tap[0];}
    }
#endif
    if(pid<0)goto fail;
    if(!pid){
        /* The launcher's standard descriptors may have been closed at boot. */
        if(dup2(in[0],0)<0||dup2(out[1],1)<0||fcntl(0,F_SETFD,0)<0||fcntl(1,F_SETFD,0)<0)_exit(126);
        /* All pipe ends other than stdin/stdout are CLOEXEC. */
        execl(BASE "/network/cloud-player","cloud-player",native.stream_path,volume,(char*)NULL);
        _exit(127);
    }
    close(in[0]);close(out[1]);
    playback_reset(&native.session);
    native.player=pid;native.player_in=in[1];native.player_out=out[0];
    decoder_mode_last=0;
    native.pause_generation=native.paused?1:0;
    native.pause_deadline=native.paused?now()+PB_CONTROL_TIMEOUT:0;
    native.pcm_buffer_ms=native.pcm_xruns=native.pcm_suspends=0;
    native.pcm4_open=native.pcm4_restore_idle=native.pcm4_stalled=native.jack_lost=false;
    decoder_clear_pcm_power();
    native.ended=native.decoder_error=native.transport_lost=false;
    native.start_seek=0;native.message[0]=0;
    return true;
fail:
    for(int i=0;i<2;i++){
        if(in[i]>=0)close(in[i]);
        if(out[i]>=0)close(out[i]);
    }
    return false;
}
static bool decoder_pcm_flag(const cJSON *j,const char *name){
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(j,name);
    return cJSON_IsNumber(value)&&value->valuedouble==1;
}
static void decoder_pcm_event(const cJSON *j){
    const cJSON *claim=cJSON_GetObjectItemCaseSensitive(j,"pcm4PowerLease");
    if(cJSON_IsNumber(claim)){
        double value=claim->valuedouble;
        unsigned generation=value>=1&&value<=2147483647.0?(unsigned)value:0;
        const cJSON *mode=cJSON_GetObjectItemCaseSensitive(j,"modeBefore");
        bool valid=generation&&value==(double)generation&&
                   cJSON_IsNumber(mode)&&mode->valuedouble==0&&decoder_pcm_flag(j,"idleBefore");
        if(valid&&generation>decoder_mode_last&&!decoder_mode_lease.active&&
           pcm4_mode_adopt(&decoder_mode_lease,generation)){
            decoder_mode_last=generation;
            decoder_power_deadline=decoder_power_next=0;
            native.pcm4_restore_idle=false;
        }else if(!(valid&&decoder_mode_lease.active&&generation==decoder_mode_lease.generation)){
            decoder_mode_blocked=true;native.decoder_error=true;
        }
    }
    const cJSON *released=cJSON_GetObjectItemCaseSensitive(j,"pcm4PowerReleased");
    if(cJSON_IsNumber(released)&&decoder_mode_lease.active&&
       released->valuedouble==(double)decoder_mode_lease.generation){
        if(pcm4_mode_accept_release(&decoder_mode_lease,decoder_mode_lease.generation))
            native.pcm4_restore_idle=false;
    }
    if(cJSON_IsTrue(cJSON_GetObjectItem(j,"pcm4Open"))){
        native.pcm4_open=true;
        native.pcm4_restore_idle=!decoder_mode_lease.active&&decoder_pcm_flag(j,"idleBefore");
    }
    if(cJSON_IsTrue(cJSON_GetObjectItem(j,"pcm4Closed")))
        native.pcm4_open=native.pcm4_restore_idle=false;
}
static void decoder_retired_event(const char *line){
    cJSON *j=cJSON_ParseWithOpts(line,NULL,1);
    if(cJSON_IsObject(j))decoder_pcm_event(j);
    cJSON_Delete(j);
}
static void decoder_event(const char *line){
    cJSON *j=cJSON_ParseWithOpts(line,NULL,1);
    if(!cJSON_IsObject(j)){native.session.invalid++;cJSON_Delete(j);return;}
    decoder_pcm_event(j);
    cJSON *pause_ack=cJSON_GetObjectItemCaseSensitive(j,"pauseAck");
    if(native.pause_deadline&&native.paused&&!native.pcm4_open&&!decoder_mode_lease.active&&
       !decoder_mode_blocked&&cJSON_IsNumber(pause_ack)&&
       pause_ack->valuedouble==(double)native.pause_generation&&
       cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"pauseReady")))
        native.pause_deadline=0;
    if(cJSON_IsTrue(cJSON_GetObjectItem(j,"jackLost")))native.jack_lost=true;
    if(native.pcm4_open&&cJSON_IsTrue(cJSON_GetObjectItem(j,"pcm4Stalled")))native.pcm4_stalled=true;
    cJSON *elapsed=cJSON_GetObjectItem(j,"elapsed");
    if(cJSON_IsNumber(elapsed)&&elapsed->valuedouble>=0&&elapsed->valuedouble<=86400000&&
       !(native.session.pending&(1u<<PB_SEEK))){
        native.elapsed=(unsigned)elapsed->valueint;
        if(native.reconnect_deadline&&native.elapsed>native.reconnect_position+3000){
            native.reconnect_deadline=native.reconnect_after=0;
            native.reconnect_attempt=0;
        }
    }
    cJSON *buffer=cJSON_GetObjectItem(j,"buffering");
    if(cJSON_IsBool(buffer))native.buffering=cJSON_IsTrue(buffer);
    cJSON *tail=cJSON_GetObjectItem(j,"tailReady");
    if(cJSON_IsBool(tail))native.tail_ready=cJSON_IsTrue(tail);
    if(cJSON_IsTrue(cJSON_GetObjectItem(j,"transportError")))native.transport_lost=true;
    if(cJSON_IsNumber(cJSON_GetObjectItem(j,"pcmBufferMs"))){
        native.pcm_buffer_ms=nint(j,"pcmBufferMs");native.pcm_xruns=nint(j,"pcmXruns");
        native.pcm_suspends=nint(j,"pcmSuspends");
        bool live=native_pcm_live()&&!(native.session.pending&((1u<<PB_PAUSE)|(1u<<PB_SEEK)));
        native.pcm_latency=live&&decoder_pcm_flag(j,"pcmLatency");
    }
    if(nint(j,"sourceRate")>0){
        native.source_rate=nint(j,"sourceRate");native.source_bits=nint(j,"sourceBits");
        native.source_channels=nint(j,"sourceChannels");native.output_bits=nint(j,"outputBits");
    }
    if(cJSON_IsTrue(cJSON_GetObjectItem(j,"cacheError")))native.stream_failed=true;
    if(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"bufferTimeout")))
        native.session.buffer_timeout=true;
    if(cJSON_IsTrue(cJSON_GetObjectItem(j,"ended"))){
        native.ended=true;
        decoder_clear_pcm_power();
        if(cJSON_IsTrue(cJSON_GetObjectItem(j,"error")))native.decoder_error=true;
    }
    cJSON_Delete(j);
}
static void decoder_read_events(void (*consume)(const char *)){
    if(native.player_out<0)return;
    char data[1024];
    /* Bound work per service turn. The final drain runs after waitpid. */
    for(unsigned i=0;i<64;i++){
        ssize_t n=read(native.player_out,data,sizeof(data));
        if(n>0)playback_feed(&native.session,data,(size_t)n,consume);
        else if(n<0&&errno==EINTR)continue;
        else break;
    }
}
static void decoder_drain(void){decoder_read_events(decoder_event);}
