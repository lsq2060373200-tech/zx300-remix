/* SPDX-License-Identifier: MIT. Read-only local music browser. Paths are
 * enumerations under MUSIC; the UI never supplies a filesystem path. */
#ifndef ZX_LOCAL_MUSIC_H
#define ZX_LOCAL_MUSIC_H
#include "music_tags_read.h"
#include <sys/wait.h>
#include <time.h>
#ifndef LOCAL_SD_MUSIC_ROOT
#define LOCAL_SD_MUSIC_ROOT "/contents_ext/MUSIC"
#endif

static const char *local_ext_format(const char *name){
    const char *dot=strrchr(name,'.');
    if(!dot)return NULL;
    if(!strcasecmp(dot,".mp3"))return "mp3";
    if(!strcasecmp(dot,".flac"))return "flac";
    if(!strcasecmp(dot,".wav"))return "wav";
    if(!strcasecmp(dot,".aif")||!strcasecmp(dot,".aiff"))return "aiff";
    if(!strcasecmp(dot,".dsf"))return "dsf";
    if(!strcasecmp(dot,".dff"))return "dff";
    if(!strcasecmp(dot,".m4a"))return "m4a";
    if(!strcasecmp(dot,".aac"))return "aac";
    if(!strcasecmp(dot,".wma"))return "wma";
    return NULL;
}
static bool local_audio_ext(const char *name){
    return local_ext_format(name)!=NULL;
}
struct local_audio_info {
    const char *format;
    unsigned duration_ms;
    unsigned bitrate;
    unsigned sample_rate;
    unsigned bits;
    unsigned channels;
};
static unsigned local_u16le(const unsigned char *p){return p[0]|((unsigned)p[1]<<8);}
static unsigned local_u16be(const unsigned char *p){return ((unsigned)p[0]<<8)|p[1];}
static void local_info_dsf(int fd,off_t size,struct local_audio_info *out){
    unsigned char h[80];
    if(size<80||!tag_read_at(fd,0,h,sizeof(h))||memcmp(h,"DSD ",4))return;
    out->sample_rate=tag_u32le(h+56);
    out->channels=tag_u32le(h+52);
    out->bits=tag_u32le(h+60);
    uint64_t samples=tag_u64le(h+64);
    if(out->sample_rate&&samples)out->duration_ms=(unsigned)((samples*1000ULL)/out->sample_rate);
    if(out->duration_ms)out->bitrate=(unsigned)(((uint64_t)size*8000ULL)/out->duration_ms);
}
static unsigned local_aiff_rate(const unsigned char *p){
    unsigned e=((unsigned)(p[0]&0x7f)<<8)|p[1];
    uint64_t mant=tag_u64be(p+2);
    if(e<16383+63){unsigned shift=16383+63-e;return shift>=64?0:(unsigned)(mant>>shift);}
    unsigned shift=e-(16383+63);return shift>31?0:(unsigned)(mant<<shift);
}
static void local_info_aiff(int fd,off_t size,struct local_audio_info *out){
    unsigned char h[12];
    if(size<12||!tag_read_at(fd,0,h,sizeof(h))||memcmp(h,"FORM",4))return;
    uint64_t file=(uint64_t)size;off_t pos=12;
    while((uint64_t)pos+8<=file){
        unsigned char c[8],d[18];if(!tag_read_at(fd,pos,c,8))break;
        uint64_t n=tag_u32be(c+4);if(n>file-(uint64_t)pos-8)break;
        if(!memcmp(c,"COMM",4)&&n>=18&&tag_read_at(fd,pos+8,d,18)){
            out->channels=local_u16be(d);
            uint64_t frames=tag_u32be(d+2);
            out->bits=local_u16be(d+6);
            out->sample_rate=local_aiff_rate(d+8);
            if(out->sample_rate&&frames)out->duration_ms=(unsigned)((frames*1000ULL)/out->sample_rate);
        }
        pos+=(off_t)(8+n+(n&1));
    }
    if(out->duration_ms)out->bitrate=(unsigned)(((uint64_t)size*8000ULL)/out->duration_ms);
}
static void local_info_wav(int fd,off_t size,struct local_audio_info *out){
    unsigned char h[12];
    if(size<12||!tag_read_at(fd,0,h,sizeof(h))||memcmp(h,"RIFF",4)||memcmp(h+8,"WAVE",4))return;
    uint64_t file=(uint64_t)size;off_t pos=12;unsigned rate=0,byte_rate=0,channels=0,bits=0;uint64_t data=0;
    while((uint64_t)pos+8<=file){
        unsigned char c[8];if(!tag_read_at(fd,pos,c,8))break;
        uint64_t n=tag_u32le(c+4);if(n>file-(uint64_t)pos-8)break;
        if(!memcmp(c,"fmt ",4)&&n>=16){
            unsigned char d[16];if(tag_read_at(fd,pos+8,d,16)){
                channels=local_u16le(d+2);rate=tag_u32le(d+4);byte_rate=tag_u32le(d+8);bits=local_u16le(d+14);
            }
        }else if(!memcmp(c,"data",4))data=n;
        pos+=(off_t)(8+n+(n&1));
    }
    out->channels=channels;out->sample_rate=rate;out->bits=bits;
    if(data&&byte_rate)out->duration_ms=(unsigned)((data*1000ULL)/byte_rate);
    if(byte_rate)out->bitrate=byte_rate*8;
    else if(out->duration_ms)out->bitrate=(unsigned)(((uint64_t)size*8000ULL)/out->duration_ms);
}
static void local_info_dff(int fd,off_t size,struct local_audio_info *out){
    unsigned char h[16];
    if(size<16||!tag_read_at(fd,0,h,sizeof(h))||memcmp(h,"FRM8",4)||memcmp(h+12,"DSD ",4))return;
    uint64_t file=(uint64_t)size;off_t pos=16;unsigned rate=0,channels=0;uint64_t data=0;
    while((uint64_t)pos+12<=file){
        unsigned char c[12];if(!tag_read_at(fd,pos,c,12))break;
        uint64_t n=tag_u64be(c+4);if(n>file-(uint64_t)pos-12)break;
        off_t body=pos+12;
        if(!memcmp(c,"PROP",4)&&n>=4){
            unsigned char form[4];uint64_t p=0;
            if(tag_read_at(fd,body,form,4)&&!memcmp(form,"SND ",4))p=4;
            while(p+12<=n){
                unsigned char s[12];if(!tag_read_at(fd,body+(off_t)p,s,12))break;
                uint64_t sn=tag_u64be(s+4);if(sn>n-p-12)break;
                if(!memcmp(s,"FS  ",4)&&sn>=4){
                    unsigned char d[4];if(tag_read_at(fd,body+(off_t)p+12,d,4))rate=tag_u32be(d);
                }else if(!memcmp(s,"CHNL",4)&&sn>=2){
                    unsigned char d[2];if(tag_read_at(fd,body+(off_t)p+12,d,2))channels=local_u16be(d);
                }
                p+=12+sn+(sn&1);
            }
        }else if(!memcmp(c,"DSD ",4))data=n;
        pos=body+(off_t)n+(off_t)(n&1);
    }
    if(!channels)channels=2;if(!rate)rate=2822400;
    out->channels=channels;out->sample_rate=rate;out->bits=1;
    if(data&&rate&&channels)out->duration_ms=(unsigned)((data*8000ULL)/(uint64_t)rate/channels);
    if(out->duration_ms)out->bitrate=(unsigned)(((uint64_t)size*8000ULL)/out->duration_ms);
}
static void local_info_m4a(int fd,off_t size,struct local_audio_info *out){
    off_t pos=0;bool found=false;
    while(pos+8<=size){
        struct tag_m4a_atom outer;
        if(!tag_m4a_atom_read(fd,pos,size,&outer))break;
        if(!memcmp(outer.type,"moov",4)){
            off_t q=outer.body;
            while(q+8<=outer.end){
                struct tag_m4a_atom child;
                if(!tag_m4a_atom_read(fd,q,outer.end,&child))break;
                if(!memcmp(child.type,"mvhd",4)&&child.size>=28){
                    unsigned char d[32];size_t take=child.size-8;if(take>sizeof(d))take=sizeof(d);
                    if(tag_read_at(fd,child.body,d,take)){
                        unsigned ver=d[0];
                        if((ver==1&&take>=32)||(ver==0&&take>=20)){
                            uint32_t ts=ver==1?tag_u32be(d+20):tag_u32be(d+12);
                            uint64_t dur=ver==1?tag_u64be(d+24):tag_u32be(d+16);
                            if(ts&&dur)out->duration_ms=(unsigned)(dur*1000ULL/ts);
                            found=true;
                        }
                    }
                }
                q=child.end;
            }
        }
        pos=outer.end;
    }
    if(!found)return;
    if(out->duration_ms)out->bitrate=(unsigned)(((uint64_t)size*8000ULL)/out->duration_ms);
}
static bool local_audio_info_read(const char *path,off_t size,struct local_audio_info *out){
    memset(out,0,sizeof(*out));
    const char *extension_format=local_ext_format(path);
    if(!extension_format)return false;
    out->format=extension_format;
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return false;
    unsigned char head[10],data[42];
    if(pread(fd,head,10,0)!=10){close(fd);return false;}
    if(!memcmp(head,"fLaC",4)){
        out->format="flac";
        if(pread(fd,data,sizeof(data),0)==(ssize_t)sizeof(data)&&(data[4]&0x7f)==0){
            unsigned rate=((unsigned)data[18]<<12)|((unsigned)data[19]<<4)|(data[20]>>4);
            unsigned channels=((data[20]>>1)&7)+1;
            unsigned bits=(((data[20]&1)<<4)|(data[21]>>4))+1;
            unsigned long long samples=((unsigned long long)(data[21]&0x0f)<<32)|
                ((unsigned long long)data[22]<<24)|((unsigned long long)data[23]<<16)|
                ((unsigned long long)data[24]<<8)|data[25];
            out->sample_rate=rate;out->bits=bits;out->channels=channels;
            if(rate&&samples)out->duration_ms=(unsigned)((samples*1000ULL)/rate);
            if(out->duration_ms)out->bitrate=(unsigned)(((unsigned long long)size*8*1000)/out->duration_ms);
        }
        close(fd);return true;
    }
    if(!strcmp(extension_format,"dsf")){local_info_dsf(fd,size,out);close(fd);return true;}
    if(!strcmp(extension_format,"dff")){local_info_dff(fd,size,out);close(fd);return true;}
    if(!strcmp(extension_format,"wav")){local_info_wav(fd,size,out);close(fd);return true;}
    if(!strcmp(extension_format,"aiff")){local_info_aiff(fd,size,out);close(fd);return true;}
    if(!strcmp(extension_format,"m4a")){local_info_m4a(fd,size,out);close(fd);return true;}
    if(strcmp(extension_format,"mp3")){close(fd);return true;}
    off_t at=0;
    if(!memcmp(head,"ID3",3)){
        at=10+(((off_t)head[6]<<21)|((off_t)head[7]<<14)|((off_t)head[8]<<7)|head[9]);
    }
    if(at>=size){close(fd);return false;}
    unsigned char b[4096];
    ssize_t n=pread(fd,b,sizeof(b),at);
    close(fd);
    if(n<4)return false;
    static const unsigned br1[16]={0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
    static const unsigned br2[16]={0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
    static const unsigned sr1[3]={44100,48000,32000},sr2[3]={22050,24000,16000},sr25[3]={11025,12000,8000};
    for(ssize_t i=0;i+4<=n;i++){
        if(b[i]!=0xff||(b[i+1]&0xe0)!=0xe0)continue;
        unsigned version=(b[i+1]>>3)&3,layer=(b[i+1]>>1)&3,index=(b[i+2]>>4)&15,sri=(b[i+2]>>2)&3;
        if(version==1||layer!=1||!index||index==15||sri>=3)continue;
        unsigned kbps=version==3?br1[index]:br2[index];
        if(!kbps)continue;
        unsigned rate=version==3?sr1[sri]:version==2?sr2[sri]:sr25[sri];
        out->format="mp3";out->bitrate=kbps*1000;out->sample_rate=rate;
        out->channels=((b[i+3]>>6)==3)?1:2;
        out->duration_ms=(unsigned)(((unsigned long long)(size-at)*8)/kbps);
        return true;
    }
    return false;
}
static cJSON *local_source_info(const char *path){
    struct stat st;
    struct local_audio_info info;
    if(!path||lstat(path,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||
       !local_audio_info_read(path,st.st_size,&info)||!info.format)return NULL;
    const char *level;
    if(!strcmp(info.format,"dsf")||!strcmp(info.format,"dff"))
        level="hires";
    else if(!strcmp(info.format,"flac")||!strcmp(info.format,"wav")||
            !strcmp(info.format,"aiff")||!strcmp(info.format,"m4a"))
        level=(info.sample_rate>48000||info.bits>16)?"hires":"lossless";
    else
        level=info.bitrate>=256000?"exhigh":"standard";
    cJSON *q=cJSON_CreateObject();
    if(!q)return NULL;
    cJSON_AddStringToObject(q,"level",level);
    cJSON_AddStringToObject(q,"requested",level);
    cJSON_AddStringToObject(q,"format",info.format);
    cJSON_AddNumberToObject(q,"br",info.bitrate);
    cJSON_AddNumberToObject(q,"sr",info.sample_rate);
    cJSON_AddNumberToObject(q,"bitDepth",info.bits);
    return q;
}
static unsigned long long local_id_hash(const char *text){
    unsigned long long h=1469598103934665603ULL;
    for(const unsigned char *p=(const unsigned char*)text;*p;p++){h^=*p;h*=1099511628211ULL;}
    return h;
}
static bool local_sidecar_path(const char *audio,const char *ext,char *out,size_t size){
    const char *slash=strrchr(audio,'/'),*name=slash?slash+1:audio,*dot=strrchr(name,'.');
    if(!dot||dot==name)return false;
    int n=snprintf(out,size,"%.*s.%s",(int)(dot-audio),audio,ext);
    return n>0&&(size_t)n<size;
}
static bool local_copy_file(const char *src,const char *dst){
    int in=open(src,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(in<0)return false;
    struct stat st;if(fstat(in,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>8*1024*1024){close(in);return false;}
    int out=open(dst,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(out<0){close(in);return false;}
    bool ok=tag_copy(in,out,0,(unsigned)st.st_size)&&!fsync(out);
    if(close(out))ok=false;close(in);
    if(!ok)unlink(dst);
    return ok;
}
static bool local_folder_cover(const char *audio,char *out,size_t size){
    char dir[560];const char *slash=strrchr(audio,'/');
    if(!slash||(size_t)(slash-audio)>=sizeof(dir))return false;
    memcpy(dir,audio,(size_t)(slash-audio));dir[slash-audio]=0;
    DIR *d=opendir(dir);if(!d)return false;
    static const char *names[]={"folder.jpg","folder.jpeg","folder.png","cover.jpg","cover.jpeg","cover.png"};
    bool found=false;struct dirent *e;
    while((e=readdir(d))&&!found){
        if(e->d_name[0]=='.')continue;
        for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);i++)if(!strcasecmp(e->d_name,names[i])){
            found=snprintf(out,size,"%s/%s",dir,e->d_name)>0&&strlen(dir)+strlen(e->d_name)+2<size;
            break;
        }
    }
    closedir(d);return found;
}
/* Prefer an explicitly supplied same-basename cover, then embedded art, then
 * an album-folder image (folder.jpg/cover.png etc.). The generated private
 * JPEG is what the existing /art/<id> route serves. */
static bool local_cover_install(const char *id,const char *audio){
    char dest[520],tmp[560],side[560];
    snprintf(dest,sizeof(dest),NCACHE "/%s.jpg",id);
    if(access(dest,R_OK)==0)return true;
    snprintf(tmp,sizeof(tmp),NCACHE "/%s.jpg.tmp.%ld",id,(long)getpid());
    unlink(tmp);
    bool ok=false;
    if(local_sidecar_path(audio,"jpg",side,sizeof(side))||
       local_sidecar_path(audio,"jpeg",side,sizeof(side))||
       local_sidecar_path(audio,"png",side,sizeof(side))){
        ok=local_copy_file(side,tmp);
    }
    if(!ok){
        struct song_tags tags;
        ok=tag_read_audio(audio,&tags,tmp);
        if(ok){
            struct stat st;
            if(lstat(tmp,&st)||!S_ISREG(st.st_mode)||st.st_size<=0){unlink(tmp);ok=false;}
        }
    }
    if(!ok){
        char folder[560];
        if(local_folder_cover(audio,folder,sizeof(folder))){
            unlink(tmp);
            ok=local_copy_file(folder,tmp);
        }
    }
    if(ok&&rename(tmp,dest))ok=false;
    if(!ok)unlink(tmp);
    return ok;
}
static bool local_lyrics_read(const char *audio,char *out,size_t size){
    char path[560];
    if(!local_sidecar_path(audio,"lrc",path,sizeof(path)))return false;
    FILE *f=fopen(path,"rb");if(!f){out[0]=0;return false;}
    size_t n=fread(out,1,size-1,f);fclose(f);out[n]=0;
    return n>0;
}
/* Online lyrics for local files are cached as the same-basename sidecar. Never
 * replace an existing user lyric file; only the first successful match is saved. */
static bool local_lyrics_save_file(const char *audio,const char *src){
    char path[1100],tmp[1200],buf[4096];
    if(!audio||!*audio||!src||!*src)return false;
    if(!local_sidecar_path(audio,"lrc",path,sizeof(path))||access(path,F_OK)==0)return false;
    int n=snprintf(tmp,sizeof(tmp),"%s.tmp.%ld",path,(long)getpid());
    if(n<=0||(size_t)n>=sizeof(tmp))return false;
    FILE *in=fopen(src,"rb");if(!in)return false;
    FILE *out=fopen(tmp,"wb");if(!out){fclose(in);return false;}
    size_t got;bool ok=true;
    while((got=fread(buf,1,sizeof(buf),in))>0)
        if(fwrite(buf,1,got,out)!=got){ok=false;break;}
    if(ferror(in))ok=false;
    if(fclose(in))ok=false;
    if(fclose(out))ok=false;
    if(!ok||rename(tmp,path)){unlink(tmp);return false;}
    return true;
}
/* The folder picker returns every music directory, not just the first page.
 * A full SD library can contain well over a thousand directories, so each
 * root gets its own bounded walk; otherwise internal MUSIC would consume the
 * budget and truncate the SD tree. */
#define LOCAL_FOLDERS_MAX 4096
#define LOCAL_FOLDERS_DEPTH 12
static void local_folders_walk(cJSON *items,const char *dir,const char *rel,unsigned *count,const char *prefix,int depth){
    if(depth>LOCAL_FOLDERS_DEPTH||*count>=LOCAL_FOLDERS_MAX)return;
    DIR *d=opendir(dir);if(!d)return;
    struct dirent *e;
    while((e=readdir(d))&&*count<LOCAL_FOLDERS_MAX){
        if(e->d_name[0]=='.')continue;
        char full[1024],next[512],key[512];
        if(snprintf(full,sizeof(full),"%s/%s",dir,e->d_name)>=(int)sizeof(full))continue;
        struct stat st;
        if(lstat(full,&st)||!S_ISDIR(st.st_mode))continue;
        if(snprintf(next,sizeof(next),"%s%s%s",rel?rel:"",rel&&*rel?"/":"",e->d_name)>=(int)sizeof(next))continue;
        if(snprintf(key,sizeof(key),"%s%s",prefix?prefix:"",next)>=(int)sizeof(key))continue;
        cJSON_AddItemToArray(items,cJSON_CreateString(key));
        (*count)++;
        local_folders_walk(items,full,next,count,prefix,depth+1);
    }
    closedir(d);
}
static char *native_folder_list(const char *current){
    cJSON *j=cJSON_CreateObject();
    if(!j)return NULL;
    cJSON_AddStringToObject(j,"current",current);
    cJSON *items=cJSON_AddArrayToObject(j,"folders");
    if(!items){cJSON_Delete(j);return NULL;}
    char root[512];
    library_download_root(root,sizeof(root),".");
    unsigned count=0;
    local_folders_walk(items,root,"",&count,"i:",0);
    if(access(LOCAL_SD_MUSIC_ROOT,R_OK)==0){
        cJSON_AddItemToArray(items,cJSON_CreateString("sd:"));
        count=0;
        local_folders_walk(items,LOCAL_SD_MUSIC_ROOT,"",&count,"sd:",0);
    }
    char *out=cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    return out;
}
static char *native_download_folders(void){return native_folder_list(library_download_current());}
static char *native_local_folders(void){return native_folder_list(library_local_current());}
static void local_tracks_walk(cJSON *items,const char *dir,const char *rel,unsigned *count,int depth,const char *source,bool extract_cover){
    if(depth>8||*count>=1500)return;
    DIR *d=opendir(dir);if(!d)return;
    struct dirent *e;
    while((e=readdir(d))&&*count<1500){
        if(e->d_name[0]=='.')continue;
        char full[1024],next[512];
        if(snprintf(full,sizeof(full),"%s/%s",dir,e->d_name)>=(int)sizeof(full))continue;
        struct stat st;
        if(lstat(full,&st))continue;
        if(S_ISDIR(st.st_mode)){
            if(snprintf(next,sizeof(next),"%s%s%s",rel?rel:"",rel&&*rel?"/":"",e->d_name)<(int)sizeof(next))
                local_tracks_walk(items,full,next,count,depth+1,source,extract_cover);
            continue;
        }
        if(!S_ISREG(st.st_mode)||st.st_size<=0||!local_audio_ext(e->d_name))continue;
        char id[20];
        unsigned long long number=900000000000000000ULL+(local_id_hash(full)%99999999999999999ULL);
        snprintf(id,sizeof(id),"%llu",number);
        char name[512];
        snprintf(name,sizeof(name),"%s",e->d_name);
        char *dot=strrchr(name,'.');if(dot)*dot=0;
        struct song_tags tags;tag_read_audio(full,&tags,NULL);
        struct local_audio_info info;local_audio_info_read(full,st.st_size,&info);
        if(extract_cover)local_cover_install(id,full);
        cJSON *o=cJSON_CreateObject();
        if(!o)continue;
        cJSON_AddStringToObject(o,"id",id);
        cJSON_AddStringToObject(o,"name",*tags.title?tags.title:(*name?name:e->d_name));
        const char *fallback=rel&&*rel?rel:source,*leaf=strrchr(fallback,'/');
        if(leaf)fallback=leaf+1;
        cJSON_AddStringToObject(o,"artist",*tags.artist?tags.artist:fallback);
        if(*tags.album)cJSON_AddStringToObject(o,"album",tags.album);
        cJSON_AddNumberToObject(o,"duration",info.duration_ms);
        cJSON_AddNumberToObject(o,"bitrate",info.bitrate);
        cJSON_AddStringToObject(o,"format",info.format?info.format:"");
        cJSON_AddNumberToObject(o,"sampleRate",info.sample_rate);
        cJSON_AddNumberToObject(o,"bitDepth",info.bits);
        cJSON_AddNumberToObject(o,"channels",info.channels);
        cJSON_AddStringToObject(o,"source",source);
        cJSON_AddStringToObject(o,"localPath",full);
        cJSON_AddBoolToObject(o,"local",true);
        cJSON_AddBoolToObject(o,"artLocal",true);
        cJSON_AddItemToArray(items,o);
        (*count)++;
    }
    closedir(d);
}
#define LOCAL_TRACKS_CACHE "/data/rockbox-zx300/cloud-local-tracks.json"
#define LOCAL_TRACKS_FOLDER "/data/rockbox-zx300/cloud-local-tracks.folder"
#define LOCAL_TRACKS_LOCK "/tmp/zx300-local-tracks.lock"
#define LOCAL_TRACKS_TTL 600
static char *native_local_tracks_build(void){
    const char *folder=library_local_current();
    cJSON *j=cJSON_CreateObject();
    if(!j)return NULL;
    cJSON_AddStringToObject(j,"folder",folder);
    cJSON *items=cJSON_AddArrayToObject(j,"items");
    if(!items){cJSON_Delete(j);return NULL;}
    unsigned count=0;
    const char *base=NETEASE_MUSIC_ROOT,*rel="",*source="本机";
    bool cover=true;
    if(library_folder_sd(folder)){base=LOCAL_SD_MUSIC_ROOT;rel=folder+3;source="SD卡";}
    else if(!strncmp(folder,"i:",2))rel=folder+2;
    else if(strcmp(folder,"."))rel=folder;
    char dir[1024];
    if(snprintf(dir,sizeof(dir),"%s%s%s",base,*rel?"/":"",rel)<(int)sizeof(dir))
        local_tracks_walk(items,dir,rel,&count,0,source,cover);
    cJSON_AddNumberToObject(j,"total",count);
    char *out=cJSON_PrintUnformatted(j);
    cJSON_Delete(j);
    return out;
}
static bool local_write_atomic(const char *path,const char *data,size_t size){
    char tmp[560];
    if(snprintf(tmp,sizeof(tmp),"%s.tmp.%ld",path,(long)getpid())>=(int)sizeof(tmp))return false;
    int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0)return false;
    size_t at=0;bool ok=true;
    while(at<size){ssize_t n=write(fd,data+at,size-at);if(n<=0){ok=false;break;}at+=(size_t)n;}
    if(ok&&fsync(fd))ok=false;
    if(close(fd))ok=false;
    if(!ok||rename(tmp,path)){unlink(tmp);return false;}
    return true;
}
static bool local_cache_folder_matches(const char *folder){
    int fd=open(LOCAL_TRACKS_FOLDER,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return false;
    char b[512];ssize_t n=read(fd,b,sizeof(b)-1);close(fd);
    if(n<=0)return false;
    while(n>0&&(b[n-1]=='\n'||b[n-1]=='\r'))n--;
    b[n]=0;
    return !strcmp(b,folder);
}
static char *local_cache_read(void){
    int fd=open(LOCAL_TRACKS_CACHE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return NULL;
    struct stat st;
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>24*1024*1024){close(fd);return NULL;}
    char *out=malloc((size_t)st.st_size+1);
    if(!out){close(fd);return NULL;}
    size_t at=0;bool ok=true;
    while(at<(size_t)st.st_size){ssize_t n=read(fd,out+at,(size_t)st.st_size-at);if(n<=0){ok=false;break;}at+=(size_t)n;}
    close(fd);
    if(!ok){free(out);return NULL;}
    out[at]=0;
    return out;
}
static bool local_scan_lock(void){
    for(int attempt=0;attempt<2;attempt++){
        int fd=open(LOCAL_TRACKS_LOCK,O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC,0600);
        if(fd>=0){close(fd);return true;}
        struct stat st;
        if(stat(LOCAL_TRACKS_LOCK,&st)||time(NULL)-st.st_mtime<600)return false;
        unlink(LOCAL_TRACKS_LOCK);
    }
    return false;
}
static void local_scan_run(const char *folder){
    if(!local_scan_lock())return;
    pid_t pid=fork();
    if(pid<0){unlink(LOCAL_TRACKS_LOCK);return;}
    if(pid==0){
        setsid();
        pid_t grand=fork();
        if(grand<0){unlink(LOCAL_TRACKS_LOCK);_exit(1);}
        if(grand>0)_exit(0);
        for(int fd=3;fd<256;fd++)close(fd);
        int devnull=open("/dev/null",O_RDWR);
        if(devnull>=0){dup2(devnull,0);dup2(devnull,1);dup2(devnull,2);if(devnull>2)close(devnull);}
        char *out=native_local_tracks_build();
        bool ok=out&&local_write_atomic(LOCAL_TRACKS_CACHE,out,strlen(out));
        free(out);
        if(ok)ok=local_write_atomic(LOCAL_TRACKS_FOLDER,folder,strlen(folder));
        if(!ok)unlink(LOCAL_TRACKS_CACHE);
        unlink(LOCAL_TRACKS_LOCK);
        _exit(ok?0:1);
    }
    waitpid(pid,NULL,0);
}
static void native_local_tracks_invalidate(void){
    unlink(LOCAL_TRACKS_CACHE);
    unlink(LOCAL_TRACKS_FOLDER);
}
static char *native_local_tracks(void){
    const char *folder=library_local_current();
    if(local_cache_folder_matches(folder)){
        struct stat st;
        if(!stat(LOCAL_TRACKS_CACHE,&st)&&time(NULL)-st.st_mtime<LOCAL_TRACKS_TTL){
            char *out=local_cache_read();
            if(out)return out;
        }
    }
    local_scan_run(folder);
    return NULL;
}
#endif
