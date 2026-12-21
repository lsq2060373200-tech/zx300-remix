/* SPDX-License-Identifier: MIT. A request contains IDs, never filesystem paths.
 * Only the active offline record is in scope, including its linked MUSIC file. */
static bool cache_selection_valid(const cJSON *ids){
    if(!cJSON_IsArray(ids))return false;
    int count=cJSON_GetArraySize(ids);
    if(count<1||count>500)return false;
    const cJSON *v;
    cJSON_ArrayForEach(v,ids){
        if(!cJSON_IsString(v)||!cache_id(v->valuestring))return false;
        for(const cJSON *p=ids->child;p!=v;p=p->next)
            if(!strcmp(p->valuestring,v->valuestring))return false;
    }
    return true;
}
static void cache_remove_lyric(const char *audio){
    const char *name=strrchr(audio,'/');
    if(!name)return;
    const char *dot=strrchr(name+1,'.');
    if(!dot)return;
    char sidecar[560];
    int n=snprintf(sidecar,sizeof(sidecar),"%.*s.lrc",(int)(dot-audio),audio);
    if(n>0&&(size_t)n<sizeof(sidecar))unlink(sidecar);
}
static bool cache_delete_one(const char *id){
    if(!cache_id(id))return false;
    cJSON *meta=cache_metadata(id);
    if(!meta)return false;
    double expected=cJSON_GetObjectItem(meta,"bytes")->valuedouble;
    char key[512],path[540],state[540],record[512],legacy[512],marker[512];
    snprintf(key,sizeof(key),OFFLINE "/%s.mp3",id);
    snprintf(state,sizeof(state),"%s.state",key);
    snprintf(record,sizeof(record),OFFLINE "/%s.json",id);
#ifdef NETEASE_MUSIC_ROOT
    int fd=library_resolve(key,path,sizeof(path));
    if(fd>=0&&strcmp(path,key)&&library_marked(fd,id)){
        const char *name=strrchr(path,'/'),*ext=library_extension(fd);
        bool matched=false;
        for(unsigned i=1;name&&ext&&i<=99;i++){
            char expected_name[LIBRARY_NAME_SIZE];
            if(library_filename(expected_name,nstr(meta,"artist"),nstr(meta,"name"),ext,i)&&
               !strcmp(name+1,expected_name)){matched=true;break;}
        }
        if(!matched){close(fd);fd=-1;}
    }else if(fd>=0&&strcmp(path,key)){
        /* A state file alone cannot authorize an arbitrary library filename. */
        char artist[65],title[113],prefix[LIBRARY_NAME_SIZE];
        library_text(artist,nstr(meta,"artist"),sizeof(artist)-1,"未知歌手");
        library_text(title,nstr(meta,"name"),sizeof(title)-1,id);
        int n=snprintf(prefix,sizeof(prefix),"%s - %s [%s-%s",artist,title,id,cache_requested(meta));
        const char *name=strrchr(path,'/');
        if(!name||n<=0||n>=(int)sizeof(prefix)||strncmp(name+1,prefix,n)||
           (name[n+1]!=']'&&name[n+1]!='-')){close(fd);fd=-1;}
    }
#else
    snprintf(path,sizeof(path),"%s",key);
    int fd=cache_open(key);
#endif
    cJSON_Delete(meta);
    if(fd<0)return false;
    struct stat opened,current;
    bool ok=!fstat(fd,&opened)&&S_ISREG(opened.st_mode)&&opened.st_size==expected;
    /* Imported legacy originals are kept outside the current catalog. */
    snprintf(legacy,sizeof(legacy),NCACHE "/%s.mp3",id);
    snprintf(marker,sizeof(marker),OFFLINE "/%s.removed",id);
    if(ok&&!lstat(legacy,&current)&&lstat(marker,&current)){
        int tomb=open(marker,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
        if(tomb<0)ok=false;else close(tomb);
    }
    if(ok)ok=!lstat(path,&current)&&S_ISREG(current.st_mode)&&
             current.st_dev==opened.st_dev&&current.st_ino==opened.st_ino&&
             current.st_size==opened.st_size&&!unlink(path);
    if(ok&&strcmp(path,key))cache_remove_lyric(path);
    close(fd);
    if(!ok)return false;
    int a=unlink(state),b=unlink(record);
    return !a&&!b;
}
static cJSON *cache_delete_selected(const cJSON *ids,unsigned offset,const char *playing,const char *prefetch){
    if(!cache_selection_valid(ids)||!cache_directory())return NULL;
    int lock=open(OFFLINE "/.write.lock",O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);
    if(lock<0)return NULL;
    if(flock(lock,LOCK_EX)){close(lock);return NULL;}
    cJSON *deleted=cJSON_CreateArray();
    if(!deleted){close(lock);return NULL;}
    int removed=0,failed=0,protected=0;
    const cJSON *v;
    cJSON_ArrayForEach(v,ids){
        const char *id=v->valuestring;
        if(!strcmp(id,playing)||!strcmp(id,prefetch))protected++;
        else if(cache_delete_one(id)){removed++;cJSON_AddItemToArray(deleted,cJSON_CreateString(id));}
        else failed++;
    }
    flock(lock,LOCK_UN);close(lock);
    (void)offset; /* Old callers can still send offsets; return the new catalog. */
    cJSON *result=catalog_build();
    if(!result){cJSON_Delete(deleted);return NULL;}
    cJSON_AddItemToObject(result,"deleted",deleted);
    cJSON_AddNumberToObject(result,"removed",removed);
    cJSON_AddNumberToObject(result,"failed",failed);
    cJSON_AddNumberToObject(result,"protected",protected);
    return result;
}
/* Only prune an offline queue. Leave the playing index on the same track. */
static void cache_prune_queue(void){
    cJSON *result=cJSON_Parse(native.result);
    const cJSON *id;
    cJSON_ArrayForEach(id,cJSON_GetObjectItem(result,"deleted")){
        if(!cJSON_IsString(id))continue;
        for(unsigned i=0;i<media.count;i++)if(!strcmp(media.queue[i].id,id->valuestring)){
            media_remove(i);break;
        }
        if(!native.queue)continue;
        if(!strcmp(native.prefetch_cached_id,id->valuestring))native.prefetch_cached_id[0]=0;
        if(!native.offline_only)continue;
        for(int i=cJSON_GetArraySize(native.queue)-1;i>=0;i--){
            if(i==native.index||strcmp(nstr(cJSON_GetArrayItem(native.queue,i),"id"),id->valuestring))continue;
            cJSON_DeleteItemFromArray(native.queue,i);
            native.queue_revision++;
            if(i<native.index)native.index--;
        }
    }
    /* The worker's list of up to 500 IDs is only for pruning these queues.
     * Send just the summary on all subsequent status polls. */
    if(result){
        cJSON_DeleteItemFromObjectCaseSensitive(result,"deleted");
        char *summary=cJSON_PrintUnformatted(result);
        if(summary){snprintf(native.result,sizeof(native.result),"%s",summary);free(summary);}
    }
    cJSON_Delete(result);
}
