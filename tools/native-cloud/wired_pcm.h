/* SPDX-License-Identifier: MIT
 * Shared 3.5/4.4 mm PCM writer. Never change mixer gain during recovery.
 * All storage belongs to the decoder, not the UI or the download worker. */
#ifndef ZX_WIRED_PCM_H
#define ZX_WIRED_PCM_H
#include <stdint.h>
#include <errno.h>
struct wired_state {
    unsigned rate,channels,bytes,fade,progress,buffer_ms;
    unsigned xruns,suspends,burst;
    uint64_t since;
};
static struct wired_state wired;
enum { WIRED_STALL_MS=1000 };

/* ALSA reports frames still queued in the output device. Do not charge
 * these to the listener's position or lose them when dropping on pause. */
static uint64_t wired_played(uint64_t submitted){
 snd_pcm_sframes_t queued=0;
 if(!pcm)return submitted;
 if(snd_pcm_delay(pcm,&queued)<0||queued<0)queued=0;
 uint64_t unplayed=ca_unplayed((uint64_t)queued);
 return submitted>unplayed?submitted-unplayed:0;
}
static int wired_finish(void){
 if(!pcm)return 0;
 if(ca_finish()<0){if(!stopping&&ca.started&&ca.live)ca_fail();return -EIO;}
 uint64_t deadline=clock_ms()+wired.buffer_ms+300;
 bool requested=false;
 while(!stopping&&clock_ms()<deadline){
  if(!jack_current())return jack_lost();
  /* On Sony 2.02 every nonblocking DRAIN ioctl returns EAGAIN, even
   * after snd_pcm_drain_done() has stopped the DMA. Poll the state once
   * draining; resubmitting the ioctl cannot acknowledge completion. */
  int state=snd_pcm_state(pcm);
  if(requested&&state==SND_PCM_STATE_SETUP)return 0;
  if(state==SND_PCM_STATE_PREPARED||state==SND_PCM_STATE_RUNNING){
   int rc=snd_pcm_drain(pcm);
   /* A short track may start for the first time inside drain(). */
   if(!wired_guard_check())return -EIO;
   if(rc!=-EAGAIN&&rc!=-EINTR)return rc;
   requested=true;
  }else if(!requested||state!=SND_PCM_STATE_DRAINING)return -EIO;
  usleep(10000);
 }
 return stopping?0:-ETIMEDOUT;
}
/* A network stall or delayed final checksum must not discard the tail. */
static int wired_refill(void){
 if(!pcm)return 0;
 int rc=wired_finish();
 wired_drop();
 return rc;
}

static void wired_fade(void *samples,unsigned frames){
    if(wired.progress>=wired.fade)return;
    unsigned length=wired.fade-wired.progress;
    if(length>frames)length=frames;
    for(unsigned i=0;i<length;i++){
        for(unsigned c=0;c<wired.channels;c++){
            unsigned j=i*wired.channels+c;
            if(wired.bytes==2){
                int16_t *p=samples;
                p[j]=(int16_t)((int64_t)p[j]*(wired.progress+i)/wired.fade);
            }else{
                int32_t *p=samples;
                p[j]=(int32_t)((int64_t)p[j]*(wired.progress+i)/wired.fade);
            }
        }
    }
    wired.progress+=length;
}
/* The legacy snd_pcm_recover suspend path can sleep for a second and
 * retry forever. Resume in short, cancellable intervals and preserve
 * queued frames whenever the driver can resume in place. */
static int wired_resume(uint64_t progress_at){
    while(!stopping){
        if(clock_ms()-progress_at>=WIRED_STALL_MS)return -1;
        int rc=snd_pcm_resume(pcm);
        if(rc>=0||stopping)return 0;
        if(rc!=-EAGAIN&&rc!=-EINTR)return snd_pcm_prepare(pcm);
        usleep(20000);
    }
    return 0;
}
static int wired_fault(int err,uint64_t progress_at){
    if(err==-EINTR)return 0;
    if(err!=-EPIPE&&err!=-ESTRPIPE)return -1;
    if(err==-EPIPE)wired.xruns++;else wired.suspends++;
    az_drops++;
    uint64_t tick=clock_ms();
    if(!wired.burst||tick-wired.since>=2000){wired.since=tick;wired.burst=0;}
    wired_report();
    /* Do not keep restarting a flapping output. The launcher retains position. */
    if(++wired.burst>3)return -1;
    wired_guard_restart();
    if((err==-ESTRPIPE?wired_resume(progress_at):snd_pcm_recover(pcm,err,1))<0)return -1;
    if(!wired_guard_check())return -EIO;
    wired.progress=0;
    return 0;
}
static int wired_write(void *samples,unsigned frames){
    if(snd_pcm_state(pcm)==SND_PCM_STATE_SETUP){
        wired_guard_restart();
        if(snd_pcm_prepare(pcm)<0)return -1;
        wired.progress=0;
    }
    unsigned sent=0;
    uint64_t progress_at=0;
    int apply=1,retrying=0;
    while(sent<frames&&!stopping){
        /* Only accepted frames reset the budget. A ready indication or
         * a successful recovery does not mean the hardware consumed PCM. */
        if(retrying&&clock_ms()-progress_at>=WIRED_STALL_MS)return -ETIMEDOUT;
        unsigned char *p=(unsigned char*)samples+sent*wired.bytes*wired.channels;
        /* A short write or EAGAIN must not attenuate the same block twice. */
        if(apply){wired_fade(p,frames-sent);apply=0;}
        snd_pcm_sframes_t n=snd_pcm_writei(pcm,p,frames-sent);
        /* The threshold-crossing write can execute START synchronously.
         * Once guarded, this check performs no sysfs or ALSA queries. */
        if(!wired_guard_check())return -EIO;
        if(n>0){sent+=(unsigned)n;retrying=0;continue;}
        if(stopping)break;
        if(!retrying){progress_at=clock_ms();retrying=1;}
        if(n==-EAGAIN||n==0){
            n=snd_pcm_wait(pcm,20);
            if(n>=0||n==-EAGAIN)continue;
        }
        if(n==-EINTR)continue;
        if(wired_fault((int)n,progress_at)<0)return -1;
        apply=1;
    }
    return (int)sent;
}
#endif
