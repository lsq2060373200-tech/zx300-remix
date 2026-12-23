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
static bool tag_read_at(int fd,off_t at,void *dst,size_t size){
    unsigned char *p=dst;
    while(size){
        ssize_t n=pread(fd,p,size,at);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        p+=n;at+=(off_t)n;size-=(size_t)n;
    }
    return true;
}
static uint32_t tag_u32be(const unsigned char *p){
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}
static uint64_t tag_u64be(const unsigned char *p){
    return ((uint64_t)tag_u32be(p)<<32)|tag_u32be(p+4);
}
static uint64_t tag_u64le(const unsigned char *p){
    return (uint64_t)tag_u32le(p)|((uint64_t)tag_u32le(p+4)<<32);
}
static bool tag_id3_region(int fd,off_t base,uint64_t file,struct song_tags *t,const char *cover_out){
    if(base<0||(uint64_t)base+10>file)return false;
    unsigned char h[10];
    if(!tag_read_at(fd,base,h,10)||memcmp(h,"ID3",3)||h[3]<3||h[3]>4)return false;
    unsigned len;
    if(!tag_sync(h+6,&len)||(uint64_t)base+10+len>file)return false;
    uint64_t end=(uint64_t)base+10+len,pos=(uint64_t)base+10;
    bool have=false;unsigned char *best=NULL;size_t bestlen=0;
    while(pos+10<=end){
        unsigned char f[10];
        if(!tag_read_at(fd,(off_t)pos,f,10)||!f[0])break;
        unsigned size;
        if(h[3]==4){if(!tag_sync(f+4,&size))break;}
        else size=((unsigned)f[4]<<24)|(f[5]<<16)|(f[6]<<8)|f[7];
        if(!size||size>end-pos-10)break;
        if(!memcmp(f,"TIT2",4)||!memcmp(f,"TPE1",4)||!memcmp(f,"TALB",4)){
            unsigned char buf[1024];unsigned take=size<sizeof(buf)?size:sizeof(buf);
            if(take>1&&tag_read_at(fd,(off_t)pos+10,buf,take)){
                int enc=buf[0];const unsigned char *text=buf+1;size_t textlen=take-1;
                if(!memcmp(f,"TIT2",4))have|=tag_read_text(t->title,sizeof(t->title),text,textlen,enc);
                else if(!memcmp(f,"TPE1",4))have|=tag_read_text(t->artist,sizeof(t->artist),text,textlen,enc);
                else have|=tag_read_text(t->album,sizeof(t->album),text,textlen,enc);
            }
        }else if(cover_out&&!memcmp(f,"APIC",4)&&size<=8*1024*1024){
            unsigned char *buf=malloc(size);
            unsigned type;size_t off=0,clen=0;
            if(buf&&tag_read_at(fd,(off_t)pos+10,buf,size)&&tag_apic(buf,size,&type,&off,&clen)){
                if(!best){best=malloc(clen);if(best){memcpy(best,buf+off,clen);bestlen=clen;}}
            }
            free(buf);
        }
        pos+=10+size;
    }
    if(best){have=tag_cover_file(cover_out,best,bestlen)||have;free(best);}
    return have;
}
static bool tag_read_dsf(int fd,struct song_tags *t,const char *cover_out){
    struct stat st;unsigned char h[28];
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<28||!tag_read_at(fd,0,h,sizeof(h))||memcmp(h,"DSD ",4))return false;
    uint64_t ptr=tag_u64le(h+20),file=(uint64_t)st.st_size;
    if(ptr<28||ptr+10>file)return false;
    return tag_id3_region(fd,(off_t)ptr,file,t,cover_out);
}
static bool tag_dff_diin(int fd,off_t start,uint64_t size,struct song_tags *t){
    uint64_t end=(uint64_t)start+size;off_t pos=start;bool have=false;
    while((uint64_t)pos+12<=end){
        unsigned char c[12];if(!tag_read_at(fd,pos,c,12))break;
        uint64_t sub=tag_u64be(c+4);
        if(sub>end-(uint64_t)pos-12)break;
        off_t data=pos+12;
        if((!memcmp(c,"DITI",4)||!memcmp(c,"DIAR",4)||!memcmp(c,"DIAA",4))&&sub>4){
            unsigned char buf[512];size_t n=(size_t)(sub-4);if(n>sizeof(buf)-1)n=sizeof(buf)-1;
            if(tag_read_at(fd,data+4,buf,n)){
                if(!memcmp(c,"DITI",4))have|=tag_read_text(t->title,sizeof(t->title),buf,n,3);
                else if(!memcmp(c,"DIAR",4))have|=tag_read_text(t->artist,sizeof(t->artist),buf,n,3);
                else have|=tag_read_text(t->album,sizeof(t->album),buf,n,3);
            }
        }
        pos=data+(off_t)sub+(off_t)(sub&1);
    }
    return have;
}
static bool tag_read_dff(int fd,struct song_tags *t,const char *cover_out){
    struct stat st;unsigned char h[16];
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<16||!tag_read_at(fd,0,h,sizeof(h))||
       memcmp(h,"FRM8",4)||memcmp(h+12,"DSD ",4))return false;
    uint64_t file=(uint64_t)st.st_size;off_t pos=16;bool have=false;
    while((uint64_t)pos+12<=file){
        unsigned char c[12];if(!tag_read_at(fd,pos,c,12))break;
        uint64_t size=tag_u64be(c+4);
        if(size>file-(uint64_t)pos-12)break;
        off_t data=pos+12;
        if(!memcmp(c,"ID3 ",4)||!memcmp(c,"id3 ",4))
            have|=tag_id3_region(fd,data,file,t,cover_out);
        else if(!memcmp(c,"DIIN",4))
            have|=tag_dff_diin(fd,data,size,t);
        pos=data+(off_t)size+(off_t)(size&1);
    }
    return have;
}
static bool tag_read_wav_tags(int fd,struct song_tags *t,const char *cover_out){
    struct stat st;unsigned char h[12];
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<12||!tag_read_at(fd,0,h,sizeof(h))||
       memcmp(h,"RIFF",4)||memcmp(h+8,"WAVE",4))return false;
    uint64_t file=(uint64_t)st.st_size;off_t pos=12;bool have=false;
    while((uint64_t)pos+8<=file){
        unsigned char c[8];if(!tag_read_at(fd,pos,c,8))break;
        uint64_t size=tag_u32le(c+4);if(size>file-(uint64_t)pos-8)break;
        off_t data=pos+8;
        if(!memcmp(c,"id3 ",4)||!memcmp(c,"ID3 ",4)){
            have|=tag_id3_region(fd,data,file,t,cover_out);
        }else if(!memcmp(c,"LIST",4)&&size>=4){
            unsigned char form[4];
            if(tag_read_at(fd,data,form,4)&&!memcmp(form,"INFO",4)){
                off_t p=data+4;uint64_t end=(uint64_t)data+size;
                while((uint64_t)p+8<=end){
                    unsigned char s[8];if(!tag_read_at(fd,p,s,8))break;
                    uint64_t n=tag_u32le(s+4);if(n>end-(uint64_t)p-8)break;
                    if(n&&n<512){
                        unsigned char buf[512];
                        if(tag_read_at(fd,p+8,buf,n)){
                            if(!memcmp(s,"INAM",4)&&!*t->title)have|=tag_read_text(t->title,sizeof(t->title),buf,n,3);
                            else if(!memcmp(s,"IART",4)&&!*t->artist)have|=tag_read_text(t->artist,sizeof(t->artist),buf,n,3);
                            else if(!memcmp(s,"IPRD",4)&&!*t->album)have|=tag_read_text(t->album,sizeof(t->album),buf,n,3);
                        }
                    }
                    p+=(off_t)(8+n+(n&1));
                }
            }
        }
        pos=data+(off_t)size+(off_t)(size&1);
    }
    return have;
}
static bool tag_read_aiff_tags(int fd,struct song_tags *t,const char *cover_out){
    struct stat st;unsigned char h[12];
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<12||!tag_read_at(fd,0,h,sizeof(h))||
       memcmp(h,"FORM",4)||(memcmp(h+8,"AIFF",4)&&memcmp(h+8,"AIFC",4)))return false;
    uint64_t file=(uint64_t)st.st_size;off_t pos=12;bool have=false;
    while((uint64_t)pos+8<=file){
        unsigned char c[8];if(!tag_read_at(fd,pos,c,8))break;
        uint64_t size=tag_u32be(c+4);if(size>file-(uint64_t)pos-8)break;
        off_t data=pos+8;
        if(!memcmp(c,"ID3 ",4)||!memcmp(c,"id3 ",4)){
            have|=tag_id3_region(fd,data,file,t,cover_out);
        }else if((!memcmp(c,"NAME",4)||!memcmp(c,"AUTH",4))&&size>0){
            size_t n=(size_t)size;if(n>511)n=511;unsigned char buf[512];
            if(tag_read_at(fd,data,buf,n)){
                if(!memcmp(c,"NAME",4)&&!*t->title)have|=tag_read_text(t->title,sizeof(t->title),buf,n,3);
                else if(!memcmp(c,"AUTH",4)&&!*t->artist)have|=tag_read_text(t->artist,sizeof(t->artist),buf,n,3);
            }
        }
        pos=data+(off_t)size+(off_t)(size&1);
    }
    return have;
}
struct tag_m4a_atom {uint64_t size;off_t body,end;unsigned char type[4];};
static bool tag_m4a_atom_read(int fd,off_t pos,off_t limit,struct tag_m4a_atom *a){
    unsigned char h[16];if(pos<0||limit-pos<8||!tag_read_at(fd,pos,h,8))return false;
    uint64_t size=tag_u32be(h);int header=8;
    if(size==1){
        if(limit-pos<16||!tag_read_at(fd,pos+8,h+8,8))return false;
        size=tag_u64be(h+8);header=16;
    }else if(size==0)size=(uint64_t)(limit-pos);
    if(size<(uint64_t)header||size>(uint64_t)(limit-pos))return false;
    memcpy(a->type,h+4,4);a->size=size;a->body=pos+header;a->end=pos+(off_t)size;
    return true;
}
static bool tag_m4a_ilst(int fd,off_t start,off_t end,struct song_tags *t,const char *cover_out){
    static const unsigned char names[3][4]={{0xa9,'n','a','m'},{0xa9,'A','R','T'},{0xa9,'a','l','b'}};
    static const unsigned char cover[4]={'c','o','v','r'};
    off_t pos=start;bool have=false;
    while(pos+8<=end){
        struct tag_m4a_atom item;if(!tag_m4a_atom_read(fd,pos,end,&item))break;
        int field=-1;
        for(int i=0;i<3;i++)if(!memcmp(item.type,names[i],4)){field=i;break;}
        bool cov=!memcmp(item.type,cover,4);
        if(field>=0||cov){
            off_t q=item.body;
            while(q+8<=item.end){
                struct tag_m4a_atom data;if(!tag_m4a_atom_read(fd,q,item.end,&data))break;
                if(!memcmp(data.type,"data",4)&&data.size>=16){
                    unsigned char dh[8];if(!tag_read_at(fd,data.body,dh,8))break;
                    unsigned dtype=tag_u32be(dh);size_t n=(size_t)(data.size-16);
                    if(cov&&cover_out&&(dtype==13||dtype==14)&&n<=8*1024*1024){
                        unsigned char *buf=malloc(n);
                        if(buf&&tag_read_at(fd,data.body+8,buf,n))have=tag_cover_file(cover_out,buf,n)||have;
                        free(buf);
                    }else if(field>=0&&(dtype==1||dtype==2)&&n){
                        unsigned char buf[1024];size_t take=n<sizeof(buf)?n:sizeof(buf);
                        if(tag_read_at(fd,data.body+8,buf,take)){
                            int enc=dtype==2?2:3;
                            if(field==0)have|=tag_read_text(t->title,sizeof(t->title),buf,take,enc);
                            else if(field==1)have|=tag_read_text(t->artist,sizeof(t->artist),buf,take,enc);
                            else have|=tag_read_text(t->album,sizeof(t->album),buf,take,enc);
                        }
                    }
                }
                q=data.end;
            }
        }
        pos=item.end;
    }
    return have;
}
static bool tag_m4a_scan(int fd,off_t start,off_t end,struct song_tags *t,const char *cover_out,int depth){
    if(depth>8)return false;
    off_t pos=start;bool have=false;
    while(pos+8<=end){
        struct tag_m4a_atom a;if(!tag_m4a_atom_read(fd,pos,end,&a))break;
        if(!memcmp(a.type,"moov",4)||!memcmp(a.type,"udta",4))
            have|=tag_m4a_scan(fd,a.body,a.end,t,cover_out,depth+1);
        else if(!memcmp(a.type,"meta",4)&&a.body+4<=a.end)
            have|=tag_m4a_scan(fd,a.body+4,a.end,t,cover_out,depth+1);
        else if(!memcmp(a.type,"ilst",4))
            have|=tag_m4a_ilst(fd,a.body,a.end,t,cover_out);
        pos=a.end;
    }
    return have;
}
static bool tag_read_m4a(int fd,struct song_tags *t,const char *cover_out){
    struct stat st;unsigned char h[8];
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<8||!tag_read_at(fd,0,h,8)||memcmp(h+4,"ftyp",4))return false;
    uint64_t file=(uint64_t)st.st_size;off_t pos=0;bool have=false;
    while((uint64_t)pos+8<=file){
        struct tag_m4a_atom a;if(!tag_m4a_atom_read(fd,pos,(off_t)file,&a))break;
        if(!memcmp(a.type,"moov",4))have|=tag_m4a_scan(fd,a.body,a.end,t,cover_out,0);
        pos=a.end;
    }
    return have;
}
static bool tag_read_audio(const char *path,struct song_tags *t,const char *cover_out){
    memset(t,0,sizeof(*t));
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return false;
    unsigned char magic[12];bool ok=false;
    if(pread(fd,magic,12,0)==12){
        if(!memcmp(magic,"fLaC",4))ok=tag_read_flac(fd,t,cover_out);
        else if(!memcmp(magic,"DSD ",4))ok=tag_read_dsf(fd,t,cover_out);
        else if(!memcmp(magic,"FRM8",4))ok=tag_read_dff(fd,t,cover_out);
        else if(!memcmp(magic,"RIFF",4)&&!memcmp(magic+8,"WAVE",4))ok=tag_read_wav_tags(fd,t,cover_out);
        else if(!memcmp(magic,"FORM",4)&&(!memcmp(magic+8,"AIFF",4)||!memcmp(magic+8,"AIFC",4)))ok=tag_read_aiff_tags(fd,t,cover_out);
        else if(!memcmp(magic+4,"ftyp",4))ok=tag_read_m4a(fd,t,cover_out);
        else if(!memcmp(magic,"ID3",3)||(magic[0]==255&&(magic[1]&0xe6)==0xe2))ok=tag_read_mp3(fd,t,cover_out);
    }
    close(fd);return ok;
}
#endif
