/* SPDX-License-Identifier: MIT. Normalize once, then use the same strings for
 * the filename, NetEase catalog and the Sony scanner. No PCM transcoding. */
#ifndef ZX_MUSIC_TAGS_H
#define ZX_MUSIC_TAGS_H
#include <stdint.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "cJSON.h"
#include "tag_cancel.h"

struct song_tags {
    char id[19],title[481],artist[481],album[481],album_artist[481],track[12],disc[12];
    char year[8],track_total[12],disc_total[12];
    char cover_path[512];
};
static const char *tag_string(const cJSON *j,const char *key){
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(j,key);
    return cJSON_IsString(v)?v->valuestring:"";
}
static unsigned tag_char(const unsigned char *p,uint32_t *code){
    unsigned n=*p<128?1:*p>=194&&*p<=223?2:*p>=224&&*p<=239?3:*p>=240&&*p<=244?4:0;
    if(!n)return 0;
    uint32_t cp=n==1?*p:*p&(127u>>n);
    for(unsigned i=1;i<n;i++){
        if((p[i]&192)!=128)return 0;
        cp=cp*64+(p[i]&63);
    }
    if((n==3&&cp<2048)||(n==4&&cp<65536)||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return 0;
    *code=cp;return n;
}
static bool tag_clean(char *dst,size_t cap,const char *input){
    size_t used=0;bool space=false;
    dst[0]=0;
    for(const unsigned char *p=(const unsigned char*)input;*p;){
        uint32_t cp;unsigned n=tag_char(p,&cp);
        if(!n||cp==0xfffd){dst[0]=0;return false;}
        if(cp==0xfeff||cp==0x200b||cp==0x7f||(cp>=0x202a&&cp<=0x202e)){p+=n;continue;}
        if(cp<=32||cp==0xa0||cp==0x3000){space=used>0;p+=n;continue;}
        if(used+space+n>=cap)break;
        if(space)dst[used++]=' ';
        space=false;memcpy(dst+used,p,n);used+=n;p+=n;
    }
    dst[used]=0;return used>0;
}
static const cJSON *tag_member(const cJSON *o,const char *key,const char *alternate){
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,key);
    return v&&!cJSON_IsNull(v)?v:cJSON_GetObjectItemCaseSensitive(o,alternate);
}
static bool tag_artists(char *dst,size_t cap,const cJSON *j){
    const cJSON *a=tag_member(j,"ar","artists"),*item;
    size_t used=0;dst[0]=0;
    if(cJSON_IsArray(a))cJSON_ArrayForEach(item,a){
        char name[481];
        if(!tag_clean(name,sizeof(name),tag_string(item,"name")))continue;
        size_t size=strlen(name);
        if(used+(used?3:0)+size>=cap)break;
        if(used){memcpy(dst+used,"、",3);used+=3;}
        memcpy(dst+used,name,size);used+=size;
    }
    dst[used]=0;return used>0;
}
static void tag_index(char *out,const cJSON *v){
    if(cJSON_IsNumber(v)&&v->valueint>0&&v->valueint<100000)
        snprintf(out,12,"%d",v->valueint);
    else if(cJSON_IsString(v)){
        const char *s=v->valuestring;
        if(*s&&strlen(s)<=5&&strspn(s,"0123456789")==strlen(s)&&atoi(s)>0)
            snprintf(out,12,"%d",atoi(s));
    }
}
/* ID3v2.3 expresses totals as TRCK/TPOS "n/m"; Vorbis comments use separate
 * total fields. Omit the total when the track/disc number is unavailable. */
