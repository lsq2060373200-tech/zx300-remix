/* SPDX-License-Identifier: MIT. Read-only ID3v2/FLAC metadata and cover. */
#ifndef ZX_MUSIC_TAGS_READ_H
#define ZX_MUSIC_TAGS_READ_H
#include <sys/stat.h>
#include <fcntl.h>
#include <strings.h>
#include <unistd.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "music_tags.h"

static bool tag_utf8_put(char *out,size_t cap,size_t *used,uint32_t cp){
    if(!cp||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff)||*used+4>=cap)return false;
    if(cp<0x80)out[(*used)++]=(char)cp;
    else if(cp<0x800){out[(*used)++]=(char)(0xc0|(cp>>6));out[(*used)++]=(char)(0x80|(cp&63));}
    else if(cp<0x10000){out[(*used)++]=(char)(0xe0|(cp>>12));out[(*used)++]=(char)(0x80|((cp>>6)&63));out[(*used)++]=(char)(0x80|(cp&63));}
    else{out[(*used)++]=(char)(0xf0|(cp>>18));out[(*used)++]=(char)(0x80|((cp>>12)&63));out[(*used)++]=(char)(0x80|((cp>>6)&63));out[(*used)++]=(char)(0x80|(cp&63));}
    return true;
}
/* ID3 encoding 0 is ISO-8859-1, 1/2 are UTF-16 with/without BOM, 3 is UTF-8. */
static bool tag_read_text(char *dst,size_t cap,const unsigned char *src,size_t n,int enc){
    char raw[2048];size_t used=0;
    if(enc==0){
        for(size_t i=0;i<n&&used+3<sizeof(raw);i++)if(!src[i])break;else tag_utf8_put(raw,sizeof(raw),&used,src[i]);
    }else if(enc==3){
        for(size_t i=0;i<n&&used+1<sizeof(raw);i++){if(!src[i])break;raw[used++]=(char)src[i];}
    }else{
        size_t at=0;bool be=enc==2;
        if(enc==1&&n>=2&&src[0]==0xff&&src[1]==0xfe)at=2;
        else if(enc==1&&n>=2&&src[0]==0xfe&&src[1]==0xff){at=2;be=true;}
        while(at+1<n&&used+5<sizeof(raw)){
            uint32_t cp=be?((uint32_t)src[at]<<8|src[at+1]):((uint32_t)src[at+1]<<8|src[at]);
            at+=2;if(!cp)break;
            if(cp>=0xd800&&cp<=0xdbff&&at+1<n){
                uint32_t low=be?((uint32_t)src[at]<<8|src[at+1]):((uint32_t)src[at+1]<<8|src[at]);
                if(low>=0xdc00&&low<=0xdfff){cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);at+=2;}
            }
            tag_utf8_put(raw,sizeof(raw),&used,cp);
        }
    }
    raw[used]=0;
    return tag_clean(dst,cap,raw);
}
static bool tag_cover_file(const char *path,const unsigned char *data,size_t len){
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0)return false;
    bool ok=len&&write(fd,data,len)==(ssize_t)len;
    if(close(fd))ok=false;
    if(!ok)unlink(path);
    return ok;
}
static bool tag_apic(const unsigned char *p,size_t n,unsigned *type,size_t *off,size_t *len){
    if(n<4)return false;
    unsigned enc=p[0];size_t at=1;
    while(at<n&&p[at])at++;
    if(at+2>=n)return false;
    *type=p[at+1];at+=2;
    if(enc==1||enc==2){
        bool found=false;
        for(;at+1<n;at+=2)if(!p[at]&&!p[at+1]){at+=2;found=true;break;}
        if(!found)return false;
    }else{
        while(at<n&&p[at])at++;
        if(at>=n)return false;
        at++;
    }
    if(at>n)return false;
    *off=at;*len=n-at;return *len>0;
}
static bool tag_read_mp3(int fd,struct song_tags *t,const char *cover_out){
    struct stat st;
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<4)return false;
    unsigned char h[10];size_t file=(size_t)st.st_size;
    bool have=false;
    if(pread(fd,h,10,0)==10&&!memcmp(h,"ID3",3)&&h[3]>=3&&h[3]<=4){
        unsigned len;
        if(tag_sync(h+6,&len)&&10+len<=file){
            unsigned end=10+len,pos=10;unsigned char *best=NULL;size_t bestlen=0;unsigned besttype=0;
            while(pos+10<=end){
                unsigned char f[10];if(pread(fd,f,10,pos)!=10||!f[0])break;
                unsigned size;
                if(h[3]==4){if(!tag_sync(f+4,&size))break;}
                else size=((unsigned)f[4]<<24)|(f[5]<<16)|(f[6]<<8)|f[7];
                if(!size||size>end-pos-10)break;
                bool text=!memcmp(f,"TIT2",4)||!memcmp(f,"TPE1",4)||!memcmp(f,"TALB",4);
                if(text){
                    unsigned char buf[1024];unsigned take=size<sizeof(buf)?size:sizeof(buf);
                    if(pread(fd,buf,take,pos+10)==(ssize_t)take&&take>1){
                        int enc=buf[0];const unsigned char *text=buf+1;size_t textlen=take-1;
                        if(!memcmp(f,"TIT2",4))have|=tag_read_text(t->title,sizeof(t->title),text,textlen,enc);
                        else if(!memcmp(f,"TPE1",4))have|=tag_read_text(t->artist,sizeof(t->artist),text,textlen,enc);
                        else have|=tag_read_text(t->album,sizeof(t->album),text,textlen,enc);
                    }
                }else if(cover_out&&!memcmp(f,"APIC",4)&&size<=8*1024*1024){
                    unsigned char *buf=malloc(size);
                    if(buf&&pread(fd,buf,size,pos+10)==(ssize_t)size){
                        unsigned type;size_t off,len;
                        if(tag_apic(buf,size,&type,&off,&len)&&(!best||(type==3&&besttype!=3))){
                            free(best);best=malloc(len);
                            if(best){memcpy(best,buf+off,len);bestlen=len;besttype=type;}
                        }
                    }
                    free(buf);
                }
                pos+=10+size;
            }
            if(best){have=tag_cover_file(cover_out,best,bestlen)||have;free(best);}
        }
    }
    if(!*t->title||!*t->artist||!*t->album){
        unsigned char tag[128];
        if(file>=128&&pread(fd,tag,128,file-128)==128&&!memcmp(tag,"TAG",3)){
            if(!*t->title)tag_read_text(t->title,sizeof(t->title),tag+3,30,0);
            if(!*t->artist)tag_read_text(t->artist,sizeof(t->artist),tag+33,30,0);
            if(!*t->album)tag_read_text(t->album,sizeof(t->album),tag+63,30,0);
        }
    }
    return have;
}
static bool tag_read_flac(int fd,struct song_tags *t,const char *cover_out){
    unsigned char h[4];if(pread(fd,h,4,0)!=4||memcmp(h,"fLaC",4))return false;
    struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode))return false;
    size_t file=(size_t)st.st_size;size_t pos=4;bool have=false;
    unsigned besttype=0;off_t bestoff=0;size_t bestlen=0;
    for(int blocks=0;blocks<512&&pos+4<=file;blocks++){
        unsigned char b[4];if(pread(fd,b,4,pos)!=4)break;
        unsigned type=b[0]&127;size_t len=((size_t)b[1]<<16)|((size_t)b[2]<<8)|b[3];
        pos+=4;if(len>file-pos)break;
        if(type==4&&len>=8&&len<=1024*1024){
            unsigned char *p=malloc(len);
            if(p&&pread(fd,p,len,pos)==(ssize_t)len){
                size_t at=0;uint32_t vendor=tag_u32le(p);at=4+vendor;
                if(at+4<=len){
                    uint32_t fields=tag_u32le(p+at);at+=4;
                    for(uint32_t i=0;i<fields&&at+4<=len;i++){
                        uint32_t n=tag_u32le(p+at);at+=4;
                        if(n>len-at)break;
                        if(n>=3&&n<=2048){
                            const char *entry=(const char *)p+at;
                            const char *eq=memchr(entry,'=',n);
                            if(eq){
                                size_t kl=(size_t)(eq-entry),vl=n-kl-1;
                                if(kl==5&&!strncasecmp(entry,"TITLE",5))
                                    have|=tag_read_text(t->title,sizeof(t->title),(const unsigned char*)eq+1,vl,3);
                                else if(kl==6&&!strncasecmp(entry,"ARTIST",6))
                                    have|=tag_read_text(t->artist,sizeof(t->artist),(const unsigned char*)eq+1,vl,3);
                                else if(kl==5&&!strncasecmp(entry,"ALBUM",5))
                                    have|=tag_read_text(t->album,sizeof(t->album),(const unsigned char*)eq+1,vl,3);
                            }
                        }
                        at+=n;
                    }
                }
            }
            free(p);
        }else if(cover_out&&type==6&&len>=32){
            unsigned char b4[4];size_t at=pos;uint32_t mlen,dlen,datalen;
            if(pread(fd,b4,4,at)!=4)goto skip;
            uint32_t ptype=(uint32_t)b4[0]<<24|(uint32_t)b4[1]<<16|(uint32_t)b4[2]<<8|b4[3];at+=4;
            if(pread(fd,b4,4,at)!=4)goto skip;mlen=(uint32_t)b4[0]<<24|(uint32_t)b4[1]<<16|(uint32_t)b4[2]<<8|b4[3];at+=4;
            if(mlen>len-(at-pos))goto skip;at+=mlen;
            if(pread(fd,b4,4,at)!=4)goto skip;dlen=(uint32_t)b4[0]<<24|(uint32_t)b4[1]<<16|(uint32_t)b4[2]<<8|b4[3];at+=4;
            if(dlen>len-(at-pos))goto skip;at+=dlen;
            if(pread(fd,b4,4,at)!=4)goto skip;at+=4; /* width */
            if(pread(fd,b4,4,at)!=4)goto skip;at+=4; /* height */
            if(pread(fd,b4,4,at)!=4)goto skip;at+=4; /* depth */
            if(pread(fd,b4,4,at)!=4)goto skip;at+=4; /* colors */
            if(pread(fd,b4,4,at)!=4)goto skip;datalen=(uint32_t)b4[0]<<24|(uint32_t)b4[1]<<16|(uint32_t)b4[2]<<8|b4[3];at+=4;
            if(datalen>len-(at-pos)||!datalen)goto skip;
            if(!bestlen||(ptype==3&&besttype!=3)){besttype=ptype;bestoff=(off_t)at;bestlen=datalen;}
        }
skip:
        pos+=len;
        if(b[0]&128)break;
    }
    if(bestlen){
        int out=open(cover_out,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
        if(out>=0){
            have=tag_copy(fd,out,(unsigned)bestoff,bestlen)||have;
            if(close(out))have=false;
        }
    }
    return have;
}
static bool tag_read_audio(const char *path,struct song_tags *t,const char *cover_out){
    memset(t,0,sizeof(*t));
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return false;
    unsigned char magic[4];bool ok=false;
    if(pread(fd,magic,4,0)==4){
        if(!memcmp(magic,"fLaC",4))ok=tag_read_flac(fd,t,cover_out);
        else if(!memcmp(magic,"ID3",3)||(magic[0]==255&&(magic[1]&0xe6)==0xe2))ok=tag_read_mp3(fd,t,cover_out);
    }
    close(fd);return ok;
}
#endif
