/* SPDX-License-Identifier: MIT. Bounded native Apple Music catalogue worker. */
#define _GNU_SOURCE
#include <curl/curl.h>
#include "cJSON.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <signal.h>
#include "apple_catalog.h"
#ifndef APPLE_TOKEN_FILE
#define APPLE_TOKEN_FILE "/data/rockbox-zx300/music-plus/apple-developer-token"
#endif
#ifndef APPLE_CA_FILE
#define APPLE_CA_FILE "/system/vendor/rockbox-zx300/network/ca.pem"
#endif
static volatile sig_atomic_t cancelled;
static void cancel(int sig){(void)sig;cancelled=1;}
static int progress(void*p,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d){(void)p;(void)a;(void)b;(void)c;(void)d;return cancelled?1:0;}
struct buffer {char*data;size_t size;};
static size_t receive(char*p,size_t n,size_t m,void*user){struct buffer*b=user;if(n&&m>SIZE_MAX/n)return 0;size_t len=n*m;if(len>524288-b->size)return 0;char*next=realloc(b->data,b->size+len+1);if(!next)return 0;b->data=next;memcpy(next+b->size,p,len);b->size+=len;next[b->size]=0;return len;}
static bool token_read(char*token,size_t size){
 int fd=open(APPLE_TOKEN_FILE,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return false;struct stat st;bool ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&077)&&st.st_size>0&&st.st_size<(off_t)size;
 ssize_t n=ok?read(fd,token,size-1):-1;close(fd);if(n<=0||n!=st.st_size)return false;while(n>0&&(token[n-1]=='\r'||token[n-1]=='\n'))n--;token[n]=0;
 if(memchr(token,0,(size_t)n))return false;
 /* Header-safe JWT syntax; Apple's server verifies signature and expiration. */
 unsigned dots=0;for(char*p=token;*p;p++){if(*p=='.')dots++;else if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='_'||*p=='-'))return false;}return dots==2&&strlen(token)>20;
}
int main(int argc,char**argv){
 if(argc!=3||!apple_store(argv[1])||!*argv[2]||strlen(argv[2])>256){fputs("usage: apple-catalog STOREFRONT QUERY\n",stderr);return 2;}
 cJSON*result=NULL;char token[4096]={0},header[4128]={0};struct buffer b={0};CURL*c=NULL;struct curl_slist*headers=NULL;int rc=1;
 if(!token_read(token,sizeof(token))){result=apple_result("developer_token_required");goto done;}
 signal(SIGTERM,cancel);signal(SIGINT,cancel);
 if(curl_global_init(CURL_GLOBAL_DEFAULT)){result=apple_result("transport_unavailable");goto done;}
 c=curl_easy_init();if(!c){result=apple_result("transport_unavailable");goto done;}
 char*q=curl_easy_escape(c,argv[2],0);if(!q){result=apple_result("invalid_query");goto done;}
 char url[1200];snprintf(url,sizeof(url),"https://api.music.apple.com/v1/catalog/%s/search?types=songs&limit=20&term=%s",argv[1],q);curl_free(q);
 snprintf(header,sizeof(header),"Authorization: Bearer %s",token);headers=curl_slist_append(NULL,header);if(!headers){result=apple_result("transport_unavailable");goto done;}
 curl_easy_setopt(c,CURLOPT_URL,url);curl_easy_setopt(c,CURLOPT_HTTPHEADER,headers);curl_easy_setopt(c,CURLOPT_CAINFO,APPLE_CA_FILE);curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
 curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);curl_easy_setopt(c,CURLOPT_PROXY,"");curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,5L);curl_easy_setopt(c,CURLOPT_TIMEOUT,15L);curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
#ifndef APPLE_HOST_TEST
 curl_easy_setopt(c,CURLOPT_INTERFACE,"wlan0");
#endif
 curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,receive);curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,progress);
 CURLcode code=curl_easy_perform(c);long status=0;curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
 if(code!=CURLE_OK)result=apple_result(cancelled?"cancelled":"network_error");
 else if(status==200){result=apple_parse(b.data?b.data:"",b.size,argv[1]);rc=strcmp(apple_text(result,"status"),"ok")?1:0;}
 else result=apple_result(status==401?"developer_token_rejected":status==403?"access_denied":status==429?"rate_limited":"http_error");
done:
 if(result){char*s=cJSON_PrintUnformatted(result);if(s){puts(s);free(s);}cJSON_Delete(result);}free(b.data);if(c)curl_easy_cleanup(c);curl_slist_free_all(headers);memset(token,0,sizeof(token));memset(header,0,sizeof(header));curl_global_cleanup();return rc;
}
