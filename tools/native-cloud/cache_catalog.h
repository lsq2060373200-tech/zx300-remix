/* SPDX-License-Identifier: MIT. NetEase only. The cache worker publishes one
 * immutable, length-indexed snapshot per scan. Keep records out of status,
 * which is serialized and parsed for every playback/UI heartbeat.
 *
 * Files live only in the launcher's private runtime directory. Clients may
 * supply a generation, offset and optional row count, never a path.
 * A reader holds one inode while the worker publishes a new generation. */
#define CATALOG_PATH NROOT "/cached.index"
#define CATALOG_BLOCK 32
#define CATALOG_BYTES 32768
#define CATALOG_ROWS 1000000
#define CATALOG_RADIUS 3
struct catalog_header {char ticket[32];uint32_t count;};
static struct {struct catalog_header file;int base;} catalog;

static int catalog_compare(const void *a,const void *b){return strcmp(a,b);}

/* A raw record starts with '{'. A zero byte is the v1 dictionary tag,
 * followed by the uncompressed JSON size (LE16) and a single LZ4 block.
 * Keep the existing offset table and allow mixed raw and compressed rows.
 * Only the disposable catalog uses this encoding. No .json or audio changes. */
#ifdef ZX300_RUST_LITE
#include "rust-lite/policy.h"
#define CATALOG_ROW_LIMIT 1024
#endif
static bool catalog_write_row(FILE *out,const char *json){
#ifdef ZX300_RUST_LITE
    size_t len=strlen(json);
    if(len>=48&&len<=CATALOG_ROW_LIMIT){
        unsigned char block[CATALOG_ROW_LIMIT];
        size_t n=zx_catalog_lz4((const unsigned char *)json,len,block+3,len-3,0);
        if(n){
            block[0]=0;block[1]=(unsigned char)len;block[2]=(unsigned char)(len>>8);
            return fwrite(block,1,n+3,out)==n+3;
        }
    }
#endif
    return fputs(json,out)>=0&&fputc('\n',out)!=EOF;
}
static bool catalog_compact(cJSON *song,const char *id,FILE *out){
    const cJSON *q=cJSON_GetObjectItemCaseSensitive(song,"quality");
    const char *name=nstr(song,"name"),*artist=nstr(song,"artist");
    int duration=nint(song,"duration");
    bool has_art=media_cover(id);
    if(!has_art){
        char key[512],audio[560];
        snprintf(key,sizeof(key),OFFLINE "/%s.mp3",id);
        int fd=library_resolve(key,audio,sizeof(audio));
        if(fd>=0){close(fd);has_art=local_cover_install(id,audio);}
    }
#ifdef ZX300_RUST_LITE
    /* The validated metadata already owns these strings. Avoid allocating
     * and then serializing a second DOM for every row in the library. */
    struct zx_library_fields fields={
        .id=id,.name=name,.artist=artist,
        .level=q?nstr(q,"level"):NULL,.format=q?nstr(q,"format"):NULL,
        .duration=duration,.art=has_art
    };
    unsigned char scratch[CATALOG_ROW_LIMIT+1];
    if(zx_library_row(&fields,scratch,sizeof(scratch)))
        return catalog_write_row(out,(const char *)scratch);
#endif
    /* Keep complete long names and escaped metadata above the fast limit. */
    cJSON *row=cJSON_CreateObject();
    bool ok=row&&cJSON_AddStringToObject(row,"id",id)&&
        cJSON_AddStringToObject(row,"name",*name?name:id)&&
        cJSON_AddStringToObject(row,"artist",artist)&&
        cJSON_AddNumberToObject(row,"duration",duration)&&
        cJSON_AddBoolToObject(row,"artLocal",has_art);
    if(ok&&q){
        cJSON *quality=cJSON_AddObjectToObject(row,"quality");
        ok=quality&&cJSON_AddStringToObject(quality,"level",nstr(q,"level"))&&
            cJSON_AddStringToObject(quality,"format",nstr(q,"format"));
    }
    char *json=ok?cJSON_PrintUnformatted(row):NULL;
    ok=json&&catalog_write_row(out,json);
    free(json);cJSON_Delete(row);
    return ok;
}
/* Directory entries are not ordered on VFAT. Sort fixed runs in the scan
 * worker and merge them via a single private spool. Up to one run never
 * needs the spool. Even CATALOG_ROWS uses at most 977 small heap cursors.
 * Keep the original bytewise ID order: queue relocation binary-searches it. */
