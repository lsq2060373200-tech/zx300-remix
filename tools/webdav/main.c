#define _GNU_SOURCE
#include "civetweb.h"
#include <arpa/inet.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#include <net/if.h>
#include <grp.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <pthread.h>
#include <dirent.h>
#include <sched.h>
#include <sys/mount.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "ui.h"
typedef struct mg_connection Conn;
#define N 2048
#define PORT "18083"
#define DAV_ROOT "/tmp/zxdav-root"
#define EQ(a,b) (!strcmp(a,b))
static char auth[128],addr[64],origin[96];
static unsigned ip,mask;
static int enabled;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static const char *hdr(Conn *c,const char *k){const char *s=mg_get_header(c,k);return s?s:"";}
static int reply(Conn *c,int n){
 mg_printf(c,"HTTP/1.1 %d %s\r\n%sContent-Length: 0\r\nConnection: close\r\n\r\n",n,mg_get_response_code_text(c,n),n==200?"DAV: 1, 2\r\nAllow: OPTIONS, PROPFIND, GET, HEAD, PUT, MKCOL, MOVE, DELETE, LOCK, UNLOCK\r\n":"");
 return n;
}
/* Real root is the private virtual root (INTERNAL + SDCARD); enumerate user storage instead of a fixed list. */
static int equalci(const char *a,const char *b){return !strcasecmp(a,b);}
static int reserved(const char *component){
 static const char *names[]={"wampy","System Volume Information","$RECYCLE.BIN","lost.dir","zx-mrp-gm","zx300-cloud","rockbox","zx300-dsee","ZX300-Remix-Backups","NW_WM_FW.UPG","upgrade.log","DevLogo.fil","DevIcon.fil","FOR_MAC","FOR_WINDOWS","Help_Guide","MEDIAGO","CFW","cfunction.ext","instruments.sf2","qmldir",NULL};
 for(int i=0;names[i];i++)if(equalci(component,names[i]))return 1;
 if(!strncasecmp(component,"zx300_",6)||!strncasecmp(component,"zx300-",6)&&strcasestr(component,"disable"))return 1;
 const char *ext=strrchr(component,'.');
 static const char *code[]={".qml",".qmlc",".jsc",".js",".mjs",".so",".sh",".rc",".ext",".qrc",".rcc",".elf",".service",".desktop",NULL};
 if(ext)for(int i=0;code[i];i++)if(equalci(ext,code[i]))return 1;
 return 0;
}
static int protected_mrp(const char *p){
 const char *paths[]={"/MRP/mythroad/system","/MRP/mythroad/plugins",NULL};
 for(int i=0;paths[i];i++){
  size_t n=strlen(paths[i]);if(!strncasecmp(p,paths[i],n)&&(!p[n]||p[n]=='/'))return 1;
 }
 return 0;
}
static int allowed(const char *p){
 if(*p!='/')return 0;
 if(!p[1])return 1;
 if(strpbrk(p,"\\:*?\"<>|")||protected_mrp(p))return 0;
 char tmp[N];if(strlen(p)>=N)return 0;strcpy(tmp,p);
 for(char *s=tmp+1;s;){
  char *end=strchr(s,'/');if(end)*end=0;
  if(!*s||(*s=='.'&&strcasecmp(s,".DS_Store")&&strncmp(s,"._",2)&&strcasecmp(s,".TemporaryItems"))||*s==' '||strlen(s)>765||s[strlen(s)-1]=='.'||s[strlen(s)-1]==' '||reserved(s))return 0;
  for(char *q=s;*q;q++)if((unsigned char)*q<32||(*q=='~'&&q[1]>='0'&&q[1]<='9'))return 0;
  struct stat st;
  if(!lstat(tmp+1,&st)){
   if(!S_ISDIR(st.st_mode)&&!S_ISREG(st.st_mode))return 0;
  }else if(errno!=ENOENT)return 0;
  if(end)*end='/';
  s=end?end+1:NULL;
 }
 return 1;
}
static int writable(const char *p){
 if(!p[1])return 0;
 /* Stable application and media directories can be entered but not replaced. */
 const char *roots[]={"/MUSIC","/VIDEO","/PICTURE","/PICTURES","/PODCASTS","/Transfer","/MRP","/MRP/mythroad","/zx300-games","/zx300-merge2048",NULL};
 for(int i=0;roots[i];i++)if(equalci(p,roots[i]))return 0;
 return 1;
}
static int parse(const char *url,char *p){
 if(!url)return 0;
 int n=mg_url_decode(url,strlen(url),p,N,0);
 if(n<1||n!=(int)strlen(p))return 0;
 if(n>1&&p[n-1]=='/')p[n-1]=0;
 return allowed(p);
}
static void encodepath(const char *p,char *url){
 char *q=url;
 for(const unsigned char *a=(const unsigned char*)p;*a;a++){
 if(strchr("/-_.abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789",*a))*q++=*a;
 else {sprintf(q,"%%%02X",*a);q+=3;}
 }
 *q=0;
}
#include "finder.h"
static time_t dav_mtime(const char *p,const struct stat *s){
 if(EQ(p,"/SDCARD")&&s->st_mtime<=315532800){
  time_t best=0;DIR *d=opendir("SDCARD");struct dirent *e;char x[N];struct stat cs;
  while(d&&(e=readdir(d))){
   if(EQ(e->d_name,".")||EQ(e->d_name,".."))continue;
   if(snprintf(x,sizeof(x),"SDCARD/%s",e->d_name)<(int)sizeof(x)&&!lstat(x,&cs)&&cs.st_mtime>best)best=cs.st_mtime;
  }
  if(d)closedir(d);
  return best>=315532800?best:time(NULL);
 }
 return s->st_mtime;
}
static int prop(Conn *c,const char *p,struct stat *s){
 char url[3*N+4],buf[8*N+2048],dt[80],desc[4*N];struct tm t;
 int d=S_ISDIR(s->st_mode);encodepath(p,url);if(d&&p[1])strcat(url,"/");
 time_t mt=dav_mtime(p,s);gmtime_r(&mt,&t);strftime(dt,sizeof(dt),"%a, %d %b %Y %T GMT",&t);
 pthread_mutex_lock(&leases);describe(desc,sizeof(desc),p,url);pthread_mutex_unlock(&leases);
 struct statvfs v={0};if(d)statvfs(".",&v);
 char quota[256]={0};
 if(d)snprintf(quota,sizeof(quota),"<D:quota-available-bytes>%llu</D:quota-available-bytes><D:quota-used-bytes>%llu</D:quota-used-bytes>",(unsigned long long)v.f_bavail*v.f_frsize,(unsigned long long)(v.f_blocks-v.f_bfree)*v.f_frsize);
 int n=snprintf(buf,sizeof(buf),"<D:response><D:href>%s</D:href><D:propstat><D:prop><D:resourcetype>%s</D:resourcetype><D:getcontentlength>%lld</D:getcontentlength><D:getlastmodified>%s</D:getlastmodified><Z:editable xmlns:Z=\"urn:zx-dav\">%d</Z:editable><D:getetag>\"%lx.%lld\"</D:getetag>%s<D:supportedlock><D:lockentry><D:lockscope><D:exclusive/></D:lockscope><D:locktype><D:write/></D:locktype></D:lockentry></D:supportedlock>%s</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>",url,d?"<D:collection/>":"",d?0LL:(long long)s->st_size,dt,writable(p),(unsigned long)s->st_mtime,(long long)s->st_size,quota,desc);
 return n>0&&n<sizeof(buf)?mg_send_chunk(c,buf,n):-1;
}
static int list(Conn *c,char *p,struct stat *st){
 const char *depth=hdr(c,"Depth");if(*depth&&!EQ(depth,"0")&&!EQ(depth,"1"))return reply(c,403);
 char x[2048];if(mg_get_request_info(c)->content_length>65536)return reply(c,413);
 if(mg_get_request_info(c)->content_length>0)while(mg_read(c,x,sizeof(x))>0){}
 mg_printf(c,"HTTP/1.1 207 Multi-Status\r\nContent-Type: application/xml; charset=utf-8\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n");
 const char *start="<?xml version=\"1.0\" encoding=\"utf-8\"?><D:multistatus xmlns:D=\"DAV:\">";
 mg_send_chunk(c,start,strlen(start));prop(c,p,st);
 if(S_ISDIR(st->st_mode)&&!EQ(depth,"0")){
 DIR *d=opendir(p[1]?p+1:".");struct dirent *e;
 while(d&&(e=readdir(d))){
 if((e->d_name[0]=='.'&&!strstr(hdr(c,"User-Agent"),"WebDAVFS"))||snprintf(x,N,"%s/%s",p[1]?p:"",e->d_name)>=N||!allowed(x))continue;
 struct stat s;if(!lstat(x+1,&s)&&prop(c,x,&s)<0)break;
 }if(d)closedir(d);
 }
 mg_send_chunk(c,"</D:multistatus>",strlen("</D:multistatus>"));mg_send_chunk(c,"",0);return 207;
}
static int movable_tree(Conn *c,const char *p,int level){
 if(level>=32)return 0;
 DIR *d=opendir(p+1);if(!d)return 0;
 int ok=1;struct dirent *e;char path[N];struct stat st;
 while((e=readdir(d))){
  if(EQ(e->d_name,".")||EQ(e->d_name,".."))continue;
  if(snprintf(path,N,"%s/%s",p,e->d_name)>=N||!allowed(path)||!writable(path)||deny(c,path)||lstat(path+1,&st)||(S_ISDIR(st.st_mode)&&!movable_tree(c,path,level+1))){ok=0;break;}
 }
 closedir(d);return ok;
}
static int change(Conn *c,char *p,const char *m){
 struct stat s;int exists=!lstat(p+1,&s);
 if(!writable(p))return 403;
 if(EQ(m,"LOCK")||EQ(m,"UNLOCK"))return locking(c,p,EQ(m,"UNLOCK"));
 if(deny(c,p))return 423;
 if(exists&&EQ(hdr(c,"If-None-Match"),"*"))return 412;
 if(*hdr(c,"If-Match")){
  if(!exists)return 412;
  char tag[80];snprintf(tag,sizeof(tag),"\"%lx.%lld\"",(unsigned long)s.st_mtime,(long long)s.st_size);
  if(!EQ(hdr(c,"If-Match"),"*")&&!EQ(hdr(c,"If-Match"),tag))return 412;
 }
 if(EQ(m,"DELETE")){
  if(!exists)return 404;
  if(remove(p+1))return errno==EACCES?403:409;
  drop(p);return 204;
 }
 if(EQ(m,"MOVE")){
  char dst[N];const char *u=hdr(c,"Destination");
  if(!strncmp(u,origin,strlen(origin)))u+=strlen(origin);
  if(!exists||!parse(u,dst)||!writable(dst))return 403;
  if(deny(c,dst))return 423;
  if(S_ISDIR(s.st_mode)&&!movable_tree(c,p,0))return 409;
  struct stat to;int present=!lstat(dst+1,&to);
  if(present&&(EQ(hdr(c,"Overwrite"),"F")||!S_ISREG(to.st_mode)))return 412;
  if(rename(p+1,dst+1))return 409;
  drop(p);return present?204:201;
 }
 if(EQ(m,"MKCOL"))return exists?405:mkdir(p+1,0777)?409:201;
 if(!EQ(m,"PUT")||(exists&&!S_ISREG(s.st_mode)))return 405;
 return upload(c,p,exists);
}
static int handle(Conn *c){
 if(!__atomic_load_n(&enabled,__ATOMIC_ACQUIRE))return reply(c,403);
 const struct mg_request_info *r=mg_get_request_info(c);
 const char *m=r->request_method,*o=hdr(c,"Origin");
 struct in_addr peer;
 if(!inet_aton(r->remote_addr,&peer)||((peer.s_addr^ip)&mask)||strcasecmp(hdr(c,"Host"),addr)||(*o&&!EQ(o,origin))||EQ(hdr(c,"Sec-Fetch-Site"),"cross-site"))return reply(c,403);
 if(!strcasecmp(hdr(c,"Expect"),"100-continue"))mg_printf(c,"HTTP/1.1 100 Continue\r\n\r\n");
 if(EQ(m,"OPTIONS"))return reply(c,200);
 char p[N];if(!parse(r->local_uri_raw,p))return reply(c,403);
 struct stat st;
 if(EQ(m,"PROPFIND")||EQ(m,"GET")||EQ(m,"HEAD")){
 if(lstat(p[1]?p+1:".",&st))return reply(c,404);
 if(EQ(m,"PROPFIND"))return list(c,p,&st);
 if(EQ(m,"HEAD")&&S_ISDIR(st.st_mode))return reply(c,200);
 if(!p[1]){
 mg_printf(c,"HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nX-Frame-Options: DENY\r\nConnection: close\r\n\r\n",sizeof(ui));
 if(EQ(m,"GET"))mg_write(c,ui,sizeof(ui));
 }else{
 if(!S_ISREG(st.st_mode))return reply(c,405);
 mg_send_mime_file2(c,p+1,"application/octet-stream","Content-Disposition: attachment\r\nX-Content-Type-Options: nosniff\r\n");
 }return 200;
 }
 if(!EQ(m,"LOCK")&&!EQ(m,"UNLOCK")&&!EQ(m,"PUT")&&!EQ(m,"MOVE")&&!EQ(m,"DELETE")&&!EQ(m,"MKCOL"))return reply(c,405);
 if(pthread_mutex_trylock(&lock))return reply(c,423);
 int code=change(c,p,m);pthread_mutex_unlock(&lock);return reply(c,code);
}
static unsigned net(const char *name,int op){
 int fd=socket(AF_INET,SOCK_DGRAM,0);struct ifreq f={0};strcpy(f.ifr_name,name);
 unsigned val=ioctl(fd,op,&f)?0:((struct sockaddr_in*)&f.ifr_addr)->sin_addr.s_addr;
 close(fd);return val;
}
#ifdef LOCAL_TEST
static const char *dev="lo";
#else
static const char *dev="wlan0";
#endif
static pthread_mutex_t state=PTHREAD_MUTEX_INITIALIZER;
static struct mg_context *share;
static char status[120]="OFF";
static struct mg_callbacks wc={0};
static int startup_log(const struct mg_connection *c,const char *msg){
 (void)c;
 if(!c)fprintf(stderr,"CivetWeb %.160s\n",msg);
 return 1;
}
static struct mg_context *listen_ctx(struct mg_callbacks *cb,const char **opts){
 struct mg_init_data init={cb,NULL,opts};
 char err[256]={0};
 struct mg_error_data e={0,0,err,sizeof(err)};
 cb->log_message=startup_log;
 errno=0;
 struct mg_context *ctx=mg_start2(&init,&e);
 if(!ctx)fprintf(stderr,"DAV_START code=%u sub=%u errno=%d %s\n",e.code,e.code_sub,errno,err);
 return ctx;
}
static int probe_net(void){
 int fd=socket(AF_INET,SOCK_STREAM,0);
 if(fd<0){perror("AF_INET socket");return 1;}
 int yes=1;setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));
 struct sockaddr_in sa={.sin_family=AF_INET,.sin_port=htons(18084),.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
 int rc=bind(fd,(void*)&sa,sizeof(sa));
 if(rc)perror("bind 127.0.0.1:18084");
 else if((rc=listen(fd,1)))perror("listen 18084");
 close(fd);return rc;
}
static void setshare(int on){
 if(!on){
  __atomic_store_n(&enabled,0,__ATOMIC_RELEASE);
  if(share)mg_stop(share);
  share=NULL;pthread_mutex_lock(&leases);memset(table,0,sizeof(table));pthread_mutex_unlock(&leases);strcpy(status,"OFF");return;
 }
 if(share)return;
 ip=net(dev,SIOCGIFADDR);mask=net(dev,SIOCGIFNETMASK);
 if(!ip||!mask){strcpy(status,"NO_WIFI");return;}
 struct in_addr a={.s_addr=ip};
 snprintf(addr,sizeof(addr),"%s:"PORT,inet_ntoa(a));
 snprintf(origin,sizeof(origin),"http://%s",addr);
 const char *opts[]={"listening_ports",addr,"num_threads","3","decode_url","no","enable_keep_alive","no","request_timeout_ms","15000",NULL};
 share=listen_ctx(&wc,opts);
 if(!share){strcpy(status,"BIND_FAILED");return;}
 __atomic_store_n(&enabled,1,__ATOMIC_RELEASE);
 snprintf(status,sizeof(status),"%s/",origin);
}
static int text_file(Conn *c,const char *path,const char *fallback){
 unsigned char buf[16384];FILE *f=fopen(path,"rb");int n=-1;size_t len=0;const char *s=fallback;
 if(f){n=(int)fread(buf,1,sizeof(buf),f);fclose(f);}
 if(n>=0){s=(const char*)buf;len=(size_t)n;}else len=strlen(s);
 mg_printf(c,"HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",len);
 if(len)mg_write(c,s,len);
 return 200;
}
static int request_body(Conn *c,const char *path){
 const struct mg_request_info *r=mg_get_request_info(c);
 long long len=r->content_length;
 if(len<=0||len>900)return 400;
 char body[901];long long got=0;
 while(got<len){int n=mg_read(c,body+got,(size_t)(len-got));if(n<=0)break;got+=n;}
 if(got!=len)return 400;
 char tmp[160];if(snprintf(tmp,sizeof(tmp),"%s.new",path)>=(int)sizeof(tmp))return 400;
 int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC,0600);
 if(fd<0)return 500;
 int ok=1;long long off=0;
 while(off<len){int n=write(fd,body+off,(size_t)(len-off));if(n<=0){ok=0;break;}off+=n;}
 if(close(fd)||!ok||rename(tmp,path)){unlink(tmp);return 500;}
 return 202;
}
static int control(Conn *c){
 const struct mg_request_info *r=mg_get_request_info(c);
 const char *u=r->local_uri_raw,*m=r->request_method;
 if(!u||!EQ(r->remote_addr,"127.0.0.1")||!EQ(hdr(c,"Host"),"127.0.0.1:18084")||strncmp(u,auth,34))return reply(c,403);
 u+=34;
 if(EQ(m,"GET")&&!strncmp(u,"ls/",3)){
 char p[N],f[N],line[N+64];if(!parse(u+2,p))return reply(c,403);
 DIR *d=opendir(p[1]?p+1:".");if(!d)return reply(c,404);
 mg_printf(c,"HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nCache-Control: no-store\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n");
 struct dirent *e;int i=0;
 while((e=readdir(d))){
 if(e->d_name[0]=='.'||snprintf(f,N,"%s/%s",p[1]?p:"",e->d_name)>=N||!allowed(f))continue;
 struct stat s;if(lstat(f+1,&s))continue;
 if(++i>1000){mg_send_chunk(c,"!\n",2);break;}
 int n=snprintf(line,sizeof(line),"%c%lld\t%s\n",S_ISDIR(s.st_mode)?'D':writable(f)?'F':'R',(long long)s.st_size,e->d_name);
 if(mg_send_chunk(c,line,n)<0)break;
 }closedir(d);mg_send_chunk(c,"",0);return 200;
 }
 if(EQ(m,"POST")&&!strncmp(u,"del/",4)){
 char p[N];struct stat s;if(!parse(u+3,p)||!writable(p)||lstat(p+1,&s)||!S_ISREG(s.st_mode))return reply(c,403);
 if(pthread_mutex_trylock(&lock))return reply(c,423);
 if(deny(c,p)){pthread_mutex_unlock(&lock);return reply(c,423);}
 int result=unlink(p+1);pthread_mutex_unlock(&lock);return reply(c,result?409:204);
 }
 if(EQ(m,"POST")&&EQ(u,"wifi/on")){
  int fd=open("/.ZX300_DAV_WIFI",O_WRONLY|O_CREAT|O_TRUNC,0666);
  if(fd<0)return reply(c,500);
  close(fd);return reply(c,200);
 }
 if(EQ(m,"POST")&&EQ(u,"wifi/off")){unlink("/.ZX300_DAV_WIFI");return reply(c,200);}
 if(EQ(m,"GET")&&EQ(u,"wifi")){
  const char *s=net(dev,SIOCGIFADDR)?"CONNECTED":"NO_WIFI";
  mg_printf(c,"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n%s",strlen(s),s);
  return 200;
 }
 if(EQ(m,"POST")&&EQ(u,"wifi/scan")){
  unlink("/.ZX300_DAV_WIFI_SCAN_OUT");
  int fd=open("/.ZX300_DAV_WIFI_SCAN_REQ",O_WRONLY|O_CREAT|O_TRUNC,0666);
  if(fd<0)return reply(c,500);
  close(fd);return reply(c,202);
 }
 if(EQ(m,"GET")&&EQ(u,"wifi/scan"))return text_file(c,"/.ZX300_DAV_WIFI_SCAN_OUT","PENDING");
 if(EQ(m,"POST")&&EQ(u,"wifi/connect")){
  unlink("/.ZX300_DAV_WIFI_CONNECT_OUT");
  int rc=request_body(c,"/.ZX300_DAV_WIFI_CONNECT_REQ");
  return rc==202?reply(c,202):reply(c,rc);
 }
 if(EQ(m,"GET")&&EQ(u,"wifi/connect"))return text_file(c,"/.ZX300_DAV_WIFI_CONNECT_OUT","PENDING");
 char out[128];pthread_mutex_lock(&state);
 if(EQ(m,"POST")&&(EQ(u,"on")||EQ(u,"off")))setshare(EQ(u,"on"));
 else if(!EQ(u,"state")||!EQ(m,"GET")){pthread_mutex_unlock(&state);return reply(c,403);}
 strcpy(out,status);pthread_mutex_unlock(&state);
 mg_printf(c,"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n%s",strlen(out),out);
 return 200;
}
static int sd_source_mounted(void){
 FILE *f=fopen("/proc/mounts","r");if(!f)return 0;char line[512];int ok=0;
 while(fgets(line,sizeof(line),f))if(strstr(line," /contents_ext ")){ok=1;break;}
 fclose(f);return ok;
}
static int dav_root_bind(void){
 if((mkdir(DAV_ROOT,0755)&&errno!=EEXIST)||
    (mkdir(DAV_ROOT "/INTERNAL",0755)&&errno!=EEXIST)||
    (mkdir(DAV_ROOT "/SDCARD",0755)&&errno!=EEXIST))return -1;
 chmod(DAV_ROOT,0777);
 if(mount("/contents",DAV_ROOT "/INTERNAL",NULL,MS_BIND,NULL))return -1;
 if(sd_source_mounted())mount("/contents_ext",DAV_ROOT "/SDCARD",NULL,MS_BIND,NULL);
 return 0;
}
int main(int argc,char **argv){
 if(!fgets(auth,sizeof(auth),stdin))return 2;
 auth[strcspn(auth,"\r\n")]=0;
 if(strlen(auth)!=34||auth[0]!='/'||auth[33]!='/')return 2;
 signal(SIGPIPE,SIG_IGN);
#ifndef LOCAL_TEST
 for(int i=0;i<45&&!sd_source_mounted();i++)sleep(1);
 const char *root="/contents";
 if(!unshare(CLONE_NEWNS)){
  mount("none","/",NULL,MS_REC|MS_PRIVATE,NULL);
  if(!dav_root_bind())root=DAV_ROOT;else perror("dav root");
 }else perror("dav namespace");
 if(chdir(root)||chroot(".")||chdir("/")||setgroups(0,NULL)||setgid(3003)||setuid(65534)||!getuid()){perror("contents isolation");return 3;}
#endif
 if(argc==2&&EQ(argv[1],"--selftest")){
  DIR *d=opendir(".");if(!d){perror("contents");return 7;}
  struct dirent *e;int tested=0,fail=0;
  while((e=readdir(d))){
   char path[N],tmp[N+64],next[N+80];struct stat s;
   if(e->d_name[0]=='.'||snprintf(path,N,"/%s",e->d_name)>=N||!allowed(path)||lstat(path+1,&s)||!S_ISDIR(s.st_mode))continue;
   snprintf(tmp,sizeof(tmp),"%s/.zxcheck-XXXXXX",path+1);
   int fd=mkstemp(tmp);
   if(fd<0){perror(path);fail++;continue;}
   int bad=write(fd,"ok",2)!=2||fsync(fd);close(fd);
   snprintf(next,sizeof(next),"%s.done",tmp);
   if(bad||!access(next,F_OK)||rename(tmp,next)){perror("write/rename");unlink(tmp);fail++;continue;}
   if(unlink(next)){perror("delete");fail++;continue;}
   printf("RW_OK %s\n",path);tested++;
  }
  closedir(d);
  if(!tested||fail){fprintf(stderr,"RW_FAILED %d\n",fail);return 9;}
  puts("DAV23_SELFTEST_OK");return 0;
 }
 if(probe_net())return 6;
 fprintf(stderr,"socket OK uid=%lu gid=%lu\n",(unsigned long)getuid(),(unsigned long)getgid());
 mg_init_library(0);
 struct mg_callbacks cb={0};cb.begin_request=control;wc.begin_request=handle;
 const char *opts[]={"listening_ports","127.0.0.1:18084","num_threads","2","decode_url","no","enable_keep_alive","no","request_timeout_ms","4000",NULL};
 if(!listen_ctx(&cb,opts)){fprintf(stderr,"CONTROL_BIND_FAILED\n");return 5;}
 fprintf(stderr,"DAV2_LOCAL_READY\n");
 for(;;){
 sleep(2);pthread_mutex_lock(&state);
 if(share&&(ip!=net(dev,SIOCGIFADDR)||mask!=net(dev,SIOCGIFNETMASK)))setshare(0);
 pthread_mutex_unlock(&state);
 }
}
