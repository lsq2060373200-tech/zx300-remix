/* SPDX-License-Identifier: MIT
 * Private loopback native UI service, included by the ZX300 launcher.
 * All commands map to fixed executable/verb pairs. Never executes client code.
 */
#include "cJSON.h"
#include "qrcodegen.h"
#include "headphone_name.h"
#include "../pan/network_time.h"
#include <strings.h>
#ifndef NPHONE
#define NPHONE "/data/rockbox-zx300/network/phone"
#endif
#ifndef NPHONEINFO
#define NPHONEINFO "/data/rockbox-zx300/network/phone-info"
#endif
#ifndef WIFI_CONF
#define WIFI_CONF "/data/wifi-zx300/wpa.conf"
#endif
#ifndef NROOT
#define NROOT "/tmp/zx300-native-cloud"
#endif
#ifndef NCACHE
#define NCACHE "/contents/.astrapod-zx300/cloud"
#ifndef NETEASE_MUSIC_ROOT
#define NETEASE_MUSIC_ROOT "/contents/MUSIC"
#endif
#endif
#define NETEASE_KEEP_SONGS 1
#include "account_session.h"
static struct account_session cloud_login;
static bool restore_blocked;
static void native_open_account(void){
 /* Once per open, never on the polling or audio paths. Do not promote the
  * saved hint to a verified account or clear an earlier server rejection. */
 int fd=open("/data/rockbox-zx300/cloud-account/cookies.txt",O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
 if(fd<0){if(errno==ENOENT)cloud_login.saved=false;return;}
 struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)){close(fd);return;}
 FILE *fp=fdopen(fd,"r");if(!fp){close(fd);return;}
 bool saved=account_cookie_present(fp);if(!ferror(fp))cloud_login.saved=saved;
 fclose(fp);
}
static bool local_lyrics_read(const char*,char*,size_t);
static bool local_lyrics_save_file(const char*,const char*);
static cJSON *local_source_info(const char*);
static bool local_cover_install(const char*,const char*);
#include "playback_service.h"
#include "cache_delete.h"
#include "local_music.h"
static void native_lookup_like(const char *id){native_job_start(3,"liked","ui-liked",id,false);}
static bool native_can_forget_phone(const char *phone){
 /* A paused local decoder can remain open. No active network producer,
  * output handoff or pending pause may race the controller shutdown. */
 if(!native.active||native.hold||native.clearing||native.jobs[0].pid||
    batch.running||batch.job.pid||media.pid||native.stream.pid||native.prefetch.pid||
    native.waiting||native.buffering||native.output_resume||native.download_recovering||
    native.transport_lost||native_should_wake())return false;
 if(strlen(phone)!=17)return false;
 char peer[18];memcpy(peer,phone,sizeof(peer));
 return headphone_address(peer)&&strcmp(peer,"00:00:00:00:00:00")&&strcmp(peer,"FF:FF:FF:FF:FF:FF");
}
static bool native_wifi_write(const char *path,const char *data,size_t len){
 char tmp[512];if(strlen(path)+8>sizeof(tmp))return false;
 snprintf(tmp,sizeof(tmp),"%s.new",path);
 int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return false;
 size_t off=0;bool ok=true;
 while(off<len){
  ssize_t n=write(fd,data+off,len-off);
  if(n<0&&errno==EINTR)continue;
  if(n<=0){ok=false;break;}
  off+=(size_t)n;
 }
 if(close(fd)||!ok){unlink(tmp);return false;}
 if(rename(tmp,path)){unlink(tmp);return false;}
 return true;
}
static bool native_wifi_quote(const char *in,char *out,size_t cap){
 if(!in)return false;size_t used=0;
 for(const unsigned char *p=(const unsigned char*)in;*p;p++){
  if(*p<0x20||*p==0x7f)return false;
  if(*p=='"'||*p=='\\'){
   if(used+2>=cap)return false;out[used++]='\\';out[used++]=(char)*p;
  }else{
   if(used+1>=cap)return false;out[used++]=(char)*p;
  }
 }
 out[used]=0;return true;
}
static bool native_wifi_save(const char *ssid,const char *password,bool have_password){
 if(!ssid||!*ssid||strlen(ssid)>32)return false;
 for(const unsigned char *p=(const unsigned char*)ssid;*p;p++)if(*p<0x20||*p==0x7f)return false;
 if(have_password&&password&&*password&&(strlen(password)<8||strlen(password)>63))return false;
 char quoted_ssid[160],quoted_password[384]={0};
 if(!native_wifi_quote(ssid,quoted_ssid,sizeof(quoted_ssid)))return false;
 if(have_password&&password&&*password&&!native_wifi_quote(password,quoted_password,sizeof(quoted_password)))return false;
 if(have_password){
  char config[1024];int n;
  if(password&&*password)
   n=snprintf(config,sizeof(config),"ctrl_interface=/tmp/cinder-wifi/ctrl\nupdate_config=1\nnetwork={\n    ssid=\"%s\"\n    psk=\"%s\"\n}\n",quoted_ssid,quoted_password);
  else
   n=snprintf(config,sizeof(config),"ctrl_interface=/tmp/cinder-wifi/ctrl\nupdate_config=1\nnetwork={\n    ssid=\"%s\"\n    key_mgmt=NONE\n}\n",quoted_ssid);
  if(n<=0||(size_t)n>=sizeof(config)||!native_wifi_write(WIFI_CONF,config,(size_t)n))return false;
 }
 char phone[96],info[192];int pn=snprintf(phone,sizeof(phone),"%s\n",ssid),in=snprintf(info,sizeof(info),"%s\n%s\n",ssid,ssid);
 if(pn<=0||(size_t)pn>=sizeof(phone)||in<=0||(size_t)in>=sizeof(info))return false;
 if(!native_wifi_write(NPHONE,phone,(size_t)pn)||!native_wifi_write(NPHONEINFO,info,(size_t)in))return false;
 return true;
}
static void native_wifi_display_name(const char *peer,char *out,size_t cap){
 out[0]=0;if(!peer||!*peer)return;
 FILE *f=fopen(NPHONEINFO,"r");if(!f)return;
 char first[256],second[256];
 if(fgets(first,sizeof(first),f)&&fgets(second,sizeof(second),f)){
  first[strcspn(first,"\r\n")]=0;second[strcspn(second,"\r\n")]=0;
  if(!strcmp(first,peer))snprintf(out,cap,"%s",second);
 }
 fclose(f);
}
static bool native_confirm_phone(const cJSON *j,const char *arg){
 if(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"confirm"))||!native_can_forget_phone(arg))return false;
