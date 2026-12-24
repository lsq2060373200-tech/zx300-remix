/* SPDX-License-Identifier: MIT. Shared service, included once per launcher.
 * Each app supplies its own storage roots and like lookup before use. */
#include <dirent.h>
#include "cache.h"
#include "tag_cancel.h"
#include "artwork_file.h"
#include "playback_state.h"
#ifdef ZX300_RUST_LITE
#include "rust-lite/pressure.h"
#endif
#ifdef NETEASE_KEEP_SONGS
/* One shared sample for all optional workers. Never gate the decoder, user
 * actions, child reaping or a file which has reached atomic publication. */
static bool native_memory_busy(void){
#ifdef ZX300_RUST_LITE
 return (rust_pressure_sample() & (ZX_PRESSURE_UNKNOWN|ZX_PRESSURE_BACKOFF)) != 0;
#else
 return false;
#endif
}
#endif
static void native_lookup_like(const char *id);
#ifndef AUDIO_HOLD
#define AUDIO_HOLD "/data/rockbox-zx300/network/sony-audio"
#endif
#ifndef PAN_LOCK
#define PAN_LOCK "/tmp/zx300-pan-r22/lock"
#endif
#ifndef PAN_STATUS_FILE
#define PAN_STATUS_FILE "/tmp/zx300-pan-r22/status"
#endif
static bool native_bluetooth(void){return access(AUDIO_HOLD,F_OK)==0;}
#ifndef PAN_AUDIO_MODE
#define PAN_AUDIO_MODE "/data/rockbox-zx300/network/pan-audio"
#endif
static bool native_pan_audio(void){return !native_bluetooth()&&access(PAN_AUDIO_MODE,F_OK)==0;}
static bool native_wireless_audio(void){return native_bluetooth()||native_pan_audio();}
#ifndef BALANCED_MODE
#define BALANCED_MODE "/data/rockbox-zx300/network/balanced-audio"
#endif
static bool native_balanced(void){return !native_wireless_audio()&&access(BALANCED_MODE,F_OK)==0;}
static const char*native_output(void){return native_bluetooth()?"sony-bluetooth":native_pan_audio()?"pan-bluetooth":native_balanced()?"balanced":"wired";}
static const char*native_volume_path(void){return native_wireless_audio()?"/data/rockbox-zx300/native-cloud-bt-volume":native_balanced()?"/data/rockbox-zx300/native-cloud-balanced-volume":"/data/rockbox-zx300/native-cloud-volume";}
static bool native_pan_owned(void){return access(PAN_LOCK,F_OK)==0;}
static void native_line(const char *path,char *out,size_t size){out[0]=0;FILE*f=fopen(path,"r");if(!f)return;if(fgets(out,size,f))out[strcspn(out,"\r\n")]=0;fclose(f);}
static void native_read(const char *path,char *out,size_t size){out[0]=0;FILE*f=fopen(path,"rb");if(!f)return;size_t n=fread(out,1,size-1,f);fclose(f);out[n]=0;}
static const char*native_quality(void){static char q[32];native_line(CLOUD_QUALITY_FILE,q,sizeof(q));return cloud_quality_or_default(q);}
static cJSON*native_source_info(const char*path,const char*id){
 if(library_local_path_valid(path))return local_source_info(path);
 if(!strncmp(path,NCACHE "/offline/",strlen(NCACHE "/offline/"))){cJSON*m=cache_metadata(id);cJSON*q=cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(m,"quality"),true);cJSON_Delete(m);return q;}
 return *path?cache_source_info(path):NULL;
}
static bool native_id(const char*s){size_t n=strlen(s);return n>0&&n<=18&&strspn(s,"0123456789")==n;}
static const char*nstr(const cJSON*j,const char*k){cJSON*v=cJSON_GetObjectItemCaseSensitive(j,k);return cJSON_IsString(v)?v->valuestring:"";}
static void native_lyric_field(const char *s,char *out,size_t cap){
 size_t n=0;if(s)for(;*s&&n+1<cap;s++){char c=*s;if(c=='\t'||c=='\r'||c=='\n')c=' ';out[n++]=c;}out[n]=0;
}
static int nint(cJSON*j,const char*k){cJSON*v=cJSON_GetObjectItemCaseSensitive(j,k);return cJSON_IsNumber(v)?v->valueint:0;}
static pid_t native_poll_child(pid_t pid,int *status){
 pid_t result;
 do { result=waitpid(pid,status,WNOHANG); } while(result<0&&errno==EINTR);
 return result;
}
static void native_cancel_timeout(pid_t *pid,int attempts){
 if(*pid<=1)return;
 int status;
 if(native_poll_child(*pid,&status)!=0){*pid=0;return;}
 kill(*pid,SIGTERM);
 for(int i=0;i<attempts;i++){
  if(native_poll_child(*pid,&status)!=0){*pid=0;return;}
  usleep(5000);
 }
 kill(*pid,SIGKILL);
 while(waitpid(*pid,&status,0)<0&&errno==EINTR){}
 *pid=0;
}
static void native_cancel(pid_t *pid){native_cancel_timeout(pid,60);}
static pid_t native_spawn(const char *script,const char *verb,const char *arg,const char*out,const char*err){
 pid_t p=fork();if(p)return p;
 setenv("ZX300_PAN_NATIVE_UI","1",1);
 setenv("ZX300_CLOUD_QUALITY",native_quality(),1);
 int o=open(out,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600),e=open(err,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);
 if(o<0||e<0)_exit(126);dup2(o,1);dup2(e,2);close(o);close(e);
 int null=open("/dev/null",O_RDONLY);if(null>=0){dup2(null,0);close(null);}
 /* CLOEXEC descriptors include the HTTP listener, evdev, lock, and pipes. */
 execl("/system/xbin/busybox","busybox","sh",script,verb,arg,NULL);_exit(127);
}
static bool native_job_start(int slot,const char *kind,const char *verb,const char *arg,bool network){
 struct native_job*j=&native.jobs[slot];if(j->pid)return false;j->local[0]=0;
 snprintf(j->kind,sizeof(j->kind),"%s",kind);snprintf(j->arg,sizeof(j->arg),"%s",arg);
 snprintf(j->out,sizeof(j->out),NROOT "/job%d.out",slot);snprintf(j->err,sizeof(j->err),NROOT "/job%d.err",slot);
 const char *script=network?(strncmp(kind,"wifi-",5)==0?BASE "/network/wifictl.sh":BASE "/network/networkctl.sh"):BASE "/network/worker.sh";
 j->pid=native_spawn(script,verb,arg,j->out,j->err);
 if(j->pid<0){j->pid=0;return false;}return true;
}
static void native_remove_stream(char *path){
 if(!*path)return;if(strncmp(path,NCACHE "/stream-",strlen(NCACHE "/stream-"))){*path=0;return;}
 const char*suffix[]={"",".state",".state.next",".quality",".ranges",".ranges.next",".request",".request.next"};
 for(unsigned i=0;i<sizeof(suffix)/sizeof(*suffix);i++){char p[560];snprintf(p,sizeof(p),"%s%s",path,suffix[i]);unlink(p);}*path=0;
}
/* Read producer-published bytes, including the period before the first playable
 * 64 KiB. File size is sparse reservation, never download progress. */
