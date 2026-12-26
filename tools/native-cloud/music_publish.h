/* SPDX-License-Identifier: MIT. Called in the cache worker under .write.lock. */
#include "music_library.h"
#include "music_tags.h"
#include "lrc_format.h"
#ifndef _WIN32
#include <sys/syscall.h>
#endif
static void library_text(char *dst,const char *s,size_t limit,const char *fallback){
    if(!s)s="";
    size_t used=0;
    for(const unsigned char *p=(const unsigned char*)s;*p;){
        if(!used&&(*p==' '||*p=='.')){p++;continue;}
        size_t len=*p<128?1:*p>=0xc2&&*p<=0xdf?2:*p>=0xe0&&*p<=0xef?3:*p>=0xf0&&*p<=0xf4?4:0;
        if(!len)break;
        if(used+len>limit)break;
        for(size_t i=1;i<len;i++)if((p[i]&0xc0)!=0x80){len=0;break;}
        if(!len)break;
        if(*p<32||*p==127||strchr("/\\:*?\"<>|",*p))dst[used]='_';
        else memcpy(dst+used,p,len);
        used+=len;p+=len;
    }
    while(used&&(dst[used-1]==' '||dst[used-1]=='.'))used--;
    dst[used]=0;
    if(!used)snprintf(dst,limit+1,"%s",fallback);
}
static const char *library_extension(int fd){
    unsigned char b[4];if(pread(fd,b,sizeof(b),0)!=sizeof(b))return NULL;
    if(!memcmp(b,"fLaC",4))return "flac";
    if(!memcmp(b,"ID3",3)||(b[0]==255&&(b[1]&0xe6)==0xe2&&(b[1]&0x18)!=8&&
       (b[2]&0xf0)!=0xf0&&(b[2]&0x0c)!=0x0c))return "mp3";
    return NULL;
}
static bool library_identical(int source,const char *path,unsigned bytes){
    struct stat st;
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return false;
    bool same=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size==(off_t)bytes;
    unsigned char a[16384],b[16384];
    for(unsigned at=0;same&&at<bytes;){
        size_t n=bytes-at;if(n>sizeof(a))n=sizeof(a);
        same=pread(fd,a,n,at)==(ssize_t)n&&pread(source,b,n,at)==(ssize_t)n&&!memcmp(a,b,n);
        at+=n;
    }
    close(fd);return same;
}
/* The private cache is on the internal /contents filesystem, while an SD
 * MUSIC folder is mounted separately at /contents_ext. rename() therefore
 * returns EXDEV when publishing there. Copy into a hidden temp beside the
 * destination, then rename it over the reservation made by this writer. */
