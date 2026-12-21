"""Exercise the production cover reader/downloader against both catalog schemas."""
import subprocess, tempfile, unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
class Artwork(unittest.TestCase):
 def test_metadata_cache_and_download(self):
  code=(ROOT/'tools/pan/cloud_music.c').read_text(encoding='utf-8')
  production=code.split('#include "cloud_account.inc"',1)[1].split('#include "cloud_quality.inc"',1)[0]
  with tempfile.TemporaryDirectory() as td:
   p=Path(td)
   prefix=r'''
#include <curl/curl.h>
#include "cJSON.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../native-cloud/artwork_file.h"
#define ALBUM_META CACHE "/albums"
struct sink {char *data;size_t size,max;FILE *file;};
static int details,downloads,fail,format,param_expected=480;
static const char *str(cJSON *j,const char *key){cJSON*v=cJSON_GetObjectItemCaseSensitive(j,key);return cJSON_IsString(v)?v->valuestring:NULL;}
static cJSON *json_get(const char *u){assert(strstr(u,"/api/song/detail/"));details++;return cJSON_Parse("{\"songs\":[{\"album\":{\"picUrl\":\"http://p1.music.126.net/fallback.jpg\"}}]}");}
static cJSON *json_get_timeout(const char *u,long seconds){(void)seconds;assert(strstr(u,"/api/v1/album/"));details++;return cJSON_Parse("{\"album\":{\"picUrl\":\"http://p1.music.126.net/album.jpg\"}}");}
static int fetch(const char*u,struct sink*s,long seconds){(void)seconds;downloads++;assert(strstr(u,"https://p1.music.126.net/"));assert(strstr(u,param_expected==240?"param=240y240":"param=480y480"));if(fail)return 0;
 static const unsigned char jpeg[]={255,216,255,217};
 static const unsigned char png[]={137,80,78,71,13,10,26,10,0,0,0,0,0,0,0,0,'I','E','N','D',0,0,0,0};
 assert(s->file&&!s->data&&s->max==CLOUD_ART_MAX);
 s->size=format?sizeof(png):sizeof(jpeg);
 if(format==2)s->size-=1;
 return fwrite(format?png:jpeg,1,s->size,s->file)==s->size;}
static void meta(const char*id,const char*text){char path[1024];snprintf(path,sizeof(path),CACHE "/%s.json",id);FILE*f=fopen(path,"w");assert(f);fputs(text,f);fclose(f);}
static void cover(const char*id,const char*url){char d[1024];snprintf(d,sizeof(d),ALBUM_META);mkdir(d,0700);char path[1200];snprintf(path,sizeof(path),ALBUM_META "/%s.cover",id);FILE*f=fopen(path,"w");assert(f);fputs(url,f);fclose(f);}
'''
   main=r'''
int main(void){
 meta("1","{\"al\":{\"picUrl\":\"http://p1.music.126.net/new.jpg\"}}");assert(artwork("1"));assert(downloads==1&&details==0);
 assert(artwork("1"));assert(downloads==1);
 meta("2","{\"album\":{\"picUrl\":\"http://p1.music.126.net/old.jpg\"}}");assert(artwork("2"));assert(downloads==2&&details==0);
 assert(artwork("3"));assert(details==1); // Missing metadata still resolves.
 FILE*f=fopen(CACHE "/4.jpg","w");fputs("broken",f);fclose(f);assert(artwork("4"));assert(details==2);
 fail=1;assert(!artwork("5"));assert(access(CACHE "/5.jpg",F_OK));assert(access(CACHE "/5.jpg.new",F_OK));fail=0;assert(artwork("5"));
 format=1;assert(artwork("6"));int before=downloads;assert(artwork("6"));assert(downloads==before);
 meta("7","{\"al\":{\"picUrl\":\"http://p1.music.126.net.evil.test/image\"}}");assert(!artwork("7"));assert(downloads==before);
 assert(!symlink(CACHE "/1.jpg",CACHE "/8.jpg.new"));assert(!artwork("8"));assert(artwork("1"));
 format=2;assert(!artwork("9"));assert(access(CACHE "/9.jpg",F_OK));assert(access(CACHE "/9.jpg.new",F_OK));
 format=0;downloads=details=0;param_expected=240;
 cover("123","http://p1.music.126.net/album.jpg");
 assert(artwork("a123"));assert(downloads==1&&details==0);
 assert(artwork("a123"));assert(downloads==1);
 assert(artwork("a456"));assert(downloads==2&&details==1);
 assert(!artwork("a"));assert(!artwork("a12x"));assert(downloads==2&&details==1);
 meta("321","{\"al\":{\"picUrl\":\"http://p1.music.126.net/thumb.jpg\"}}");
 assert(artwork("s321"));assert(downloads==3&&details==1);
 assert(artwork("s321"));assert(downloads==3);
 assert(artwork("s456"));assert(downloads==4&&details==2);
 assert(!artwork("s"));assert(!artwork("s12x"));assert(downloads==4&&details==2);
 return 0;
}
'''
   src=p/'test.c';src.write_text(prefix+production+main)
   deps=ROOT/'build/audio-test-deps'
   if not (deps/'cJSON.c').is_file():deps=ROOT/'build/pan-r22/cjson-1.7.19'
   subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-fsanitize=address,undefined','-D_DARWIN_C_SOURCE','-D_GNU_SOURCE','-DCACHE="'+td+'"','-I'+str(ROOT/'tools/pan'),'-I'+str(deps),str(src),str(deps/'cJSON.c'),'-lcurl','-o',str(p/'test')],check=True)
   subprocess.run([str(p/'test')],check=True,capture_output=True)
if __name__=='__main__':unittest.main()
