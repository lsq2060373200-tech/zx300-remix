#define main existing_api_test_main
#define NROOT "/tmp/zx300-r32-test"
#define NCACHE "/tmp/zx300-r32-test/cache"
#define CLOUD_QUALITY_FILE NROOT "/quality"
#define PAN_STATUS_FILE NROOT "/status"
#define AUDIO_HOLD NROOT "/sony-audio"
#define PAN_AUDIO_MODE NROOT "/pan-audio"
#include "test_service.c"
#include "music_tags.h"
#undef main
static void fixture(const char *path,unsigned received,unsigned total,int status){
 FILE*f=fopen(path,"w");assert(f);assert(!ftruncate(fileno(f),total));fclose(f);
 char side[600];snprintf(side,sizeof(side),"%s.state",path);f=fopen(side,"w");assert(f);fprintf(f,"%u %u %d\n",received,total,status);fclose(f);
}
static void reset_offline(void){
 for(int i=0;i<2;i++)if(cache_saves[i].pid){int s;assert(waitpid(cache_saves[i].pid,&s,0)==cache_saves[i].pid);}
 memset(cache_saves,0,sizeof(cache_saves));cache_clear_directory(OFFLINE,true);
}
static void check_copy_handoff(const char *next){
 /* Slot 1 was started before Next. The same stream now belongs to slot 0.
  * Its writer must stay unique even if the explicit stop path runs. */
 cJSON *song=cJSON_GetArrayItem(native.queue,1);
 native.paused=true;native_save_audio(next,song,1);assert(!cache_saves[1].pid);native.paused=false;
 native_save_audio(next,song,1);assert(cache_saves[1].pid>0);
 native_save_audio(next,song,0);assert(!cache_saves[0].pid);
 reset_offline();
}
#ifdef ZX300_RUST_LITE
static void check_admission(const char *current){
 /* Mirror the launcher order, where prefetch runs before the save tick. */
 native.player=getpid();native.elapsed=100000;
 rust_mem_at=now();rust_mem_state=0;
 fixture(current,800000,1000000,0);native_prefetch_tick();
 assert(!*native.prefetch_id&&!cache_saves[0].pid);
 fixture(current,1000000,1000000,1);
 rust_mem_state=ZX_PRESSURE_LOW|ZX_PRESSURE_WRITE_BUSY;native_prefetch_tick();native_save_tick();
 assert(!*native.prefetch_id&&!cache_saves[0].pid);
 assert(!native_memory_busy());
 rust_mem_state=ZX_PRESSURE_LOW|ZX_PRESSURE_BACKOFF;assert(native_memory_busy());
 native_prefetch_tick();assert(!*native.prefetch_id&&!cache_saves[0].pid);
 rust_mem_state=ZX_PRESSURE_UNKNOWN;assert(native_memory_busy());
 rust_mem_state=0;native.buffering=true;native_prefetch_tick();native_save_tick();
 assert(!*native.prefetch_id&&!cache_saves[0].pid);
 native.buffering=false;native.elapsed=12000;rust_mem_state=ZX_PRESSURE_LOW;native_prefetch_tick();
 /* Check before the periodic tick is allowed to reap a fast writer. */
 assert(!*native.prefetch_id&&cache_saves[0].pid>0);
 native_prefetch_tick();assert(!*native.prefetch_id);
 reset_offline();native.elapsed=0;native.player=0;
}
#endif
static void check_early_and_tail_start(const char *current){
 /* Simulate a completed, already saved 24-bit track. No external worker
  * is required: test_service.c uses a nonexistent network script. */
 native.player=getpid();native.elapsed=12000;
 fixture(current,50507983,50507983,1);
 strcpy(cache_saves[0].path,current);
#ifdef ZX300_RUST_LITE
 rust_mem_at=now();rust_mem_state=ZX_PRESSURE_LOW;
#endif
 native.offline_only=true;native_prefetch_tick();assert(!*native.prefetch_id);
 native.offline_only=false;native.paused=true;native_prefetch_tick();assert(!*native.prefetch_id);
 native.paused=false;native.jobs[2].pid=1;native_prefetch_tick();assert(!*native.prefetch_id);
 native.jobs[2].pid=0;batch.job.pid=1;native_prefetch_tick();assert(!*native.prefetch_id);
 batch.job.pid=0;
 unlink(PAN_STATUS_FILE);
 native_prefetch_tick();
 assert(!*native.prefetch_id&&!native.prefetch.pid&&native.prefetch_retry_at&&!native.prefetch_retries);
 FILE *net=fopen(PAN_STATUS_FILE,"w");assert(net);fputs("connected\n",net);fclose(net);
 native.prefetch_retry_at=0;
 for(unsigned i=0;i<sizeof(cloud_quality_levels)/sizeof(*cloud_quality_levels);i++){
  cJSON *request=cJSON_CreateObject();
  cJSON_AddStringToObject(request,"command","quality");
  cJSON_AddStringToObject(request,"arg",cloud_quality_levels[i]);
  assert(native_action(request));cJSON_Delete(request);
  assert(!*native.prefetch_id&&!native.prefetch.pid&&!strcmp(native_quality(),cloud_quality_levels[i]));
  native_prefetch_tick();
  assert(!strcmp(native.prefetch_id,"456")&&native.prefetch.pid>0);
 }
 /* A seek while the current file is complete retains the next producer. */
 pid_t ahead=native.prefetch.pid;
 native.player=0;native.waiting=true;
 cJSON *seek=cJSON_Parse("{\"value\":4000}");
 assert(native_player_value(seek,true)&&native.prefetch.pid==ahead&&native.start_seek==4000);
 cJSON_Delete(seek);native.waiting=false;native.start_seek=0;native.player=getpid();
 native_drop_prefetch();unlink(CLOUD_QUALITY_FILE);
 /* Only retry a failed worker that explicitly marked a transient fault.
  * Simulate reaping, without connecting to a real phone or service. */
 strcpy(native.prefetch.err,NROOT "/prefetch.err");strcpy(native.prefetch_id,"456");
 FILE *fault=fopen(native.prefetch.err,"w");assert(fault);fputs("download_retryable=1\n",fault);fclose(fault);
 for(unsigned i=0;i<3;i++){
  pid_t p=fork();assert(p>=0);if(!p)_exit(1);
  native.prefetch.pid=p;native.prefetch_failed=false;native.prefetch_retry_at=0;
  for(int k=0;k<200&&native.prefetch.pid;k++){native_prefetch_tick();usleep(1000);}
  assert(native.prefetch_failed&&!native.prefetch.pid);
  assert(native.prefetch_retries==(i<2?i+1:2));
  assert((native.prefetch_retry_at!=0)==(i<2));
 }
 native_drop_prefetch();
 /* The current song was itself promoted from the prefetch slot. Sharing
  * the network in its final quarter must leave its pipe files intact. */
 native.stream.pid=1;strcpy(native.stream.out,NROOT "/prefetch.out");
 native.elapsed=90000;fixture(current,7700000,10000000,0);
 native_prefetch_tick();assert(!*native.prefetch_id);
 fixture(current,9500000,10000000,0);native_prefetch_tick();
 assert(!strcmp(native.prefetch_id,"456")&&native.prefetch.pid>0);
 assert(strcmp(native.prefetch.out,native.stream.out)&&!strcmp(native.prefetch.out,NROOT "/stream.out"));
 native.elapsed=113000;native_prefetch_tick();
 assert(!native.prefetch.pid&&!*native.prefetch_id);
 /* A retry of the promoted song must not unlink an already reaped
  * next song's announcement. That file is still required on handoff. */
 strcpy(native.prefetch_id,"456");strcpy(native.prefetch.out,NROOT "/stream.out");
 FILE *marker=fopen(native.prefetch.out,"w");assert(marker);
 fputs("/CloudMusic/stream-456-102.mp3\n",marker);fclose(marker);
 native.stream.pid=0;
 char retry[512];
 assert(native_start_stream(&native.stream,retry,sizeof(retry),"123","stream"));
 assert(!strcmp(native.stream.out,NROOT "/prefetch.out"));
 assert(!strcmp(native.stream.err,NROOT "/prefetch.err"));
 native_cancel(&native.stream.pid);
 char saved[128];native_line(native.prefetch.out,saved,sizeof(saved));
 assert(!strcmp(saved,"/CloudMusic/stream-456-102.mp3"));
 unlink(native.prefetch.out);native.prefetch_id[0]=0;unlink(PAN_STATUS_FILE);
 native.stream.pid=0;native.stream.out[0]=0;native.elapsed=0;native.player=0;
 cache_saves[0].path[0]=0;fixture(current,1000000,1000000,1);
}
int main(void){
 signal(SIGPIPE,SIG_IGN);mkdir(NROOT,0700);mkdir(NCACHE,0700);reset_offline();
 assert(!native_prefetch_due(89999,120000));assert(native_prefetch_due(90000,120000));
 assert(!native_prefetch_due(14000,20000));assert(native_prefetch_due(15000,20000));assert(!native_prefetch_due(20000,20000));assert(!native_prefetch_due(1,0));
 unsigned r=0,t=0;char current[512]=NCACHE "/stream-123-101.mp3",next[512]=NCACHE "/stream-456-102.mp3";
 fixture(current,4096,1000000,0);assert(native_stream_progress(current,&r,&t)==0&&r==4096&&t==1000000);
 {
  int in=open(current,O_RDONLY),out=open(NROOT "/tag-cancel-test",O_WRONLY|O_CREAT|O_TRUNC,0600);
  assert(in>=0&&out>=0);
  zx_tag_cancel_requested=1;assert(!tag_copy(in,out,0,1));zx_tag_cancel_requested=0;
  close(in);close(out);
 }
 fixture(current,1000001,1000000,0);assert(native_stream_progress(current,&r,&t)==-2);
 assert(r==4096&&t==1000000);
 fixture(current,1000000,1000000,0);assert(native_stream_progress(current,&r,&t)==0&&r==t);
 fixture(current,0,1000000,-1);assert(native_stream_progress(current,&r,&t)==-1&&!r&&t==1000000);
 /* A library sidecar starts with the same progress record. Do not parse
  * the UTF-8 filename or RX2 marker as additional progress fields. */
 FILE *side=fopen(NCACHE "/stream-123-101.mp3.state","w");assert(side);
 assert(fputs("536870912 536870912 1\n歌手 - 曲目.flac\nRX2\n",side)>=0);assert(!fclose(side));
 assert(native_stream_progress(current,&r,&t)==1&&r==536870912&&t==r);
 fixture(current,1024,2048,1);assert(native_stream_progress(current,&r,&t)==-2);
 assert(r==536870912&&t==r);
 fixture(current,1000000,1000000,1);fixture(next,1000000,1000000,1);
 native.queue=cJSON_Parse("[{\"id\":\"123\",\"duration\":120000},{\"id\":\"456\",\"duration\":120000}]");native.active=true;
 check_copy_handoff(next);
 strcpy(native.stream_path,current);
#ifdef ZX300_RUST_LITE
 check_admission(current);
#endif
 check_early_and_tail_start(current);
 strcpy(native.prefetch_path,next);strcpy(native.prefetch_id,"456");strcpy(native.prefetch.arg,"456");
 strcpy(native.prefetch.out,NROOT "/prefetch.out");native.prefetch_received=native.prefetch_total=1000000;native.prefetch_status=1;
 /* A temporary current-track stall must not discard a complete next song. */
 native.buffering=true;native_prefetch_tick();native.buffering=false;
 assert(native.prefetch_status==1&&access(next,F_OK)==0&&!strcmp(native.prefetch_id,"456"));
#ifdef ZX300_RUST_LITE
 /* Pressure defers periodic copies. A published complete track remains
  * available even while the producer is still finishing up. */
 rust_mem_state=ZX_PRESSURE_LOW;rust_mem_at=now();
 native_save_tick();assert(!cache_saves[0].pid&&!cache_saves[1].pid);
 pid_t finishing=fork();assert(finishing>=0);if(!finishing){for(;;)pause();}
 native.prefetch.pid=finishing;native_prefetch_tick();
 assert(native.prefetch.pid==finishing&&native.prefetch_status==1&&access(next,F_OK)==0);
 native_cancel(&native.prefetch.pid);
#endif
 cJSON*state=native_state(),*cache=cJSON_GetObjectItem(state,"cache");assert(!strcmp(nstr(cache,"target"),"next")&&nint(cache,"percent")==100);cJSON_Delete(state);
 native_play(1);assert(native.index==1&&native.waiting&&!native.stream.pid);assert(!strcmp(native.stream_path,next));assert(access(current,F_OK)!=0&&access(next,F_OK)==0);assert(!*native.prefetch_id);
 native_close();reset_offline();assert(access(next,F_OK)!=0);cJSON_Delete(native.queue);native.queue=NULL;
 /* An in-flight producer must survive handoff (manual Next before 100%). */
 native.queue=cJSON_Parse("[{\"id\":\"123\"},{\"id\":\"456\"}]");native.index=0;native.active=true;
#ifdef ZX300_RUST_LITE
 /* Before manual handoff an incomplete background download can yield. */
 fixture(next,70000,1000000,0);strcpy(native.prefetch_path,next);strcpy(native.prefetch_id,"456");
 pid_t partial=fork();assert(partial>=0);if(!partial){for(;;)pause();}
 native.prefetch.pid=partial;rust_mem_state=ZX_PRESSURE_LOW|ZX_PRESSURE_BACKOFF;rust_mem_at=now();
 native_prefetch_tick();
 assert(!native.prefetch.pid&&!*native.prefetch_id&&access(next,F_OK)!=0);
 assert(kill(partial,0)<0&&errno==ESRCH);
#endif
 fixture(next,70000,1000000,0);strcpy(native.prefetch_path,next);strcpy(native.prefetch_id,"456");strcpy(native.prefetch.arg,"456");
 pid_t producer=fork();assert(producer>=0);if(!producer){for(;;)pause();}
 native.prefetch.pid=producer;native.prefetch_failed=false;
 native_play(1);assert(native.stream.pid==producer&&native.waiting&&kill(producer,0)==0);assert(!strcmp(native.stream_path,next));
 /* Even a prefetched stream must not start competing API workers before
  * initial playback, including a cover retry sent by the UI during handoff. */
 assert(native_companion_art_pending());
 assert(!native_art_start());native_companion_tick();
 for(int i=1;i<=3;i++)assert(!native.jobs[i].pid);
 native_close();reset_offline();assert(kill(producer,0)<0&&errno==ESRCH);assert(access(next,F_OK)!=0);cJSON_Delete(native.queue);native.queue=NULL;
 /* A failed sidecar cannot be promoted even before its producer exits. */
 native.queue=cJSON_Parse("[{\"id\":\"123\"},{\"id\":\"456\"}]");native.index=0;native.active=true;
 fixture(next,0,1000000,-1);strcpy(native.prefetch_path,next);strcpy(native.prefetch_id,"456");native.prefetch_failed=false;
 producer=fork();assert(producer>=0);if(!producer){for(;;)pause();}native.prefetch.pid=producer;
 native_play(1);assert(strcmp(native.stream_path,next));assert(access(next,F_OK)!=0);assert(kill(producer,0)<0&&errno==ESRCH);
 native_close();reset_offline();cJSON_Delete(native.queue);native.queue=NULL;
 /* A replaced queue must never consume a different track's prefetched file. */
 native.queue=cJSON_Parse("[{\"id\":\"123\"},{\"id\":\"789\"}]");native.index=0;strcpy(native.prefetch_id,"456");strcpy(native.prefetch_path,next);fixture(next,100,200,0);
 native_prefetch_tick();assert(!*native.prefetch_id&&access(next,F_OK)!=0);cJSON_Delete(native.queue);native.queue=NULL;
 puts("prefetch: all qualities, early completion, buffered tail, promotion, cleanup and queue invalidation passed");return 0;
}
