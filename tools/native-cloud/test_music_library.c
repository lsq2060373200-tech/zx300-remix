/* SPDX-License-Identifier: MIT. Run from a fresh temporary directory. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#define main previous_service_main
#define NROOT "./session"
#define NCACHE "./session/cloud"
#define NETEASE_MUSIC_ROOT "./MUSIC"
#define AUDIO_HOLD "./session/test-sony-audio"
#define PAN_AUDIO_MODE "./session/test-pan-audio"
#define CLOUD_QUALITY_FILE "./session/test-quality"
#include "test_service.c"
#undef main

static void fixture(const char *path,const char *data){
 int f=open(path,O_WRONLY|O_CREAT|O_EXCL,0600);assert(f>=0);
 assert(write(f,data,strlen(data))==(ssize_t)strlen(data));assert(!close(f));
}
static void verify_song(const char *id,const char *expected){
 char path[512],bytes[32]={0};assert(cache_ready(id,path,sizeof(path)));
 int f=library_open(path);struct stat st;assert(f>=0&&!fstat(f,&st));
 size_t n=strlen(expected);assert(n<sizeof(bytes)&&st.st_size>=(off_t)n);
 if(strcmp(id,"789"))assert(library_marked(f,id)&&!library_marked(f,"111"));
 assert(pread(f,bytes,n,st.st_size-n)==(ssize_t)n&&!memcmp(bytes,expected,n));close(f);
 unsigned a,b;assert(native_stream_progress(path,&a,&b)==1&&a==b&&a==(unsigned)st.st_size);
}
static void check_cached_playback(void){
 /* Use the real asynchronous stream and prefetch publishers. Change tracks
  * before reaping either child, then play back entirely from disk. */
 native.queue=cJSON_Parse("[{\"id\":\"811\",\"name\":\"Now\"},{\"id\":\"812\",\"name\":\"Next\"}]");
 native.active=true;native.offline_only=true;
 for(int i=0;i<2;i++){
  char path[256],state[280];
  snprintf(path,sizeof(path),NCACHE "/stream-%d-13.mp3",811+i);
  snprintf(state,sizeof(state),"%s.state",path);
  fixture(path,"\xff\xfb\x90\x64test");fixture(state,"8 8 1\n");
  native_save_audio(path,cJSON_GetArrayItem(native.queue,i),i);
  assert(cache_saves[i].pid>0);
  native_remove_stream(path);
 }
 native.index=1;
 for(int i=0;i<500&&(cache_saves[0].pid||cache_saves[1].pid);i++){native_save_tick();usleep(10000);}
 assert(media.count==2&&media_waiting("811",MEDIA_ART)&&media_waiting("812",MEDIA_LRC));
 media_stop(MEDIA_PLAY);
 thumbnail_fixture(NCACHE "/811.jpg");fixture(NCACHE "/811.lrc","[00:01]第一首");
 thumbnail_fixture(NCACHE "/812.jpg");fixture(NCACHE "/812.lrc","[00:02]下一首");
 assert(!cache_clear_temporary());
 for(int i=1;i>=0;i--){
  native_play(i);
  assert(native.offline&&native.art_ready&&!media.count&&!native.stream.pid);
  assert(!strcmp(native.lrc,i?"[00:02]下一首":"[00:01]第一首"));
  for(int slot=0;slot<5;slot++)assert(!native.jobs[slot].pid);
 }
 native_close();cJSON_Delete(native.queue);native.queue=NULL;
 puts("Both save slots, immediate switch, persistence and offline playback with no workers passed");
}
int main(void){
 assert(!mkdir(NROOT,0700));assert(!mkdir(NCACHE,0700));assert(cache_directory());
 /* An older NCACHE may still hold three-digit NetEase timestamps. */
 fixture(NCACHE "/901.lrc","[00:01.000]第一句\n[00:02.5]第二句\n");
 thumbnail_fixture(NCACHE "/901.jpg");
 assert(!mkdir("./lyric-root",0700));
 assert(library_lyric_sidecar("./lyric-root","Test Song","901"));
 assert(access("./lyric-root/Test Song.jpg",F_OK));
 char lyric_sidecar[128]={0};int lyric_fd=open("./lyric-root/Test Song.lrc",O_RDONLY);
 assert(lyric_fd>=0&&read(lyric_fd,lyric_sidecar,sizeof(lyric_sidecar)-1)>0);close(lyric_fd);
 assert(!strcmp(lyric_sidecar,"[00:01.00]第一句\n[00:02.50]第二句\n"));
 unsigned char flac[47]="fLaC\200\0\0\42";
 memcpy(flac+42,"-test",5);
 int f=open("source",O_RDWR|O_CREAT|O_EXCL,0600);assert(f>=0&&write(f,flac,47)==47);
 cJSON *j=cJSON_Parse("{\"name\":\"a/b\",\"artist\":\"歌手\",\"id\":\"123\",\"quality\":{\"requested\":\"hires\"}}");
 assert(!cache_commit(f,j,4));assert(access(NETEASE_MUSIC_ROOT,F_OK));
 assert(!mkdir(NETEASE_MUSIC_ROOT,0700));assert(!mkdir(LIBRARY_DIR,0700));
 fixture(LIBRARY_DIR "/歌手 - a_b.flac","existing!");
 assert(cache_commit(f,j,47));assert(cache_commit(f,j,47));close(f);cJSON_Delete(j);
 assert(!access(LIBRARY_DIR "/歌手 - a_b (2).flac",F_OK));
 assert(access(OFFLINE "/123.mp3",F_OK));verify_song("123","-test");
 fixture("song","\xff\xfb\x90\x64test");f=open("song",O_RDONLY);
 j=cJSON_Parse("{\"name\":\"Track\",\"artist\":\"Artist\",\"id\":\"456\"}");
 assert(cache_commit(f,j,8));close(f);cJSON_Delete(j);verify_song("456","test");
 assert(!access(LIBRARY_DIR "/Artist - Track.mp3",F_OK));
 fixture(OFFLINE "/789.mp3","old");fixture(OFFLINE "/789.mp3.state","3 3 1\n");
 fixture(OFFLINE "/789.json","{\"id\":\"789\",\"bytes\":3}");verify_song("789","old");
 fixture(NCACHE "/stream-123-42.mp3","partial");fixture(OFFLINE "/456.part.42","partial");
 fixture(NCACHE "/account.json","private");fixture(LIBRARY_DIR "/mine.mp3","mine");
 assert(!cache_clear_temporary());assert(access(NCACHE "/stream-123-42.mp3",F_OK));
 assert(access(OFFLINE "/456.part.42",F_OK));assert(!access(NCACHE "/account.json",F_OK));
 assert(!access(LIBRARY_DIR "/mine.mp3",F_OK));verify_song("123","-test");
 verify_song("456","test");verify_song("789","old");
 j=catalog_build();assert(nint(j,"total")==3&&*nstr(j,"catalog"));cJSON_Delete(j);
 cJSON *invalid=cJSON_Parse("[\"123\",\"../456\"]");assert(!cache_delete_selected(invalid,0,"",""));cJSON_Delete(invalid);
 invalid=cJSON_Parse("[\"123\",\"123\"]");assert(!cache_delete_selected(invalid,0,"",""));cJSON_Delete(invalid);
 cJSON *ids=cJSON_Parse("[\"123\",\"456\",\"789\"]");
 j=cache_delete_selected(ids,20,"123","456");assert(j&&nint(j,"protected")==2&&nint(j,"removed")==1&&nint(j,"offset")==0);
 assert(cJSON_PrintPreallocated(j,native.result,sizeof(native.result),0));
 cache_prune_queue();
 cJSON *summary=cJSON_Parse(native.result);
 assert(summary&&!cJSON_GetObjectItem(summary,"deleted")&&nint(summary,"removed")==1&&
        nint(summary,"protected")==2&&!strcmp(nstr(summary,"catalog"),nstr(j,"catalog")));
 cJSON_Delete(summary);
 cJSON_Delete(j);assert(access(OFFLINE "/789.mp3",F_OK));verify_song("123","-test");verify_song("456","test");
 char saved[320];native_read(OFFLINE "/123.mp3.state",saved,sizeof(saved));
 assert(strstr(saved,"\n歌手 - a_b (2).flac\nRX2\n"));
 assert(cache_write(OFFLINE "/123.mp3.state","9 9 1\n歌手 - a_b.flac\nRX2\n"));
 assert(!cache_metadata("123"));
 assert(cache_write(OFFLINE "/123.mp3.state","9 9 1\n../source\n"));
 assert(!cache_metadata("123"));assert(library_open(OFFLINE "/123.mp3")<0);
 assert(!unlink(LIBRARY_DIR "/Artist - Track.mp3"));assert(!cache_metadata("456"));
 assert(!symlink("../../song",LIBRARY_DIR "/Artist - Track.mp3"));assert(!cache_metadata("456"));
 j=cache_delete_selected(ids,0,"","");assert(j&&nint(j,"failed")==3&&!nint(j,"removed"));cJSON_Delete(j);
 assert(!access("source",F_OK)&&!access("song",F_OK));
 assert(cache_write(OFFLINE "/123.mp3.state",saved));
 j=cache_delete_selected(ids,0,"","");assert(j&&nint(j,"removed")==1&&nint(j,"failed")==2);cJSON_Delete(j);cJSON_Delete(ids);
 assert(access(LIBRARY_DIR "/歌手 - a_b (2).flac",F_OK));
 assert(!access(LIBRARY_DIR "/歌手 - a_b.flac",F_OK));
 assert(!access(LIBRARY_DIR "/mine.mp3",F_OK)&&!access(NCACHE "/account.json",F_OK));
 check_cached_playback();
 {
  fixture("sidecar-song","\xff\xfb\x90\x64test");
  fixture(NCACHE "/990.lrc","[00:01.000]歌词\n");
  int sf=open("sidecar-song",O_RDONLY);assert(sf>=0);
  cJSON *sj=cJSON_Parse("{\"name\":\"SidecarLyrics\",\"artist\":\"Artist\",\"id\":\"990\"}");
  assert(sj&&cache_commit(sf,sj,8));close(sf);cJSON_Delete(sj);
  assert(!access(LIBRARY_DIR "/Artist - SidecarLyrics.mp3",F_OK));
  assert(!access(LIBRARY_DIR "/Artist - SidecarLyrics.lrc",F_OK));
  cJSON *one=cJSON_Parse("[\"990\"]");
  cJSON *deleted=cache_delete_selected(one,0,"","");
  assert(deleted&&nint(deleted,"removed")==1&&!nint(deleted,"failed"));
  assert(access(LIBRARY_DIR "/Artist - SidecarLyrics.mp3",F_OK));
  assert(access(LIBRARY_DIR "/Artist - SidecarLyrics.lrc",F_OK));
  cJSON_Delete(deleted);cJSON_Delete(one);
 }
 puts("Music library persistence, collisions, offline lookup and scoped cleanup passed");
 return 0;
}