static int native_stream_progress(const char*path,unsigned*received,unsigned*total){
 if(library_local_path_valid(path)){
  struct stat st;if(lstat(path,&st))return -2;
  *received=*total=(unsigned)st.st_size;return 1;
 }
#ifdef ZX300_RUST_LITE
 /* All producers atomically rename the complete state record. A single
  * unbuffered read covers even a 512 MiB prefix and failure status. */
 char p[540];size_t len=strlen(path);
 if(!len||len>sizeof(p)-sizeof(".state"))return -2;
 memcpy(p,path,len);memcpy(p+len,".state",sizeof(".state"));
 int fd=open(p,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
 if(fd<0)return -2;
 unsigned char line[32];ssize_t n;
 do {n=read(fd,line,sizeof(line));}while(n<0&&errno==EINTR);
 close(fd);
 return n>0?zx_stream_parse(line,(size_t)n,received,total):-2;
#else
 if(!*path)return -2;char p[540];snprintf(p,sizeof(p),"%s.state",path);FILE*f=fopen(p,"r");if(!f)return -2;
 unsigned long a=0,t=0;int status=-1;int count=fscanf(f,"%lu %lu %d",&a,&t,&status);fclose(f);
 if(count!=3||!t||t>CLOUD_AUDIO_MAX||a>t||(status==1&&a!=t)||status < -1||status>1)return -2;
 *received=a;*total=t;return status;
#endif
}
static cJSON*native_song(void);
#ifdef NETEASE_KEEP_SONGS
#include "cache_media_files.h"
#include "cache_media.h"
#endif
#ifndef CLOUD_AUTO_CACHE_FILE
#define CLOUD_AUTO_CACHE_FILE "/data/rockbox-zx300/cloud-auto-cache"
#endif
static int native_auto_cache_state=-1;
static bool native_auto_cache_enabled(void){
 if(native_auto_cache_state>=0)return native_auto_cache_state!=0;
 int value=1;
 int fd=open(CLOUD_AUTO_CACHE_FILE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd>=0){
  char b[8]={0};ssize_t n=read(fd,b,sizeof(b)-1);close(fd);
  if(n>0&&(b[0]=='0'||b[0]=='1'))value=b[0]-'0';
 }
 native_auto_cache_state=value;
 return value!=0;
}
static bool native_auto_cache_store(bool enabled){
 char tmp[256];
 snprintf(tmp,sizeof(tmp),"%s.tmp.%ld",CLOUD_AUTO_CACHE_FILE,(long)getpid());
 int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd<0)return false;
 char line[4];int n=snprintf(line,sizeof(line),"%d\n",enabled?1:0);
 bool ok=n>0&&write(fd,line,(size_t)n)==n&&!fsync(fd);
 if(close(fd))ok=false;
 if(!ok||rename(tmp,CLOUD_AUTO_CACHE_FILE)){unlink(tmp);return false;}
 native_auto_cache_state=enabled?1:0;
 return true;
}
#ifndef CLOUD_NEXT_CACHE_FILE
#define CLOUD_NEXT_CACHE_FILE "/data/rockbox-zx300/cloud-next-cache"
#endif
static int native_next_cache_state=-1;
static bool native_next_cache_enabled(void){
 if(native_next_cache_state>=0)return native_next_cache_state!=0;
 int value=1;
 int fd=open(CLOUD_NEXT_CACHE_FILE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd>=0){
  char b[8]={0};ssize_t n=read(fd,b,sizeof(b)-1);close(fd);
  if(n>0&&(b[0]=='0'||b[0]=='1'))value=b[0]-'0';
 }
 native_next_cache_state=value;
 return value!=0;
}
static bool native_next_cache_store(bool enabled){
 char tmp[256];
 snprintf(tmp,sizeof(tmp),"%s.tmp.%ld",CLOUD_NEXT_CACHE_FILE,(long)getpid());
 int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd<0)return false;
 char line[4];int n=snprintf(line,sizeof(line),"%d\n",enabled?1:0);
 bool ok=n>0&&write(fd,line,(size_t)n)==n&&!fsync(fd);
 if(close(fd))ok=false;
 if(!ok||rename(tmp,CLOUD_NEXT_CACHE_FILE)){unlink(tmp);return false;}
 native_next_cache_state=enabled?1:0;
 return true;
}
static int native_play_mode(void){
 if(native.play_mode>=0&&native.play_mode<=2)return native.play_mode;
 int value=0;
 int fd=open("/data/rockbox-zx300/cloud-play-mode",O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd>=0){
  char b[4]={0};ssize_t n=read(fd,b,sizeof(b)-1);close(fd);
  if(n>0&&b[0]>='0'&&b[0]<='2')value=b[0]-'0';
 }
 native.play_mode=value;
 return value;
}
static const char*native_play_mode_name(void){
 int mode=native_play_mode();
 return mode==1?"loop":mode==2?"shuffle":"sequence";
}
static bool native_play_mode_store(int mode){
 if(mode<0||mode>2)return false;
 char tmp[256];snprintf(tmp,sizeof(tmp),"/data/rockbox-zx300/cloud-play-mode.tmp.%ld",(long)getpid());
 int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd<0)return false;
 char line[4];int n=snprintf(line,sizeof(line),"%d\n",mode);
 bool ok=n>0&&write(fd,line,(size_t)n)==n&&!fsync(fd);
 if(close(fd))ok=false;
 if(!ok||rename(tmp,"/data/rockbox-zx300/cloud-play-mode")){unlink(tmp);return false;}
 native.play_mode=mode;native.revision++;
 return true;
}
static struct {pid_t pid;char path[512],id[20];bool canceling;} cache_saves[2];
static void native_autosave_stop(int signal_number){(void)signal_number;zx_tag_cancel_requested=1;}
static void native_save_audio(const char*path,const cJSON*song,int slot){
 if(!native_auto_cache_enabled()||native.paused)return;
 if(native.clearing||!song||!*path||cache_saves[slot].pid||!strcmp(cache_saves[slot].path,path)||strncmp(path,NCACHE "/stream-",strlen(NCACHE "/stream-")))return;
 /* A handoff promotes the producer, not its cache writer. The writer keeps
  * its own fd and can finish after the promoted stream has been unlinked. */
 if(cache_saves[1-slot].pid&&!strcmp(cache_saves[1-slot].path,path))return;
 unsigned received=0,total=0;if(native_stream_progress(path,&received,&total)!=1||received!=total)return;
 char prefix[96];snprintf(prefix,sizeof(prefix),NCACHE "/stream-%s-",nstr(song,"id"));if(strncmp(path,prefix,strlen(prefix)))return;
 int fd=cache_open(path);if(fd<0)return;
 /* Snapshot quality before the parent can unlink the stream sidecars. */
 cJSON*q=cache_source_info(path);
 sigset_t cancel_mask,cancel_old;
 sigemptyset(&cancel_mask);sigaddset(&cancel_mask,SIGTERM);
 sigprocmask(SIG_BLOCK,&cancel_mask,&cancel_old);
 pid_t p=fork();
 if(!p){
  signal(SIGTERM,native_autosave_stop);zx_tag_cancel_requested=0;
  sigprocmask(SIG_SETMASK,&cancel_old,NULL);
  cJSON*copy=cJSON_Duplicate(song,true);
  if(copy){
   cJSON_DeleteItemFromObjectCaseSensitive(copy,"quality");
   if(q)cJSON_AddItemToObject(copy,"quality",q);
  }else cJSON_Delete(q);
  bool ok=copy&&cache_commit(fd,copy,total);
  cJSON_Delete(copy);close(fd);_exit(ok?0:1);
 }
 sigprocmask(SIG_SETMASK,&cancel_old,NULL);
 cJSON_Delete(q);close(fd);
 if(p>0){
  cache_saves[slot].canceling=false;
  cache_saves[slot].pid=p;snprintf(cache_saves[slot].path,sizeof(cache_saves[slot].path),"%s",path);
  snprintf(cache_saves[slot].id,sizeof(cache_saves[slot].id),"%s",nstr(song,"id"));
 }
}
static void native_save_tick(void){
 for(int i=0;i<2;i++)if(cache_saves[i].pid){
  int s;pid_t p=native_poll_child(cache_saves[i].pid,&s);
  if(!p)continue;
  bool canceled=cache_saves[i].canceling;
  cache_saves[i].pid=0;cache_saves[i].canceling=false;
  if(canceled){cache_saves[i].path[0]=0;cache_saves[i].id[0]=0;continue;}
  if(p<0||!WIFEXITED(s)||WEXITSTATUS(s))snprintf(native.message,sizeof(native.message),"离线缓存未保存，请检查存储空间");
#ifdef NETEASE_KEEP_SONGS
  else media_offer(cache_saves[i].id,MEDIA_PLAY);
#endif
 }
#ifdef ZX300_RUST_LITE
 /* Reap first. Only periodic copies yield to downloads and other copies.
  * Explicit stop and track changes still get their last chance to save. */
 if((!*native.stream_path&&!*native.prefetch_path)||native.stream.pid||native.prefetch.pid||
    native.waiting||native.buffering||native.download_recovering||native.output_resume||
    cache_saves[0].pid||cache_saves[1].pid||rust_pressure_sample())return;
#endif
 native_save_audio(native.stream_path,native_song(),0);
#ifdef ZX300_RUST_LITE
 if(cache_saves[0].pid)return;
#endif
 cJSON*next=cJSON_GetArrayItem(native.queue,native.index+1);if(!strcmp(nstr(next,"id"),native.prefetch_id))native_save_audio(native.prefetch_path,next,1);
}
static void native_cancel_auto_cache(void){
 for(int i=0;i<2;i++)if(cache_saves[i].pid>0){
  cache_saves[i].canceling=true;
  kill(cache_saves[i].pid,SIGTERM);
 }
}
static void native_hold_stream(bool hold){
 if(native.stream.pid>0)kill(native.stream.pid,hold?SIGSTOP:SIGCONT);
}
static void native_cancel_prefetch(void){
 native_cancel(&native.prefetch.pid);native_remove_stream(native.prefetch_path);
 native.prefetch_id[0]=native.prefetch_cached_id[0]=0;native.prefetch_received=native.prefetch_total=0;native.prefetch_status=-2;native.prefetch_failed=false;
 native.prefetch_retries=0;native.prefetch_retry_at=0;
}
static void native_drop_prefetch(void){
 cJSON*next=cJSON_GetArrayItem(native.queue,native.index+1);if(!strcmp(nstr(next,"id"),native.prefetch_id))native_save_audio(native.prefetch_path,next,1);
 native_cancel_prefetch();
}
static bool native_start_stream(struct native_job*j,char*path,size_t size,const char*id,const char*slot){
 /* Next can promote a still-running prefetch without renaming its pipes.
  * Reserve the other slot in BOTH directions, including download retries:
  * even a reaped prefetch needs its announcement when it becomes current. */
 if(j==&native.prefetch&&!strcmp(native.stream.out,NROOT "/prefetch.out"))slot="stream";
 if(j==&native.stream&&*native.prefetch_id&&!strcmp(native.prefetch.out,NROOT "/stream.out"))slot="prefetch";
 snprintf(j->out,sizeof(j->out),NROOT "/%s.out",slot);snprintf(j->err,sizeof(j->err),NROOT "/%s.err",slot);
 unlink(j->out);unlink(j->err);snprintf(j->arg,sizeof(j->arg),"%s",id);
 if(j==&native.stream){native.announced=false;native.start=(struct stream_start){0};}
 j->pid=native_spawn(BASE "/network/worker.sh","ui-stream",id,j->out,j->err);
 if(j->pid<=0){j->pid=0;*path=0;return false;}
 snprintf(path,size,NCACHE "/stream-%s-%ld.mp3",id,(long)j->pid);return true;
}
static bool power_write(bool hold,const char *key){
 int fd=open(hold?"/sys/power/wake_lock":"/sys/power/wake_unlock",O_WRONLY|O_CLOEXEC);
 if(fd<0)return false;
 bool ok=write(fd,key,strlen(key))==(ssize_t)strlen(key);close(fd);
 return ok;
}
#include "playback_power.h"
#include "stream_trace.h"
#include "pcm_idle_restore.h"
#include "decoder_transport.h"
#include "playback_recovery.h"
static cJSON*native_song(void){return cJSON_GetArrayItem(native.queue,native.index);}
static bool native_local_is_current(const char *path){
 if(!native.active||!native.queue||!path||!*path)return false;
 cJSON *song=cJSON_GetArrayItem(native.queue,native.index);
 return song&&!strcmp(path,nstr(song,"localPath"));
}
static void native_local_lyric_query(char *out,size_t cap){
 char title[170],artist[90];
 cJSON *song=native_song();
 native_lyric_field(nstr(song,"name"),title,sizeof(title));
 native_lyric_field(nstr(song,"artist"),artist,sizeof(artist));
 cJSON *d=cJSON_GetObjectItemCaseSensitive(song,"duration");
 unsigned duration=cJSON_IsNumber(d)?(unsigned)d->valuedouble:0;
 snprintf(out,cap,"%s\t%s\t%u",title,artist,duration);
}
/* A finished, verified private stream already contains the bytes a manual
 * download needs. The device's /contents filesystem does not support hard
 * links, so copy the audio with its tiny state/quality sidecars under a
 * batch-owned stream name. Only status==1 (full size + MD5 verified),
 * quality-matched, regular files are accepted. Orphaned finished streams are
 * eligible too, so a download can reuse a file left by an earlier playback. */