static void tag_pair(char *out,size_t cap,const char *number,const char *total){
    if(*number&&*total)snprintf(out,cap,"%s/%s",number,total);
    else snprintf(out,cap,"%s",*number?number:"");
}
static void tag_year(char *out,size_t cap,const cJSON *al){
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(al,"publishTime");
    if(!cJSON_IsNumber(v)||v->valuedouble<=0)return;
    double value=v->valuedouble;
    time_t seconds=(time_t)(value<100000000000.0?value:value/1000.0);
    seconds+=8*3600; /* NetEase release dates are stored in China local time. */
    struct tm *tm=gmtime(&seconds);
    if(tm)snprintf(out,cap,"%d",tm->tm_year+1900);
}
static void tag_collect(struct song_tags *t,const char *id,const cJSON *song,const cJSON *detail){
    memset(t,0,sizeof(*t));snprintf(t->id,sizeof(t->id),"%s",id);
    const cJSON *key=cJSON_GetObjectItemCaseSensitive(detail,"id");
    char check[32]={0};
    if(cJSON_IsNumber(key))snprintf(check,sizeof(check),"%.0f",key->valuedouble);
    if(strcmp(id,check)&&strcmp(id,tag_string(detail,"id")))detail=NULL;
    const cJSON *al=tag_member(detail,"al","album");
    if(!tag_clean(t->title,sizeof(t->title),tag_string(detail,"name"))&&
       !tag_clean(t->title,sizeof(t->title),tag_string(song,"name")))strcpy(t->title,"未命名歌曲");
    if(!tag_artists(t->artist,sizeof(t->artist),detail)&&
       !tag_clean(t->artist,sizeof(t->artist),tag_string(song,"artist")))strcpy(t->artist,"未知歌手");
    if(!tag_clean(t->album,sizeof(t->album),tag_string(al,"name")))
        tag_clean(t->album,sizeof(t->album),tag_string(song,"album"));
    if(!tag_artists(t->album_artist,sizeof(t->album_artist),al)&&
       !tag_clean(t->album_artist,sizeof(t->album_artist),tag_string(cJSON_GetObjectItemCaseSensitive(al,"artist"),"name"))&&
       !tag_artists(t->album_artist,sizeof(t->album_artist),detail)&&
       !tag_artists(t->album_artist,sizeof(t->album_artist),song)&&
       !tag_clean(t->album_artist,sizeof(t->album_artist),tag_string(song,"artist")))
        snprintf(t->album_artist,sizeof(t->album_artist),"%s",t->artist);
    tag_index(t->track,tag_member(detail,"no","trackNo"));
    tag_index(t->disc,tag_member(detail,"cd","disc"));
    tag_index(t->track_total,tag_member(al,"size","trackCount"));
    tag_index(t->disc_total,tag_member(al,"discCount","totalDiscs"));
    tag_year(t->year,sizeof(t->year),al);
}
static bool tag_read(int fd,unsigned at,void *dst,size_t size){
    unsigned char *p=dst;
    while(size){
        ssize_t n=pread(fd,p,size,at);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        p+=n;at+=(unsigned)n;size-=(size_t)n;
    }
    return true;
}
static bool tag_write(int fd,const void *src,size_t size){
    const unsigned char *p=src;
    while(size){
        ssize_t n=write(fd,p,size);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        p+=n;size-=(size_t)n;
    }
    return true;
}
static bool tag_copy(int in,int out,unsigned at,unsigned count){
    unsigned char block[32768];
    while(count){
        if(zx_tag_cancel_requested)return false;
        unsigned n=count<sizeof(block)?count:sizeof(block);
        if(!tag_read(in,at,block,n)||!tag_write(out,block,n))return false;
        count-=n;at+=n;
    }
    return true;
}
static void tag_be(unsigned char *p,uint32_t value){
    for(int i=3;i>=0;i--){p[i]=(unsigned char)value;value>>=8;}
}
static void tag_le(unsigned char *p,uint32_t value){
    for(int i=0;i<4;i++){p[i]=(unsigned char)value;value>>=8;}
}
static uint32_t tag_u32le(const unsigned char *p){
    return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static bool tag_sync(const unsigned char *p,unsigned *size){
    *size=0;
    for(int i=0;i<4;i++){if(p[i]&128)return false;*size=*size*128+p[i];}
    return true;
}
static size_t tag_frame(unsigned char *p,const char *key,const char *text){
    if(!*text)return 0;
    memcpy(p,key,4);p[8]=p[9]=0;p[10]=1;p[11]=255;p[12]=254;
    size_t at=13;
    for(const unsigned char *s=(const unsigned char*)text;*s;){
        uint32_t cp;unsigned n=tag_char(s,&cp);if(!n)return 0;
        if(cp>65535){
            cp-=65536;unsigned hi=0xd800+(cp>>10);
            p[at++]=(unsigned char)hi;p[at++]=(unsigned char)(hi>>8);cp=0xdc00+(cp&1023);
        }
        p[at++]=(unsigned char)cp;p[at++]=(unsigned char)(cp>>8);s+=n;
    }
    tag_be(p+4,(uint32_t)at-10);return at;
}
/* ID3v2.3 uses UTF-16 with a BOM. Rebuild descriptive frames, keep the
 * original picture and leave MPEG frames (including Xing) byte-identical. */
static bool tag_mp3(int in,int out,unsigned bytes,const struct song_tags *t){
    unsigned char h[10],data[6144]={0};unsigned start=0,end=bytes,pic=0,piclen=0;
    if(bytes<4||!tag_read(in,0,h,4))return false;
    if(!memcmp(h,"ID3",3)){
        unsigned len;
        if(bytes<10||!tag_read(in,0,h,10)||h[3]<2||h[3]>4||
           !tag_sync(h+6,&len)||len>bytes-10)return false;
        start=10+len;
        if(h[3]==4&&(h[5]&16))start+=10;
        if(h[3]>=3&&!(h[5]&0xc0)){
            for(unsigned pos=10,frames=0;pos+10<=10+len&&frames<512;frames++){
                unsigned char f[10];unsigned n;
                if(!tag_read(in,pos,f,10)||!f[0])break;
                if(h[3]==4){if(!tag_sync(f+4,&n))break;}
                else n=((unsigned)f[4]<<24)|(f[5]<<16)|(f[6]<<8)|f[7];
                if(!n||n>len-pos)break;
                if(!memcmp(f,"APIC",4)&&!f[8]&&!f[9]){pic=pos+10;piclen=n;break;}
                pos+=10+n;
            }
        }
    }
    if(bytes>=128&&tag_read(in,bytes-128,h,3)&&!memcmp(h,"TAG",3))end-=128;
    if(start>=end)return false;
    /* Replace an old cover only when a new one is present. The MIME string is
     * ASCII; the payload is written in chunks so large covers stay off heap. */
    int cover=-1;unsigned coverlen=0;
    if(*t->cover_path){
        struct stat st;
        cover=open(t->cover_path,O_RDONLY|O_CLOEXEC);
        if(cover>=0&&(fstat(cover,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||
                      (uint64_t)st.st_size>0x7fffffff)){close(cover);cover=-1;}
        if(cover>=0){coverlen=(unsigned)st.st_size;pic=piclen=0;}
    }
    memcpy(data,"ID3\3\0\0",6);
    unsigned n=(unsigned)strlen(t->id);
    memcpy(data+10,"PRIV",4);tag_be(data+14,12+n);
    memcpy(data+20,"zx300-remix",12);memcpy(data+32,t->id,n);
    size_t used=32+n;
    char track[32],disc[32];
    tag_pair(track,sizeof(track),t->track,t->track_total);
    tag_pair(disc,sizeof(disc),t->disc,t->disc_total);
    used+=tag_frame(data+used,"TIT2",t->title);
    used+=tag_frame(data+used,"TPE1",t->artist);
    used+=tag_frame(data+used,"TALB",t->album);
    used+=tag_frame(data+used,"TPE2",t->album_artist);
    used+=tag_frame(data+used,"TYER",t->year);
    used+=tag_frame(data+used,"TRCK",track);
    used+=tag_frame(data+used,"TPOS",disc);
    static const unsigned char apic[]={0,'i','m','a','g','e','/','j','p','e','g',0,3,0};
    unsigned apiclen=cover>=0?(unsigned)sizeof(apic)+coverlen:0;
    unsigned extra=apiclen?apiclen:piclen;
    if(extra){memcpy(data+used,"APIC",4);tag_be(data+used+4,extra);used+=10;}
    unsigned size=(unsigned)used-10+extra;
    if(size>0xfffffff){if(cover>=0)close(cover);return false;}
    for(int i=9;i>=6;i--){data[i]=(unsigned char)(size&127);size>>=7;}
    bool ok=tag_write(out,data,used);
    if(ok&&apiclen)ok=tag_write(out,apic,sizeof(apic))&&tag_copy(cover,out,0,coverlen);
    else if(ok)ok=tag_copy(in,out,pic,piclen);
    if(cover>=0)close(cover);
    return ok&&tag_copy(in,out,start,end-start);
}
static size_t tag_comment(unsigned char *p,const char *name,const char *value){
    size_t a=strlen(name),b=strlen(value);
    tag_le(p,(unsigned)(a+b+1));memcpy(p+4,name,a);p[4+a]='=';memcpy(p+5+a,value,b);
    return 5+a+b;
}
/* Keep STREAMINFO, pictures, cues, seek tables and unrelated comments.
 * Copy potentially large cover data in chunks instead of allocating it. */
static bool tag_flac(int in,int out,unsigned bytes,const struct song_tags *t){
    unsigned char first[42],block[4],data[4096]={0};
    bool ok=false;int cover=-1;unsigned coverlen=0;
    if(bytes<=42||!tag_read(in,0,first,42)||memcmp(first,"fLaC",4)||
       (first[4]&127)||first[5]||first[6]||first[7]!=34)goto done;
    bool last=!!(first[4]&128);first[4]=0;
    if(*t->cover_path){
        struct stat st;
        cover=open(t->cover_path,O_RDONLY|O_CLOEXEC);
        if(cover>=0&&(fstat(cover,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||
                      (uint64_t)st.st_size>0x7fffffff)){close(cover);cover=-1;}
        if(cover>=0)coverlen=(unsigned)st.st_size;
    }
    const char *keys[]={"NETEASE_ID","TITLE","ARTIST","ALBUM","ALBUMARTIST",
        "TRACKNUMBER","TRACKTOTAL","TOTALTRACKS","DISCNUMBER","DISCTOTAL","TOTALDISCS","DATE"};
    const char *values[]={t->id,t->title,t->artist,t->album,t->album_artist,
        t->track,t->track_total,t->track_total,t->disc,t->disc_total,t->disc_total,t->year};
    const unsigned key_count=(unsigned)(sizeof(keys)/sizeof(keys[0]));
    unsigned used=23,count=0;
    tag_le(data+4,11);memcpy(data+8,"ZX300 Remix",11);
    for(unsigned k=0;k<key_count;k++)if(*values[k]){
        used+=(unsigned)tag_comment(data+used,keys[k],values[k]);count++;
    }
    unsigned payload=used-4,at=42,blocks=0,comment=0,comment_size=0,other=0;
    while(!last){
        if(++blocks>512||bytes-at<4||!tag_read(in,at,block,4))goto done;
        unsigned size=(block[1]<<16)|(block[2]<<8)|block[3],kind=block[0]&127;
        last=!!(block[0]&128);at+=4;
        if(size>bytes-at||kind==0||kind==127)goto done;
        if(kind==4){if(comment)goto done;comment=at;comment_size=size;}
        else if(!(cover>=0&&kind==6))other++;
        at+=size;
    }
    if(at>=bytes||!tag_write(out,first,42))goto done;
    off_t header=lseek(out,0,SEEK_CUR);
    if(header<0||!tag_write(out,data,used))goto done;
    if(comment){
        unsigned limit=comment+comment_size,pos=comment;
        unsigned char raw[4];
        if(limit-pos<8||!tag_read(in,pos,raw,4))goto done;
        unsigned vendor=tag_u32le(raw);
        if(vendor>limit-pos-8)goto done;
        pos+=4+vendor;
        if(!tag_read(in,pos,raw,4))goto done;
        unsigned fields=tag_u32le(raw);pos+=4;
        if(fields>4096)goto done;
        for(unsigned i=0;i<fields;i++){
            if(limit-pos<4||!tag_read(in,pos,raw,4))goto done;
            unsigned len=tag_u32le(raw);pos+=4;
            if(len>limit-pos)goto done;
            char prefix[32]={0};
            if(!tag_read(in,pos,prefix,len<31?len:31))goto done;
            bool replace=false;
            for(unsigned k=0;k<key_count;k++){
                size_t z=strlen(keys[k]);
                if(*values[k]&&prefix[z]=='='&&!strncasecmp(prefix,keys[k],z))replace=true;
            }
            if(!replace){
                if(payload+len+4>0xffffff||!tag_copy(in,out,pos-4,len+4))goto done;
                count++;payload+=len+4;
            }
            pos+=len;
        }
    }
    tag_be(data,payload);data[0]=(other||cover>=0)?4:0x84;tag_le(data+19,count);
    if(lseek(out,header,SEEK_SET)<0||!tag_write(out,data,23)||lseek(out,0,SEEK_END)<0)goto done;
    if(cover>=0){
        unsigned long long total=42ULL+coverlen;
        if(total>0xffffff){close(cover);cover=-1;goto done;}
        unsigned char ph[4]={(unsigned char)(6|(other?0:128)),
                             (unsigned char)(total>>16),(unsigned char)(total>>8),(unsigned char)total};
        unsigned char f[4];
        if(!tag_write(out,ph,4))goto done;
        tag_be(f,3);if(!tag_write(out,f,4))goto done;
        tag_be(f,10);if(!tag_write(out,f,4))goto done;
        if(!tag_write(out,"image/jpeg",10))goto done;
        tag_be(f,0);if(!tag_write(out,f,4))goto done;
        tag_be(f,0);if(!tag_write(out,f,4))goto done;
        tag_be(f,0);if(!tag_write(out,f,4))goto done;
        tag_be(f,0);if(!tag_write(out,f,4))goto done;
        tag_be(f,0);if(!tag_write(out,f,4))goto done;
        tag_be(f,coverlen);if(!tag_write(out,f,4))goto done;
        if(!tag_copy(cover,out,0,coverlen))goto done;
    }
    for(unsigned pos=42;pos<at;){
        if(!tag_read(in,pos,block,4))goto done;
        unsigned n=(block[1]<<16)|(block[2]<<8)|block[3];
        unsigned kind=block[0]&127;
        if(kind!=4&&!(cover>=0&&kind==6)){
            block[0]=(unsigned char)(kind|(--other?0:128));
            if(!tag_write(out,block,4)||!tag_copy(in,out,pos+4,n))goto done;
        }
        pos+=4+n;
    }
    ok=tag_copy(in,out,at,bytes-at);
done:
    if(cover>=0)close(cover);
    return ok;
}
static bool tag_audio(int in,int out,unsigned bytes,const struct song_tags *t){
    unsigned char magic[4];
    if(bytes<4||!tag_read(in,0,magic,4))return false;
    if(!memcmp(magic,"fLaC",4))return tag_flac(in,out,bytes,t);
    if(memcmp(magic,"ID3",3)&&!(magic[0]==255&&(magic[1]&0xe6)==0xe2))return false;
    return tag_mp3(in,out,bytes,t);
}
#endif
