/* Bounded exclusive write locks. The local UI and HTTP writer share lock. */
typedef struct {char path[N],token[96];time_t until;} DavLock;
static DavLock table[24];
static pthread_mutex_t leases=PTHREAD_MUTEX_INITIALIZER;
static unsigned counter;
static time_t mono(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec;}
static DavLock *lookup(const char *p){
 for(unsigned i=0;i<24;i++)if(table[i].until>mono()&&!strcasecmp(table[i].path,p))return table+i;
 return NULL;
}
static int has(Conn *c,DavLock *l){
 char t[104];snprintf(t,sizeof(t),"<%s>",l->token);
 const char *h=hdr(c,"If");
 return strstr(h,t)!=NULL&&!strstr(h,"Not ");
}
static int deny(Conn *c,const char *p){
 pthread_mutex_lock(&leases);
 DavLock *l=lookup(p);
 int res=l&&!has(c,l);
 pthread_mutex_unlock(&leases);
 return res;
}
static void drop(const char *p){
 pthread_mutex_lock(&leases);DavLock *l=lookup(p);if(l)l->until=0;pthread_mutex_unlock(&leases);
}
static void describe(char *out,size_t size,const char *p,const char *url){
 DavLock *l=lookup(p);
 if(!l){snprintf(out,size,"<D:lockdiscovery/>");return;}
 snprintf(out,size,"<D:lockdiscovery><D:activelock><D:locktype><D:write/></D:locktype><D:lockscope><D:exclusive/></D:lockscope><D:depth>0</D:depth><D:timeout>Second-%ld</D:timeout><D:locktoken><D:href>%s</D:href></D:locktoken><D:lockroot><D:href>%s</D:href></D:lockroot></D:activelock></D:lockdiscovery>",(long)(l->until-mono()),l->token,url);
}
static int locking(Conn *c,char *p,int unlock){
 struct stat st;int exists=!lstat(p+1,&st);
 if(!writable(p)||(exists&&!S_ISREG(st.st_mode)))return reply(c,403);
 char body[16385]={0},token[110],url[3*N+8],desc[4*N],xml[4*N+256];
 long long len=mg_get_request_info(c)->content_length;
 int got=0;
 if(!unlock&&(len>0||*hdr(c,"Transfer-Encoding"))){
  if(len>16384)return reply(c,413);
  while(got<16384){int r=mg_read(c,body+got,16384-got);if(r<0)return reply(c,400);if(!r)break;got+=r;}
  if(!strstr(body,"exclusive")||!strstr(body,"write"))return reply(c,400);
 }
 pthread_mutex_lock(&leases);
 DavLock *l=lookup(p);int code=200;
 if(unlock){
  if(l)snprintf(token,sizeof(token),"<%s>",l->token);
  if(!l||!EQ(hdr(c,"Lock-Token"),token))code=409;
  else {l->until=0;code=204;}
 }else if(!got){
  if(!l||!has(c,l))code=412;
 }else if(l)code=423;
 else{
  for(int i=0;i<24;i++)if(table[i].until<=mono()){l=table+i;break;}
  if(!l)code=507;
  else if(!exists){
   int fd=open(p+1,O_WRONLY|O_CREAT|O_EXCL,0666);
   if(fd<0)code=409;else{close(fd);code=201;}
  }
  if(code<300){
   strcpy(l->path,p);
   snprintf(l->token,sizeof(l->token),"opaquelocktoken:%08x-%04x-4a61-80bd-%012x",(unsigned)time(NULL),(unsigned)getpid()&65535,++counter);
  }
 }
 if(code==200||code==201){
  l->until=mono()+600;
  snprintf(token,sizeof(token),"<%s>",l->token);
  encodepath(p,url);describe(desc,sizeof(desc),p,url);
 }
 pthread_mutex_unlock(&leases);
 if(code!=200&&code!=201)return reply(c,code);
 int n=snprintf(xml,sizeof(xml),"<?xml version=\"1.0\" encoding=\"utf-8\"?><D:prop xmlns:D=\"DAV:\">%s</D:prop>",desc);
 mg_printf(c,"HTTP/1.1 %d %s\r\nContent-Type: application/xml; charset=utf-8\r\nLock-Token: %s\r\nTimeout: Second-600\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",code,code==200?"OK":"Created",token,n);
 mg_write(c,xml,n);return code;
}
static int upload(Conn *c,char *p,int exists){
 const char *te=hdr(c,"Transfer-Encoding");
 int chunked=!strcasecmp(te,"chunked");
 long long n=mg_get_request_info(c)->content_length,used=0;
 if(chunked&&*hdr(c,"Content-Length"))return 400;
 if(!chunked&&(*te||n<0))return 411;
 struct statvfs v;if(statvfs(".",&v))return 507;
 long long max=(long long)v.f_bavail*v.f_frsize-8388608;
 if(max>4294967295LL)max=4294967295LL;
 if(!chunked&&n>max)return 507;
 char tmp[N+32],buf[32768];strcpy(tmp,p+1);char *slash=strrchr(tmp,'/');strcpy(slash?slash+1:tmp,".zxupload-XXXXXX");
 int fd=mkstemp(tmp);if(fd<0)return errno==EACCES?403:409;
 int rc=201;
 while(chunked||used<n){
 int size=chunked||n-used>32768?32768:(int)(n-used);
 int r=mg_read(c,buf,size);
 if(!r&&chunked)break;
 if(r<=0){rc=400;break;}
 if((used+=r)>max){rc=507;break;}
 int pos=0;
 while(pos<r){ssize_t w=write(fd,buf+pos,r-pos);if(w<0&&errno==EINTR)continue;if(w<=0){rc=507;break;}pos+=w;}
 if(rc!=201)break;
 }
 if(fsync(fd))rc=507;
 if(close(fd))rc=507;
 struct stat s;
 if(rc==201&&!exists&&!lstat(p+1,&s))rc=412;
 if(rc==201&&rename(tmp,p+1))rc=409;
 if(rc!=201)unlink(tmp);
 return rc==201&&exists?204:rc;
}