#define CATALOG_RUN 1024
#define CATALOG_OFFSETS 128
#ifndef _WIN32
#include <sys/statvfs.h>
#endif
#ifdef ZX_ANALYZER
static long az_available(FILE *);
#endif
struct catalog_run {char id[19];uint32_t next,end;};
struct catalog_order {
    char block[CATALOG_RUN][19];
    uint32_t count,runs;
    FILE *spool;
    struct catalog_run *heap;
};
/* NROOT may be RAM-backed. Keep room for playback and fail the refresh,
 * never the active catalog. Check large writes in the worker only. */
static bool catalog_space(uint32_t projected){
#ifndef _WIN32
    struct statvfs fs;
    if(statvfs(NROOT,&fs))return false;
    if(fs.f_blocks&&(uint64_t)fs.f_bavail*(fs.f_frsize?fs.f_frsize:fs.f_bsize)<1048576)return false;
#endif
#ifdef ZX_ANALYZER
    if(projected>1048576){
        FILE *mem=fopen("/proc/meminfo","r");
        if(mem){
            long kb=az_available(mem);fclose(mem);
            if(kb>=0&&kb<8192)return false;
        }
    }
#else
    (void)projected;
#endif
    return true;
}
/* Job zero is the only publisher. Never truncate an existing inode, even
 * when a cancelled worker has left a stale file at the same private name. */
