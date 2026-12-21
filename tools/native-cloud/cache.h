/* SPDX-License-Identifier: MIT. Completed audio only; no account storage here. */
#include <dirent.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#define OFFLINE NCACHE "/offline"
#include "quality.h"
#ifdef NETEASE_MUSIC_ROOT
#include "music_publish.h"
#endif
#define CACHE_AUDIO_MAX CLOUD_AUDIO_MAX
static bool cache_id(const char*s){size_t n=strlen(s);return n&&n<=18&&strspn(s,"0123456789")==n;}
static bool cache_filename(const char*name,const char*suffix,char*id){size_t n=strlen(name),z=strlen(suffix);if(n<=z||n-z>18||strcmp(name+n-z,suffix))return false;memcpy(id,name,n-z);id[n-z]=0;return cache_id(id);}
static bool cache_directory(void){struct stat st;if(mkdir(OFFLINE,0700)&&errno!=EEXIST)return false;return !lstat(OFFLINE,&st)&&S_ISDIR(st.st_mode);}
static int cache_open(const char*path){int f=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat st;if(f>=0&&(fstat(f,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||(uint64_t)st.st_size>CACHE_AUDIO_MAX)){close(f);f=-1;}return f;}
static cJSON*cache_metadata(const char*id){
 struct stat directory;if(lstat(OFFLINE,&directory)||!S_ISDIR(directory.st_mode)||!cache_id(id))return NULL;char p[512],data[4096];snprintf(p,sizeof(p),OFFLINE "/%s.json",id);
 int fd=cache_open(p);if(fd<0)return NULL;ssize_t n=read(fd,data,sizeof(data)-1);close(fd);if(n<=0||n>=(ssize_t)sizeof(data)-1)return NULL;data[n]=0;
 cJSON*j=cJSON_Parse(data);if(!j)return NULL;
 cJSON*v=cJSON_GetObjectItem(j,"id");if(!cJSON_IsString(v)||strcmp(v->valuestring,id)){cJSON_Delete(j);return NULL;}
 snprintf(p,sizeof(p),OFFLINE "/%s.mp3",id);
#ifdef NETEASE_MUSIC_ROOT
 fd=library_open(p);
#else
 fd=cache_open(p);
#endif
 struct stat st;bool ok=fd>=0&&!fstat(fd,&st);if(fd>=0)close(fd);
 v=cJSON_GetObjectItem(j,"bytes");ok=ok&&cJSON_IsNumber(v)&&v->valuedouble==st.st_size;
 snprintf(p,sizeof(p),OFFLINE "/%s.mp3.state",id);fd=cache_open(p);unsigned long a=0,b=0;int status=0;if(fd>=0){FILE*f=fdopen(fd,"r");if(f){if(fscanf(f,"%lu %lu %d",&a,&b,&status)!=3)status=0;fclose(f);}else close(fd);}
 if(!ok||status!=1||a!=b||b!=(unsigned long)st.st_size){cJSON_Delete(j);return NULL;}return j;
}
static cJSON*cache_source_info(const char*path){
 char file[560],buf[2048];snprintf(file,sizeof(file),"%s.quality",path);int fd=cache_open(file);if(fd<0)return NULL;
 ssize_t n=read(fd,buf,sizeof(buf)-1);close(fd);if(n<=0||n>=(ssize_t)sizeof(buf)-1)return NULL;buf[n]=0;
 cJSON*j=cJSON_Parse(buf);if(!cJSON_IsObject(j)){cJSON_Delete(j);return NULL;}return j;
}
static const char*cache_requested(const cJSON*j){cJSON*q=cJSON_GetObjectItemCaseSensitive(j,"quality");cJSON*v=cJSON_GetObjectItemCaseSensitive(q,"requested");return cloud_quality_or_default(cJSON_IsString(v)?v->valuestring:NULL);}
static bool cache_matches(const char*id,const char*quality){cJSON*j=cache_metadata(id);bool ok=j&&!strcmp(cache_requested(j),quality);cJSON_Delete(j);return ok;}
static bool cache_ready(const char*id,char*path,size_t size){cJSON*j=cache_metadata(id);if(!j)return false;cJSON_Delete(j);snprintf(path,size,OFFLINE "/%s.mp3",id);return true;}
static bool cache_write(const char*path,const char*data){int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return false;size_t n=strlen(data);bool ok=write(fd,data,n)==(ssize_t)n&&!fsync(fd);if(close(fd))ok=false;return ok;}
#ifdef NETEASE_MUSIC_ROOT
static void cache_song_tags(struct song_tags *t,const char *id,const cJSON *song){
 char path[512];snprintf(path,sizeof(path),NCACHE "/%s.json",id);
 int fd=cache_open(path);struct stat st;cJSON *detail=NULL;
 if(fd>=0){
  if(!fstat(fd,&st)&&st.st_size>0&&st.st_size<=131072){
   size_t n=(size_t)st.st_size;char *raw=malloc(n+1);
   if(raw&&tag_read(fd,0,raw,n)){raw[n]=0;detail=cJSON_ParseWithOpts(raw,NULL,1);}
   free(raw);
  }
  close(fd);
 }
 tag_collect(t,id,song,detail);cJSON_Delete(detail);
char cover[512];snprintf(cover,sizeof(cover),NCACHE "/%s.jpg",id);
if(access(cover,R_OK)==0)snprintf(t->cover_path,sizeof(t->cover_path),"%s",cover);
}
#endif
/* Run in a worker. The source fd stays valid if playback unlinks its stream. */
static bool cache_commit_unlocked(int source,const cJSON*song,unsigned bytes){
 const cJSON*v=cJSON_GetObjectItemCaseSensitive(song,"id");const char*id=cJSON_IsString(v)?v->valuestring:"";
#ifdef NETEASE_MUSIC_ROOT
 if(zx_tag_cancel_requested)return false;
#endif
 if(!cache_id(id)||!bytes||bytes>CACHE_AUDIO_MAX||!cache_directory())return false;
 if(cache_matches(id,cache_requested(song)))return true;
 struct stat st;struct statvfs space;if(fstat(source,&st)||!S_ISREG(st.st_mode)||(unsigned long)st.st_size!=bytes||statvfs(OFFLINE,&space)||(double)space.f_bavail*space.f_frsize<bytes+1048576)return false;
 char part[512],audio[512],state[540],meta[512],metapart[540];
 snprintf(part,sizeof(part),OFFLINE "/%s.part.%ld",id,(long)getpid());snprintf(audio,sizeof(audio),OFFLINE "/%s.mp3",id);
 snprintf(state,sizeof(state),"%s.state",audio);snprintf(meta,sizeof(meta),OFFLINE "/%s.json",id);snprintf(metapart,sizeof(metapart),"%s.part.%ld",meta,(long)getpid());
 int out=open(part,O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(out<0)return false;
#ifdef NETEASE_MUSIC_ROOT
 struct song_tags tags;cache_song_tags(&tags,id,song);
 bool ok=tag_audio(source,out,bytes,&tags)&&!fstat(out,&st)&&st.st_size>0&&
         (uint64_t)st.st_size<=CACHE_AUDIO_MAX&&library_marked(out,id);
 if(ok)bytes=(unsigned)st.st_size;
 if(zx_tag_cancel_requested)ok=false;
#else
 unsigned copied=0;char block[65536];bool ok=true;
 while(copied<bytes){size_t want=bytes-copied;if(want>sizeof(block))want=sizeof(block);ssize_t n=pread(source,block,want,copied);if(n<0&&errno==EINTR)continue;if(n<=0){ok=false;break;}size_t at=0;while(at<(size_t)n){ssize_t w=write(out,block+at,n-at);if(w<0&&errno==EINTR)continue;if(w<=0){ok=false;break;}at+=w;}if(!ok)break;copied+=n;}
#endif
 if(fsync(out))ok=false;
#ifndef NETEASE_MUSIC_ROOT
 if(close(out))ok=false;
#endif
 cJSON*j=cJSON_CreateObject();if(!j)ok=false;
 if(j){
  cJSON_AddStringToObject(j,"id",id);
#ifdef NETEASE_MUSIC_ROOT
  cJSON_AddStringToObject(j,"name",tags.title);
  cJSON_AddStringToObject(j,"artist",tags.artist);
  if(*tags.album)cJSON_AddStringToObject(j,"album",tags.album);
  if(*tags.track)cJSON_AddStringToObject(j,"track",tags.track);
  if(*tags.disc)cJSON_AddStringToObject(j,"disc",tags.disc);
#else
  for(int k=0;k<2;k++){const char*key=k?"artist":"name";v=cJSON_GetObjectItemCaseSensitive(song,key);cJSON_AddStringToObject(j,key,cJSON_IsString(v)?v->valuestring:k?"未知歌手":id);}
#endif
  v=cJSON_GetObjectItemCaseSensitive(song,"duration");cJSON_AddNumberToObject(j,"duration",cJSON_IsNumber(v)?v->valuedouble:0);cJSON_AddNumberToObject(j,"bytes",bytes);cJSON_AddBoolToObject(j,"cached",true);v=cJSON_GetObjectItemCaseSensitive(song,"quality");if(cJSON_IsObject(v))cJSON_AddItemToObject(j,"quality",cJSON_Duplicate(v,true));}
 char*json=j?cJSON_PrintUnformatted(j):NULL;char progress[80];snprintf(progress,sizeof(progress),"%u %u 1\n",bytes,bytes);
#ifdef NETEASE_MUSIC_ROOT
 char name[LIBRARY_NAME_SIZE],record[1024],statepart[540],folder[160],root[512];
 snprintf(statepart,sizeof(statepart),OFFLINE "/%s.state.part.%ld",id,(long)getpid());
 if(ok)ok=json&&!zx_tag_cancel_requested&&strlen(json)<4095&&cache_write(metapart,json)&&
   library_publish(out,part,id,cache_requested(song),
                   cJSON_GetStringValue(cJSON_GetObjectItem(j,"artist")),
                   cJSON_GetStringValue(cJSON_GetObjectItem(j,"name")),bytes,name);
 if(ok)zx_tag_cancel_requested=0;
 if(ok&&name[0]){
   library_download_root(root,sizeof(root),library_download_current());
   ok=library_lyric_sidecar(root,name,id);
 }
 if(close(out))ok=false;
 if(ok){
   snprintf(folder,sizeof(folder),"%s",library_download_current());
   snprintf(record,sizeof(record),"%s%s\nRX3\n%s\n",progress,name,folder);
   ok=cache_write(statepart,record)&&!rename(statepart,state)&&!rename(metapart,meta);
 }
 unlink(statepart);
#else
 if(ok)ok=json&&cache_write(metapart,json)&&!rename(part,audio)&&cache_write(state,progress)&&!rename(metapart,meta);
#endif
 free(json);cJSON_Delete(j);unlink(part);unlink(metapart);return ok;
}
static bool cache_commit(int source,const cJSON*song,unsigned bytes){
 if(!cache_directory())return false;int lock=open(OFFLINE "/.write.lock",O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);if(lock<0)return false;
 if(flock(lock,LOCK_EX)){close(lock);return false;}bool ok=cache_commit_unlocked(source,song,bytes);flock(lock,LOCK_UN);close(lock);return ok;
}
/* Historical non-stream caches have a producer-written MD5 sidecar. Verify
 * before importing, without network or a shell command assembled from text. */
#ifndef CACHE_MD5_PROGRAM
#define CACHE_MD5_PROGRAM "/system/xbin/busybox"
#define CACHE_MD5_BUSYBOX 1
#endif
static bool cache_legacy_hash(int fd,const char*expected){
 int pipefd[2];if(pipe(pipefd))return false;pid_t p=fork();if(!p){close(pipefd[0]);dup2(pipefd[1],1);close(pipefd[1]);int source=fcntl(fd,F_DUPFD,10);if(source<0)_exit(2);char path[64];snprintf(path,sizeof(path),"/proc/self/fd/%d",source);
#ifdef CACHE_MD5_BUSYBOX
 execl(CACHE_MD5_PROGRAM,"busybox","md5sum",path,NULL);
#else
 execl(CACHE_MD5_PROGRAM,"md5sum",path,NULL);
#endif
 _exit(2);}
 close(pipefd[1]);char result[128]={0};ssize_t n=read(pipefd[0],result,sizeof(result)-1);close(pipefd[0]);int status=0;if(p<=0)return false;while(waitpid(p,&status,0)<0&&errno==EINTR){}return n>=32&&WIFEXITED(status)&&WEXITSTATUS(status)==0&&!strncmp(expected,result,32);
}
static void cache_import_legacy(void){
 DIR*d=opendir(NCACHE);if(!d)return;struct dirent*e;
 while((e=readdir(d))){char id[24],path[512];if(!cache_filename(e->d_name,".mp3",id)||cache_ready(id,path,sizeof(path)))continue;
  /* An explicit removal must not be undone by the legacy importer. */
  snprintf(path,sizeof(path),OFFLINE "/%s.removed",id);
  if(!access(path,F_OK))continue;
  snprintf(path,sizeof(path),NCACHE "/%s.md5",id);int h=cache_open(path);if(h<0)continue;char hash[34]={0};ssize_t n=read(h,hash,33);close(h);if(n<32||strspn(hash,"0123456789abcdef")!=32)continue;
  snprintf(path,sizeof(path),NCACHE "/%s.mp3",id);int fd=cache_open(path);if(fd<0)continue;struct stat st;
  if(!fstat(fd,&st)&&cache_legacy_hash(fd,hash)){cJSON*j=cJSON_CreateObject();cJSON_AddStringToObject(j,"id",id);char name[48];snprintf(name,sizeof(name),"已缓存歌曲 %s",id);cJSON_AddStringToObject(j,"name",name);
   char metadata[65536];snprintf(path,sizeof(path),NCACHE "/%s.json",id);int mf=cache_open(path);if(mf>=0){ssize_t z=read(mf,metadata,sizeof(metadata)-1);close(mf);if(z>0&&z<(ssize_t)sizeof(metadata)-1){metadata[z]=0;cJSON*old=cJSON_Parse(metadata);cJSON*v=cJSON_GetObjectItem(old,"name");if(cJSON_IsString(v)&&strlen(v->valuestring)<=512){cJSON_DeleteItemFromObject(j,"name");cJSON_AddStringToObject(j,"name",v->valuestring);}v=cJSON_GetObjectItem(old,"duration");if(!v)v=cJSON_GetObjectItem(old,"dt");if(cJSON_IsNumber(v))cJSON_AddNumberToObject(j,"duration",v->valuedouble);cJSON*a=cJSON_GetObjectItem(old,"artists");if(!a)a=cJSON_GetObjectItem(old,"ar");v=cJSON_GetObjectItem(cJSON_GetArrayItem(a,0),"name");if(cJSON_IsString(v)&&strlen(v->valuestring)<=512)cJSON_AddStringToObject(j,"artist",v->valuestring);cJSON_Delete(old);}}
   cache_commit(fd,j,st.st_size);cJSON_Delete(j);}close(fd);
 }closedir(d);
}
#ifndef NETEASE_KEEP_SONGS
/* The independent Music+ client still speaks the original paged protocol. */
static int cache_sort(const void*a,const void*b){return strcmp(*(const char*const*)a,*(const char*const*)b);}
static cJSON*cache_catalog(unsigned offset){
 cJSON*result=cJSON_CreateObject(),*rows=cJSON_AddArrayToObject(result,"items");unsigned count=0,total=0;double bytes=0;char**ids=NULL;
 DIR*d=opendir(OFFLINE);struct dirent*e;if(d){while((e=readdir(d))){char id[24];if(!cache_filename(e->d_name,".json",id))continue;char**next=realloc(ids,(count+1)*sizeof(*ids));if(!next)break;ids=next;ids[count]=strdup(id);if(!ids[count])break;count++;}closedir(d);}
 if(count)qsort(ids,count,sizeof(*ids),cache_sort);
 for(unsigned i=0;i<count;i++){cJSON*j=cache_metadata(ids[i]);free(ids[i]);if(!j)continue;cJSON*v=cJSON_GetObjectItem(j,"bytes");bytes+=v->valuedouble;
  if(total>=offset&&total<offset+20)cJSON_AddItemToArray(rows,j);else cJSON_Delete(j);total++;
 }free(ids);cJSON_AddNumberToObject(result,"offset",offset);cJSON_AddNumberToObject(result,"total",total);cJSON_AddNumberToObject(result,"bytes",bytes);return result;
}
#endif
static bool cache_owned_name(const char*n,bool offline){
 char id[24];if(cache_filename(n,".mp3",id)||cache_filename(n,".mp3.state",id)||cache_filename(n,".mp3.state.next",id)||cache_filename(n,".md5",id))return true;
 if(offline){if(cache_filename(n,".json",id))return true;const char*p=strstr(n,".part.");if(p&&p>n&&(size_t)(p-n)<=24){char base[32];memcpy(base,n,p-n);base[p-n]=0;if(cache_id(base)||cache_filename(base,".json",id)||cache_filename(base,".state",id))return p[6]&&strspn(p+6,"0123456789")==strlen(p+6);}return false;}
 if(strncmp(n,"stream-",7))return false;const char*p=strchr(n+7,'-');if(!p||p-n-7<1||p-n-7>18)return false;memcpy(id,n+7,p-n-7);id[p-n-7]=0;if(!cache_id(id))return false;p++;size_t z=strspn(p,"0123456789");return z&&(!strcmp(p+z,".mp3")||!strcmp(p+z,".mp3.state")||!strcmp(p+z,".mp3.state.next")||!strcmp(p+z,".mp3.quality")||!strcmp(p+z,".mp3.ranges")||!strcmp(p+z,".mp3.ranges.next")||!strcmp(p+z,".mp3.request")||!strcmp(p+z,".mp3.request.next"));
}
static int cache_clean_files(const char*path,bool offline,bool temporary){
 struct stat dir;
 if(lstat(path,&dir))return errno==ENOENT?0:1;
 if(!S_ISDIR(dir.st_mode))return 1;
 DIR*d=opendir(path);
 if(!d)return errno==ENOENT?0:1;
 struct dirent*e;int failed=0;
 while((e=readdir(d))){
  const char *name=e->d_name;
  if(!cache_owned_name(name,offline))continue;
  if(temporary&&(offline?!strstr(name,".part."):strncmp(name,"stream-",7)))continue;
  struct stat st;
  if(fstatat(dirfd(d),name,&st,AT_SYMLINK_NOFOLLOW)||!S_ISREG(st.st_mode))continue;
  if(unlinkat(dirfd(d),name,0))failed++;
 }
 closedir(d);return failed;
}
static inline int cache_clear_directory(const char*path,bool offline){
 return cache_clean_files(path,offline,false);
}
#ifdef NETEASE_KEEP_SONGS
static int cache_clear_temporary(void){
 if(!cache_directory())return 1;
 int lock=open(OFFLINE "/.write.lock",O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);
 if(lock<0)return 1;
 if(flock(lock,LOCK_EX)){close(lock);return 1;}
 int failed=cache_clean_files(OFFLINE,true,true)+cache_clean_files(NCACHE,false,true);
 flock(lock,LOCK_UN);close(lock);
 return failed;
}
#endif
