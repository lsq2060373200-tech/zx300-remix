/* SPDX-License-Identifier: MIT
 * The Walkman's local player expects UTF-8 LRC timestamps with exactly two
 * fractional digits, for example [00:17.97]. NetEase sends three. Normalize
 * only timestamp tags; metadata, lyrics, line endings and UTF-8 bytes stay
 * untouched. */
#ifndef ZX300_LRC_FORMAT_H
#define ZX300_LRC_FORMAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct zx_lrc_buffer { char *data; size_t len; size_t cap; };

static bool zx_lrc_grow(struct zx_lrc_buffer *out,size_t extra){
    if(extra>SIZE_MAX-out->len-1)return false;
    size_t need=out->len+extra+1;
    if(need<=out->cap)return true;
    size_t cap=out->cap?out->cap:256;
    while(cap<need){
        if(cap>SIZE_MAX/2){cap=need;break;}
        cap*=2;
    }
    char *data=realloc(out->data,cap);
    if(!data)return false;
    out->data=data;out->cap=cap;
    return true;
}

static bool zx_lrc_append(struct zx_lrc_buffer *out,const char *text,size_t len){
    if(!zx_lrc_grow(out,len))return false;
    if(len)memcpy(out->data+out->len,text,len);
    out->len+=len;
    out->data[out->len]=0;
    return true;
}

/* Parse [mm:ss], [mm:ss.x], [mm:ss.xx], [mm:ss.xxx] and the colon variant.
 * Fractional digits beyond the first two are discarded, never rounded. */
static bool zx_lrc_time(const char *text,size_t len,unsigned long *minute,
                        unsigned long *second,unsigned *centi){
    const char *p=text,*end=text+len;
    unsigned long m=0,s=0;unsigned frac=0;int digits=0,fdigits=0;
    while(p<end&&*p>='0'&&*p<='9'){
        if(++digits>4)return false;
        m=m*10+(unsigned long)(*p-'0');p++;
    }
    if(!digits||p>=end||*p!=':')return false;
    p++;digits=0;
    while(p<end&&*p>='0'&&*p<='9'){
        if(++digits>2)return false;
        s=s*10+(unsigned long)(*p-'0');p++;
    }
    if(!digits)return false;
    if(p<end){
        if(*p!='.'&&*p!=':')return false;
        p++;
        while(p<end&&*p>='0'&&*p<='9'){
            if(fdigits<2)frac=frac*10+(unsigned)(*p-'0');
            fdigits++;p++;
        }
        if(!fdigits)return false;
    }
    if(p!=end)return false;
    if(fdigits==1)frac*=10;
    unsigned long long total=(unsigned long long)m*60+s;
    *minute=(unsigned long)(total/60);
    *second=(unsigned long)(total%60);
    *centi=frac;
    return true;
}

/* Return a newly allocated copy with all time tags rewritten as [mm:ss.xx].
 * NULL means allocation failure; the caller should then keep the original. */
static char *zx_lrc_two_digit(const char *text){
    if(!text)return NULL;
    struct zx_lrc_buffer out={0};
    const char *p=text;
    for(;;){
        const char *end=strchr(p,'\n');
        bool newline=end!=NULL;
        if(!end)end=p+strlen(p);
        const char *scan=p;
        while(scan<end){
            const char *open=memchr(scan,'[',(size_t)(end-scan));
            if(!open){
                if(!zx_lrc_append(&out,scan,(size_t)(end-scan))){free(out.data);return NULL;}
                break;
            }
            if(open>scan&&!zx_lrc_append(&out,scan,(size_t)(open-scan))){free(out.data);return NULL;}
            const char *close=memchr(open,']',(size_t)(end-open));
            if(!close){
                if(!zx_lrc_append(&out,open,(size_t)(end-open))){free(out.data);return NULL;}
                break;
            }
            unsigned long minute,second;unsigned centi;
            if(zx_lrc_time(open+1,(size_t)(close-open-1),&minute,&second,&centi)){
                char tag[64];
                int n=snprintf(tag,sizeof(tag),"[%02lu:%02lu.%02u]",minute,second,centi);
                if(n<=0||(size_t)n>=sizeof(tag)||!zx_lrc_append(&out,tag,(size_t)n)){
                    free(out.data);return NULL;
                }
            }else if(!zx_lrc_append(&out,open,(size_t)(close-open+1))){
                free(out.data);return NULL;
            }
            scan=close+1;
        }
        if(newline&&!zx_lrc_append(&out,"\n",1)){free(out.data);return NULL;}
        if(!newline)break;
        p=end+1;
    }
    if(!out.data&&!zx_lrc_append(&out,"",0))return NULL;
    return out.data;
}

#endif
