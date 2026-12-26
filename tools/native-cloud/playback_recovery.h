/* SPDX-License-Identifier: MIT. Recovery preserves the current song and its
 * playback position. Only a full stop discards the stream and retry budget. */
static void native_stop_audio(void){
 native.start=(struct stream_start){0};
 native.download_recovering=false;native.download_retry_at=native.download_deadline=0;native.download_attempt=0;
 native.output_resume=false;native.start_seek=0;native.transport_lost=false;native.reconnect_deadline=native.reconnect_after=0;native.reconnect_attempt=0;
 native_save_audio(native.stream_path,native_song(),0);
 native_stop_decoder();native_cancel(&native.stream.pid);native_wake(decoder_power_hold());
 native.announced=native.ended=false;native.decoder_error=decoder_mode_blocked;
 native.buffering=false;native.waiting=false;native.paused=false;native.received=native.total=0;native.stream_failed=false;
 if(native.offline)native.stream_path[0]=0;else native_remove_stream(native.stream_path);native.offline=false;
}
static void native_suspend_output(void){
 native.output_resume=native.active&&native_song()&&native_playback_pending();
 native.download_recovering=false;native.download_retry_at=native.download_deadline=0;native.download_attempt=0;
 native.transport_lost=false;native.reconnect_deadline=native.reconnect_after=0;native.reconnect_attempt=0;
 native.start_seek=native.elapsed;native.output_deadline=now()+60000;
 native_stop_decoder();native.waiting=false;native.ended=false;
 native_wake(decoder_power_pending()?decoder_power_hold():(native.output_resume&&!native.paused));
}
static bool native_output_ready(void){
 if(native_bluetooth())return true;
 return true;
}
static void native_resume_output(void){
 if(!native.output_resume||native.download_recovering)return;
 if(now()>=native.output_deadline){
  native.output_resume=false;native.paused=true;native.decoder_error=true;
  snprintf(native.message,sizeof(native.message),"输出设备尚未就绪，歌曲进度已保留，请重新连接设备");return;
 }
 if(native.jobs[0].pid||now()<native.reconnect_after||!native_output_ready())return;
 if(native.stream_failed&&!native.offline){
  if(native_bluetooth()){native.output_resume=false;native.paused=true;snprintf(native.message,sizeof(native.message),"当前歌曲缓存未完成，无法通过原厂蓝牙续播");return;}
  char net[64];native_line("/tmp/zx300-pan-r22/status",net,sizeof(net));if(strcmp(net,"connected"))return;
  native_cancel(&native.stream.pid);native_remove_stream(native.stream_path);
  native.received=native.total=0;native.reconnect_after=now()+1000;
  if(!native_start_stream(&native.stream,native.stream_path,sizeof(native.stream_path),nstr(native_song(),"id"),"stream"))return;
  native.stream_failed=false;
 }
 native.output_resume=false;native.waiting=true;native.message[0]=0;
}
static void native_reconnect_audio(void){
 if(!native.active||!native_bluetooth()||!native.transport_lost)return;
 uint64_t t=now();if(!native.reconnect_deadline){native.reconnect_deadline=t+60000;native.reconnect_attempt=0;}
 native.transport_lost=false;native.ended=false;native.waiting=false;native.start_seek=native.elapsed;
 if(t>=native.reconnect_deadline){native.output_resume=false;native.paused=true;snprintf(native.message,sizeof(native.message),"蓝牙重连超时，进度已保留，请重新连接耳机");return;}
 unsigned delay=1000u<<(native.reconnect_attempt<3?native.reconnect_attempt:3);native.reconnect_attempt++;
 native.reconnect_after=t+delay;native.output_deadline=native.reconnect_deadline;native.output_resume=true;native.reconnect_position=native.elapsed;
 fprintf(stderr,"audio_reconnect attempt=%u delay_ms=%u position_ms=%u\n",native.reconnect_attempt,delay,native.elapsed);
 snprintf(native.message,sizeof(native.message),"蓝牙连接中断，正在重连并保留播放进度…");
}
/* Worker retries keep partial bytes; this second layer refreshes an expired
 * URL / failed metadata job and restarts only the decoder at the saved time. */
static bool native_schedule_download_retry(const char*error){
 if(!native.active||native.offline||native.offline_only||native_bluetooth()||
    !strstr(error,"download_retryable=1"))return false;
 uint64_t t=now();if(!native.download_deadline)native.download_deadline=t+180000;
 if(native.download_attempt>=3||t>=native.download_deadline){native.download_recovering=false;snprintf(native.message,sizeof(native.message),"网络恢复超时，歌曲进度已保留，请检查热点后继续");return false;}
 unsigned delays[]={2000,5000,10000};unsigned delay=delays[native.download_attempt++];
 native.download_retry_at=t+delay;native.download_recovering=true;native.start_seek=native.elapsed;native.ended=false;
 fprintf(stderr,"download_recover attempt=%u delay_ms=%u position_ms=%u\n",native.download_attempt,delay,native.elapsed);
 snprintf(native.message,sizeof(native.message),"下载暂时中断，正在自动重试…");return true;
}
static void native_download_recovery_tick(void){
 if(!native.download_recovering||native.player||native.stream.pid||native.paused)return;
 if(now()>=native.download_deadline){native.download_recovering=false;snprintf(native.message,sizeof(native.message),"网络恢复超时，歌曲进度已保留，请检查热点后继续");return;}
 if(now()<native.download_retry_at||(native.jobs[0].pid&&!strcmp(native.jobs[0].kind,"audio-output"))||!native_output_ready())return;
 char net[64];native_line("/tmp/zx300-pan-r22/status",net,sizeof(net));if(strcmp(net,"connected"))return;
 native_remove_stream(native.stream_path);native.received=native.total=0;
 if(!native_start_stream(&native.stream,native.stream_path,sizeof(native.stream_path),nstr(native_song(),"id"),"stream")){
  native.download_recovering=false;native_schedule_download_retry("download_retryable=1");return;
 }
 native.download_recovering=false;native.output_resume=false;native.transport_lost=false;
 native.reconnect_deadline=native.reconnect_after=0;native.reconnect_attempt=0;
 native.stream_failed=false;native.waiting=true;native.ended=false;
 snprintf(native.message,sizeof(native.message),"正在恢复下载，将从原进度继续播放…");
}
