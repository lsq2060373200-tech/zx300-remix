/* SPDX-License-Identifier: MIT
 * Private loopback native UI service, included by the ZX300 launcher.
 * All commands map to fixed executable/verb pairs. Never executes client code.
 */
#include "cJSON.h"
#include "qrcodegen.h"
#ifndef NROOT
#define NROOT "/tmp/zx300-music-plus"
#endif
#ifndef NCACHE
#define NCACHE "/contents/.music-plus/cloud"
#endif
#include "../native-cloud/playback_service.h"
#include "library.h"
static void native_lookup_like(const char *id){native.liked=plus_liked(id);}
static cJSON*native_state(void){
 cJSON*j=cJSON_CreateObject();char net[64],phone[64];native_line("/tmp/zx300-pan-r22/status",net,sizeof(net));native_line("/data/rockbox-zx300/network/phone",phone,sizeof(phone));
 cJSON_AddStringToObject(j,"audioOutput",native_output());
 cJSON_AddBoolToObject(j,"sourceEnabled",plus_enabled());
 cJSON_AddStringToObject(j,"sourceStatus","尚未检测");
 cJSON_AddStringToObject(j,"quality",native_quality());cJSON*q=native_source_info(native.stream_path,nstr(native_song(),"id"));if(q)cJSON_AddItemToObject(j,"sourceQuality",q);
 cJSON_AddNumberToObject(j,"sourceRate",native.source_rate);cJSON_AddNumberToObject(j,"sourceBits",native.source_bits);cJSON_AddNumberToObject(j,"sourceChannels",native.source_channels);cJSON_AddNumberToObject(j,"outputBits",native.output_bits);
 cJSON_AddBoolToObject(j,"active",native.active);cJSON_AddBoolToObject(j,"hold",native.hold);cJSON_AddBoolToObject(j,"busy",native.jobs[0].pid!=0||native.output_resume);cJSON_AddBoolToObject(j,"outputSwitching",native.output_resume);cJSON_AddBoolToObject(j,"audioReconnecting",native.output_resume&&native.reconnect_deadline!=0);
 cJSON_AddBoolToObject(j,"downloadRecovering",native.download_recovering);cJSON_AddNumberToObject(j,"downloadAttempt",native.download_attempt);
 cJSON_AddBoolToObject(j,"thumbnailBusy",native.jobs[4].pid!=0);cJSON_AddStringToObject(j,"thumbnailId",native.thumb_id);cJSON_AddNumberToObject(j,"thumbnailRevision",native.thumb_revision);
 cJSON_AddStringToObject(j,"network",net);cJSON_AddStringToObject(j,"phone",phone);cJSON_AddStringToObject(j,"message",native.message);
 cJSON_AddNumberToObject(j,"revision",native.revision);cJSON_AddStringToObject(j,"kind",native.kind);cJSON_AddStringToObject(j,"result",native.result);
 cJSON_AddNumberToObject(j,"qrSize",native.qr_size);cJSON_AddStringToObject(j,"qrBits",native.qr_size?native.qr_bits:"");
 cJSON_AddNumberToObject(j,"volumeRevision",native.volume_revision);
 cJSON_AddStringToObject(j,"artState",native.art_ready?"ready":native.jobs[1].pid||native.art_attempts<3?"loading":"failed");
 cJSON_AddNumberToObject(j,"artRevision",native.art_revision);cJSON_AddNumberToObject(j,"lyricRevision",native.lyric_revision);cJSON_AddStringToObject(j,"lyrics",native.lrc);
 cJSON *p=cJSON_AddObjectToObject(j,"player");cJSON *song=native_song();if(song)cJSON_AddItemToObject(p,"song",cJSON_Duplicate(song,true));
 cJSON_AddStringToObject(p,"phase",native_phase_name());
 cJSON_AddBoolToObject(p,"offline",native.offline);cJSON_AddBoolToObject(p,"offlineOnly",native.offline_only);
 cJSON_AddNumberToObject(p,"elapsed",native.elapsed);cJSON_AddNumberToObject(p,"volume",native.volume);cJSON_AddBoolToObject(p,"paused",native.paused);
 cJSON_AddBoolToObject(p,"running",native.player!=0);cJSON_AddBoolToObject(p,"waiting",native.waiting||native.output_resume||native.download_recovering||native.buffering);cJSON_AddBoolToObject(p,"liked",native.liked);
 cJSON_AddNumberToObject(p,"received",native.received);cJSON_AddNumberToObject(p,"total",native.total);cJSON_AddNumberToObject(p,"index",native.index);
 cJSON *cache=cJSON_AddObjectToObject(j,"cache");bool next=*native.prefetch_id!=0&&!native.download_recovering&&!native.stream_failed;
 unsigned received=next?native.prefetch_received:native.received,total=next?native.prefetch_total:native.total;
 const char*phase=next?(native.prefetch_failed?"failed":native.prefetch_status==1?"complete":total?"downloading":"connecting"):
     (native.download_recovering?"retrying":native.stream_failed?"failed":native.waiting&&!total?"connecting":total&&received==total&&native_stream_progress(native.stream_path,&native.received,&native.total)==1?"complete":total?"downloading":"idle");
 cJSON_AddStringToObject(cache,"target",next?"next":"current");cJSON_AddStringToObject(cache,"phase",phase);
 cJSON_AddStringToObject(cache,"songId",next?native.prefetch_id:nstr(song,"id"));
 cJSON_AddNumberToObject(cache,"received",received);cJSON_AddNumberToObject(cache,"total",total);
 cJSON_AddNumberToObject(cache,"percent",total?(int)((uint64_t)received*100/total):-1);
 if(native.queue)cJSON_AddItemToObject(j,"queue",cJSON_Duplicate(native.queue,true));return j;
}
static bool native_cache_job(bool clear,unsigned offset){
 struct native_job*j=&native.jobs[0];if(j->pid)return false;
 if(clear){native.clearing=true;native_stop_audio();native_drop_prefetch();for(int i=0;i<2;i++){native_cancel(&cache_saves[i].pid);cache_saves[i].path[0]=0;}cJSON_Delete(native.queue);native.queue=NULL;native.index=0;native.offline_only=false;}
 snprintf(j->kind,sizeof(j->kind),"%s",clear?"clear-cache":"cached");snprintf(j->out,sizeof(j->out),NROOT "/job0.out");snprintf(j->err,sizeof(j->err),NROOT "/job0.err");
 j->pid=fork();if(!j->pid){
  int fd=open(j->out,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);if(fd<0)_exit(1);
  int failed=0;if(clear){failed=cache_clear_directory(OFFLINE,true)+cache_clear_directory(NCACHE,false);}else cache_import_legacy();
  cJSON*result=cache_catalog(offset);cJSON_AddNumberToObject(result,"failed",failed);char*data=cJSON_PrintUnformatted(result);bool ok=data&&write(fd,data,strlen(data))==(ssize_t)strlen(data);free(data);cJSON_Delete(result);close(fd);_exit(ok?0:1);
 }
 if(j->pid<0){j->pid=0;native.clearing=false;return false;}return true;
}
static bool native_action(cJSON*j){
 const char*cmd=nstr(j,"command"),*arg=nstr(j,"arg");if(strlen(arg)>256)return false;
 if(!strcmp(cmd,"close")){native_close();return true;}
 if(!strcmp(cmd,"audio-output"))return native_select_output(arg);
 if(!native.active)return false;
 if(native.output_resume&&strcmp(cmd,"toggle")&&strcmp(cmd,"volume")&&strcmp(cmd,"seek"))return false;
 if(!strcmp(cmd,"cached")){char*end;unsigned long offset=strtoul(*arg?arg:"0",&end,10);if(*end||offset>1000000)return false;return native_cache_job(false,offset);}
 if(!strcmp(cmd,"clear-cache")){if(!cJSON_IsTrue(cJSON_GetObjectItem(j,"confirm")))return false;return native_cache_job(true,0);}
 if(!strcmp(cmd,"login")||!strcmp(cmd,"login-poll")||!strcmp(cmd,"account")||!strcmp(cmd,"logout")||!strcmp(cmd,"verify")||!strcmp(cmd,"playlists")||!strcmp(cmd,"playlist"))return false;
 if(!strcmp(cmd,"source-select")){if(strcmp(arg,"on")&&strcmp(arg,"off"))return false;cJSON*r=plus_read();if(!r)return false;cJSON_ReplaceItemInObject(r,"netease",cJSON_CreateBool(!strcmp(arg,"on")));bool ok=plus_write(r);cJSON_Delete(r);return ok;}
 if(!strcmp(cmd,"search")&&!plus_enabled()){snprintf(native.message,sizeof(native.message),"请先勾选音乐来源");return false;}
 if(!strcmp(cmd,"like")||!strcmp(cmd,"unlike")){bool add=!strcmp(cmd,"like");if(!plus_favorite(cJSON_GetObjectItem(j,"song"),add))return false;native.liked=plus_liked(nstr(native_song(),"id"));native.revision++;return true;}
 if(!strcmp(cmd,"favorites")){char*end;unsigned long offset=strtoul(*arg?arg:"0",&end,10);if(*end||offset>200)return false;cJSON*r=plus_read();if(!r)return false;cJSON*a=cJSON_GetObjectItem(r,"favorites"),*result=cJSON_CreateObject(),*items=cJSON_AddArrayToObject(result,"items");cJSON_AddNumberToObject(result,"total",cJSON_GetArraySize(a));cJSON_AddNumberToObject(result,"offset",offset);for(unsigned i=offset;i<(unsigned)cJSON_GetArraySize(a)&&i<offset+20;i++)cJSON_AddItemToArray(items,cJSON_Duplicate(cJSON_GetArrayItem(a,i),true));char*text=cJSON_PrintUnformatted(result);bool ok=text&&strlen(text)<sizeof(native.result);if(ok){snprintf(native.result,sizeof(native.result),"%s",text);snprintf(native.kind,sizeof(native.kind),"favorites");native.revision++;}free(text);cJSON_Delete(result);cJSON_Delete(r);return ok;}
 if(native.clearing)return false;
 if(!strcmp(cmd,"thumbnail"))return native_thumbnail(arg);
 if(!strcmp(cmd,"cancel")){if(!strcmp(native.jobs[0].kind,"audio-output"))return false;native_cancel(&native.jobs[0].pid);return true;}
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
 if(!strcmp(cmd,"previous")){native_play(native.index>0?native.index-1:0);return true;}
 if(!strcmp(cmd,"next")){native_play(native.index+1);return true;}
 if(!strcmp(cmd,"volume"))return native_player_value(j,false);
 if(!strcmp(cmd,"seek"))return native_player_value(j,true);
 if(!strcmp(cmd,"enqueue")){
  cJSON*song=cJSON_GetObjectItem(j,"song");if(!plus_playable(song)||!native_id(nstr(song,"id"))||strlen(nstr(song,"name"))>512||strlen(nstr(song,"artist"))>512||!native.queue)return false;
  if(cJSON_GetArraySize(native.queue)>=20)cJSON_DeleteItemFromArray(native.queue,19);
  native_drop_prefetch();return cJSON_InsertItemInArray(native.queue,native.index+1,cJSON_Duplicate(song,true));
 }
 if(!strcmp(cmd,"play")){
  cJSON*q=cJSON_GetObjectItem(j,"queue");int count=cJSON_GetArraySize(q),index=nint(j,"index");if(!cJSON_IsArray(q)||count<1||count>20||index<0||index>=count)return false;
  for(int i=0;i<count;i++){cJSON*s=cJSON_GetArrayItem(q,i);if(!plus_playable(s)||!native_id(nstr(s,"id"))||strlen(nstr(s,"name"))>512||strlen(nstr(s,"artist"))>512||nint(s,"duration")<0)return false;}
  cJSON*copy=cJSON_Duplicate(q,true);if(!copy)return false;native_stop_audio();native_drop_prefetch();cJSON_Delete(native.queue);native.queue=copy;native.offline_only=cJSON_IsTrue(cJSON_GetObjectItem(j,"offline"));native_play(index);return true;
 }
 struct {const char*cmd,*verb;bool network;} verbs[]={
 {"search","ui-search",false},{"account","ui-account",false},{"favorites","ui-favorites",false},{"playlists","ui-playlists",false},{"playlist","ui-playlist",false},
 {"login","ui-login",false},{"login-poll","ui-login-poll",false},{"verify","ui-verify",false},{"logout","ui-logout",false},{"like","ui-like",false},{"unlike","ui-unlike",false},
 };
 for(unsigned i=0;i<sizeof(verbs)/sizeof(verbs[0]);i++)if(!strcmp(cmd,verbs[i].cmd))return native_job_start(0,cmd,verbs[i].verb,arg,verbs[i].network);
 return false;
}
