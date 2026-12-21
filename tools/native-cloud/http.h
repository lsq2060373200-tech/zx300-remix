/* SPDX-License-Identifier: MIT. Capability-authenticated local API. */
#include "artwork_file.h"
static bool native_send_until(int fd,const void *data,size_t len,uint64_t deadline){
 const char*p=data;
 while(len&&now()<deadline){ssize_t n=send(fd,p,len,MSG_NOSIGNAL);if(n>0){p+=n;len-=n;}else if(n<0&&(errno==EAGAIN||errno==EINTR)){struct pollfd f={fd,POLLOUT,0};poll(&f,1,10);}else break;}return !len;
}
static bool native_send(int fd,const void *data,size_t len){
 return native_send_until(fd,data,len,now()+1500);
}
static bool native_header(int fd,int code,const char*type,size_t len){
 char h[256];int n=snprintf(h,sizeof(h),"HTTP/1.1 %d Result\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n\r\n",code,type,len);
 return n>0&&(size_t)n<sizeof(h)&&native_send(fd,h,(size_t)n);
}
static void native_reply(int fd,int code,const char*type,const void*data,size_t len){
 if(native_header(fd,code,type,len))native_send(fd,data,len);
}
#ifdef NETEASE_KEEP_SONGS
/* Both revisions belong to this request. Never advance a server cursor
 * for a response that another client received, or one lost in transit. */
