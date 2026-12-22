/* SPDX-License-Identifier: MIT
 * Independent progressive MP3 player. No Rockbox runtime or framebuffer.
 * stdin: pause 0|1, seek MS, volume 0..120, stop. stdout: bounded JSON state.
 */
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "quality.h"
#include "pcm_lowpower.h"
#include "pcm_idle_restore.h"
#include "pcm4_mode_lease.h"
#define OFFLINE "/contents/.astrapod-zx300/cloud/offline"
#define NETEASE_MUSIC_ROOT "/contents/MUSIC"
#include "music_library.h"
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#include "vendor/minimp3.h"
#include "mp3_seek.h"
#include "stream_ranges.h"
static volatile sig_atomic_t stopping;
static void stop(int sig){(void)sig;stopping=1;}
static uint64_t clock_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
#define ZX_ANALYZER_PLAYER
#include "analyzer_link.h"
#include "sony_bt_pcm.h"
#include "pan_bt_pcm.h"
static bool bluetooth,pan_bluetooth,balanced;
static snd_ctl_t *ctl;
static snd_pcm_t *pcm;
static struct saved {const char *name;snd_ctl_elem_value_t *value;} saved[]={
 {"master volume",NULL},{"master gain",NULL},{"analog playback mute",NULL},
 {"analog input device",NULL},{"output device",NULL},{"headphone amp",NULL},
 {"playback mute",NULL},{"digital playback mute",NULL},{"headphone mute",NULL}};