static bool native_copy_file(const char *from,const char *to){
 int in=open(from,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
 if(in<0)return false;
 int out=open(to,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
 if(out<0){close(in);return false;}
 char buf[65536];bool ok=true;
 for(;;){
  ssize_t n=read(in,buf,sizeof(buf));
  if(n<0){if(errno==EINTR)continue;ok=false;break;}
  if(!n)break;
  ssize_t off=0;
  while(off<n){ssize_t w=write(out,buf+off,(size_t)(n-off));
   if(w<0){if(errno==EINTR)continue;ok=false;break;}off+=w;}
  if(!ok)break;
 }
 if(close(in))ok=false;
 if(close(out))ok=false;
 if(!ok)unlink(to);
 return ok;
}
static bool native_adopt_candidate(const char *source,const char *id,const char *quality,const char *target){
 char prefix[96];snprintf(prefix,sizeof(prefix),NCACHE "/stream-%s-",id);
 if(strncmp(source,prefix,strlen(prefix)))return false;
 unsigned received=0,total=0;
 if(native_stream_progress(source,&received,&total)!=1||!total||received!=total)return false;
 struct stat st;if(lstat(source,&st)||!S_ISREG(st.st_mode)||st.st_size!=(off_t)total)return false;
 cJSON *q=cache_source_info(source);if(!q)return false;
 const char *requested=nstr(q,"requested");
 bool quality_ok=requested&&*requested&&!strcmp(requested,quality);
 cJSON_Delete(q);if(!quality_ok)return false;
 char source_state[560],source_quality[560],target_state[560],target_quality[560];
 snprintf(source_state,sizeof(source_state),"%s.state",source);
 snprintf(source_quality,sizeof(source_quality),"%s.quality",source);
 snprintf(target_state,sizeof(target_state),"%s.state",target);
 snprintf(target_quality,sizeof(target_quality),"%s.quality",target);
 unlink(target_state);unlink(target_quality);
 if(!native_copy_file(source_state,target_state)||
    !native_copy_file(source_quality,target_quality)||
    !native_copy_file(source,target)){
  unlink(target_state);unlink(target_quality);unlink(target);return false;
 }
 return true;
}
static bool native_adopt_stream(const char *id,const char *quality,char *out,size_t size){
 if(!id||!*id||!quality||!*quality||!out||!size)return false;
 char target[512];snprintf(target,sizeof(target),NCACHE "/stream-%s-%ld.mp3",id,(long)getpid());
 char target_state[560],target_quality[560];
 snprintf(target_state,sizeof(target_state),"%s.state",target);
 snprintf(target_quality,sizeof(target_quality),"%s.quality",target);
 unlink(target);unlink(target_state);unlink(target_quality);
 const char *sources[2]={native.stream_path,native.prefetch_path};
 const char *current=nstr(cJSON_GetArrayItem(native.queue,native.index),"id");
 for(int i=0;i<2;i++){
  const char *source=sources[i];
  if(!source||!*source)continue;
  if(i==0&&(!current||strcmp(current,id)))continue;
  if(!strcmp(source,target))continue;
  if(native_adopt_candidate(source,id,quality,target)){snprintf(out,size,"%s",target);return true;}
 }
 DIR *d=opendir(NCACHE);
 if(!d)return false;
 char prefix[96];snprintf(prefix,sizeof(prefix),"stream-%s-",id);
 size_t plen=strlen(prefix);
 struct dirent *e;
 while((e=readdir(d))){
  size_t n=strlen(e->d_name);
  if(n<=plen+4||strncmp(e->d_name,prefix,plen)||strcmp(e->d_name+n-4,".mp3"))continue;
  size_t digits=n-4-plen;
  if(strspn(e->d_name+plen,"0123456789")!=digits)continue;
  char source[600];snprintf(source,sizeof(source),NCACHE "/%s",e->d_name);
  if(!strcmp(source,target))continue;
  if(native_adopt_candidate(source,id,quality,target)){closedir(d);snprintf(out,size,"%s",target);return true;}
 }
 closedir(d);
 return false;
}
#include "playback_companions.h"
/* Browsing artwork has its own single worker. It must not replace the current
 * song's art job, metadata result, lyric revision or playback queue. */
static bool native_thumbnail(const char*id){
 if(!artwork_key_valid(id)||native.jobs[4].pid||native.waiting||native.clearing)return false;
 bool thumb=id[0]=='a'||id[0]=='s'||id[0]=='p';
#ifdef NETEASE_KEEP_SONGS
 if(thumb){
  char file[160];snprintf(file,sizeof(file),NCACHE "/%s.jpg",id);
  int fd=artwork_open(file,NULL,NULL);
  if(fd>=0){close(fd);media_notify(id,MEDIA_ART);return true;}
  if(media_thumbnail_busy())return false;
  if(native_bluetooth()||media_thumbnail_deferred())return false;
 }else{
  if(media_thumbnail_busy())return false;
  if(media_cover(id)){media_notify(id,MEDIA_ART);return true;}
  if(native_bluetooth()||media_thumbnail_deferred())return false;
 }
#else
 char file[160];snprintf(file,sizeof(file),NCACHE "/%s.jpg",id);
 struct stat st;
 if(lstat(file,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=1048576){
  snprintf(native.thumb_id,sizeof(native.thumb_id),"%s",id);native.thumb_revision++;return true;
 }
#endif
 char net[64];native_line("/tmp/zx300-pan-r22/status",net,sizeof(net));
 if(strcmp(net,"connected"))return false;
 bool ok=native_job_start(4,"thumbnail","ui-art",id,false);
 if(ok)native.thumb_started=now();return ok;
}
static bool native_forgetting_phone(void){
 return native.jobs[0].pid&&!strcmp(native.jobs[0].kind,"forget-phone");
}
#ifdef NETEASE_KEEP_SONGS
#include "cache_catalog.h"
#endif
static void native_play(int index){
 if(native_forgetting_phone())return;
 if(!native.player&&!decoder_power_retry())return;
 if(native.output_resume||(native.jobs[0].pid&&!strcmp(native.jobs[0].kind,"audio-output"))||(native_bluetooth()&&native_pan_owned())){snprintf(native.message,sizeof(native.message),"正在交还蓝牙控制器，请稍后播放");return;}
 if(native_pan_audio()){
  char state[80];native_line("/tmp/zx300-pan-r22/audio-status",state,sizeof(state));state[strcspn(state," ")]=0;
  if(!native_pan_owned()||(strcmp(state,"ready")&&strcmp(state,"streaming"))){snprintf(native.message,sizeof(native.message),"蓝牙耳机尚未就绪，请在音频输出中连接实验耳机");return;}
 }
 int n=cJSON_GetArraySize(native.queue);if(index<0||index>=n)return;
 const char*id=nstr(cJSON_GetArrayItem(native.queue,index),"id");
 int prefetched=native_stream_progress(native.prefetch_path,&native.prefetch_received,&native.prefetch_total);
 bool reuse=*native.prefetch_id&&!strcmp(id,native.prefetch_id)&&!native.prefetch_failed&&prefetched!=-1&&
     (native.prefetch.pid>0||prefetched==1);
 native_cancel(&native.jobs[4].pid);
#ifdef NETEASE_KEEP_SONGS
 native_companion_reset();
#endif
 for(int i=1;i<=3;i++)native_cancel(&native.jobs[i].pid);
 native_stop_audio();native.index=index;native.elapsed=native.received=native.total=0;native.source_rate=native.source_bits=native.source_channels=native.output_bits=0;native.ended=false;native.liked=false;native.lrc[0]=0;native.lyric_revision++;
 native.message[0]=0;
 const char*local=nstr(cJSON_GetArrayItem(native.queue,index),"localPath");
 bool local_track=*local;
 if(*local){
  if(!library_local_path_valid(local)){native.waiting=false;native.stream_failed=true;snprintf(native.message,sizeof(native.message),"本地音频文件不可用");return;}
  native_drop_prefetch();native.offline=true;
  snprintf(native.stream_path,sizeof(native.stream_path),"%s",local);
  native.waiting=true;native_stream_progress(local,&native.received,&native.total);
 }else{
 char cached[512];native.offline=(native.offline_only||native_bluetooth()||cache_matches(id,native_quality()))&&cache_ready(id,cached,sizeof(cached));
 if(native.offline){native_drop_prefetch();snprintf(native.stream_path,sizeof(native.stream_path),"%s",cached);native.waiting=true;native_stream_progress(cached,&native.received,&native.total);}
 else if(native.offline_only||native_bluetooth()){native_drop_prefetch();native.waiting=false;}
 else if(reuse){
  native.stream=native.prefetch;snprintf(native.stream_path,sizeof(native.stream_path),"%s",native.prefetch_path);
  native.received=native.prefetch_received;native.total=native.prefetch_total;native.waiting=true;
  memset(&native.prefetch,0,sizeof(native.prefetch));native.prefetch_path[0]=native.prefetch_id[0]=0;
  native.prefetch_received=native.prefetch_total=0;native.prefetch_failed=false;
  native.prefetch_retries=0;native.prefetch_retry_at=0;
 }else{
  native_drop_prefetch();native.waiting=native_start_stream(&native.stream,native.stream_path,sizeof(native.stream_path),id,"stream");
  }
 }
 native.art_attempts=0;native.art_ready=false;native.art_retry_at=0;
#ifdef NETEASE_KEEP_SONGS
 if(local_track){
  native.art_ready=media_cover(id);
  if(!native.art_ready&&local_cover_install(id,local))native.art_ready=media_cover(id);
  native.art_attempts=3;native.art_revision++;
  bool have=local_lyrics_read(local,native.lrc,sizeof(native.lrc));
  native.lyric_revision++;
  if(!have){
   char query[300];native_local_lyric_query(query,sizeof(query));
   if(native_job_start(2,"local-lyrics","ui-local-lyrics",query,false))
    snprintf(native.jobs[2].local,sizeof(native.jobs[2].local),"%s",local);
  }
 }else{
  native.art_ready=media_cover(id);native.art_revision++;
  if(media_lyrics(id,native.lrc,sizeof(native.lrc)))native.lyric_revision++;
  if(native.offline||native.offline_only||native_bluetooth()){
   native.art_attempts=3;
   if(native.offline&&(!native.art_ready||!*native.lrc))media_offer(id,MEDIA_PLAY);
  }else if(native.waiting)native_companion_begin(id);
 }
#else
 if(native.offline||native.offline_only||native_bluetooth()){char file[512];snprintf(file,sizeof(file),NCACHE "/%s.jpg",id);native.art_ready=access(file,R_OK)==0;native.art_attempts=3;native.art_revision++;snprintf(file,sizeof(file),NCACHE "/%s.lrc",id);native_read(file,native.lrc,sizeof(native.lrc));native.lyric_revision++;}
 else {native_art_start();native_job_start(2,"lyrics","ui-lyrics",id,false);native_lookup_like(id);}
#endif
 if(!native.waiting){native.stream_failed=true;snprintf(native.message,sizeof(native.message),native_bluetooth()?"蓝牙耳机模式仅播放已缓存音乐；请先切回有线模式缓存歌曲":native.offline_only?"该歌曲缓存不完整，请联网重新播放后再试":"无法连接音源，请重试");}
#ifdef NETEASE_KEEP_SONGS
 catalog_slide();
#endif
}
static unsigned native_shuffle_state;
static int native_random_other_index(int current,int count){
 if(count<=1)return current;
 if(!native_shuffle_state)native_shuffle_state=(unsigned)now()^0x9e3779b9u;
 int pick=current;
 for(int tries=0;tries<8;tries++){
  native_shuffle_state^=native_shuffle_state<<13;
  native_shuffle_state^=native_shuffle_state>>17;
  native_shuffle_state^=native_shuffle_state<<5;
  pick=(int)(native_shuffle_state%(unsigned)count);
  if(pick!=current)break;
 }
 return pick;
}
static int native_next_index(void){
 int count=native.queue?cJSON_GetArraySize(native.queue):0;
 if(count<=0)return -1;
 int mode=native_play_mode();
 if(mode==2)return native_random_other_index(native.index,count);
 if(native.index+1<count)return native.index+1;
 return mode==1?0:-1;
}
static void native_play_next(void){
 int index=native_next_index();
 if(index>=0)native_play(index);
}
static void native_play_previous(void){
 int count=native.queue?cJSON_GetArraySize(native.queue):0;
 if(count<=0)return;
 int mode=native_play_mode(),index;
 if(mode==2)index=native_random_other_index(native.index,count);
 else if(native.index>0)index=native.index-1;
 else index=(mode==1&&count>1)?count-1:0;
 native_play(index);
}
#ifdef NETEASE_KEEP_SONGS
#include "cache_batch.h"
static void cache_prune_queue(void);
#endif
static void native_close(void){
 native.art_retry_at=0;
#ifdef NETEASE_KEEP_SONGS
 native_companion_reset();
 batch_stop();
 media_stop(MEDIA_PLAY|MEDIA_BATCH);
#endif
 native_stop_audio();native_drop_prefetch();
 for(int i=0;i<5;i++){
  if(i==0&&(native_forgetting_phone()||!strcmp(native.jobs[i].kind,"delete-cache")))continue;
  native_cancel(&native.jobs[i].pid);
 }
 native.active=false;native.clearing=false;native.hold=false;native.qr_size=0;memset(native.key_down,0,sizeof(native.key_down));
}
static void native_toggle(void){
 if(native_forgetting_phone())return;
 if(!native.player&&!decoder_power_retry())return;
 if(native.download_recovering){native.paused=!native.paused;if(native.paused){native_cancel_auto_cache();native_hold_stream(true);}else{native_hold_stream(false);native.download_deadline=now()+180000;}return;}
 if(native.output_resume){native.paused=!native.paused;if(native.paused){native_cancel_auto_cache();native_hold_stream(true);}else native_hold_stream(false);return;}
 if(!native.player){if(native.start_seek&&!native.waiting&&*native.stream_path){native.paused=false;native_hold_stream(false);native.download_attempt=0;native.download_deadline=0;native.output_resume=true;native.reconnect_deadline=native.reconnect_after=0;native.reconnect_attempt=0;native.output_deadline=now()+60000;return;}if(native.waiting){native.paused=!native.paused;if(native.paused){native_cancel_auto_cache();native_hold_stream(true);}else native_hold_stream(false);return;}if(native.queue)native_play(native.index);return;}
 native.paused=!native.paused;if(native.paused){native_cancel_auto_cache();native_hold_stream(true);}else native_hold_stream(false);decoder_control(PB_PAUSE,native.paused);
}
static void native_volume(int v){
 if(v<0)v=0;if(v>120)v=120;native.volume=v;native.volume_revision++;decoder_control(PB_VOLUME,(unsigned)v);
 const char*path=native_volume_path();
 char temp[128];snprintf(temp,sizeof(temp),"%s.new",path);FILE*f=fopen(temp,"w");if(f){fprintf(f,"%d\n",v);if(!fclose(f))rename(temp,path);}
}
static void native_load_volume(void){
 char text[24];native_line(native_volume_path(),text,sizeof(text));
 char *end;long v=strtol(text,&end,10);native.volume=*text&&!*end&&v>=0&&v<=120?v:((native_wireless_audio()||native_balanced())?24:31);native.volume_revision++;
}
static void native_key(unsigned code,int value){
 if(!native.active||code>KEY_MAX)return;
 if(code==35){native.hold=value!=0;return;}
 bool was_down=native.key_down[code],pressed=value!=0&&value!=2&&!was_down;
 native.key_down[code]=value!=0;if(native.hold)return;
 if(pressed||(value==2&&was_down)){if(code==115)native_volume(native.volume+1);if(code==114)native_volume(native.volume-1);}
 if(pressed){if(code==105)native_play_previous();if(code==106)native_play_next();if(code==28)native_toggle();}
}
static int native_qr_encode(const char*text,char*out,size_t capacity){
 uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(10)],bits[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
 if(!qrcodegen_encodeText(text,temp,bits,qrcodegen_Ecc_MEDIUM,1,10,qrcodegen_Mask_AUTO,true))return 0;
 int n=qrcodegen_getSize(bits);if(n*n+1>(int)capacity)return 0;
 for(int y=0;y<n;y++)for(int x=0;x<n;x++)out[y*n+x]=qrcodegen_getModule(bits,x,y)?'1':'0';
 out[n*n]=0;return n;
}
static void native_qr(const char*text){
 native.qr_size=native_qr_encode(text,native.qr_bits,sizeof(native.qr_bits));
 if(!native.qr_size)native.qr_bits[0]=0;
}
static const char*native_error(const char*s){
 if(strstr(s,"unsupported_source_format"))return "该音源格式暂不支持，请选择其他音质";
 if(strstr(s,"quality_request_failed"))return "音质请求失败，请重试";
 if(strstr(s,"radio_properties_unavailable"))return "蓝牙控制器未就绪，请稍后重试";
 if(strstr(s,"radio_busy"))return "蓝牙正在使用，请稍后再试";
 if(strstr(s,"bluetooth_scan_failed"))return "蓝牙搜索未完成，请稍后重试";
 if(strstr(s,"phone_changed"))return "已选手机已变更，请重新确认";
 if(strstr(s,"phone_busy"))return "蓝牙正在使用，请稍后再试";
 if(strstr(s,"phone_stop_failed"))return "未能断开热点，已保留手机记录";
 if(strstr(s,"phone_forget_failed"))return "无法忽略此热点，请检查连接后重试";
 if(strstr(s,"audio_range_rejected"))return "音源不支持续传，请重新播放当前歌曲";
 if(strstr(s,"audio_checksum_mismatch"))return "歌曲下载校验失败，请重新下载";
 if(strstr(s,"insufficient_cache_space"))return "存储空间不足，请清理播放缓存";
 if(strstr(s,"select_headphone_first"))return "请先扫描并选择实验耳机";
 if(strstr(s,"pan_audio_unavailable"))return "尚未安装热点与耳机实验后端";
 if(strstr(s,"radio_reserved"))return "蓝牙正在使用。连接热点请前往蓝牙联网";
 if(strstr(s,"pairing_required"))return "请在蓝牙联网中确认手机配对";
 if(strstr(s,"sony_audio_in_use"))return "请先在 Sony 设置关闭蓝牙音频，再连接手机热点";
 if(strstr(s,"sony_audio_active"))return "当前为蓝牙耳机模式，请在音频输出中切回有线模式后联网";
 if(strstr(s,"sony_audio_unavailable"))return "Sony 蓝牙服务尚未恢复，请返回 Sony 设置检查蓝牙";
 if(strstr(s,"login_required"))return "请先登录网易云音乐";
 if(strstr(s,"not_available"))return "该歌曲暂无可用音源或需要相应播放权限";
 if(strstr(s,"no_lyrics"))return "这首歌暂无歌词";
 if(strstr(s,"qr_expired"))return "二维码已过期，请重新获取";
 if(strstr(s,"clock_unavailable")||strstr(s,"clock_needs_sync")||strstr(s,"clock_set_failed"))
  return "请在 Sony 设置中校准日期和时间，再打开网易云音乐";
 if(strstr(s,"rtc_checkpoint_failed"))return "播放器无法保存时间，请检查日期和时间设置";
 if(strstr(s,"seed_unavailable")||strstr(s,"entropy_needs_seed")||strstr(s,"seed_init_failed"))
  return "播放器安全随机数初始化失败，请重启。若仍失败，请检查安装数据";
 if(strstr(s,"no_phone"))return "请先选择已开启蓝牙网络共享的手机";
 return "请求未完成，请检查网络后重试";
}
/* The radio runs the same inquiry for PAN phones and experimental headsets.
 * The requested operation, not the active audio jack, identifies the target. */
static const char*native_job_error(const char*kind,const char*err){
#ifdef NETEASE_KEEP_SONGS
 if(!strcmp(kind,"daily")&&strstr(err,"error=collection_request_failed"))
  return "每日推荐暂时不可用，请稍后重试";
#endif
 if(strstr(err,"bluetooth_scan_failed")){
  if(!strcmp(kind,"scan"))return "请检查手机蓝牙和网络共享，保持手机可被发现后重试";
  if(!strcmp(kind,"scan-headphones"))return "请确认耳机处于配对状态后重试";
 }
 return native_error(err);
}
/* The worker may name a FLAC stream .mp3. Use the same signature as
 * player.c so its frame-aware prebuffer is the only startup gate. */
static bool native_flac_prefix(const char *path){
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return false;
    char magic[4];
    bool flac=pread(fd,magic,sizeof(magic),0)==4&&!memcmp(magic,"fLaC",4);
    close(fd);
    return flac;
}
#include "playback_engine.h"
static void native_tick(void){
#ifdef NETEASE_KEEP_SONGS
 batch_tick();
#endif
 native_wake(native_should_wake());
 native_save_tick();
 /* A missing UI heartbeat expires only idle sessions, not ongoing playback,
  * buffering, a bounded download retry or an output handoff. */
 if(native.active&&!native_playback_pending()&&now()-native.heartbeat>20000)native_close();
 if(native.jobs[4].pid&&now()-native.thumb_started>30000)native_cancel(&native.jobs[4].pid);
 for(int i=0;i<5;i++){
  struct native_job*j=&native.jobs[i];if(!j->pid)continue;int status;pid_t p=native_poll_child(j->pid,&status);if(!p)continue;j->pid=0;
  bool ok=p>0&&WIFEXITED(status)&&WEXITSTATUS(status)==0;
  if(i==4){
#ifdef NETEASE_KEEP_SONGS
   if(ok&&(j->arg[0]=='a'||j->arg[0]=='s'||j->arg[0]=='p')&&artwork_key_valid(j->arg)){
    char file[160];snprintf(file,sizeof(file),NCACHE "/%s.jpg",j->arg);
    int art=artwork_open(file,NULL,NULL);
    if(art>=0){close(art);media_notify(j->arg,MEDIA_ART);}
   }else if(ok&&media_cover(j->arg))media_notify(j->arg,MEDIA_ART);
#else
   if(ok){snprintf(native.thumb_id,sizeof(native.thumb_id),"%s",j->arg);native.thumb_revision++;}
#endif
   continue;
  }
  if(i==3){char liked[32];native_line(j->out,liked,sizeof(liked));native.liked=ok&&!strcmp(liked,"liked");continue;}
  if(i==1){
   /* A queue replacement can retire this track before the child is reaped.
    * Never undo a newer publication by the background media worker. */
   if(!native.active||native.clearing||native.art_ready||strcmp(j->arg,nstr(native_song(),"id")))continue;
#ifdef NETEASE_KEEP_SONGS
   ok=ok&&media_cover(j->arg);
#endif
   if(ok){native.art_ready=true;native.art_revision++;native.art_retry_at=0;}
   else native.art_retry_at=native_art_retry_at(false);
   continue;
  }
  if(i==2){
   if(!strcmp(j->kind,"local-lyrics")){
    bool current=native_local_is_current(j->local);
    if(ok&&*j->local)local_lyrics_save_file(j->local,j->out);
    if(current){native_read(j->out,native.lrc,sizeof(native.lrc));if(!ok)native.lrc[0]=0;native.lyric_revision++;}
    continue;
   }
   native_read(j->out,native.lrc,sizeof(native.lrc));if(!ok)native.lrc[0]=0;native.lyric_revision++;continue;
  }
  native.revision++;snprintf(native.kind,sizeof(native.kind),"%s",j->kind);
  if(ok){native_read(j->out,native.result,sizeof(native.result));native.message[0]=0;if(!strcmp(j->kind,"clear-cache"))native.clearing=false;
#ifdef NETEASE_KEEP_SONGS
   account_result(&cloud_login,j->kind,true,native.result,"");
   restore_blocked=false;
   if(!strcmp(j->kind,"delete-cache"))cache_prune_queue();
   if(catalog.file.count&&(!strcmp(j->kind,"cached")||!strcmp(j->kind,"delete-cache"))){
    cJSON *summary=cJSON_Parse(native.result);
    catalog_refresh(nstr(summary,"catalog"));cJSON_Delete(summary);
   }
#endif
   if(!strcmp(j->kind,"audio-output"))native_load_volume();
   if(!strcmp(j->kind,"login")||!strcmp(j->kind,"verify")){
    char *url=strchr(native.result,'\t');if(url){url++;url[strcspn(url,"\r\n")]=0;native_qr(url);}
   }
#ifdef NETEASE_KEEP_SONGS
   if(!strcmp(j->kind,"like")||!strcmp(j->kind,"unlike"))
    native_companion_liked(j->arg,!strcmp(j->kind,"like"));
#else
   if(!strcmp(j->arg,nstr(native_song(),"id"))){if(!strcmp(j->kind,"like"))native.liked=true;if(!strcmp(j->kind,"unlike"))native.liked=false;}
#endif
  }else{
   if(!strcmp(j->kind,"audio-output")){native.output_resume=false;native.paused=true;native.decoder_error=true;}
   if(!strcmp(j->kind,"clear-cache"))native.clearing=false;
   char err[2048];native_read(j->err,err,sizeof(err));native.result[0]=0;
#ifdef NETEASE_KEEP_SONGS
   account_result(&cloud_login,j->kind,false,"",err);
   restore_blocked=!strcmp(j->kind,"restore-network")&&strstr(err,"radio_reserved");
#endif
   snprintf(native.message,sizeof(native.message),"%s",native_job_error(j->kind,err));
  }
 }
 /* Consume a due timer once. A cancelled or stale request must not retry on
  * every launcher tick, including after returning to a different queue. */
 if(native.art_retry_at&&now()>=native.art_retry_at){
  native.art_retry_at=0;
  if(!native.clearing&&!strcmp(native.jobs[1].arg,nstr(native_song(),"id")))native_art_start();
 }
 native_playback_tick();
#ifdef NETEASE_KEEP_SONGS
 native_companion_tick();
 /* Keep reaping an existing background worker, but don't start a second
  * metadata transfer when an audio download completes mid-request. */
 if(media.pid||(!native.jobs[1].pid&&!native.jobs[2].pid&&!native.jobs[3].pid))media_tick();
#endif
}
static void native_prefetch_tick(void){
 if(!native_next_cache_enabled()){
  if(*native.prefetch_id||native.prefetch.pid)native_cancel_prefetch();
  return;
 }
 bool stalled=native.buffering||native.download_recovering||native.stream_failed;
 cJSON*next=cJSON_GetArrayItem(native.queue,native.index+1);const char*id=nstr(next,"id");
 if(*native.prefetch_id && strcmp(native.prefetch_id,id))native_drop_prefetch();
 if(native.prefetch_retry_at&&now()<native.prefetch_retry_at)return;
 if(native.prefetch_failed&&!native.prefetch.pid){
  if(!native.prefetch_retry_at)return;
  unsigned retries=native.prefetch_retries;
  native_drop_prefetch();native.prefetch_retries=retries;
 }
 if(*native.prefetch_id){
  native_refresh_prefetch(stalled);
  /* Yield bandwidth immediately, but keep verified audio for Next. Dropping
   * it would start a cache copy during a stall and lose the direct handoff. */
  bool low_reserve=native.stream.pid&&!native.tail_ready&&native.received<native.total&&
      !native_prefix_reserve(native.received,native.total,native.elapsed,nint(native_song(),"duration"),4000,96u*1024u);
  if((stalled||low_reserve)&&native.prefetch_status!=1){native_drop_prefetch();return;}
#ifdef ZX300_RUST_LITE
  /* A completed sidecar can precede producer exit. Preserve it for handoff. */
  if(native.prefetch.pid&&native.prefetch_status!=1&&
     (rust_pressure_sample()&(ZX_PRESSURE_BACKOFF|ZX_PRESSURE_UNKNOWN))){
   fprintf(stderr,"RUST_LITE_PREFETCH_CANCEL pressure=%u current_bytes=%u\n",rust_mem_state,native.total);
   native_drop_prefetch();return;
  }
#endif
  if(native.prefetch.pid){int status;pid_t p=native_poll_child(native.prefetch.pid,&status);if(p){native.prefetch.pid=0;
   native_refresh_prefetch(true);
   native.prefetch_failed=p<0||!WIFEXITED(status)||WEXITSTATUS(status)!=0||native.prefetch_status!=1;
   if(native.prefetch_failed&&native.prefetch_retries<2){
    char reason[2048];native_read(native.prefetch.err,reason,sizeof(reason));
    if(strstr(reason,"download_retryable=1")){
     native.prefetch_retry_at=now()+(native.prefetch_retries?10000:3000);
     native.prefetch_retries++;
    }
   }
  }}return;
 }
 if(stalled||native.offline_only||native_bluetooth()||(*native.prefetch_cached_id&&!strcmp(id,native.prefetch_cached_id)))return;
 if(!native.active||!native.player||native.paused||native.waiting||native.output_resume||native.clearing||!native_id(id))return;
 int duration=nint(native_song(),"duration");
 /* A live producer outside the tail cannot qualify yet. Avoid opening its
  * sidecar at the launcher polling rate for the entire track. */
 if(native.stream.pid&&!native_prefetch_due(native.elapsed,duration))return;
 for(int i=0;i<5;i++)if(native.jobs[i].pid)return;
#ifdef NETEASE_KEEP_SONGS
 if(batch.job.pid||media.pid)return;
 if((companion.art||companion.lyrics)&&native_companion_ready())return;
#endif
 bool saving=cache_saves[0].pid||cache_saves[1].pid;
 if(saving)return;
 int stream_status=native_stream_progress(native.stream_path,&native.received,&native.total);
 if(!native_prefetch_ready(stream_status,native.received,native.total,native.elapsed,duration,
                           native.stream.pid>0,native.tail_ready))return;
#ifdef ZX300_RUST_LITE
 if(zx_rust_prefetch(rust_pressure_sample(),native.total,native.received,stream_status,native.elapsed,duration,saving))return;
#endif
 /* The launcher calls this before native_save_tick(). If the last block
  * arrived in the prefetch window, commit it first. Otherwise a slow next
  * download could defer the current copy until stop or queue handoff. */
 if(stream_status==1)native_save_audio(native.stream_path,native_song(),0);
 if(cache_saves[0].pid)return;
 char cached_next[512];if(cache_matches(id,native_quality())&&cache_ready(id,cached_next,sizeof(cached_next))){
  snprintf(native.prefetch_cached_id,sizeof(native.prefetch_cached_id),"%s",id);
#ifdef NETEASE_KEEP_SONGS
  media_offer(id,MEDIA_PLAY);
#endif
  return;
 }
 /* A cached song can start before the phone is connected. Do not spend
  * the retry budget on a missing hotspot or poll disk every UI tick. */
 char net[64];native_line(PAN_STATUS_FILE,net,sizeof(net));
 if(strcmp(net,"connected")){native.prefetch_retry_at=now()+1000;return;}
 native.prefetch_retry_at=0;
 snprintf(native.prefetch_id,sizeof(native.prefetch_id),"%s",id);native.prefetch_status=-2;
 native.prefetch_failed=!native_start_stream(&native.prefetch,native.prefetch_path,sizeof(native.prefetch_path),id,"prefetch");
}

static bool native_select_output(const char *arg){
  if(strcmp(arg,"bluetooth")&&strcmp(arg,"wired")&&strcmp(arg,"balanced")&&strcmp(arg,"pan-bluetooth"))return false;
  if(native.jobs[0].pid||native.clearing||(native.output_resume&&!native.reconnect_deadline))return false;
  if(!strcmp(native_output(),!strcmp(arg,"bluetooth")?"sony-bluetooth":arg))return true;
  /* The original Sony stack cannot keep PAN online. Do not destroy a working
   * stream that has not downloaded enough to survive that radio handoff. */
  if(!strcmp(arg,"bluetooth")&&native.active&&native_playback_pending()&&!native.offline){
   unsigned received=0,total=0;
   if(native_stream_progress(native.stream_path,&received,&total)!=1||received!=total){snprintf(native.message,sizeof(native.message),"请等当前歌曲缓存完成，或选择热点 + 蓝牙耳机继续在线播放");return true;}
  }
  native_suspend_output();
  native.art_retry_at=0;
#ifdef NETEASE_KEEP_SONGS
  companion.art=false;
#endif
  for(int i=1;i<5;i++)native_cancel(&native.jobs[i].pid);
  bool started=native_job_start(0,"audio-output","audio",arg,true);if(!started){native.output_resume=false;native.paused=true;native.decoder_error=true;}return started;
}

static bool native_player_value(cJSON *request,bool seek){
 cJSON *item=cJSON_GetObjectItemCaseSensitive(request,"value");
 if(!cJSON_IsNumber(item)||item->valuedouble!=item->valueint||
    item->valueint<0||item->valueint>(seek?86400000:120))return false;
 int value=item->valueint;
 if(!seek){native_volume(value);return true;}
 if(!native_playback_pending())return false;
 int duration=nint(native_song(),"duration");
 if(duration>0&&value>duration)value=duration;
 /* Seeking inside a verified local file does not consume PAN bandwidth. */
 unsigned received=0,total=0;
 if(!native.offline&&native_stream_progress(native.stream_path,&received,&total)!=1)native_drop_prefetch();
 native.tail_ready=false;native.elapsed=(unsigned)value;
 if(native.output_resume||native.download_recovering||!native.player)native.start_seek=(unsigned)value;
 else decoder_control(PB_SEEK,(unsigned)value);
 return true;
}