static bool native_status_revisions(const char *p,unsigned *revision,unsigned *lyric){
 unsigned values[2];
 for(unsigned i=0;i<2;i++){
  size_t n=strspn(p,"0123456789");
  if(!n||n>10||p[n]!=(i?'\0':'/'))return false;
  uint64_t value=strtoull(p,NULL,10);
  if(value>UINT32_MAX)return false;
  values[i]=(unsigned)value;p+=n+1;
 }
 *revision=values[0];*lyric=values[1];return true;
}
#endif
static void cloud_accept(int server,pid_t child){
 int fd=accept4(server,NULL,NULL,SOCK_CLOEXEC|SOCK_NONBLOCK);if(fd<0)return;
 char request[32768];size_t used=0,body_at=0,body_len=0;uint64_t deadline=now()+500;bool bad=false;
 while(used<sizeof(request)-1&&now()<deadline){
  struct pollfd p={fd,POLLIN,0};if(poll(&p,1,10)<=0)continue;
  ssize_t n=read(fd,request+used,sizeof(request)-1-used);if(n<=0)break;used+=n;request[used]=0;
  if(!body_at){char*end=strstr(request,"\r\n\r\n");if(end){body_at=end+4-request;
   if(body_at>4096||strcasestr(request,"Transfer-Encoding:")){bad=true;break;}
   char*cl=strcasestr(request,"\r\nContent-Length:");if(cl&&cl<end){char*tail;unsigned long len=strtoul(cl+17,&tail,10);if(tail==cl+17||strncmp(tail,"\r\n",2)||len>24000){bad=true;break;}body_len=len;}
  }}
  if(body_at&&used>=body_at+body_len)break;
 }
 if(bad||!body_at||used!=body_at+body_len){native_reply(fd,400,"text/plain","Bad request",11);close(fd);return;}
 request[used]=0;char method[8],path[192],version[16];int code=403;char *payload=NULL;
 if(sscanf(request,"%7s %191s %15s",method,path,version)==3&&!strcmp(version,"HTTP/1.1")&&!strncmp(path,cloud_prefix,strlen(cloud_prefix))){
  char*route=path+strlen(cloud_prefix);
  if(!strcmp(method,"POST")&&!strcmp(route,"open")){
   code=409;if(!child&&access("/tmp/zx300-launch-session",F_OK)!=0&&(native.active||audio_idle())){
    native_open_account();native.active=true;native.heartbeat=now();code=202;
   }
  }else if(!strcmp(method,"GET")&&native.active&&!strncmp(route,"project-qr/",11)){
   /* Local rendering only. Never expose or mutate the sign-in QR state. */
   const char*repo=route+11,*slash=strchr(repo,'/');
   code=400;
   if(slash&&slash!=repo&&slash[1]&&!strchr(slash+1,'/')&&!strstr(repo,"..")&&
      repo[0]!='.'&&slash[1]!='.'&&strlen(repo)<=100&&
      strspn(repo,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._/")==strlen(repo)){
    char url[128],bits[57*57+1];
    snprintf(url,sizeof(url),"https://github.com/%s",repo);
    int n=native_qr_encode(url,bits,sizeof(bits));
    if(n){native_reply(fd,200,"text/plain",bits,(size_t)n*n);close(fd);return;}
   }
#ifdef ZX_WAVE
  }else if(!strcmp(method,"GET")&&native.active&&!strcmp(route,"wave-card")){
   payload=wave_card();code=payload?200:503;
#endif
#ifdef ZX_ANALYZER
  }else if(!strcmp(method,"GET")&&!strcmp(route,"analysis")&&native.active){
   payload=az_report();code=payload?200:503;
  }else if(!strcmp(method,"GET")&&!strcmp(route,"analysis-health")){
   payload=az_health();code=payload?200:503;
  }else if(!strcmp(method,"GET")&&native.active&&
           (!strcmp(route,"analysis/0")||!strcmp(route,"analysis/1")||!strcmp(route,"analysis/2"))){
   payload=az_view_report((enum az_view)(AZ_SPECTRUM+route[9]-'0'));code=payload?200:503;
#endif
#ifdef NETEASE_KEEP_SONGS
  }else if(!strcmp(method,"GET")&&native.active&&!strncmp(route,"catalog/",8)){
   native.heartbeat=now();payload=catalog_get(route+8);code=payload?200:409;
#ifdef ZX300_RUST_LITE
  }else if(!strcmp(method,"GET")&&!strncmp(route,"pulse/",6)){
   uint32_t cursor[3];code=400;
   if(zx_status_cursor(route+6,strlen(route+6),cursor)){
    native.heartbeat=now();
    cJSON *j=native_status(!native.active||cursor[0]!=native.revision,
                           !native.active||cursor[1]!=native.lyric_revision,&cursor[2]);
    payload=cJSON_PrintUnformatted(j);cJSON_Delete(j);code=payload?200:503;
   }
#endif
  }else if(!strcmp(method,"GET")&&!strncmp(route,"status/",7)){
   unsigned rev,lyric;
   code=400;
   if(native_status_revisions(route+7,&rev,&lyric)){
    native.heartbeat=now();
    cJSON *j=native_status_since(rev,lyric);
    payload=cJSON_PrintUnformatted(j);cJSON_Delete(j);code=payload?200:503;
   }
#endif
  }else if(!strcmp(method,"GET")&&!strcmp(route,"download-folders")){
   char *out=native_download_folders();payload=out;code=out?200:503;
  }else if(!strcmp(method,"GET")&&!strcmp(route,"local-folders")){
   char *out=native_local_folders();payload=out;code=out?200:503;
  }else if(!strcmp(method,"GET")&&!strcmp(route,"local-tracks")){
   char *out=native_local_tracks();
   if(out){payload=out;code=200;}
   else{payload=strdup("{\"pending\":true}");code=payload?202:503;}
  }else if(!strcmp(method,"GET")&&!strcmp(route,"status")){
   native.heartbeat=now();cJSON*j=native_state();payload=cJSON_PrintUnformatted(j);cJSON_Delete(j);code=payload?200:503;
  }else if(!strcmp(method,"POST")&&!strcmp(route,"action")){
   cJSON*j=cJSON_Parse(request+body_at);code=j&&native_action(j)?202:409;cJSON_Delete(j);native.heartbeat=now();
  }else if(!strcmp(method,"GET")&&!strncmp(route,"art/",4)){
   char id[24];size_t digits=strcspn(route+4,"?");
   if(digits<sizeof(id)){memcpy(id,route+4,digits);id[digits]=0;}else id[0]=0;
   if(artwork_key_valid(id)){
    char file[160];snprintf(file,sizeof(file),NCACHE "/%s.jpg",id);
    size_t left;const char *mime;
    int art=artwork_open(file,&left,&mime);
    if(art>=0){
     /* Once the ID is validated, reuse request scratch. Bound the whole body
      * by one send deadline even if the client switches views mid-response. */
     uint64_t until=now()+1500;
     if(native_header(fd,200,mime,left))while(left&&now()<until){
      ssize_t n=read(art,request,left>4096?4096:left);
      if(n<0&&errno==EINTR)continue;
      if(n<=0||!native_send_until(fd,request,(size_t)n,until))break;
      left-=(size_t)n;
     }
     close(art);close(fd);return;
    }
    code=404;
   }
  }
 }
 native_reply(fd,code,payload?"application/json":"text/plain",payload?payload:"",payload?strlen(payload):0);free(payload);close(fd);
}