static int volume;
static bool mixer_snapshot,mixer_error;
static struct pcm4_mode_lease lp_mode;
static unsigned lp_generation;
static uint64_t jack_due;
static int jack_kind;
static bool jack_changed;
static int mixer_enum(const char *name){
 snd_ctl_elem_value_t *value;snd_ctl_elem_value_alloca(&value);
 snd_ctl_elem_value_set_interface(value,SND_CTL_ELEM_IFACE_MIXER);
 snd_ctl_elem_value_set_name(value,name);
 if(!ctl||snd_ctl_elem_read(ctl,value)<0)return -1;
 return (int)snd_ctl_elem_value_get_enumerated(value,0);
}
static bool other_ports_free(void){
 for(unsigned i=0;i<6;i++){
  if(i==4)continue;
  char path[64],state[16];
  snprintf(path,sizeof(path),"/proc/asound/card0/pcm%up/sub0/status",i);
  if(!lp_idle_load(path,state,sizeof(state))||strcmp(state,"closed\n"))return false;
 }
 return true;
}
static int selected_jack(void){
 int se=mixer_enum("jack status se"),btl=mixer_enum("jack status btl");
 return output_jack_ok(balanced,se,btl)?(balanced?btl:se):0;
}
static bool jack_current(void){
 return jack_kind&&selected_jack()==jack_kind&&
        mixer_enum("output device")==1&&mixer_enum("headphone amp")==(balanced?2:1);
}
static int jack_lost(void){
 jack_changed=true;
 puts("{\"jackLost\":true}");
 return -1;
}
static long mixer_value(const snd_ctl_elem_value_t *v,snd_ctl_elem_type_t type){
 if(type==SND_CTL_ELEM_TYPE_ENUMERATED)return snd_ctl_elem_value_get_enumerated(v,0);
 if(type==SND_CTL_ELEM_TYPE_BOOLEAN)return snd_ctl_elem_value_get_boolean(v,0);
 return snd_ctl_elem_value_get_integer(v,0);
}
static int control(const char *name,long value,const char *item,bool maximum){
 snd_ctl_elem_info_t *info;snd_ctl_elem_info_alloca(&info);
 snd_ctl_elem_info_set_interface(info,SND_CTL_ELEM_IFACE_MIXER);snd_ctl_elem_info_set_name(info,name);
 if(snd_ctl_elem_info(ctl,info)<0)return -1;
 snd_ctl_elem_type_t type=snd_ctl_elem_info_get_type(info);unsigned count=snd_ctl_elem_info_get_count(info);
 if(count!=1)return -1;
 if(item){
  if(type!=SND_CTL_ELEM_TYPE_ENUMERATED)return -1;
  unsigned n=snd_ctl_elem_info_get_items(info),i;
  for(i=0;i<n;i++){snd_ctl_elem_info_set_item(info,i);if(snd_ctl_elem_info(ctl,info)<0)return -1;if(!strcmp(item,snd_ctl_elem_info_get_item_name(info)))break;}
  if(i==n)return -1;value=i;
 }else if(type==SND_CTL_ELEM_TYPE_INTEGER){
  long lo=snd_ctl_elem_info_get_min(info),hi=snd_ctl_elem_info_get_max(info);
  if(maximum)value=hi;if(value<lo||value>hi)return -1;
 }else if(type!=SND_CTL_ELEM_TYPE_BOOLEAN)return -1;
 snd_ctl_elem_value_t *v;snd_ctl_elem_value_alloca(&v);snd_ctl_elem_value_set_interface(v,SND_CTL_ELEM_IFACE_MIXER);snd_ctl_elem_value_set_name(v,name);
 if(type==SND_CTL_ELEM_TYPE_ENUMERATED)snd_ctl_elem_value_set_enumerated(v,0,value);
 else if(type==SND_CTL_ELEM_TYPE_BOOLEAN)snd_ctl_elem_value_set_boolean(v,0,value);
 else snd_ctl_elem_value_set_integer(v,0,value);
 if(snd_ctl_elem_write(ctl,v)<0||snd_ctl_elem_read(ctl,v)<0)return -1;
 long actual=mixer_value(v,type);
 if(actual!=value){fprintf(stderr,"mixer_readback_failed=%s\n",name);return -1;}
 return 0;
}
static void player_volume(int level){
 if(ctl&&!jack_current()){jack_lost();mixer_error=true;stopping=1;return;}
 if(ctl&&control("master volume",level,NULL,false)<0){
  mixer_error=true;stopping=1;
 }else volume=level;
}
static bool jack_wait(unsigned milliseconds){
 return !stopping&&usleep(milliseconds*1000)==0&&!stopping;
}
static int route(void){
 if(snd_ctl_open(&ctl,"hw:0",0)<0)return -1;
 jack_kind=output_stable_jack(selected_jack,jack_wait);
 if(stopping)return -1;
 if(!jack_kind)return jack_lost();
 for(unsigned i=0;i<sizeof(saved)/sizeof(saved[0]);i++){
  if(snd_ctl_elem_value_malloc(&saved[i].value)<0)return -1;
  snd_ctl_elem_value_set_interface(saved[i].value,SND_CTL_ELEM_IFACE_MIXER);snd_ctl_elem_value_set_name(saved[i].value,saved[i].name);
  if(snd_ctl_elem_read(ctl,saved[i].value)<0){snd_ctl_elem_value_free(saved[i].value);saved[i].value=NULL;if(i>=7)continue;fprintf(stderr,"missing mixer: %s\n",saved[i].name);return -1;}
 }
 if(stopping||!other_ports_free())return -1;
 if(selected_jack()!=jack_kind)return jack_lost();
 mixer_snapshot=true;
 return output_stage(balanced,saved[7].value!=NULL,saved[8].value!=NULL,control);
}
static int restore_control(unsigned row){
 if(!saved[row].value)return 0;
 snd_ctl_elem_info_t *info;snd_ctl_elem_info_alloca(&info);
 snd_ctl_elem_info_set_interface(info,SND_CTL_ELEM_IFACE_MIXER);
 snd_ctl_elem_info_set_name(info,saved[row].name);
 if(snd_ctl_elem_info(ctl,info)<0||snd_ctl_elem_info_get_count(info)!=1)return -1;
 snd_ctl_elem_type_t type=snd_ctl_elem_info_get_type(info);
 if(type!=SND_CTL_ELEM_TYPE_ENUMERATED&&type!=SND_CTL_ELEM_TYPE_INTEGER&&type!=SND_CTL_ELEM_TYPE_BOOLEAN)return -1;
 /* Do not restore a nonzero level to a different headset or Sony session. */
 if(row==0&&(selected_jack()!=jack_kind||!lp_idle_all_closed()))return -1;
 long expected=mixer_value(saved[row].value,type);
 if(snd_ctl_elem_write(ctl,saved[row].value)<0||snd_ctl_elem_read(ctl,saved[row].value)<0)return -1;
 return mixer_value(saved[row].value,type)==expected?0:-1;
}
/* Scope latency requests to the wired PCM lifetime. The kernel releases the
 * descriptor even if the decoder dies. No hotplug or governor writes. */
