/* SPDX-License-Identifier: MIT
 * Native account/catalog routes verified against api-enhanced module sources.
 * Direct first-party HTTPS. No proxy, password capture, or cookie output.
 */
static cJSON *account_get(const char *path) {
    char url[12288];if(snprintf(url,sizeof(url),"https://music.163.com%s",path)>=(int)sizeof(url))return NULL;
    struct sink s={.max=META_MAX};int ok=fetch(url,&s,35);
    cJSON *j=ok&&s.data?cJSON_ParseWithLength(s.data,s.size+1):NULL;free(s.data);return j;
}
static int response_code(cJSON *j) {
    cJSON *c=cJSON_GetObjectItemCaseSensitive(j,"code");return cJSON_IsNumber(c)?c->valueint:0;
}
static cJSON *account_profile(char uid[24]) {
    cJSON *j=account_get("/api/w/nuser/account/get");
    if(!j){err="account_unavailable";return NULL;}
    cJSON *p=cJSON_GetObjectItemCaseSensitive(j,"profile");
    cJSON *id=cJSON_GetObjectItemCaseSensitive(p,"userId");
    int code=response_code(j);
    if(code!=200){cJSON_Delete(j);err=(code==301||code==302)?"login_required":"account_unavailable";return NULL;}
    if(!cJSON_IsNumber(id)||id->valuedouble<=0){cJSON_Delete(j);err="login_required";return NULL;}
    snprintf(uid,24,"%.0f",id->valuedouble);return j;
}
static int auth_file(const char *name,const char *value) {
    char p[256],t[256];snprintf(p,sizeof(p),ACCOUNT "/%s",name);snprintf(t,sizeof(t),ACCOUNT "/%s.new",name);
    int fd=open(t,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);if(fd<0)return 0;
    size_t n=strlen(value);int ok=write(fd,value,n)==(ssize_t)n&&!fsync(fd);if(close(fd))ok=0;
    if(ok&&!rename(t,p))return 1;
    unlink(t);return 0;
}
#include "cloud_verify.inc"
static int qr_login(void) {
    unlink(ACCOUNT "/verify-required");unlink(ACCOUNT "/secure-captcha");unlink(ACCOUNT "/verify-route");unlink(ACCOUNT "/qr-state");unlink(ACCOUNT "/proof-last");
    cJSON *j=account_get("/api/login/qrcode/unikey?type=3");
    const char *key=str(j,"unikey");int ok=0;
    if(response_code(j)==200&&key&&strlen(key)>8&&strlen(key)<160&&strspn(key,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==strlen(key)) {
        ok=auth_file("qr-key",key);
        if(ok)printf("qr\thttps://music.163.com/login?codekey=%s\n",key);
    }else err="login_request_failed";
    cJSON_Delete(j);return ok;
}
static int qr_poll(void) {
    if(verification_expired()) {
        auth_file("qr-state","800");unlink(ACCOUNT "/verify-required");unlink(ACCOUNT "/qr-key");
        puts("login\t800");return 1;
    }
    char key[192]={0};int fd=open(ACCOUNT "/qr-key",O_RDONLY|O_NOFOLLOW);if(fd<0){err="qr_expired";return 0;}
    ssize_t n=read(fd,key,sizeof(key)-1);close(fd);
    if(n<=8||n>=160||strspn(key,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")!=(size_t)n)return 0;
    char proof[2100]={0};bool verifying=!access(ACCOUNT "/verify-required",R_OK);
    if(verifying&&!private_read("secure-captcha",proof,sizeof(proof))){puts("login\t8821");return 1;}
    char path[8192];snprintf(path,sizeof(path),"/api/login/qrcode/client/login?type=3&key=%s",key);
    if(*proof){CURL *c=curl_easy_init();char *encoded=c?curl_easy_escape(c,proof,0):NULL;
        if(!encoded){curl_easy_cleanup(c);return 0;}
        snprintf(path+strlen(path),sizeof(path)-strlen(path),"&secureCaptcha=%s",encoded);curl_free(encoded);curl_easy_cleanup(c);
        unlink(ACCOUNT "/secure-captcha");}

    cJSON *j=account_get(path);int code=response_code(j);
    fprintf(stderr,"qr_status=%d json=%d data_code=%d\n",code,cJSON_IsObject(j),response_code(cJSON_GetObjectItemCaseSensitive(j,"data")));
    cJSON_Delete(j);
    char state[24];snprintf(state,sizeof(state),"%d",code);auth_file("qr-state",state);
    if(code==8821){auth_file("verify-required","8821");printf("login\t8821\n");return 1;}
    if(code==800||code==801||code==802||code==803||code==8830) {
        printf("login\t%d\n",code);if(code==800||code==803){unlink(ACCOUNT "/qr-key");unlink(ACCOUNT "/verify-required");unlink(ACCOUNT "/proof-last");}return 1;
    }err="login_request_failed";return 0;
}
static int offset_arg(const char *arg,int *offset) {
    char *end;long n=strtol(arg,&end,10);if(!*arg||*end||n<0||n>100000)return 0;*offset=n;return 1;
}
static int detail_rows(cJSON *ids,int offset,int limit) {
    int total=cJSON_GetArraySize(ids);char spec[1536]="[";size_t used=1;
    for(int i=offset;i<total&&i<offset+limit;i++) {
        cJSON *id=cJSON_GetArrayItem(ids,i);
        if(cJSON_IsObject(id))id=cJSON_GetObjectItemCaseSensitive(id,"id");
        if(!cJSON_IsNumber(id)||id->valuedouble<=0)continue;
        int n=snprintf(spec+used,sizeof(spec)-used,"%s{\"id\":%.0f}",used>1?",":"",id->valuedouble);
        if(n<0||(size_t)n>=sizeof(spec)-used)return 0;
        used+=n;
    }
    strcpy(spec+used,"]");
    if(used==1){printf("page\t%d\t%d\n",offset,total);return 1;}
    CURL *c=curl_easy_init();char *q=c?curl_easy_escape(c,spec,0):NULL;char path[4096];
    if(!q){curl_easy_cleanup(c);return 0;}
    snprintf(path,sizeof(path),"/api/v3/song/detail?c=%s",q);curl_free(q);curl_easy_cleanup(c);
    cJSON *j=account_get(path);int ok=response_code(j)==200;
    if(ok){printf("page\t%d\t%d\n",offset,total);ok=song_rows(cJSON_GetObjectItemCaseSensitive(j,"songs"));}
    cJSON_Delete(j);return ok;
}
/* NetEase returns the full day's songs, already in playback order. Page only
 * usable tracks so a malformed entry cannot strand the next page. Keep the
 * same public metadata used by artwork and music tags, omitting recommendation
 * reasons and ranking data from the on-disk song cache. */
static int daily_rows(cJSON *songs,int offset) {
    if(!cJSON_IsArray(songs))return 0;
    static const char *const fields[]={"id","name","ar","artists","dt","duration",
                                       "al","album","no","trackNo","cd","disc"};
    cJSON *page=cJSON_CreateArray(),*s;
    if(!page)return 0;
    int total=0,ok=0;
    cJSON_ArrayForEach(s,songs) {
        cJSON *id=cJSON_GetObjectItemCaseSensitive(s,"id");
        const char *name=str(s,"name");
        if(!cJSON_IsNumber(id)||id->valuedouble<1||id->valuedouble>9007199254740991.0||
           (double)(unsigned long long)id->valuedouble!=id->valuedouble||!name||!*name)continue;
        int index=total++;
        if(index<offset||index>=offset+10)continue;
        cJSON *row=cJSON_CreateObject();
        if(!cJSON_AddItemToArray(page,row)){cJSON_Delete(row);goto done;}
        for(size_t k=0;k<sizeof(fields)/sizeof(fields[0]);k++) {
            cJSON *value=cJSON_GetObjectItemCaseSensitive(s,fields[k]);
            if(value&&!cJSON_AddItemReferenceToObject(row,fields[k],value))goto done;
        }
    }
    if(!total&&cJSON_GetArraySize(songs))goto done;
    printf("page\t%d\t%d\n",offset,total);
    ok=song_rows(page);
done:
    cJSON_Delete(page);return ok;
}
static int account_command(const char *command,const char *arg) {
    int offset=0;
    if(!strcmp(command,"daily")&&(strlen(arg)>6||strspn(arg,"0123456789")!=strlen(arg)||
       !offset_arg(arg,&offset)||offset%10))return 0;
    if(!account_ready()){err="account_storage_failed";return 0;}
    if(!strcmp(command,"login"))return qr_login();
    if(!strcmp(command,"verify"))return start_verification();
    if(!strcmp(command,"login-poll"))return qr_poll();
    if(!strcmp(command,"logout")) {
        /* Local logout succeeds even offline; no credentials are retained. */
        unlink(ACCOUNT "/cookies.txt");unlink(ACCOUNT "/cookies.next");unlink(ACCOUNT "/qr-key");
        unlink(ACCOUNT "/verify-required");unlink(ACCOUNT "/secure-captcha");unlink(ACCOUNT "/verify-route");unlink(ACCOUNT "/qr-state");unlink(ACCOUNT "/proof-last");
        puts("logged_out");return 1;
    }
    char uid[24];cJSON *account=account_profile(uid);
    if(!account) {
        /* Resume an unfinished human verification after a UI update/restart.
         * This is pending authorization, never a logged-in account. */
        struct stat st;
        if(!strcmp(command,"account")&&!access(ACCOUNT "/verify-required",R_OK)&&
           !stat(ACCOUNT "/qr-key",&st)&&time(NULL)>=st.st_mtime&&time(NULL)-st.st_mtime<300) {
            puts("login\t8821");return 1;
        }
        return 0;
    }
    if(!strcmp(command,"account")) {
        printf("account\t%s\t",uid);field(str(cJSON_GetObjectItemCaseSensitive(account,"profile"),"nickname"));putchar('\n');
        cJSON_Delete(account);return 1;
    }cJSON_Delete(account);
    int ok=0;char path[1024];cJSON *j=NULL;
    if(!strcmp(command,"liked")) {
        if(!numeric_id(arg))return 0;
        snprintf(path,sizeof(path),"/api/song/like/get?uid=%s",uid);j=account_get(path);
        if(response_code(j)==200){cJSON *ids=cJSON_GetObjectItemCaseSensitive(j,"ids");int liked=0;
            cJSON *id;
            cJSON_ArrayForEach(id,ids){char n[24];
                if(!cJSON_IsNumber(id))continue;
                snprintf(n,sizeof(n),"%.0f",id->valuedouble);if(!strcmp(n,arg)){liked=1;break;}}
            puts(liked?"liked":"unliked");ok=1;}
    }else if(!strcmp(command,"daily")) {
        request_post="";
        j=account_get("/api/v3/discovery/recommend/songs");
        request_post=NULL;
        int code=response_code(j);
        if(code==200) {
            cJSON *data=cJSON_GetObjectItemCaseSensitive(j,"data");
            ok=daily_rows(cJSON_GetObjectItemCaseSensitive(data,"dailySongs"),offset);
        }
        if(!ok)err=code==301||code==302?"login_required":"collection_request_failed";
        cJSON_Delete(j);return ok;
    }else if(!strcmp(command,"favorites")) {
        if(!offset_arg(arg,&offset))return 0;
        snprintf(path,sizeof(path),"/api/song/like/get?uid=%s",uid);j=account_get(path);
        if(response_code(j)==200)ok=detail_rows(cJSON_GetObjectItemCaseSensitive(j,"ids"),offset,20);
    } else if(!strcmp(command,"playlists")) {
        if(!offset_arg(arg,&offset))return 0;
        snprintf(path,sizeof(path),"/api/user/playlist?uid=%s&limit=10&offset=%d",uid,offset);j=account_get(path);
        if(response_code(j)==200) {
            cJSON *list=cJSON_GetObjectItemCaseSensitive(j,"playlist");int total=cJSON_GetArraySize(list);
            int more=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"more"));
            printf("page\t%d\t%d\n",offset,offset+total+(more?1:0));
            for(int i=0;i<total&&i<10;i++) {
                cJSON *p=cJSON_GetArrayItem(list,i),*id=cJSON_GetObjectItemCaseSensitive(p,"id"),*n=cJSON_GetObjectItemCaseSensitive(p,"trackCount");
                if(!cJSON_IsNumber(id)||id->valuedouble<=0)continue;
                printf("%.0f\t%d\t",id->valuedouble,cJSON_IsNumber(n)?n->valueint:0);field(str(p,"name"));
                putchar('\t');field(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p,"subscribed"))?"收藏的歌单":"我的歌单");putchar('\n');
            }ok=1;
        }
    } else if(!strcmp(command,"albums")) {
        if(!offset_arg(arg,&offset))return 0;
        snprintf(path,sizeof(path),"/api/album/sublist?limit=10&offset=%d",offset);j=account_get(path);
        if(response_code(j)==200) {
            cJSON *list=cJSON_GetObjectItemCaseSensitive(j,"data");
            if(!cJSON_IsArray(list))list=cJSON_GetObjectItemCaseSensitive(j,"albums");
            int n=cJSON_GetArraySize(list);
            cJSON *cnt=cJSON_GetObjectItemCaseSensitive(j,"count");
            int more=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"hasMore"));
            int total=cJSON_IsNumber(cnt)?cnt->valueint:offset+n+(more?1:0);
            if(total<offset+n)total=offset+n;
            printf("page\t%d\t%d\n",offset,total);
            for(int i=0;i<n&&i<10;i++) {
                cJSON *a=cJSON_GetArrayItem(list,i),*id=cJSON_GetObjectItemCaseSensitive(a,"id"),*size=cJSON_GetObjectItemCaseSensitive(a,"size");
                if(!cJSON_IsNumber(id)||id->valuedouble<=0)continue;
                char album_id[24];snprintf(album_id,sizeof(album_id),"%.0f",id->valuedouble);
                album_cover_store(album_id,str(a,"picUrl"));
                printf("%.0f\t%d\t",id->valuedouble,cJSON_IsNumber(size)?size->valueint:0);field(str(a,"name"));putchar('\t');
                cJSON *artists=cJSON_GetObjectItemCaseSensitive(a,"artists");
                field(str(cJSON_GetArrayItem(artists,0),"name"));putchar('\n');
            }ok=1;
        }
    } else if(!strcmp(command,"playlist")) {
        char id[24];const char *colon=strchr(arg,':');if(!colon||colon-arg>=23)return 0;
        memcpy(id,arg,colon-arg);id[colon-arg]=0;if(!numeric_id(id)||!offset_arg(colon+1,&offset))return 0;
        snprintf(path,sizeof(path),"/api/v6/playlist/detail?id=%s&n=0&s=0",id);j=account_get(path);
        if(response_code(j)==200)ok=detail_rows(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j,"playlist"),"trackIds"),offset,10);
    } else if(!strcmp(command,"album")) {
        char id[24];const char *colon=strchr(arg,':');if(!colon||colon-arg>=23)return 0;
        memcpy(id,arg,colon-arg);id[colon-arg]=0;if(!numeric_id(id)||!offset_arg(colon+1,&offset))return 0;
        snprintf(path,sizeof(path),"/api/v1/album/%s",id);j=account_get(path);
        if(response_code(j)==200) {
            cJSON *songs=cJSON_GetObjectItemCaseSensitive(j,"songs");
            printf("page\t%d\t%d\n",offset,cJSON_GetArraySize(songs));
            ok=song_rows_from(songs,offset);
        }
    } else if(!strcmp(command,"like")||!strcmp(command,"unlike")) {
        if(!numeric_id(arg))return 0;
        snprintf(path,sizeof(path),"/api/radio/like?alg=itembased&trackId=%s&like=%s&time=3",arg,!strcmp(command,"like")?"true":"false");
        j=account_get(path);ok=response_code(j)==200;if(ok)puts(!strcmp(command,"like")?"liked":"unliked");
    }
    if(!ok)err=response_code(j)==301?"login_required":"collection_request_failed";
    cJSON_Delete(j);return ok;
}
