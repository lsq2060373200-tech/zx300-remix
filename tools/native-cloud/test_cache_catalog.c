/* SPDX-License-Identifier: MIT. Run in a fresh temp directory. */
#define _GNU_SOURCE
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include "cJSON.h"
#ifdef _WIN32
#include <windows.h>
#define O_NOFOLLOW 0
#define O_CLOEXEC 0
#define rename(x,y) (!MoveFileExA((x),(y),MOVEFILE_REPLACE_EXISTING))
#else
#define O_BINARY 0
#endif
#define OFFLINE "."
#define NROOT "."
static unsigned reads;
static char long_title[2401];
static bool fail_reader;
static uint64_t now(void){static unsigned t=123456;return ++t;}
static bool cache_id(const char*s){size_t n=strlen(s);return n&&n<=18&&strspn(s,"0123456789")==n;}
static bool cache_filename(const char*name,const char*suffix,char*id){size_t n=strlen(name),z=strlen(suffix);if(n<=z||n-z>18||strcmp(name+n-z,suffix))return false;memcpy(id,name,n-z);id[n-z]=0;return cache_id(id);}
static const char*nstr(const cJSON*j,const char*k){cJSON*v=cJSON_GetObjectItemCaseSensitive(j,k);return cJSON_IsString(v)?v->valuestring:"";}
static int nint(cJSON*j,const char*k){cJSON*v=cJSON_GetObjectItemCaseSensitive(j,k);return cJSON_IsNumber(v)?v->valueint:0;}
static bool media_cover(const char *id){return !!(atoi(id)%2);}
static cJSON *cache_metadata(const char*id){
 reads++;
 if(fail_reader&&reads==300){errno=ENOMEM;return NULL;}
 if(!strcmp(id,"999999"))return NULL;
 cJSON *j=cJSON_CreateObject();
 cJSON_AddStringToObject(j,"id",id);
 cJSON_AddStringToObject(j,"name",*long_title?long_title:"Long title / 长歌名");
 cJSON_AddStringToObject(j,"artist","Artist");
 cJSON_AddNumberToObject(j,"duration",54321);
 cJSON_AddNumberToObject(j,"bytes",123);
 cJSON *q=cJSON_AddObjectToObject(j,"quality");
 cJSON_AddStringToObject(q,"level","lossless");
 cJSON_AddStringToObject(q,"format","flac");
 return j;
}
static void touch_id(unsigned i){
 char p[32];snprintf(p,sizeof(p),"%06u.json",i);
 FILE *f=fopen(p,"w");assert(f);assert(!fclose(f));
}
/* A minimal playback owner checks that catalog windows never own the full list. */
static struct {cJSON *queue;int index;uint32_t queue_revision;} native;
static void native_stop_audio(void){}
static void native_drop_prefetch(void){}
static int library_resolve(const char *key,char *resolved,size_t capacity){(void)key;(void)resolved;(void)capacity;return -1;}
static bool local_cover_install(const char *id,const char *audio){(void)id;(void)audio;return false;}
#include "cache_catalog.h"
static unsigned compact_allocations;
static void *track_compact_alloc(size_t n){compact_allocations++;return malloc(n);}
static void check_compact_row(void){
 /* Compare serialized bytes including the LZ4 tag, not just reparsed data. */
 const char *const fixtures[]={
  "{\"id\":\"000001\",\"name\":\"甲 / \\\"乙\\\"\",\"artist\":\"\\b\\f\\n\\r\\t\\\\\\u0001\\u001e\","
  "\"duration\":-2147483648,\"artLocal\":true,\"quality\":{\"level\":\"无损\",\"format\":\"flac\"}}",
  "{\"id\":\"000002\",\"name\":\"000002\",\"artist\":\"\",\"duration\":0,\"artLocal\":false}"
 };
 for(unsigned i=0;i<2;i++){
  cJSON *song=cJSON_Parse(fixtures[i]);assert(song);
  if(i)cJSON_DeleteItemFromObjectCaseSensitive(song,"name");
  FILE *f=fopen("compact.tmp","w+b");assert(f);
  assert(catalog_write_row(f,fixtures[i]));
  long n=ftell(f);assert(n>0&&n<256);
  cJSON_Hooks hooks={track_compact_alloc,free};compact_allocations=0;
  cJSON_InitHooks(&hooks);
  assert(catalog_compact(song,nstr(song,"id"),f));
  cJSON_InitHooks(NULL);
#ifdef ZX300_RUST_LITE
  assert(!compact_allocations);
#else
  assert(compact_allocations>0);
#endif
  assert(ftell(f)==n*2&&!fseek(f,0,SEEK_SET));
  unsigned char bytes[512];
  assert(fread(bytes,(size_t)n,2,f)==2&&!memcmp(bytes,bytes+n,(size_t)n));
  assert(!fclose(f)&&!unlink("compact.tmp"));
  cJSON_Delete(song);
 }
}
static void check_record_limits(void){
 /* Alternate small packed records with an incompressible row, then corrupt
  * each kind. Never let bad metadata enter the active queue. */
 FILE *f=fopen("catalog-fixture.tmp","w+b");assert(f);
 struct catalog_header h={.count=3};
 uint32_t offsets[33];offsets[0]=sizeof(h)+4*sizeof(*offsets);
 const char *sample="{\"id\":\"123\",\"name\":\"歌曲\",\"artist\":\"Artist\",\"duration\":12000,\"artLocal\":true}";
 assert(!fseek(f,offsets[0],SEEK_SET));
 for(unsigned i=0;i<3;i++){
  assert(catalog_write_row(f,i==1?"{\"id\":\"7\"}":sample));
  offsets[i+1]=(uint32_t)ftell(f);
 }
 assert(!fseek(f,sizeof(h),SEEK_SET)&&fwrite(offsets,4,4,f)==4);
 cJSON *list=catalog_rows(f,&h,0,3);assert(list&&cJSON_GetArraySize(list)==3);
 assert(!strcmp(nstr(cJSON_GetArrayItem(list,1),"id"),"7"));
 assert(!strcmp(nstr(cJSON_GetArrayItem(list,2),"name"),"歌曲"));
 cJSON_Delete(list);
 assert(!fseek(f,offsets[1]+3,SEEK_SET)&&fputc(0,f)!=EOF);
 assert(!catalog_slice(f,&h,1,1,true));
#ifdef ZX300_RUST_LITE
 assert(offsets[1]-offsets[0]<strlen(sample));
 assert(!fseek(f,offsets[0],SEEK_SET)&&fgetc(f)==0);
 assert(!fseek(f,offsets[0]+1,SEEK_SET)&&fputc(255,f)!=EOF&&fputc(255,f)!=EOF);
 assert(!catalog_slice(f,&h,0,1,true));
#endif
 /* Wire limit applies after expansion, even when all 32 records fit on disk. */
 h.count=32;offsets[0]=sizeof(h)+sizeof(offsets);
 char row[1025];memset(row,'x',sizeof(row));
 memcpy(row,sample,strlen(sample)-1);
 memcpy(row+strlen(sample)-1,",\"extra\":\"",10);
 memcpy(row+1022,"\"}",3);
 assert(!fseek(f,offsets[0],SEEK_SET));
 for(unsigned i=0;i<32;i++){
  assert(catalog_write_row(f,row));offsets[i+1]=(uint32_t)ftell(f);
 }
 assert(!fseek(f,sizeof(h),SEEK_SET)&&fwrite(offsets,sizeof(offsets),1,f)==1);
 assert(!catalog_slice(f,&h,0,32,false));
 char *raw=catalog_slice(f,&h,0,32,true);assert(raw);
 cJSON *page=cJSON_Parse(raw);free(raw);
 assert(cJSON_GetArraySize(cJSON_GetObjectItem(page,"items"))==31);cJSON_Delete(page);
 assert(!fclose(f)&&!unlink("catalog-fixture.tmp"));
}
int main(void){
 check_compact_row();
 check_record_limits();
 cJSON *empty=catalog_build();assert(empty&&nint(empty,"total")==0&&!reads);
 char start[72];snprintf(start,sizeof(start),"%s/0/8",nstr(empty,"catalog"));
 assert(!catalog_get(start));cJSON_Delete(empty);
 for(int i=236;i>=0;i--)touch_id(i);
 touch_id(999999);
 cJSON *r=catalog_build();assert(r&&nint(r,"total")==237&&reads==238);
 assert(!cJSON_GetObjectItem(r,"items")&&nint(r,"bytes")==237*123);
 char token[40],path[70];
 snprintf(token,sizeof(token),"%s",nstr(r,"catalog"));assert(*token);
 char *summary=cJSON_PrintUnformatted(r);assert(summary&&strlen(summary)<128);
 size_t resident=strlen(summary);free(summary);
 unsigned received=0,chunks=0;
 while(received<237){
  snprintf(path,sizeof(path),"%s/%u",token,received);
  char *data=catalog_get(path);assert(data&&strlen(data)<33000);
  cJSON *page=cJSON_Parse(data);free(data);assert(page&&(unsigned)nint(page,"offset")==received);
  cJSON *items=cJSON_GetObjectItem(page,"items"),*song;
  assert(cJSON_GetArraySize(items)>0&&cJSON_GetArraySize(items)<=32);
  cJSON_ArrayForEach(song,items){
   char id[32];snprintf(id,sizeof(id),"%06u",received);
   assert(!strcmp(nstr(song,"id"),id)&&!strcmp(nstr(song,"artist"),"Artist"));
   assert(cJSON_IsTrue(cJSON_GetObjectItem(song,"artLocal"))==(received%2));
   assert(!strcmp(nstr(cJSON_GetObjectItem(song,"quality"),"level"),"lossless"));
   received++;
  }
  cJSON_Delete(page);chunks++;
 }
 assert(received==237&&reads==238);
 snprintf(path,sizeof(path),"%s/237",token);assert(!catalog_get(path));
 assert(!catalog_get("0/0")&&!catalog_get("../foo/0")&&!catalog_get("/0"));
 /* Legacy clients omit count. A viewport can instead ask for 1..32 rows. */
 const char *bad[]={"0/","0/0","0/33","0/9999999999","0//1","0/1/2","0/01",
                    "0/-1","0/+1","0/8x","0/8/","0/ 2","/3","2x/8","237/1"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){
  snprintf(path,sizeof(path),"%s/%s",token,bad[i]);assert(!catalog_get(path));
 }
 for(unsigned i=1;i<=32;i++){
  snprintf(path,sizeof(path),"%s/109/%u",token,i);
  char *raw=catalog_get(path);assert(raw);
  cJSON *part=cJSON_Parse(raw);free(raw);
  cJSON *list=cJSON_GetObjectItem(part,"items");
  assert(nint(part,"offset")==109&&nint(part,"total")==237);
  assert(cJSON_GetArraySize(list)==(int)i);
  assert(!strcmp(nstr(cJSON_GetArrayItem(list,0),"id"),"000109"));cJSON_Delete(part);
 }
 snprintf(path,sizeof(path),"%s/236/8",token);
 char *tail=catalog_get(path);assert(tail);
 cJSON *last=cJSON_Parse(tail);free(tail);
 assert(cJSON_GetArraySize(cJSON_GetObjectItem(last,"items"))==1);cJSON_Delete(last);
 assert(reads==238);
 snprintf(path,sizeof(path),"%s/-1",token);assert(!catalog_get(path));
 assert(!catalog_bind(token,28,"000027"));
 assert(!catalog_bind(token,238,"000238"));
 assert(native.queue_revision==0);
 assert(catalog_bind(token,0,"000000"));
#if defined(ZX300_RUST_LITE) && defined(NETEASE_KEEP_SONGS)
 assert(native.queue_revision==1);
#endif
 for(int i=0;i<237;i++){
  if(i){assert(native.index+1<cJSON_GetArraySize(native.queue));native.index++;catalog_slide();}
  assert(catalog.base+native.index==i&&cJSON_GetArraySize(native.queue)<=7);
  assert(atoi(nstr(cJSON_GetArrayItem(native.queue,native.index),"id"))==i);
 }
 assert(native.index+1==cJSON_GetArraySize(native.queue));
 for(int i=235;i>=0;i--){
  assert(native.index>0);native.index--;catalog_slide();
  assert(catalog.base+native.index==i);
 }
 assert(catalog_bind(token,120,"000120")&&reads==238);
 assert(!unlink("000010.json"));
 cJSON *next=catalog_build();assert(next&&nint(next,"total")==236);
 snprintf(path,sizeof(path),"%s/0",token);assert(!catalog_get(path));
 assert(!catalog_bind(token,120,"000120"));
 catalog_refresh(nstr(next,"catalog"));
 assert(catalog.base+native.index==119);
 assert(!strcmp(nstr(cJSON_GetArrayItem(native.queue,native.index),"id"),"000120"));
 assert(reads==475);
 /* A worker can publish before the parent reaps it. Reaching the last
  * queue item in this interval must keep the same song and future rows. */
 assert(!unlink("000011.json"));
 memset(long_title,'a',sizeof(long_title)-1);
 cJSON *fresh=catalog_build();assert(fresh&&nint(fresh,"total")==235);
 native.index+=3;
 catalog_slide();
 assert(catalog.file.count==235&&catalog.base+native.index==121);
 assert(!strcmp(nstr(cJSON_GetArrayItem(native.queue,native.index),"id"),"000123"));
 assert(native.index+1<cJSON_GetArraySize(native.queue));
 assert(!catalog_bind(nstr(next,"catalog"),122,"000123"));
 /* An unusually long title can hit the byte limit before the row limit. */
 snprintf(path,sizeof(path),"%s/0",nstr(fresh,"catalog"));
 char *data=catalog_get(path);assert(data&&strlen(data)<33000);
 cJSON *page=cJSON_Parse(data);free(data);assert(page);
 int count=cJSON_GetArraySize(cJSON_GetObjectItem(page,"items"));assert(count>0&&count<32);
 cJSON_Delete(page);
 snprintf(path,sizeof(path),"%s/%d",nstr(fresh,"catalog"),count);
 data=catalog_get(path);assert(data);
 page=cJSON_Parse(data);free(data);assert(page&&nint(page,"offset")==count);
 cJSON_Delete(page);
 /* More than two sorted runs, an incomplete final run and an invalid record.
  * A failed refresh must leave the currently playing snapshot readable. */
 long_title[0]=0;
 touch_id(10);touch_id(11);
 for(unsigned i=237;i<3121;i++)touch_id(i);
 reads=0;fail_reader=true;
 assert(!catalog_build()&&reads==300);
 assert(access(CATALOG_PATH ".part",F_OK)&&access(CATALOG_PATH ".sort",F_OK));
 snprintf(path,sizeof(path),"%s/234/8",nstr(fresh,"catalog"));
 data=catalog_get(path);assert(data);free(data);
 reads=0;fail_reader=false;
 /* An interrupted writer may leave stale scratch data. */
 FILE *aborted=fopen(CATALOG_PATH ".part","wb");assert(aborted);
 assert(fputs("interrupted",aborted)>=0&&!fclose(aborted));
 cJSON *large=catalog_build();assert(large&&nint(large,"total")==3121&&reads==3122);
 struct stat index_stat;assert(!stat(CATALOG_PATH,&index_stat));
 printf("3121 rows: %ld index bytes\n",(long)index_stat.st_size);
#ifdef ZX300_RUST_LITE
 assert(index_stat.st_size<3121*100);
#endif
 assert(access(CATALOG_PATH ".part",F_OK)&&access(CATALOG_PATH ".sort",F_OK));
 const char *generation=nstr(large,"catalog");
 catalog_refresh(generation);
 assert(catalog.file.count==3121&&catalog.base+native.index==123);
 assert(catalog_bind(generation,3120,"003120")&&cJSON_GetArraySize(native.queue)<=7);
 for(unsigned i=0;i<3121;i+=8){
  snprintf(path,sizeof(path),"%s/%u/8",generation,i);
  data=catalog_get(path);assert(data);page=cJSON_Parse(data);free(data);
  assert(page&&nint(page,"offset")==(int)i&&nint(page,"total")==3121);
  cJSON *items=cJSON_GetObjectItem(page,"items");
  int take=i+8>3121?(int)(3121-i):8;
  assert(cJSON_GetArraySize(items)==take);
  for(int j=0;j<take;j++){
   char want[24];snprintf(want,sizeof(want),"%06u",i+j);
   assert(!strcmp(nstr(cJSON_GetArrayItem(items,j),"id"),want));
  }
  cJSON_Delete(page);
 }
 assert(reads==3122);cJSON_Delete(large);cJSON_Delete(fresh);
 puts("3121 rows in 8-row windows, ordered merge, late playback and failed refresh passed.");
 cJSON_Delete(next);cJSON_Delete(r);cJSON_Delete(native.queue);native.queue=NULL;
 printf("237 cached songs loaded once in %u chunks. Compact status %zu bytes. Forward, reverse, stale requests and deletion passed.\n",chunks,resident);
 return 0;
}