static bool wired_active;
static int wired_qos=-1;
static void wired_report(void);
static void wired_release(void){
 if(wired_qos>=0){close(wired_qos);wired_qos=-1;}
 if(wired_active){wired_active=false;wired_report();}
}
static void wired_request_latency(void){
 if(wired_qos>=0)return;
 int fd=open("/dev/cpu_dma_latency",O_WRONLY|O_CLOEXEC|O_NOFOLLOW);
 if(fd<0)return;
 struct stat st;int32_t usec=1000;
 if(fstat(fd,&st)||!S_ISCHR(st.st_mode)||write(fd,&usec,sizeof(usec))!=sizeof(usec)){close(fd);return;}
 wired_qos=fd;
}
static void wired_acquire(void){
 if(wired_active)return;
 wired_active=true;
 wired_request_latency();
 wired_report();
}
static int restore(void);
static void wired_drop(void){
 if(pcm&&restore()<0){mixer_error=true;stopping=1;}
}
static void wired_guard_restart(void){pcm4_mode_restart(&lp_mode);}
static bool wired_guard_check(void){
 if(lp_mode.failed)return false;
 if(!lp_mode.pending&&lp_mode.active&&lp_mode.ready)return true;
 snd_pcm_state_t state=snd_pcm_state(pcm);
 if(state==SND_PCM_STATE_DISCONNECTED||
    !pcm4_mode_after_start(&lp_mode,state==SND_PCM_STATE_RUNNING||state==SND_PCM_STATE_DRAINING)){
  lp_mode.failed=true;
  fprintf(stderr,"player_failure=pcm4_mode_guard\n");
  return false;
 }
 return true;
}
#include "cloud_ai.h"
#include "wired_pcm.h"
static void wired_report(void){
 printf("{\"pcmBufferMs\":%u,\"pcmXruns\":%u,\"pcmSuspends\":%u,\"pcmLatency\":%d}\n",
        wired.buffer_ms,wired.xruns,wired.suspends,wired_qos>=0);
}
static bool player_mode_announce(unsigned generation){
 return printf("{\"pcm4PowerLease\":%u,\"modeBefore\":0,\"idleBefore\":1}\n",generation)>0&&fflush(stdout)==0;
}
static bool player_mode_released(unsigned generation){
 return printf("{\"pcm4PowerReleased\":%u}\n",generation)>0&&fflush(stdout)==0;
}
static int restore(void){
 int result=mixer_error?-1:0;
 bt_close();
 bool same_jack=!jack_changed&&(!jack_kind||selected_jack()==jack_kind);
 if(mixer_snapshot&&control("master volume",0,NULL,false)<0)result=-1;
 if(pcm){
  int dropped=snd_pcm_drop(pcm),closed=snd_pcm_close(pcm);pcm=NULL;
  if(dropped<0||closed<0)result=-1;
  if(dropped>=0&&closed>=0)puts("{\"pcm4Closed\":true}");
 }
 /* Acquisition can fail after changing power but before opening PCM. */
 if(lp_mode.active&&!pcm4_mode_release(&lp_mode,player_mode_released)){
  fprintf(stderr,"player_failure=pcm4_mode_restore\n");result=-1;
 }
 jack_due=0;
 wired_release();
 if(ctl){
  unsigned count=sizeof(saved)/sizeof(saved[0]);
  if(mixer_snapshot&&same_jack&&selected_jack()==jack_kind&&lp_idle_all_closed()&&
     output_restore(count,control,restore_control)<0){
   fprintf(stderr,"player_failure=mixer_restore\n");result=-1;
  }
  mixer_snapshot=false;
  for(unsigned i=0;i<count;i++)if(saved[i].value){snd_ctl_elem_value_free(saved[i].value);saved[i].value=NULL;}
  snd_ctl_close(ctl);ctl=NULL;
 }
 jack_kind=0;
 ca_close();
 /* Do not leave the cloud DMP bypass active while paused, stopped, or
  * switching back to the native Walkman player. */
 ca_restore_dmp();
 return result;
}
static bool player_pause_confirm(const char *command,bool paused){
 unsigned generation;char extra;
 if(sscanf(command,"pause-confirm %u%c",&generation,&extra)!=1||!generation)return false;
 printf("{\"pauseAck\":%u,\"pauseReady\":%s}\n",generation,
        paused&&!pcm&&!ctl&&!lp_mode.active&&!mixer_error?"true":"false");
 return true;
}
/* PCM0 and PCM4 share I2S1. Never reprogram the mixer under a Sony,
 * USB DAC or DSD session, or fall back to PCM0 on a busy device. */
