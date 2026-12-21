/* SPDX-License-Identifier: MIT
 * The decoder still takes a private offline/<id>.mp3 key. A second line
 * in its private .state identifies completed audio in the Walkman library.
 * A single progress line is the original private cache format. */
#ifndef ZX_MUSIC_LIBRARY_H
#define ZX_MUSIC_LIBRARY_H
#include "quality.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define LIBRARY_DIR NETEASE_MUSIC_ROOT "/NetEase"
#define LIBRARY_NAME_SIZE 240
#ifndef CLOUD_DOWNLOAD_FILE
#define CLOUD_DOWNLOAD_FILE "/data/rockbox-zx300/cloud-download"
#endif
#ifndef CLOUD_LOCAL_FOLDER_FILE
#define CLOUD_LOCAL_FOLDER_FILE "/data/rockbox-zx300/cloud-local-folder"
#endif
#define LIBRARY_DEFAULT_DIR "NetEase"
#ifndef LOCAL_SD_MUSIC_ROOT
#define LOCAL_SD_MUSIC_ROOT "/contents_ext/MUSIC"
#endif
static char library_download_selected[160];
static char library_local_selected[160];
static bool library_folder_sd(const char *d){return d&&!strncmp(d,"sd:",3);}
static const char *library_folder_base(const char *d){return library_folder_sd(d)?LOCAL_SD_MUSIC_ROOT:NETEASE_MUSIC_ROOT;}

static bool library_directory(const char *path,bool create){
    struct stat st;
    if(create&&mkdir(path,0700)&&errno!=EEXIST)return false;
    return !lstat(path,&st)&&S_ISDIR(st.st_mode);
}
static bool library_download_valid(const char *d){
    if(!d||!*d||strlen(d)>=128)return false;
    if(!strcmp(d,"."))return true;
    const char *p=d;
    if(!strncmp(p,"i:",2))p+=2;
    else if(!strncmp(p,"sd:",3))p+=3;
    if(!*p)return true;
    if(*p=='/'||p[strlen(p)-1]=='/')return false;
    for(;;){
        const char *s=strchr(p,'/');
        size_t n=s?(size_t)(s-p):strlen(p);
        if(!n||(n==1&&p[0]=='.')||(n==2&&p[0]=='.'&&p[1]=='.'))return false;
        for(size_t i=0;i<n;i++){
            unsigned char c=(unsigned char)p[i];
            if(c<32||c==127||c=='\\'||c==':'||c=='*'||c=='?'||c=='"'||c=='<'||c=='>'||c=='|')return false;
        }
        if(!s)break;
        p=s+1;
    }
    return true;
}
static void library_download_root(char *out,size_t size,const char *folder){
    const char *base=NETEASE_MUSIC_ROOT,*rel="";
    if(folder&&*folder){
        if(library_folder_sd(folder)){base=LOCAL_SD_MUSIC_ROOT;rel=folder+3;}
        else if(!strncmp(folder,"i:",2))rel=folder+2;
        else if(strcmp(folder,"."))rel=folder;
    }
    if(*rel)snprintf(out,size,"%s/%s",base,rel);
    else snprintf(out,size,"%s",base);
}
static const char *library_download_current(void){
    if(library_download_selected[0])return library_download_selected;
    char buf[160];
    int fd=open(CLOUD_DOWNLOAD_FILE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd>=0){
        ssize_t n=read(fd,buf,sizeof(buf)-1);
        close(fd);
        if(n>0){
            buf[n]=0;
            while(n&&(buf[n-1]=='\n'||buf[n-1]=='\r'))buf[--n]=0;
            if(library_download_valid(buf)){
                memcpy(library_download_selected,buf,(size_t)n+1);
                return library_download_selected;
            }
        }
    }
    snprintf(library_download_selected,sizeof(library_download_selected),"%s",LIBRARY_DEFAULT_DIR);
    return library_download_selected;
}
static bool library_download_store(const char *d){
    if(!library_download_valid(d))return false;
    char root[512],tmp[512];
    library_download_root(root,sizeof(root),d);
    if(!library_directory(root,false))return false;
    snprintf(tmp,sizeof(tmp),"%s.tmp.%ld",CLOUD_DOWNLOAD_FILE,(long)getpid());
    int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0)return false;
    char line[170];
    int n=snprintf(line,sizeof(line),"%s\n",d);
    bool ok=n>0&&n<(int)sizeof(line)&&write(fd,line,(size_t)n)==n&&!fsync(fd);
    if(close(fd))ok=false;
    if(!ok||rename(tmp,CLOUD_DOWNLOAD_FILE)){unlink(tmp);return false;}
    memcpy(library_download_selected,d,strlen(d)+1);
    return true;
}
static const char *library_local_current(void){
    if(library_local_selected[0])return library_local_selected;
    char buf[160];
    int fd=open(CLOUD_LOCAL_FOLDER_FILE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd>=0){
        ssize_t n=read(fd,buf,sizeof(buf)-1);
        close(fd);
        if(n>0){
            buf[n]=0;
            while(n&&(buf[n-1]=='\n'||buf[n-1]=='\r'))buf[--n]=0;
            if(library_download_valid(buf)){
                if(!strcmp(buf,"."))
                    snprintf(library_local_selected,sizeof(library_local_selected),"%s",access(LOCAL_SD_MUSIC_ROOT,R_OK)==0?"sd:":"i:");
                else if(!strncmp(buf,"i:",2)||library_folder_sd(buf))snprintf(library_local_selected,sizeof(library_local_selected),"%s",buf);
                else snprintf(library_local_selected,sizeof(library_local_selected),"i:%s",buf);
                return library_local_selected;
            }
        }
    }
    snprintf(library_local_selected,sizeof(library_local_selected),"%s",access(LOCAL_SD_MUSIC_ROOT,R_OK)==0?"sd:":"i:");
    return library_local_selected;
}
static bool library_local_store(const char *d){
    if(!library_download_valid(d))return false;
    char root[512],tmp[512];
    library_download_root(root,sizeof(root),d);
    if(!library_directory(root,false))return false;
    snprintf(tmp,sizeof(tmp),"%s.tmp.%ld",CLOUD_LOCAL_FOLDER_FILE,(long)getpid());
    int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0)return false;
    char line[170];
    int n=snprintf(line,sizeof(line),"%s\n",d);
    bool ok=n>0&&n<(int)sizeof(line)&&write(fd,line,(size_t)n)==n&&!fsync(fd);
    if(close(fd))ok=false;
    if(!ok||rename(tmp,CLOUD_LOCAL_FOLDER_FILE)){unlink(tmp);return false;}
    memcpy(library_local_selected,d,strlen(d)+1);
    return true;
}
static bool library_dirs(bool create){
    const char *folder=library_download_current();
    char root[512];
    library_download_root(root,sizeof(root),folder);
    return library_directory(library_folder_base(folder),create)&&library_directory(root,create);
}
static bool library_safe_name(const char *name){
    if(!*name||*name=='.'||strlen(name)>=LIBRARY_NAME_SIZE||strpbrk(name,"/\\:*?\"<>|"))return false;
    for(const unsigned char *p=(const unsigned char*)name;*p;p++)if(*p<32||*p==127)return false;
    const char *ext=strrchr(name,'.');
    return ext&&(!strcmp(ext,".flac")||!strcmp(ext,".mp3"));
}
/* New records keep technical IDs inside the audio. Require the exact
 * first private field so a forged path cannot target an unrelated song. */
