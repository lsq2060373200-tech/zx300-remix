/* SPDX-License-Identifier: MIT
 * User-operated NetEase Yidun verification on the paired phone's browser.
 * The listener binds only to PAN, expires after thirty minutes, and exposes no
 * cookies or QR key. SDK/API reference: Rainlxyl/netease-music-mcp-safe server.py.
 */
#include "cloud_verify_page.h"
static int private_read(const char *name,char *out,size_t size) {
    char path[256];snprintf(path,sizeof(path),ACCOUNT "/%s",name);
    int fd=open(path,O_RDONLY|O_NOFOLLOW);if(fd<0)return 0;
    ssize_t n=read(fd,out,size-1);close(fd);if(n<=0||(size_t)n>=size-1)return 0;out[n]=0;return 1;
}
static bool verification_expired(void) {
    struct stat st;
    if(stat(ACCOUNT "/qr-key",&st))return true;
    time_t now=time(NULL);return now<st.st_mtime||now-st.st_mtime>=300;
}
static void http_reply(int fd,int status,const char *type,const char *body) {
    char h[512];int n=snprintf(h,sizeof(h),"HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n",status,status==200?"OK":"Rejected",type,strlen(body));
    if(send(fd,h,n,MSG_NOSIGNAL)<0)return;
    size_t left=strlen(body);while(left){ssize_t k=send(fd,body,left,MSG_NOSIGNAL);if(k<=0)break;body+=k;left-=k;}
}
static void verify_request(int fd,const char *route,const char *host) {
    char buf[8192],method[12],path[256],wanted[256];size_t used=0;int length=-1;char *body=NULL;
    struct timeval timeout={.tv_sec=5};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
    while(used<sizeof(buf)-1){ssize_t n=recv(fd,buf+used,sizeof(buf)-used-1,0);if(n<=0)return;used+=n;buf[used]=0;
        body=strstr(buf,"\r\n\r\n");if(body){body+=4;break;}}
    if(!body||sscanf(buf,"%11s %255s",method,path)!=2){http_reply(fd,400,"text/plain","bad_request");return;}
    bool valid_host=false,valid_origin=true,json_type=false;
    char *h=strstr(buf,"\r\n")+2;
    while(h<body-2){char *end=strstr(h,"\r\n");if(!end)break;*end=0;
        if(!strncasecmp(h,"Host:",5)){char *v=h+5;while(*v==' ')v++;valid_host=!strcmp(v,host);}
        if(!strncasecmp(h,"Origin:",7)){char *v=h+7;while(*v==' ')v++;char origin[96];snprintf(origin,sizeof(origin),"http://%s",host);valid_origin=!strcmp(v,origin);}
        if(!strncasecmp(h,"Content-Type:",13)){char *v=h+13;while(*v==' ')v++;json_type=!strcmp(v,"application/json");}
        if(!strncasecmp(h,"Content-Length:",15)){char *endnum;long l=strtol(h+15,&endnum,10);if(*endnum||l<0||l>4096){http_reply(fd,400,"text/plain","bad_length");return;}length=l;}
        h=end+2;
    }
    if(!valid_host||!valid_origin){http_reply(fd,403,"text/plain","forbidden");return;}
    if(!strcmp(method,"GET")&&!strcmp(path,route)){http_reply(fd,200,"text/html; charset=utf-8",verify_html);return;}
    snprintf(wanted,sizeof(wanted),"%sstate",route);
    if(!strcmp(method,"GET")&&!strcmp(path,wanted)){char state[24]="waiting";private_read("qr-state",state,sizeof(state));if(strcmp(state,"803")&&verification_expired())strcpy(state,"800");http_reply(fd,200,"text/plain",state);return;}
    snprintf(wanted,sizeof(wanted),"%sproof",route);
    if(strcmp(method,"POST")||strcmp(path,wanted)||!json_type||length<1){http_reply(fd,404,"text/plain","not_found");return;}
    if(verification_expired()){http_reply(fd,410,"text/plain","expired");return;}
    size_t header=body-buf;if(header+(size_t)length>=sizeof(buf)){http_reply(fd,413,"text/plain","too_large");return;}
    while(used<header+(size_t)length){ssize_t n=recv(fd,buf+used,header+length-used,0);if(n<=0)return;used+=n;}buf[header+length]=0;
    cJSON *j=cJSON_Parse(body);const char *proof=str(j,"validate");
    if(!proof||strlen(proof)<16||strlen(proof)>2048||access(ACCOUNT "/verify-required",R_OK)) {cJSON_Delete(j);http_reply(fd,400,"text/plain","invalid_state");return;}
    for(const char *v=proof;*v;v++)if((unsigned char)*v<32||(unsigned char)*v>126){cJSON_Delete(j);http_reply(fd,400,"text/plain","invalid_proof");return;}
    char previous[2100];
    if(private_read("proof-last",previous,sizeof(previous))&&!strcmp(previous,proof)){cJSON_Delete(j);http_reply(fd,409,"text/plain","proof_already_submitted");return;}
    int ok=auth_file("proof-last",proof)&&auth_file("secure-captcha",proof);cJSON_Delete(j);http_reply(fd,ok?200:500,"text/plain",ok?"accepted":"storage_failed");
}
static int start_verification(void) {
    if(verification_expired()){err="qr_expired";return 0;}
    if(access(ACCOUNT "/verify-required",R_OK)){err="verification_not_required";return 0;}
    int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return 0;
    struct sockaddr_in address={.sin_family=AF_INET};
#ifdef CLOUD_HOST_TEST
    address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
#else
    struct ifreq iface={0};strcpy(iface.ifr_name,"wlan0");
    if(ioctl(fd,SIOCGIFADDR,&iface)){close(fd);err="verification_network_failed";return 0;}
    address.sin_addr=((struct sockaddr_in*)&iface.ifr_addr)->sin_addr;
#endif
    if(bind(fd,(struct sockaddr*)&address,sizeof(address))||listen(fd,2)){close(fd);return 0;}
    socklen_t size=sizeof(address);if(getsockname(fd,(struct sockaddr*)&address,&size)){close(fd);return 0;}
    unsigned char random[24];int rng=open("/dev/urandom",O_RDONLY);if(rng<0){close(fd);return 0;}
    ssize_t count=read(rng,random,sizeof(random));close(rng);if(count!=sizeof(random)){close(fd);return 0;}
    char token[49],route[64],host[80],url[180];for(unsigned i=0;i<sizeof(random);i++)snprintf(token+i*2,3,"%02x",random[i]);
    snprintf(route,sizeof(route),"/%s/",token);snprintf(host,sizeof(host),"%s:%u",inet_ntoa(address.sin_addr),ntohs(address.sin_port));snprintf(url,sizeof(url),"http://%s%s",host,route);
    if(!auth_file("verify-route",route)){close(fd);return 0;}
    fflush(NULL);pid_t child=fork();if(child<0){close(fd);return 0;}
    if(!child){
        setsid();signal(SIGHUP,SIG_IGN);signal(SIGPIPE,SIG_IGN);int null=open("/dev/null",O_RDWR);if(null>=0){dup2(null,0);dup2(null,1);dup2(null,2);if(null!=fd&&null>2)close(null);}
        time_t end=time(NULL)+1800;
        while(time(NULL)<end){char current[80];if(!private_read("verify-route",current,sizeof(current))||strcmp(current,route))break;
            struct pollfd p={.fd=fd,.events=POLLIN};if(poll(&p,1,1000)<=0)continue;
            int c=accept(fd,NULL,NULL);if(c>=0){verify_request(c,route,host);close(c);}}
        close(fd);_exit(0);
    }
    close(fd);printf("verify\t%s\n",url);return 1;
}