static int open_pcm_format_native(int rate,snd_pcm_format_t format){
 if(!lp_device_matches()||!lp_idle_all_closed())return -1;
 if(lp_generation>=2147483647u||stopping||
    !pcm4_mode_acquire(&lp_mode,++lp_generation,player_mode_announce))return -1;
 if(stopping||!lp_idle_all_closed())return -1;
 if(snd_pcm_open(&pcm,"hw:0,4",SND_PCM_STREAM_PLAYBACK,SND_PCM_NONBLOCK)<0)return -1;
 if(!other_ports_free()||route()<0)return -1;
 int r=lp_configure(pcm,(unsigned)rate,format);
 if(r<0){fprintf(stderr,"PCM4 params: %s (%d Hz)\n",snd_strerror(r),rate);return -1;}
 snd_pcm_uframes_t size=0,period=0;
 if(snd_pcm_get_params(pcm,&size,&period)<0)return -1;
 wired.rate=rate;wired.channels=2;wired.bytes=format==SND_PCM_FORMAT_S16_LE?2:4;
 wired.fade=(unsigned)rate*6/1000;wired.progress=0;
 wired.buffer_ms=(uint64_t)size*1000/rate;
 /* The original jack must still be present after configuring the codec. */
 if(!jack_current())return jack_lost();
 if(!jack_wait(20)||!other_ports_free())return -1;
 if(!jack_current())return jack_lost();
 puts("{\"pcm4Open\":true,\"idleBefore\":1}");
 if(control("master volume",volume,NULL,false)<0)return -1;
 errno=0;int priority=getpriority(PRIO_PROCESS,0);
 if(!errno&&priority>-8)(void)setpriority(PRIO_PROCESS,0,-8);
 return 0;
}
static int open_pcm_format(int rate,snd_pcm_format_t format){
 unsigned bytes=format==SND_PCM_FORMAT_S16_LE?2:format==SND_PCM_FORMAT_S32_LE?4:0;
 ca_begin((unsigned)rate,bytes);
 if(ca.started&&ca.live&&!ca_abandoned){
  if(open_pcm_format_native(rate*4,SND_PCM_FORMAT_S32_LE)==0){ca_log("R257_PCM4X_OPEN",rate*4,32);ca_opened(rate,bytes*8,rate*4,32);return 0;}
  ca_fail();
  if(restore()<0||stopping||mixer_error)return -1;
 }
 int rc=open_pcm_format_native(rate,format);if(!rc)ca_opened(rate,bytes*8,rate,bytes*8);return rc;
}
static int wired_submit(void *data,unsigned frames){
 uint64_t t=clock_ms();
 if(t>=jack_due){
  if(!jack_current()||!other_ports_free())return jack_lost();
  jack_due=t+100;
 }
 wired_acquire();
 int rc=ca_submit(data,frames);
 if(rc<0&&!stopping&&ca.started&&ca.live)ca_fail();
 if(rc==-ETIMEDOUT)puts("{\"pcm4Stalled\":true}");
 return rc;
}
static int available(const char *path,unsigned long *bytes,unsigned long *total){
 if(library_local_path_valid(path)){struct stat st;if(lstat(path,&st))return -1;*bytes=*total=(unsigned long)st.st_size;return 1;}
 char p[512];snprintf(p,sizeof(p),"%s.state",path);FILE *f=fopen(p,"r");int status=-1;
 if(!f)return -1;int n=fscanf(f,"%lu %lu %d",bytes,total,&status);fclose(f);
 if(n!=3||*bytes>*total||*total>CLOUD_AUDIO_MAX)return -1;return status;
}
#include "flac_player.h"
/* Keep the 64 KiB MP3 input, index probe and decoder off the FLAC stack. */
static int play_mp3(int fd,const char *path) __attribute__((noinline));
int main(int argc,char **argv){
 atexit(ca_restore_dmp);
 if(argc!=3&&argc!=4)return 2;
 if(argc==4){balanced=!strcmp(argv[3],"balanced");pan_bluetooth=!strcmp(argv[3],"pan-bluetooth");bluetooth=pan_bluetooth||!strcmp(argv[3],"sony-bluetooth");if(!balanced&&!bluetooth)return 2;}
 char *end;long v=strtol(argv[2],&end,10);if(*end||v<0||v>120)return 2;volume=v;
 const char *path=argv[1];const char *prefix="/contents/.astrapod-zx300/cloud/stream-";
 const char *offline=OFFLINE "/";
 bool local=false;if(!strncmp(path,offline,strlen(offline))){const char*id=path+strlen(offline);size_t n=strspn(id,"0123456789");local=n>0&&n<=18&&!strcmp(id+n,".mp3");}
 bool direct=library_local_path_valid(path);
 if((!local&&!direct&&strncmp(path,prefix,strlen(prefix)))||strstr(path,"..")||strlen(path)>450)return 2;
 pid_t parent=getppid();if(parent==1||prctl(PR_SET_PDEATHSIG,SIGTERM)||getppid()!=parent)return 2;
 az_connect();
 signal(SIGTERM,stop);signal(SIGINT,stop);signal(SIGPIPE,stop);setvbuf(stdout,NULL,_IOLBF,0);
 int fd=local?library_open(path):open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 2;
 fcntl(0,F_SETFL,fcntl(0,F_GETFL)|O_NONBLOCK);
 unsigned char magic[4];if(pread(fd,magic,4,0)==4&&!memcmp(magic,"fLaC",4)){
  int error=play_flac(fd,path);close(fd);if(restore()<0)error=1;printf("{\"ended\":true,\"error\":%s}\n",error?"true":"false");return error;
 }
 return play_mp3(fd,path);
}
static int play_mp3(int fd,const char *path){
 bool paused=false,seek_pending=false,fast_seek=false,buffering=false;unsigned long received=0,total=0;uint64_t offset=0,samples=0,last=0,seek_ms=0;
 struct mp3_seek_index seek_index={0};bool index_checked=false,index_valid=false;
 unsigned kbps=0;bool refill=false;
 struct stream_ranges map;int status=0,mapped=0;uint64_t checked=0;
 int rate=0,channels=0,failed=0;char command[256];size_t commands=0,buffered=0;
 unsigned char buffer[65536];mp3dec_t decoder;mp3dec_init(&decoder);mp3d_sample_t output[MINIMP3_MAX_SAMPLES_PER_FRAME];
 /* Skip validated ID3 metadata; never decode unreceived sparse bytes. */
 unsigned char header[10];if(pread(fd,header,10,0)==10&&!memcmp(header,"ID3",3)){
  if((header[6]|header[7]|header[8]|header[9])&128){close(fd);return 2;}
  offset=10+((uint64_t)header[6]<<21)+((uint64_t)header[7]<<14)+((uint64_t)header[8]<<7)+header[9];
 }
 uint64_t audio_start=offset;
 while(!stopping){
  char c;while(read(0,&c,1)==1){
   if(c=='\n'){
    command[commands]=0;commands=0;long n;
    if(!strcmp(command,"stop")){stopping=1;break;}
    if(sscanf(command,"pause %ld",&n)==1){
     if(n&&!paused&&pcm&&rate>0&&!seek_pending){
      uint64_t played=wired_played(samples);
      if(played<samples){
       seek_ms=played*1000/rate;seek_pending=true;buffered=0;kbps=0;refill=false;
       mp3dec_init(&decoder);az_epoch++;
      }
     }
     paused=n!=0;if(paused){wired_drop();if(bluetooth)bt_close();}
    }
    else if(player_pause_confirm(command,paused)){}
    else if(sscanf(command,"volume %ld",&n)==1 && n>=0&&n<=120)player_volume((int)n);
    else if(sscanf(command,"seek %ld",&n)==1&&n>=0&&n<=86400000){
     az_epoch++;
     seek_ms=n;seek_pending=true;buffered=0;kbps=0;refill=false;mp3dec_init(&decoder);wired_drop();if(bluetooth)bt_close();
    }
   }else if(commands<sizeof(command)-1)command[commands++]=c;else{stopping=1;break;}
  }
  uint64_t t=clock_ms();
  if(mp3_need_refresh(t,checked,buffered,seek_pending,buffering)){
   status=available(path,&received,&total);checked=t;
   if(status<0){fprintf(stderr,"player_failure=cache_state status=%d offset=%llu received=%lu total=%lu\n",status,(unsigned long long)offset,received,total);puts("{\"cacheError\":true}");failed=1;break;}
   mapped=ranges_load(path,total,&map);if(mapped<0){failed=1;puts("{\"cacheError\":true}");break;}
  }
  if(!index_checked&&received>audio_start+16384){
   unsigned char head[16384];ssize_t got=pread(fd,head,sizeof(head),(off_t)audio_start);
   if(got>0)index_valid=mp3_seek_index(&seek_index,head,(size_t)got,audio_start,total);index_checked=true;
  }
  if(seek_pending){
   offset=audio_start;samples=0;fast_seek=false;
   if(seek_ms&&index_valid)fast_seek=mp3_seek_plan(&seek_index,seek_ms,&offset,&samples)!=0;
   if(!rate&&fast_seek)rate=seek_index.rate;
   seek_pending=false;
  }
  uint64_t readable=mapped?ranges_end(&map,offset+buffered):received;
  if(status==0&&kbps&&!mp3_lead_ready(offset,readable,total,0,kbps))refill=true;
  bool lead_ready=mp3_lead_ready(offset,readable,total,refill,kbps);
  if(mapped&&offset+buffered<total&&(!lead_ready||readable<offset+buffered+16384)&&readable<total){
   if(!ranges_request(path,total,readable)){failed=1;break;}
  }
  if(t-last>=250){uint64_t played_ms=rate?wired_played(samples)*1000/rate:0;
   printf("{\"elapsed\":%llu,\"paused\":%s,\"volume\":%d,\"received\":%lu,\"total\":%lu,\"rate\":%d,\"tailReady\":%s}\n",(unsigned long long)(played_ms<seek_ms?seek_ms:played_ms),paused?"true":"false",volume,received,total,rate,readable==total?"true":"false");last=t;}
  if(paused){usleep(10000);continue;}
  if(offset+buffered<readable && buffered<16384){
   size_t want=(size_t)(readable-offset-buffered);if(want>sizeof(buffer)-buffered)want=sizeof(buffer)-buffered;
   ssize_t n=pread(fd,buffer+buffered,want,offset+buffered);if(n>0)buffered+=n;else if(n<0&&errno!=EINTR){failed=1;break;}
  }
  bool end_available=offset+buffered>=total;
  if(status==0&&(!lead_ready||(buffered<8192&&!end_available)||(!buffered&&!fast_seek))){if(!buffering){if(wired_refill()<0){failed=1;break;}puts("{\"buffering\":true}");buffering=true;}usleep(20000);continue;}
  refill=false;
  if(!buffered&&(status==1||(fast_seek&&end_available)))break;
  if(buffering){puts("{\"buffering\":false}");buffering=false;}
  mp3dec_frame_info_t info;int frames=mp3dec_decode_frame(&decoder,buffer,(int)buffered,output,&info);
  if(info.frame_bytes<=0){if(status==1||(fast_seek&&end_available))break;usleep(10000);continue;}
  if((size_t)info.frame_bytes>buffered){failed=1;break;}
  buffered-=info.frame_bytes;offset+=info.frame_bytes;memmove(buffer,buffer+info.frame_bytes,buffered);
  if(!frames)continue;
  if(info.channels<1||info.channels>2||info.hz<8000||info.hz>48000){failed=1;break;}
  if(!rate)rate=info.hz;if(!channels)channels=info.channels;
  if(info.bitrate_kbps>0)kbps=(unsigned)info.bitrate_kbps;
  if(index_valid&&!seek_index.toc_valid&&info.bitrate_kbps!=(int)seek_index.kbps)index_valid=false;
  if(rate!=info.hz||channels!=info.channels){fprintf(stderr,"player_failure=format_change offset=%llu rate=%d next_rate=%d channels=%d next_channels=%d\n",(unsigned long long)offset,rate,info.hz,channels,info.channels);failed=1;break;}
  if(samples*1000/rate<seek_ms){samples+=frames;continue;}
  az_submit(output,frames,rate,channels,16,0,kbps);
  ca_source_kbps=kbps;
  if(bluetooth){
   if(bt_fd<0&&(pan_bluetooth?pan_bt_open():bt_open(rate))<0){fprintf(stderr,"Bluetooth PCM unavailable (rate=%d)\n",rate);if(!stopping&&(pan_bluetooth||rate==44100||rate==48000))puts("{\"transportError\":true}");failed=1;break;}
   int n=pan_bluetooth?pan_bt_write(output,frames,channels,rate,volume):bt_write(output,frames,channels,rate,volume);if(n<0){if(!stopping)puts("{\"transportError\":true}");failed=!stopping;break;}samples+=n;continue;
  }
  if(!pcm){if(open_pcm_format(rate,SND_PCM_FORMAT_S16_LE)<0){failed=1;break;}}
  if(channels==1)for(int i=frames-1;i>=0;i--)output[2*i+1]=output[2*i]=output[i];
  int written=wired_submit(output,(unsigned)frames);
  if(written<0){failed=1;break;}
  samples+=(unsigned)written;
 }
 if(!stopping&&!failed&&wired_finish()<0)failed=1;
 close(fd);if(restore()<0)failed=1;printf("{\"ended\":true,\"error\":%s}\n",failed?"true":"false");return failed?1:0;
}