static bool library_marked(int fd,const char *id){
    unsigned char buf[104];size_t n=strlen(id);
    ssize_t got=pread(fd,buf,sizeof(buf),0);
    if(got>=32+(ssize_t)n&&!memcmp(buf,"ID3\3\0\0",6))
        return !memcmp(buf+10,"PRIV\0\0\0",7)&&buf[17]==12+n&&!buf[18]&&!buf[19]&&
               !memcmp(buf+20,"zx300-remix",12)&&!memcmp(buf+32,id,n);
    return got>=80+(ssize_t)n&&!memcmp(buf,"fLaC\0\0\0\42",8)&&(buf[42]&127)==4&&
           !memcmp(buf+46,"\13\0\0\0ZX300 Remix",15)&&buf[65]==11+n&&!buf[66]&&!buf[67]&&!buf[68]&&
           !memcmp(buf+69,"NETEASE_ID=",11)&&!memcmp(buf+80,id,n);
}
static bool library_name_valid(const char *name,const char *id){
    if(!library_safe_name(name))return false;
    const char *tag=strrchr(name,'[');
    if(!tag||tag==name||tag[-1]!=' '||strncmp(tag+1,id,strlen(id)))return false;
    const char *q=tag+1+strlen(id);
    if(*q++!='-')return false;
    size_t n=strspn(q,"abcdefghijklmnopqrstuvwxyz");
    char quality[20];
    if(!n||n>=sizeof(quality))return false;
    memcpy(quality,q,n);quality[n]=0;
    if(!cloud_quality_valid(quality))return false;
    q+=n;
    if(*q=='-'){
        n=strspn(++q,"0123456789");
        if(!n||n>3)return false;
        q+=n;
    }
    return !strcmp(q,"].flac")||!strcmp(q,"].mp3");
}
static int library_resolve(const char *key,char *resolved,size_t capacity){
    const size_t prefix=sizeof(OFFLINE "/")-1;
    if(strncmp(key,OFFLINE "/",prefix))return -1;
    const char *base=key+prefix;
    size_t n=strspn(base,"0123456789");
    if(!n||n>18||strcmp(base+n,".mp3")||!library_directory(OFFLINE,false))return -1;
    char id[19],path[540],data[1024];
    memcpy(id,base,n);id[n]=0;
    snprintf(path,sizeof(path),"%s.state",key);
    int flags=O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK;
    int f=open(path,flags);if(f<0)return -1;
    struct stat st;
    bool valid=!fstat(f,&st)&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<(off_t)sizeof(data);
    ssize_t bytes=valid?read(f,data,sizeof(data)-1):-1;
    close(f);
    if(bytes<=0||bytes!=st.st_size||memchr(data,0,bytes))return -1;
    data[bytes]=0;
    char *name=strchr(data,'\n');if(name)*name++=0;
    unsigned long got,total;
    int status;char extra;
    if(sscanf(data,"%9lu %9lu %d%c",&got,&total,&status,&extra)!=3||
       status!=1||!got||got!=total||total>CLOUD_AUDIO_MAX)return -1;
    bool tagged=false,use_name=false;
    const char *folder=LIBRARY_DEFAULT_DIR;
    if(name&&*name){
        size_t len=strlen(name);
        if(name[len-1]!='\n')return -1;
        name[len-1]=0;
        char *version=strchr(name,'\n');
        if(version){
            char *v=version+1;*version=0;tagged=true;use_name=true;
            if(!strncmp(v,"RX2",3)&&(v[3]=='\0'||v[3]=='\n'||v[3]=='\r'))folder=LIBRARY_DEFAULT_DIR;
            else if(!strncmp(v,"RX3\n",4)){
                folder=v+4;char *nl=strchr(folder,'\n');if(nl)*nl=0;
                if(!library_download_valid(folder))return -1;
            }else return -1;
        }else{
            use_name=true;
            if(!library_name_valid(name,id))return -1;
        }
    }
    if(use_name){
        if(tagged){
            if(!library_safe_name(name)||!library_download_valid(folder)||
               !library_directory(library_folder_base(folder),false))return -1;
            char root[512];
            library_download_root(root,sizeof(root),folder);
            if(!library_directory(root,false)||strlen(root)+1+strlen(name)>=sizeof(path))return -1;
            snprintf(path,sizeof(path),"%s/%s",root,name);
        }else{
            if(!library_directory(NETEASE_MUSIC_ROOT,false)||!library_directory(LIBRARY_DIR,false)||
               strlen(LIBRARY_DIR)+1+strlen(name)>=sizeof(path))return -1;
            snprintf(path,sizeof(path),LIBRARY_DIR "/%s",name);
        }
    }else snprintf(path,sizeof(path),"%s",key);
    f=open(path,flags);
    if(f>=0&&(fstat(f,&st)||!S_ISREG(st.st_mode)||st.st_size!=(off_t)total||
       (tagged&&!library_marked(f,id)))){
        close(f);return -1;
    }
    if(f>=0&&resolved){
        if(strlen(path)>=capacity){close(f);return -1;}
        memcpy(resolved,path,strlen(path)+1);
    }
    return f;
}
static int library_open(const char *key){return library_resolve(key,NULL,0);}
/* Explicit local playback may name only a regular file under the internal
 * MUSIC library or the SD card's MUSIC library. The queue and player share
 * this check; it never follows a symlink. */
static bool library_local_path_valid(const char *path){
    if(!path||strstr(path,"..")||strlen(path)>=450)return false;
    const size_t root=sizeof(NETEASE_MUSIC_ROOT)-1;
    const size_t sdroot=sizeof(LOCAL_SD_MUSIC_ROOT)-1;
    bool inside=!strncmp(path,NETEASE_MUSIC_ROOT "/",root+1)||
                !strncmp(path,LOCAL_SD_MUSIC_ROOT "/",sdroot+1);
    if(!inside)return false;
    struct stat st;
    return !lstat(path,&st)&&S_ISREG(st.st_mode)&&st.st_size>0;
}
#endif