static FILE *catalog_scratch(const char *path){
    if(unlink(path)&&errno!=ENOENT)return NULL;
    int flags=O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW;
#ifdef _WIN32
    flags|=O_BINARY;
#endif
    int fd=open(path,flags,0600);
    if(fd<0)return NULL;
    FILE *f=fdopen(fd,"w+b");
    if(!f){close(fd);unlink(path);}
    return f;
}
static bool catalog_flush_run(struct catalog_order *o,unsigned n){
    if(!catalog_space(o->count*sizeof(o->block[0])))return false;
    if(!o->spool){
        o->spool=catalog_scratch(CATALOG_PATH ".sort");
        if(!o->spool)return false;
#ifndef _WIN32
        /* Free all spool storage on cancellation as well as normal exit. */
        if(unlink(CATALOG_PATH ".sort"))return false;
#endif
        /* Each merge step reads one key, often from a different run. */
        if(setvbuf(o->spool,NULL,_IONBF,0))return false;
    }
    qsort(o->block,n,sizeof(o->block[0]),catalog_compare);
    return fwrite(o->block,sizeof(o->block[0]),n,o->spool)==n;
}
static void catalog_down(struct catalog_order *o,uint32_t i){
    struct catalog_run head=o->heap[i];
    for(uint32_t k=2*i+1;k<o->runs;k=2*i+1){
        if(k+1<o->runs&&strcmp(o->heap[k+1].id,o->heap[k].id)<0)k++;
        if(strcmp(head.id,o->heap[k].id)<=0)break;
        o->heap[i]=o->heap[k];i=k;
    }
    o->heap[i]=head;
}
static bool catalog_run_advance(struct catalog_order *o,struct catalog_run *run){
    if(fseek(o->spool,(long)(run->next*sizeof(run->id)),SEEK_SET)||
       fread(run->id,sizeof(run->id),1,o->spool)!=1||run->id[sizeof(run->id)-1]||
       !cache_id(run->id))return false;
    run->next++;
    return true;
}
static bool catalog_scan(struct catalog_order *o){
    DIR *dir=opendir(OFFLINE);
    if(!dir)return errno==ENOENT;
    bool ok=true;
    unsigned used=0;
    for(;;){
        char id[24];
        errno=0;
        struct dirent *entry=readdir(dir);
        if(!entry){ok=errno==0;break;}
        if(!cache_filename(entry->d_name,".json",id))continue;
        if(o->count==CATALOG_ROWS){ok=false;break;}
        if(used==CATALOG_RUN){
            if(!catalog_flush_run(o,used)){ok=false;break;}
            used=0;
        }
        strcpy(o->block[used++],id);o->count++;
    }
    if(closedir(dir)||!ok)return false;
    if(!o->spool){
        qsort(o->block,used,sizeof(o->block[0]),catalog_compare);
        return true;
    }
    if(!catalog_flush_run(o,used))return false;
    o->runs=(o->count+CATALOG_RUN-1)/CATALOG_RUN;
    o->heap=calloc(o->runs,sizeof(*o->heap));
    if(!o->heap)return false;
    for(uint32_t i=0;i<o->runs;i++){
        struct catalog_run *run=&o->heap[i];
        run->next=i*CATALOG_RUN;
        run->end=run->next+CATALOG_RUN;
        if(run->end>o->count)run->end=o->count;
        if(!catalog_run_advance(o,run))return false;
    }
    for(uint32_t i=o->runs/2;i>0;i--)catalog_down(o,i-1);
    return true;
}
static bool catalog_next_id(struct catalog_order *o,uint32_t i,char *id){
    if(!o->spool){strcpy(id,o->block[i]);return true;}
    if(!o->runs)return false;
    struct catalog_run *first=o->heap;
    strcpy(id,first->id);
    if(first->next<first->end){
        if(!catalog_run_advance(o,first))return false;
    }else *first=o->heap[--o->runs];
    if(o->runs)catalog_down(o,0);
    return true;
}
static bool catalog_offsets(FILE *out,uint32_t index,uint32_t *offsets,unsigned n,long resume){
    long at=(long)(sizeof(struct catalog_header)+index*sizeof(*offsets));
    return !fseek(out,at,SEEK_SET)&&fwrite(offsets,sizeof(*offsets),n,out)==n&&
           !fseek(out,resume,SEEK_SET);
}
static cJSON *catalog_build(void){
    struct catalog_order order={0};
    struct catalog_header header={0};
    snprintf(header.ticket,sizeof(header.ticket),"%llu%08u",
             (unsigned long long)now(),(unsigned)getpid());
    /* Reserve the table once; fill it in small batches. Invalid metadata
     * doesn't acquire a visible row, so the last batch can end early. */
    uint32_t positions[CATALOG_OFFSETS];
    unsigned pending=0;
    double bytes=0;
    /* Reclaim a cancelled build before checking space for the new scan. */
    FILE *out=catalog_scratch(CATALOG_PATH ".part");
    if(!out)return NULL;
    bool ok=catalog_scan(&order);
    long start=(long)(sizeof(header)+(order.count+1)*sizeof(*positions));
    ok=ok&&catalog_space((uint32_t)start)&&!fseek(out,start,SEEK_SET);
    for(uint32_t i=0;ok&&i<order.count;i++){
        char id[19];
        if(!catalog_next_id(&order,i,id)){ok=false;break;}
        errno=0;
        cJSON *song=cache_metadata(id);
        if(!song){
            /* Skip an incomplete download, not a failed scan. */
            if(errno==ENOMEM||errno==EIO||errno==EMFILE||errno==ENFILE)ok=false;
            continue;
        }
        long pos=ftell(out);
        ok=pos>=start&&(uint64_t)pos<=UINT32_MAX&&catalog_compact(song,id,out);
        bytes+=cJSON_GetNumberValue(cJSON_GetObjectItem(song,"bytes"));
        cJSON_Delete(song);
        if(!ok)break;
        positions[pending++]=(uint32_t)pos;header.count++;
        if(pending==CATALOG_OFFSETS){
            long next=ftell(out);
            ok=next>pos&&(uint64_t)next<=UINT32_MAX&&catalog_space((uint32_t)next)&&
               catalog_offsets(out,header.count-pending,positions,pending,next);
            pending=0;
        }
    }
    if(order.spool){
        if(fclose(order.spool))ok=false;
#ifdef _WIN32
        if(unlink(CATALOG_PATH ".sort"))ok=false;
#endif
    }
    free(order.heap);
    long end=ftell(out);
    positions[pending]=(uint32_t)end;
    ok=ok&&end>=start&&(uint64_t)end<=UINT32_MAX&&catalog_space((uint32_t)end)&&
       catalog_offsets(out,header.count-pending,positions,pending+1,end)&&
       !fseek(out,0,SEEK_SET)&&fwrite(&header,sizeof(header),1,out)==1&&!ferror(out);
    if(fclose(out))ok=false;
    cJSON *summary=ok?cJSON_CreateObject():NULL;
    if(!summary||!cJSON_AddStringToObject(summary,"catalog",header.ticket)||
       !cJSON_AddNumberToObject(summary,"total",header.count)||
       !cJSON_AddNumberToObject(summary,"bytes",bytes)||
       !cJSON_AddNumberToObject(summary,"offset",0)||
       rename(CATALOG_PATH ".part",CATALOG_PATH)){
        unlink(CATALOG_PATH ".part");cJSON_Delete(summary);return NULL;
    }
    return summary;
}
static FILE *catalog_current(struct catalog_header *h){
    int flags=O_RDONLY|O_NOFOLLOW|O_CLOEXEC;
#ifdef _WIN32
    flags|=O_BINARY;
#endif
    int fd=open(CATALOG_PATH,flags);
    if(fd<0)return NULL;
    FILE *f=fdopen(fd,"rb");
    if(!f){close(fd);return NULL;}
    if(fread(h,sizeof(*h),1,f)!=1||h->count>CATALOG_ROWS||!h->ticket[0]||
       h->ticket[sizeof(h->ticket)-1]||strspn(h->ticket,"0123456789")!=strlen(h->ticket)){
        fclose(f);return NULL;
    }
    return f;
}
static FILE *catalog_open(const char *ticket,struct catalog_header *h){
    if(!ticket||!*ticket||strlen(ticket)>=sizeof(h->ticket))return NULL;
    FILE *f=catalog_current(h);
    if(f&&strcmp(h->ticket,ticket)){fclose(f);return NULL;}
    return f;
}
#ifdef ZX300_RUST_LITE
/* Expand only this requested window. Retain the old byte cap even when
 * compressible titles would let a larger packet fit on disk. Queue binding
 * must receive every requested row or fail, never a truncated queue. */
