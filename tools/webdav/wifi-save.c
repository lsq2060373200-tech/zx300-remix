/* SPDX-License-Identifier: MIT. Save a WebDAV-selected WiFi network. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define REQUEST_PREFIX "/tmp/zxdav-root/.ZX300_DAV_WIFI_CONNECT_REQ"
#define WIFI_CONF "/data/wifi-zx300/wpa.conf"
#define NPHONE "/data/rockbox-zx300/network/phone"
#define NPHONEINFO "/data/rockbox-zx300/network/phone-info"

static int hexval(int c){
 if(c>='0'&&c<='9')return c-'0';
 if(c>='a'&&c<='f')return c-'a'+10;
 if(c>='A'&&c<='F')return c-'A'+10;
 return -1;
}

static int decode(const char *in,unsigned char *out,size_t cap){
 size_t n=0;
 for(;*in;in++){
  unsigned char c=(unsigned char)*in;
  if(c=='%'){
   int a=hexval((unsigned char)in[1]),b=hexval((unsigned char)in[2]);
   if(a<0||b<0)return -1;
   c=(unsigned char)((a<<4)|b);in+=2;
  }
  if(n+1>=cap)return -1;
  out[n++]=c;
 }
 out[n]=0;
 return (int)n;
}

static int valid(const unsigned char *p,int n,int allow_empty){
 if(n<=0)return allow_empty;
 for(int i=0;i<n;i++)if(p[i]<0x20||p[i]==0x7f)return 0;
 return 1;
}

static int quote(const char *in,char *out,size_t cap){
 size_t n=0;
 for(const unsigned char *p=(const unsigned char*)in;*p;p++){
  if(*p=='"'||*p=='\\'){
   if(n+2>=cap)return -1;
   out[n++]='\\';
  }else if(n+1>=cap)return -1;
  out[n++]=(char)*p;
 }
 if(n+1>cap)return -1;
 out[n]=0;return 0;
}

static int write_atomic(const char *path,const char *data,size_t len,mode_t mode){
 char tmp[256];
 if(snprintf(tmp,sizeof(tmp),"%s.tmp.%ld",path,(long)getpid())>=(int)sizeof(tmp))return -1;
 int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC,mode);
 if(fd<0)return -1;
 size_t off=0;
 while(off<len){
  ssize_t n=write(fd,data+off,len-off);
  if(n<=0){close(fd);unlink(tmp);return -1;}
  off+=(size_t)n;
 }
 if(fsync(fd)||close(fd)){unlink(tmp);return -1;}
 if(rename(tmp,path)){unlink(tmp);return -1;}
 chmod(path,mode);
 return 0;
}

static int read_line(FILE *f,char *buf,size_t cap){
 if(!fgets(buf,cap,f))return -1;
 size_t n=strlen(buf);
 while(n&&(buf[n-1]=='\n'||buf[n-1]=='\r'))buf[--n]=0;
 return 0;
}

int main(int argc,char **argv){
 const char *request=argc>1?argv[1]:REQUEST_PREFIX;
 FILE *f=fopen(request,"rb");
 if(!f){printf("OPEN_FAIL\n");return 1;}
 char es[1024],ep[1024],ef[64];
 if(read_line(f,es,sizeof(es))||read_line(f,ep,sizeof(ep))||read_line(f,ef,sizeof(ef))){fclose(f);printf("BAD_REQUEST\n");return 1;}
 fclose(f);
 unsigned char ssid[512],password[512];
 int sn=decode(es,ssid,sizeof(ssid)),pn=decode(ep,password,sizeof(password));
 int secure=!strcmp(ef,"1");
 if(sn<0||pn<0||!valid(ssid,sn,0)||sn>32){printf("BAD_SSID\n");return 1;}
 if(secure&&(!valid(password,pn,0)||pn<8||pn>63)){printf("BAD_PASSWORD\n");return 1;}
 if(!secure&&pn>0&&!valid(password,pn,1)){printf("BAD_PASSWORD\n");return 1;}
 char qs[160],qp[384]={0};
 if(quote((const char*)ssid,qs,sizeof(qs))||(secure&&quote((const char*)password,qp,sizeof(qp)))){printf("BAD_FIELD\n");return 1;}
 char config[1024];
 int n=secure?
  snprintf(config,sizeof(config),"ctrl_interface=/tmp/cinder-wifi/ctrl\nupdate_config=1\nnetwork={\n    ssid=\"%s\"\n    psk=\"%s\"\n}\n",qs,qp):
  snprintf(config,sizeof(config),"ctrl_interface=/tmp/cinder-wifi/ctrl\nupdate_config=1\nnetwork={\n    ssid=\"%s\"\n    key_mgmt=NONE\n}\n",qs);
 if(n<=0||(size_t)n>=sizeof(config)){printf("TOO_LONG\n");return 1;}
 char phone[96],info[192];
 int a=snprintf(phone,sizeof(phone),"%s\n",(char*)ssid),b=snprintf(info,sizeof(info),"%s\n%s\n",(char*)ssid,(char*)ssid);
 if(a<=0||(size_t)a>=sizeof(phone)||b<=0||(size_t)b>=sizeof(info)){printf("TOO_LONG\n");return 1;}
 if(write_atomic(WIFI_CONF,config,(size_t)n,0600)||write_atomic(NPHONE,phone,(size_t)a,0644)||write_atomic(NPHONEINFO,info,(size_t)b,0644)){printf("WRITE_FAIL\n");return 1;}
 printf("OK\n");
 return 0;
}
