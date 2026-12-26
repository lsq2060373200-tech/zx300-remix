/* SPDX-License-Identifier: MIT. Two independent kernel leases. On failure
 * rate-limit retries and never report ownership beyond the last valid TTL. */
static bool native_playback_pending(void){
    return native.player>0||native.waiting||native.output_resume||native.download_recovering;
}
struct playback_lease {
    const char *acquire, *release;
    uint64_t ttl, interval, renew, expires, retry;
    bool held, requested;
};
static struct playback_lease playback_lock={
    .acquire="zx300_cloud_playback 30000000000",.release="zx300_cloud_playback",
    .ttl=30000,.interval=10000
};
static struct playback_lease stream_lock={
    .acquire="zx300_pan_stream 5000000000",.release="zx300_pan_stream",
    .ttl=5000,.interval=1000
};
#define native_playback_wake (playback_lock.held)
#define native_stream_wake (stream_lock.held)
static void playback_lease_update(struct playback_lease *lock,bool hold,uint64_t t){
    if(lock->held&&t>=lock->expires)lock->held=false;
    if(hold!=lock->requested){
        lock->requested=hold;
        lock->retry=0;
    }
    if(t<lock->retry)return;
    if(hold==lock->held&&(!hold||t<lock->renew))return;
    if(!power_write(hold,hold?lock->acquire:lock->release)){
        lock->retry=t+500;
        return;
    }
    lock->held=hold;
    lock->renew=t+lock->interval;
    lock->expires=t+lock->ttl;
    lock->retry=0;
}
static void native_wake(bool hold){
    uint64_t t=now();
    playback_lease_update(&playback_lock,hold,t);
    bool stream=hold&&(native.waiting||native.player>0)&&
                (native.stream.pid>0||native.prefetch.pid>0);
    playback_lease_update(&stream_lock,stream,t);
}