#ifndef ZX300_NO_WILIWILI
 if(!access("/tmp/zx300-wiliwili/active",F_OK))return false;
#endif
 if(!access("/tmp/zx300-launch-session",F_OK)||
    !access("/tmp/zx300-sony-dispatch.lock",F_OK)||(!native.player&&!audio_idle()))return false;
 /* Bind confirmation to the selected peer. The controller checks again
  * under its lock before removing the selection. */
 char selected[64];native_line(NPHONE,selected,sizeof(selected));
 return !strcasecmp(selected,arg);
}
/* The launcher owns the strings and queue until this response is printed
 * and deleted, before another command or tick can mutate playback state. */
static bool native_status_text(cJSON *state,const char *key,const char *text){
 cJSON *ref=cJSON_CreateStringReference(text);
 if(cJSON_AddItemToObjectCS(state,key,ref))return true;
 cJSON_Delete(ref);return false;
}
#ifdef ZX300_RUST_LITE
/* Allocate scratch only when publishing a changed lyric. The legacy string
 * stays authoritative if an index cannot be generated or allocated. */
static __attribute__((noinline)) void native_status_cues(cJSON *j){
 char buf[12800];
 if(zx_lyric_index(native.lrc,strlen(native.lrc),buf,sizeof(buf)))
  cJSON_AddRawToObject(j,"lyricCues",buf);
}
#endif
static void native_status_quality(cJSON *j,bool incremental){
#ifdef ZX300_RUST_LITE
 /* Only reuse trusted, serialized display metadata. A missing or late
  * quality publication is retried on every poll until it actually exists. */
 static struct zx_quality_key key;
 static char json[1024];
 bool remember=incremental&&native.active&&native.stream_path[0];
 if(remember&&zx_quality_reuse(&key,now(),native.lyric_revision,native.queue_revision,
                               native.stream_path,strlen(native.stream_path))&&json[0]){
  cJSON_AddRawToObject(j,"sourceQuality",json);return;
 }
 json[0]=0;
#else
 (void)incremental;
#endif
 cJSON *q=native_source_info(native.stream_path,nstr(native_song(),"id"));
 if(!q)return;
#ifdef ZX300_RUST_LITE
 if(remember&&cJSON_IsObject(q)&&!cJSON_PrintPreallocated(q,json,sizeof(json),false))json[0]=0;
#endif
 if(!cJSON_AddItemToObject(j,"sourceQuality",q))cJSON_Delete(q);
}
#ifndef CLOUD_LYRIC_SIZE_FILE
#define CLOUD_LYRIC_SIZE_FILE "/data/rockbox-zx300/cloud-lyric-size"
#endif
static int native_lyric_size_cache=-1;
static int native_lyric_size(void){
 if(native_lyric_size_cache>=28)return native_lyric_size_cache;
 int value=42;
 int fd=open(CLOUD_LYRIC_SIZE_FILE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd>=0){
  char b[16]={0};ssize_t n=read(fd,b,sizeof(b)-1);close(fd);
  if(n>0){char*end;long parsed=strtol(b,&end,10);if(end&&!*end&&parsed>=28&&parsed<=60)value=(int)parsed;}
 }
 native_lyric_size_cache=value;
 return value;
}
static bool native_lyric_size_store(int value){
 if(value<28)value=28;
 if(value>60)value=60;
 char tmp[256];
 snprintf(tmp,sizeof(tmp),"%s.tmp.%ld",CLOUD_LYRIC_SIZE_FILE,(long)getpid());
 int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd<0)return false;
 char line[16];int n=snprintf(line,sizeof(line),"%d\n",value);
 bool ok=n>0&&write(fd,line,(size_t)n)==n&&!fsync(fd);
 if(close(fd))ok=false;
 if(!ok||rename(tmp,CLOUD_LYRIC_SIZE_FILE)){unlink(tmp);return false;}
 native_lyric_size_cache=value;
 return true;
}
static cJSON*native_status(bool result,bool lyrics,const uint32_t *queue_cursor){
 cJSON*j=cJSON_CreateObject();char net[64],phone[64];native_line("/tmp/zx300-pan-r22/status",net,sizeof(net));native_line(NPHONE,phone,sizeof(phone));
 cJSON_AddBoolToObject(j,"canForgetPhone",native_can_forget_phone(phone));
 struct stat off;bool request_off=stat("/tmp/zx300-pan-r22/sony-off-request",&off)==0&&time(NULL)>=off.st_mtime&&time(NULL)-off.st_mtime<15;
 cJSON_AddBoolToObject(j,"sonyPowerOffRequested",request_off);
 cJSON_AddBoolToObject(j,"clockNeedsSync",!network_clock_ready(time(NULL)));
 cJSON_AddBoolToObject(j,"savedAccount",cloud_login.saved);
 cJSON_AddBoolToObject(j,"accountExpired",cloud_login.expired);
 cJSON_AddBoolToObject(j,"restoreBlocked",restore_blocked&&!strcmp(native.kind,"restore-network"));
 cJSON_AddStringToObject(j,"audioOutput",native_output());cJSON_AddBoolToObject(j,"panOwned",native_pan_owned());
 cJSON_AddBoolToObject(j,"panAudioAvailable",access(BASE "/network/client-audio",X_OK)==0);
 char audio_status[80];native_line("/tmp/zx300-pan-r22/audio-status",audio_status,sizeof(audio_status));audio_status[strcspn(audio_status," ")]=0;
 cJSON_AddStringToObject(j,"panAudioStatus",native_pan_audio()&&native_pan_owned()?audio_status:"");
 char headphone[256];headphone_name("/data/rockbox-zx300/network/headphone","/data/rockbox-zx300/network/headphone-info","/tmp/zx300-pan-r22/scan.log",headphone,sizeof(headphone));
 cJSON_AddStringToObject(j,"headphoneName",headphone);
 char phone_name[256];
 if(native_can_forget_phone(phone))headphone_name(NPHONE,"/data/rockbox-zx300/network/phone-info","/tmp/zx300-pan-r22/scan.log",phone_name,sizeof(phone_name));
 else native_wifi_display_name(phone,phone_name,sizeof(phone_name));
 cJSON_AddStringToObject(j,"phoneName",phone_name);
 cJSON_AddStringToObject(j,"quality",native_quality());native_status_quality(j,queue_cursor!=NULL);
 cJSON_AddStringToObject(j,"downloadFolder",library_download_current());
 cJSON_AddStringToObject(j,"localFolder",library_local_current());
 cJSON_AddBoolToObject(j,"autoCache",native_auto_cache_enabled());cJSON_AddBoolToObject(j,"nextCache",native_next_cache_enabled());
 cJSON_AddStringToObject(j,"playMode",native_play_mode_name());
 cJSON_AddNumberToObject(j,"lyricSize",native_lyric_size());
 cJSON_AddBoolToObject(j,"lyricPending",native.jobs[2].pid!=0);
 cJSON_AddNumberToObject(j,"sourceRate",native.source_rate);cJSON_AddNumberToObject(j,"sourceBits",native.source_bits);cJSON_AddNumberToObject(j,"sourceChannels",native.source_channels);cJSON_AddNumberToObject(j,"outputBits",native.output_bits);
 cJSON_AddNumberToObject(j,"pcmBufferMs",native.pcm_buffer_ms);
 cJSON_AddNumberToObject(j,"pcmXruns",native.pcm_xruns);cJSON_AddNumberToObject(j,"pcmSuspends",native.pcm_suspends);
 bool pcm_live=native_pcm_live();
 cJSON_AddBoolToObject(j,"pcmLatency",pcm_live&&native.pcm_latency);
 cJSON_AddBoolToObject(j,"pcm4Open",native.pcm4_open);
 cJSON_AddBoolToObject(j,"pcm4Stalled",native.pcm4_stalled);
 cJSON_AddBoolToObject(j,"active",native.active);cJSON_AddBoolToObject(j,"hold",native.hold);cJSON_AddBoolToObject(j,"busy",native.jobs[0].pid!=0||native.output_resume);cJSON_AddBoolToObject(j,"outputSwitching",native.output_resume);cJSON_AddBoolToObject(j,"audioReconnecting",native.output_resume&&native.reconnect_deadline!=0);
 cJSON_AddBoolToObject(j,"downloadRecovering",native.download_recovering);cJSON_AddNumberToObject(j,"downloadAttempt",native.download_attempt);
 cJSON_AddBoolToObject(j,"thumbnailBusy",batch.running||media_thumbnail_busy()||media_thumbnail_deferred());cJSON_AddStringToObject(j,"thumbnailId",native.thumb_id);cJSON_AddNumberToObject(j,"thumbnailRevision",native.thumb_revision);
 cJSON_AddBoolToObject(j,"autoConnect",!native_bluetooth()&&access("/data/rockbox-zx300/network/autoconnect",F_OK)==0);cJSON_AddStringToObject(j,"network",net);cJSON_AddStringToObject(j,"phone",phone);cJSON_AddStringToObject(j,"message",native.message);
 cJSON_AddNumberToObject(j,"revision",native.revision);cJSON_AddStringToObject(j,"kind",native.kind);
 cJSON_AddNumberToObject(j,"statusDelta",1);
 if((result&&!native_status_text(j,"result",native.result))||
    (lyrics&&!native_status_text(j,"lyrics",native.lrc))){cJSON_Delete(j);return NULL;}
#ifdef ZX300_RUST_LITE
 if(lyrics&&native.active&&native.lrc[0])native_status_cues(j);
#endif
 cJSON_AddNumberToObject(j,"qrSize",native.qr_size);cJSON_AddStringToObject(j,"qrBits",native.qr_size?native.qr_bits:"");
 cJSON_AddNumberToObject(j,"volumeRevision",native.volume_revision);
 bool loading_art=native.jobs[1].pid||native.art_retry_at||native_companion_art_pending()||media_waiting(nstr(native_song(),"id"),MEDIA_ART);
 cJSON_AddStringToObject(j,"artState",native.art_ready?"ready":loading_art?"loading":"failed");
 cJSON_AddNumberToObject(j,"artRevision",native.art_revision);cJSON_AddNumberToObject(j,"lyricRevision",native.lyric_revision);
 cJSON *song=native_song();
 unsigned play_received=native.received,play_total=native.total;
 bool next=*native.prefetch_id!=0&&!native.download_recovering&&!native.stream_failed;
 if(next&&native_prefetch_complete())native_refresh_prefetch(true);
 unsigned received=next?native.prefetch_received:native.received,total=next?native.prefetch_total:native.total;
 const char*phase=next?(native.prefetch_failed?"failed":native.prefetch_status==1?"complete":total?"downloading":"connecting"):
     (native.download_recovering?"retrying":native.stream_failed?"failed":native.waiting&&!total?"connecting":total&&received==total&&native_stream_progress(native.stream_path,&native.received,&native.total)==1?"complete":total?"downloading":"idle");
 const char *cache_id=next?native.prefetch_id:nstr(song,"id");
 bool waiting=native.waiting||native.output_resume||native.download_recovering||native.buffering;
#ifdef ZX300_RUST_LITE
 /* The queue is immutable until replaced, edited or pruned. A client only
  * acknowledges a fully received generation, never another client's read. */
 if(!cJSON_AddNumberToObject(j,"queueRevision",native.queue_revision)||
    !cJSON_AddNumberToObject(j,"queueCount",cJSON_GetArraySize(native.queue))){cJSON_Delete(j);return NULL;}
 if(queue_cursor&&native.active){
  const struct zx_pulse pulse={
   native_phase_name(),phase,cache_id,catalog.file.count?catalog.file.ticket:"",
   native.offline|native.offline_only<<1|native.paused<<2|(native.player!=0)<<3|waiting<<4|native.liked<<5|next<<6,
   native.elapsed,native.volume,play_received,play_total,native.index,catalog.base+native.index,catalog.file.count,received,total
  };
  char rows[768];
  size_t split=zx_status_rows(&pulse,rows,sizeof(rows));
  if(split){
   if(!cJSON_AddRawToObject(j,"player",rows)||!cJSON_AddRawToObject(j,"cache",rows+split)||
      !native_status_text(j,"pulseSong",nstr(song,"id"))||
      (*queue_cursor!=native.queue_revision&&native.queue&&!cJSON_AddItemReferenceToObject(j,"queue",native.queue))){
    cJSON_Delete(j);return NULL;
   }
   batch_state(j);return j;
  }
 }
#else
 (void)queue_cursor;
#endif
 cJSON *p=cJSON_AddObjectToObject(j,"player");if(song)cJSON_AddItemReferenceToObject(p,"song",song);
 cJSON_AddStringToObject(p,"phase",native_phase_name());
 cJSON_AddBoolToObject(p,"offline",native.offline);cJSON_AddBoolToObject(p,"offlineOnly",native.offline_only);
 cJSON_AddNumberToObject(p,"elapsed",native.elapsed);cJSON_AddNumberToObject(p,"volume",native.volume);cJSON_AddBoolToObject(p,"paused",native.paused);
 cJSON_AddBoolToObject(p,"running",native.player!=0);cJSON_AddBoolToObject(p,"waiting",waiting);cJSON_AddBoolToObject(p,"liked",native.liked);
 cJSON_AddNumberToObject(p,"received",play_received);cJSON_AddNumberToObject(p,"total",play_total);cJSON_AddNumberToObject(p,"index",native.index);
 if(catalog.file.count){
  cJSON_AddStringToObject(p,"catalog",catalog.file.ticket);
  cJSON_AddNumberToObject(p,"catalogIndex",catalog.base+native.index);
  cJSON_AddNumberToObject(p,"catalogTotal",catalog.file.count);
 }
 cJSON *cache=cJSON_AddObjectToObject(j,"cache");
 cJSON_AddStringToObject(cache,"target",next?"next":"current");cJSON_AddStringToObject(cache,"phase",phase);
 cJSON_AddStringToObject(cache,"songId",cache_id);
 cJSON_AddNumberToObject(cache,"received",received);cJSON_AddNumberToObject(cache,"total",total);
 cJSON_AddNumberToObject(cache,"percent",total?(int)((uint64_t)received*100/total):-1);
 batch_state(j);
 if(native.queue)cJSON_AddItemReferenceToObject(j,"queue",native.queue);return j;
}
static cJSON*native_state(void){return native_status(true,true,NULL);}
static cJSON*native_status_since(unsigned revision,unsigned lyric){
 return native_status(!native.active||revision!=native.revision,
                      !native.active||lyric!=native.lyric_revision,NULL);
}
static bool native_cache_job(bool clear,unsigned offset,const cJSON *ids){
 struct native_job*j=&native.jobs[0];if(j->pid)return false;
 if((clear||ids)&&batch.running)return false;
 if(ids&&(!cache_selection_valid(ids)||cache_saves[0].pid||cache_saves[1].pid))return false;
 if(clear)media_stop(MEDIA_PLAY);
 if(clear){
  /* Give complete streams to the writer before removing their private names. */
  native_stop_audio();native_drop_prefetch();native.clearing=true;
  cJSON_Delete(native.queue);native.queue=NULL;native.queue_revision++;native.index=0;native.offline_only=false;catalog_detach();
 }
 snprintf(j->kind,sizeof(j->kind),"%s",ids?"delete-cache":clear?"clear-cache":"cached");snprintf(j->out,sizeof(j->out),NROOT "/job0.out");snprintf(j->err,sizeof(j->err),NROOT "/job0.err");
 j->arg[0]=0;unlink(j->err);
 j->pid=fork();if(!j->pid){
  int fd=open(j->out,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);if(fd<0)_exit(1);
  cJSON *result;
  if(ids){
   const char *playing=(native_playback_pending()||native.stream.pid||*native.stream_path)?nstr(native_song(),"id"):"";
   result=cache_delete_selected(ids,offset,playing,native.prefetch_id);
  }else{
   int failed=0;if(clear)failed=cache_clear_temporary();else cache_import_legacy();
   result=catalog_build();if(result)cJSON_AddNumberToObject(result,"failed",failed);
  }
  if(!result)_exit(1);
  char*data=cJSON_PrintUnformatted(result);bool ok=data&&write(fd,data,strlen(data))==(ssize_t)strlen(data);free(data);cJSON_Delete(result);close(fd);_exit(ok?0:1);
 }
 if(j->pid<0){j->pid=0;native.clearing=false;return false;}return true;
}
static pid_t native_db_scan_pid;
static void native_db_scan_reap(void){
 if(native_db_scan_pid>0){
  pid_t p=waitpid(native_db_scan_pid,NULL,WNOHANG);
  if(p==native_db_scan_pid||(p<0&&errno==ECHILD))native_db_scan_pid=0;
 }
}
static bool native_sony_db_update(void){
 /* Ask MediaStoreService to scan in place. Restarting appmgrservice or any
  * other hagodaemon sub-service trips the watchdog and reboots this device. */
 pid_t pid=fork();
 if(pid<0)return false;
 if(pid==0){
  for(int fd=3;fd<256;fd++)close(fd);
  setenv("LD_LIBRARY_PATH","/system/lib:/system/vendor/sony/lib:/lib",1);
  execl(BASE "/network/sony-db-scan","sony-db-scan","12",(char*)NULL);
  _exit(1);
 }
 native_db_scan_pid=pid;
 return true;
}
static bool native_action(cJSON*j){
 const char*cmd=nstr(j,"command"),*arg=nstr(j,"arg");if(strlen(arg)>256)return false;
 if(!strcmp(cmd,"close")){native_close();return true;}
 if(native_forgetting_phone()&&strcmp(cmd,"volume"))return false;
 if(!strcmp(cmd,"batch-hide")){if(batch.running)return false;batch.status=NULL;return true;}
 if(!strcmp(cmd,"batch-stop")){batch_stop();return true;}
 if(batch.running&&(!strcmp(cmd,"logout")||!strcmp(cmd,"quality")||!strcmp(cmd,"disconnect")||!strcmp(cmd,"audio-output")))return false;
 if(!strcmp(cmd,"audio-output"))return native_select_output(arg);
 if(!strcmp(cmd,"sony-db-update")){
  if(batch.running||native.clearing||native.jobs[0].pid)return false;
  return cJSON_IsTrue(cJSON_GetObjectItem(j,"confirm"))&&native_sony_db_update();
 }
 if(!native.active)return false;
 if(!strcmp(cmd,"wifi-connect")){
  cJSON *pw=cJSON_GetObjectItemCaseSensitive(j,"password");
  if(pw&&!cJSON_IsString(pw))return false;
  if(!native_wifi_save(arg,pw?pw->valuestring:NULL,pw!=NULL))return false;
  return native_job_start(0,cmd,"wifi-connect",arg,true);
 }
 if(!strcmp(cmd,"wifi-scan"))return native_job_start(0,cmd,"wifi-scan","",true);
 if(!strcmp(cmd,"wifi-disconnect"))return native_job_start(0,cmd,"wifi-disconnect","",true);
 if(!strcmp(cmd,"wifi-forget"))
  return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"confirm"))&&native_job_start(0,cmd,"wifi-forget",arg,true);
 if(!strcmp(cmd,"download-folder")){
  if(batch.running||!library_download_store(arg))return false;
  native.message[0]=0;return true;
 }
 if(!strcmp(cmd,"local-folder")){
  if(batch.running||!library_local_store(arg))return false;
  native_local_tracks_invalidate();
  native.message[0]=0;return true;
 }
 if(!strcmp(cmd,"auto-cache")){
  if(strcmp(arg,"0")&&strcmp(arg,"1"))return false;
  bool on=!strcmp(arg,"1");
  if(!native_auto_cache_store(on))return false;
  if(!on)native_cancel_auto_cache();
  return true;
 }
 if(!strcmp(cmd,"next-cache")){
  if(strcmp(arg,"0")&&strcmp(arg,"1"))return false;
  bool on=!strcmp(arg,"1");
  if(!native_next_cache_store(on))return false;
  if(!on)native_cancel_prefetch();
  return true;
 }
 if(!strcmp(cmd,"lyric-size")){
  char*end;long n=strtol(arg,&end,10);
  if(!end||*end)return false;
  return native_lyric_size_store((int)n);
 }
 if(!strcmp(cmd,"forget-phone"))
  return native_confirm_phone(j,arg)&&native_job_start(0,cmd,"forget-phone",arg,true);
 if(native.output_resume&&strcmp(cmd,"toggle")&&strcmp(cmd,"volume")&&strcmp(cmd,"seek"))return false;
 if(!strcmp(cmd,"cache-batch"))return cJSON_IsTrue(cJSON_GetObjectItem(j,"confirm"))&&batch_start(arg);
 if(!strcmp(cmd,"cache-current"))return cJSON_IsTrue(cJSON_GetObjectItem(j,"confirm"))&&batch_start_current();
 if(!strcmp(cmd,"delete-cache")){
  int offset=nint(j,"offset");
  cJSON *ids=cJSON_GetObjectItemCaseSensitive(j,"ids");
  if(offset<0||offset>1000000||!ids||!cJSON_IsTrue(cJSON_GetObjectItem(j,"confirm")))return false;
  return native_cache_job(false,(unsigned)offset,ids);
 }
 if(!strcmp(cmd,"cached")){char*end;unsigned long offset=strtoul(*arg?arg:"0",&end,10);if(*end||offset>1000000)return false;return native_cache_job(false,offset,NULL);}
 if(!strcmp(cmd,"clear-cache")){if(!cJSON_IsTrue(cJSON_GetObjectItem(j,"confirm")))return false;return native_cache_job(true,0,NULL);}
 if(native.clearing)return false;
 if(!strcmp(cmd,"restore-network")){
  if(native_bluetooth()||native_pan_owned()||native.output_resume||batch.running)return false;
  return native_job_start(0,cmd,"restore","",true);
 }
 if(!strcmp(cmd,"thumbnail"))return !batch.running&&native_thumbnail(arg);
 if(!strcmp(cmd,"cancel")){if(!strcmp(native.jobs[0].kind,"audio-output")||!strcmp(native.jobs[0].kind,"delete-cache"))return false;native_cancel(&native.jobs[0].pid);return true;}
 if(!strcmp(cmd,"art")){
  if(strcmp(arg,nstr(native_song(),"id"))||!native_id(arg))return false;
  bool bad=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"bad"));
  if(bad&&native.art_ready){char file[160];snprintf(file,sizeof(file),NCACHE "/%s.jpg",arg);unlink(file);native.art_ready=false;native.art_retry_at=0;}
  if(!bad&&native.art_attempts>=3&&!native.jobs[1].pid&&now()-native.art_last_attempt>=5000){native.art_attempts=0;native.art_retry_at=0;}
  native_art_start();return true;
 }
 if(!strcmp(cmd,"quality")){
  if(!cloud_quality_valid(arg)||native.clearing)return false;
  char tmp[256];snprintf(tmp,sizeof(tmp),"%s.new",CLOUD_QUALITY_FILE);
  if(!cache_write(tmp,arg)||rename(tmp,CLOUD_QUALITY_FILE)){unlink(tmp);snprintf(native.message,sizeof(native.message),"音质设置未保存，请重试");return false;}
  native_drop_prefetch();native.message[0]=0;snprintf(native.kind,sizeof(native.kind),"quality");native.revision++;return true;
 }
 if(!strcmp(cmd,"toggle")){native_toggle();return true;}
 if(!strcmp(cmd,"previous")){native_play_previous();return true;}
 if(!strcmp(cmd,"next")){native_play_next();return true;}
 if(!strcmp(cmd,"play-mode")){
  int mode=-1;
  if(!strcmp(arg,"sequence"))mode=0;
  else if(!strcmp(arg,"loop"))mode=1;
  else if(!strcmp(arg,"shuffle"))mode=2;
  else if(!strcmp(arg,"next"))mode=(native_play_mode()+1)%3;
  return mode>=0&&native_play_mode_store(mode);
 }
 if(!strcmp(cmd,"volume"))return native_player_value(j,false);
 if(!strcmp(cmd,"seek"))return native_player_value(j,true);
 if(!strcmp(cmd,"enqueue")){
  cJSON*song=cJSON_GetObjectItem(j,"song");if(!native_id(nstr(song,"id"))||strlen(nstr(song,"name"))>512||strlen(nstr(song,"artist"))>512||!native.queue)return false;
  int count=cJSON_GetArraySize(native.queue);
  if(native.index<0||native.index>=count||count>20)return false;
  cJSON *copy=cJSON_Duplicate(song,true);if(!copy)return false;
  /* Save any ready prefetch against its old owner before inserting.
   * In a full queue the last slot may be the currently playing song. */
  native_drop_prefetch();
  if(!cJSON_InsertItemInArray(native.queue,native.index+1,copy)){cJSON_Delete(copy);return false;}
  if(count==20){
   if(native.index==19){cJSON_DeleteItemFromArray(native.queue,0);native.index--;}
   else cJSON_DeleteItemFromArray(native.queue,20);
  }
  catalog_detach();native.queue_revision++;return true;
 }
 if(!strcmp(cmd,"play")){
  if(cJSON_GetObjectItemCaseSensitive(j,"catalog")){
   cJSON *pos=cJSON_GetObjectItemCaseSensitive(j,"index");
   if(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"offline"))||
      !cJSON_IsNumber(pos)||pos->valueint!=pos->valuedouble||
      !catalog_bind(nstr(j,"catalog"),pos->valueint,arg))return false;
   native.offline_only=true;native_play(native.index);return true;
  }
  cJSON*q=cJSON_GetObjectItem(j,"queue");int count=cJSON_GetArraySize(q),index=nint(j,"index");if(!cJSON_IsArray(q)||count<1||count>20||index<0||index>=count)return false;
  for(int i=0;i<count;i++){cJSON*s=cJSON_GetArrayItem(q,i);if(!native_id(nstr(s,"id"))||strlen(nstr(s,"name"))>512||strlen(nstr(s,"artist"))>512||nint(s,"duration")<0)return false;}
  cJSON*copy=cJSON_Duplicate(q,true);if(!copy)return false;native_stop_audio();native_drop_prefetch();catalog_detach();cJSON_Delete(native.queue);native.queue=copy;native.queue_revision++;native.offline_only=cJSON_IsTrue(cJSON_GetObjectItem(j,"offline"));native_play(index);return true;
 }
 if(!strcmp(cmd,"daily")){
  /* One page fits the same 20-track queue as a playlist. */
  size_t n=strlen(arg);
  if(!n||n>6||strspn(arg,"0123456789")!=n)return false;
  unsigned long offset=strtoul(arg,NULL,10);
  if(offset>100000||offset%10)return false;
  return native_job_start(0,cmd,"ui-daily",arg,false);
 }
 struct {const char*cmd,*verb;bool network;} verbs[]={
 {"search","ui-search",false},{"album-search","ui-search-albums",false},{"account","ui-account",false},{"favorites","ui-favorites",false},{"playlists","ui-playlists",false},{"albums","ui-albums",false},{"album","ui-album",false},{"playlist","ui-playlist",false},
 {"login","ui-login",false},{"login-poll","ui-login-poll",false},{"verify","ui-verify",false},{"logout","ui-logout",false},{"like","ui-like",false},{"unlike","ui-unlike",false},
 {"scan","scan",true},{"scan-headphones","scan",true},{"select-headphone","select-headphone",true},{"select-phone","select",true},{"connect","connect",true},{"disconnect","disconnect",true}};
 for(unsigned i=0;i<sizeof(verbs)/sizeof(verbs[0]);i++)if(!strcmp(cmd,verbs[i].cmd))return native_job_start(0,cmd,verbs[i].verb,arg,verbs[i].network);
 return false;
}