static char *catalog_expand(char *data,int prefix,uint32_t *positions,
                            unsigned *count,size_t *bytes,bool response){
    const unsigned char *body=(const unsigned char *)data+prefix;
    size_t total=0;
    uint32_t ends[CATALOG_BLOCK];
    bool compressed=false;
    for(unsigned i=0;i<*count;i++){
        const unsigned char *row=body+(positions[i]-positions[0]);
        size_t n=positions[i+1]-positions[i],length=n;
        if(!row[0]){
            if(n<4||n>CATALOG_ROW_LIMIT)goto fail;
            length=1u+row[1]+((size_t)row[2]<<8);
            if(length<=n||length>CATALOG_ROW_LIMIT+1)goto fail;
            compressed=true;
        }
        if(total+length>CATALOG_BYTES){
            if(!response||!i)goto fail;
            *count=i;break;
        }
        total+=length;
        ends[i]=(uint32_t)total;
    }
    if(!compressed)return data;
    char *expanded=malloc(total+80);
    if(!expanded)goto fail;
    memcpy(expanded,data,(size_t)prefix);
    for(unsigned i=0;i<*count;i++){
        size_t start=i?ends[i-1]:0;
        unsigned char *dst=(unsigned char *)expanded+prefix+start;
        const unsigned char *row=body+(positions[i]-positions[0]);
        size_t n=positions[i+1]-positions[i];
        if(row[0])memcpy(dst,row,n);
        else{
            size_t len=ends[i]-start-1;
            if(zx_catalog_lz4(row+3,n-3,dst,len,1)!=len){
                free(expanded);goto fail;
            }
            dst[len]='\n';
        }
    }
    positions[0]=0;
    memcpy(positions+1,ends,*count*sizeof(*ends));
    *bytes=total;
    free(data);return expanded;
fail:
    free(data);return NULL;
}
#endif
/* Send each canonical row directly without parsing a second JSON tree. */
static char *catalog_slice(FILE *f,const struct catalog_header *h,uint32_t index,unsigned count,bool response){
    uint32_t positions[CATALOG_BLOCK+1];
    if(index>=h->count||count>CATALOG_BLOCK||!count)return NULL;
    if(count>h->count-index)count=h->count-index;
    if(fseek(f,(long)(sizeof(*h)+index*sizeof(*positions)),SEEK_SET)||
       fread(positions,sizeof(*positions),count+1,f)!=count+1)return NULL;
    if(positions[0]<sizeof(*h)+(h->count+1)*sizeof(*positions))return NULL;
    for(unsigned i=1;i<=count;i++){
        if(positions[i]<=positions[i-1])return NULL;
        if(positions[i]-positions[0]>CATALOG_BYTES){
            if(!response||i==1)return NULL;
            count=i-1;break;
        }
    }
    size_t bytes=positions[count]-positions[0];
    char *data=malloc(bytes+80);
    if(!data)return NULL;
    int prefix=response?snprintf(data,78,"{\"offset\":%u,\"total\":%u,\"items\":[",index,h->count):1;
    if(!response)data[0]='[';
    if(fseek(f,(long)positions[0],SEEK_SET)||fread(data+prefix,1,bytes,f)!=bytes){free(data);return NULL;}
#ifdef ZX300_RUST_LITE
    data=catalog_expand(data,prefix,positions,&count,&bytes,response);
    if(!data)return NULL;
#endif
    char *body=data+prefix;
    if(memchr(body,0,bytes)){free(data);return NULL;}
    for(unsigned i=1;i<=count;i++){
        char *first=body+(positions[i-1]-positions[0]);
        char *last=body+(positions[i]-positions[0])-1;
        if(last-first<2||*first!='{'||last[-1]!='}'||*last!='\n'){free(data);return NULL;}
        *last=i==count?']':',';
    }
    strcpy(body+bytes,response?"}":"");
    return data;
}
static char *catalog_get(const char *path){
    const char *p=strchr(path,'/');
    struct catalog_header h;
    char ticket[sizeof(h.ticket)];
    if(!p||p==path||(size_t)(p-path)>=sizeof(ticket))return NULL;
    /* Older callers use ticket/offset. The visible window can request a
     * smaller packet, including a single random-access lookup. */
    size_t digits=strspn(p+1,"0123456789");
    if(!digits||digits>7)return NULL;
    const char *tail=p+1+digits;
    unsigned limit=CATALOG_BLOCK;
    if(*tail){
        if(*tail!='/'||tail[1]<'1'||tail[1]>'9')return NULL;
        tail++;
        digits=strspn(tail,"0123456789");
        if(digits>2||tail[digits])return NULL;
        limit=(unsigned)strtoul(tail,NULL,10);
        if(limit>CATALOG_BLOCK)return NULL;
    }
    memcpy(ticket,path,p-path);ticket[p-path]=0;
    FILE *f=catalog_open(ticket,&h);if(!f)return NULL;
    char *data=catalog_slice(f,&h,(uint32_t)strtoul(p+1,NULL,10),limit,true);
    fclose(f);return data;
}