static int library_copy_over(const char *part,const char *path){
    int src=open(part,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(src<0)return -1;
    struct stat st;
    if(fstat(src,&st)||!S_ISREG(st.st_mode)){
        int error=errno?errno:EINVAL;close(src);errno=error;return -1;
    }
    const char *slash=strrchr(path,'/');
    if(!slash||slash==path){close(src);errno=EINVAL;return -1;}
    char temp[512],buf[65536];
    int dst=-1;
    for(unsigned n=0;n<100;n++){
        int len=snprintf(temp,sizeof(temp),"%.*s/.zx300-remix.%ld.%u.tmp",
                         (int)(slash-path),path,(long)getpid(),n);
        if(len<=0||len>=(int)sizeof(temp)){close(src);errno=ENAMETOOLONG;return -1;}
        dst=open(temp,O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC|O_WRONLY,0600);
        if(dst>=0)break;
        if(errno!=EEXIST){int error=errno;close(src);errno=error;return -1;}
    }
    if(dst<0){close(src);errno=EEXIST;return -1;}
    bool ok=true;
    off_t total=0;
    while(ok){
        ssize_t got=read(src,buf,sizeof(buf));
        if(got<0){if(errno==EINTR)continue;ok=false;break;}
        if(!got)break;
        size_t at=0;
        while(at<(size_t)got){
            ssize_t written=write(dst,buf+at,(size_t)got-at);
            if(written<0){if(errno==EINTR)continue;ok=false;break;}
            if(!written){errno=EIO;ok=false;break;}
            at+=(size_t)written;
        }
        total+=got;
    }
    if(ok&&total!=st.st_size){errno=EIO;ok=false;}
    if(ok&&fsync(dst))ok=false;
    if(close(dst)&&ok)ok=false;
    if(ok&&rename(temp,path))ok=false;
    int error=ok?0:errno;
    if(!ok)unlink(temp);
    close(src);
    if(!ok){errno=error?error:EIO;return -1;}
    return 0;
}
/* Older Walkman kernels and FAT may lack RENAME_NOREPLACE and hard links.
 * Only rename over a fresh reservation made by this writer. */
static int library_install(const char *part,const char *path){
#ifdef SYS_renameat2
    if(!syscall(SYS_renameat2,AT_FDCWD,part,AT_FDCWD,path,1))return 0;
    if(errno!=ENOSYS&&errno!=EINVAL&&errno!=EOPNOTSUPP&&errno!=EXDEV)return -1;
#endif
    int f=open(path,O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC|O_WRONLY,0600);
    if(f<0)return -1;
    struct stat before,after;
    bool own=!fstat(f,&before)&&!lstat(path,&after)&&before.st_dev==after.st_dev&&
             before.st_ino==after.st_ino&&after.st_size==0&&S_ISREG(after.st_mode);
    close(f);
    if(!own){errno=EIO;return -1;}
    if(!rename(part,path))return 0;
    int error=errno;
    if(error==EXDEV){
        if(!library_copy_over(part,path))return 0;
        error=errno;
    }
    if(!lstat(path,&after)&&before.st_dev==after.st_dev&&before.st_ino==after.st_ino&&!after.st_size)unlink(path);
    errno=error;return -1;
}
static bool library_filename(char *name,const char *artist,const char *title,
                             const char *ext,unsigned copy){
    char a[81],t[137],suffix[8]="";
    library_text(a,artist,sizeof(a)-1,"未知歌手");library_text(t,title,sizeof(t)-1,"未命名歌曲");
    if(copy>1)snprintf(suffix,sizeof(suffix)," (%u)",copy);
    int len=snprintf(name,LIBRARY_NAME_SIZE,"%s - %s%s.%s",a,t,suffix,ext);
    return len>0&&len<LIBRARY_NAME_SIZE&&library_safe_name(name);
}
static bool library_publish(int source,const char *part,const char *id,const char *quality,
                            const char *artist,const char *title,unsigned bytes,char *name){
    const char *ext=library_extension(source);
    if(!ext||!cloud_quality_valid(quality)||!library_dirs(true))return false;
    if(!library_marked(source,id))return false;
    char path[512],root[512];
    library_download_root(root,sizeof(root),library_download_current());
    for(unsigned copy=1;copy<=99;copy++){
        if(!library_filename(name,artist,title,ext,copy))return false;
        snprintf(path,sizeof(path),"%s/%s",root,name);
        if(!library_install(part,path))return true;
        if(errno!=EEXIST)return false;
        if(library_identical(source,path,bytes))return true;
    }
    return false;
}
/* The public companion uses exactly the audio basename and is lyrics only:
 * cover art is embedded in the audio tags by cache_commit. A missing lyric is
 * normal (NetEase may have no lyrics). Never overwrite an existing user
 * sidecar; the audio naming loop already picked a unique name. */
static void library_stem(const char *name,char *out,size_t size){
    snprintf(out,size,"%s",name);
    char *dot=strrchr(out,'.');if(dot)*dot=0;
}
static bool library_sidecar_copy(const char *src,const char *dst){
    int in=open(src,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(in<0)return errno==ENOENT;
    struct stat st;
    if(fstat(in,&st)||!S_ISREG(st.st_mode)||st.st_size<=0){close(in);return true;}
    int out=open(dst,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(out<0){close(in);return errno==EEXIST;}
    bool ok=tag_copy(in,out,0,(unsigned)st.st_size)&&!fsync(out);
    if(close(out))ok=false;
    close(in);
    if(!ok)unlink(dst);
    return ok;
}
static bool library_lrc_copy(const char *src,const char *dst){
    int in=open(src,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(in<0)return errno==ENOENT;
    struct stat st;
    if(fstat(in,&st)||!S_ISREG(st.st_mode)||st.st_size<=0){close(in);return true;}
    if(st.st_size>(off_t)(1024*1024)){close(in);return library_sidecar_copy(src,dst);}
    size_t size=(size_t)st.st_size;
    char *raw=malloc(size+1);
    if(!raw){close(in);return library_sidecar_copy(src,dst);}
    size_t got=0;
    while(got<size){
        ssize_t n=read(in,raw+got,size-got);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)break;
        got+=(size_t)n;
    }
    close(in);
    if(got!=size){free(raw);return false;}
    raw[got]=0;
    char *normalized=zx_lrc_two_digit(raw);
    const char *text=normalized?normalized:raw;
    size_t len=strlen(text);
    int out=open(dst,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(out<0){
        bool skip=errno==EEXIST;
        free(normalized);free(raw);
        return skip;
    }
    bool ok=true;
    size_t off=0;
    while(off<len){
        ssize_t n=write(out,text+off,len-off);
        if(n<0&&errno==EINTR)continue;
        if(n<=0){ok=false;break;}
        off+=(size_t)n;
    }
    if(ok&&fsync(out))ok=false;
    if(close(out))ok=false;
    if(!ok)unlink(dst);
    free(normalized);free(raw);
    return ok;
}
static bool library_lyric_sidecar(const char *root,const char *name,const char *id){
    char stem[LIBRARY_NAME_SIZE],src[512],dst[1024];
    library_stem(name,stem,sizeof(stem));
    bool ok=true;
    snprintf(src,sizeof(src),NCACHE "/%s.lrc",id);
    snprintf(dst,sizeof(dst),"%s/%s.lrc",root,stem);
    ok=library_lrc_copy(src,dst)&&ok;
    return ok;
}