/* Keep the queue bounded, with a neighbor on either side when available.
 * Decoder EOF, hardware keys and on-screen transport use the same queue. */
static cJSON *catalog_rows(FILE *f,const struct catalog_header *h,int start,unsigned count){
    char *json=catalog_slice(f,h,(uint32_t)start,count,false);
    if(!json)return NULL;
    cJSON *rows=cJSON_Parse(json);free(json);
    if(!cJSON_IsArray(rows)){cJSON_Delete(rows);return NULL;}
    return rows;
}
static bool catalog_window(FILE *f,const struct catalog_header *h,int index,const char *id,bool restart){
    if(index<0||index>=(int)h->count||!cache_id(id))return false;
    int start=index>CATALOG_RADIUS?index-CATALOG_RADIUS:0;
    cJSON *rows=catalog_rows(f,h,start,2*CATALOG_RADIUS+1);
    if(!rows||strcmp(nstr(cJSON_GetArrayItem(rows,index-start),"id"),id)){
        cJSON_Delete(rows);return false;
    }
    if(restart){native_stop_audio();native_drop_prefetch();}
    cJSON_Delete(native.queue);native.queue=rows;native.index=index-start;
#if defined(ZX300_RUST_LITE) && defined(NETEASE_KEEP_SONGS)
    native.queue_revision++;
#endif
    catalog.file=*h;catalog.base=start;
    return true;
}
static bool catalog_bind(const char *ticket,int index,const char *id){
    struct catalog_header h;
    FILE *f=catalog_open(ticket,&h);if(!f)return false;
    bool ok=catalog_window(f,&h,index,id,true);
    fclose(f);return ok;
}
static void catalog_detach(void){memset(&catalog,0,sizeof(catalog));}
/* Only relocate an existing playback by its own ID. External requests
 * must always match both the exact ticket and absolute row. */
static bool catalog_relocate(FILE *f,const struct catalog_header *h){
    const char *id=nstr(cJSON_GetArrayItem(native.queue,native.index),"id");
    int lo=0,hi=(int)h->count;
    while(lo<hi){
        int mid=lo+(hi-lo)/2;
        cJSON *row=catalog_rows(f,h,mid,1);
        if(!row)return false;
        int cmp=strcmp(id,nstr(cJSON_GetArrayItem(row,0),"id"));
        cJSON_Delete(row);
        if(!cmp)return catalog_window(f,h,mid,id,false);
        if(cmp<0)hi=mid;else lo=mid+1;
    }
    return false;
}
static void catalog_slide(void){
    if(!catalog.file.count)return;
    int index=catalog.base+native.index;
    if((native.index>0||!catalog.base)&&
       (native.index+1<cJSON_GetArraySize(native.queue)||index+1==(int)catalog.file.count))return;
    struct catalog_header h;
    FILE *f=catalog_current(&h);
    const char *id=nstr(cJSON_GetArrayItem(native.queue,native.index),"id");
    if(!f||(strcmp(h.ticket,catalog.file.ticket)?!catalog_relocate(f,&h):
            !catalog_window(f,&h,index,id,false)))catalog_detach();
    if(f)fclose(f);
}
static void catalog_refresh(const char *ticket){
    if(!catalog.file.count||!strcmp(ticket,catalog.file.ticket))return;
    struct catalog_header h;
    FILE *f=catalog_open(ticket,&h);
    if(!f||!catalog_relocate(f,&h))catalog_detach();
    if(f)fclose(f);
}
