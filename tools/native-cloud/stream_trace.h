/* Optional one-second samples survive a screen-off USB disconnect. The
 * launcher never creates the file. Only append to a private, bounded file
 * under its own runtime directory. Never include metadata or addresses. */
#ifndef STREAM_TRACE_FILE
#define STREAM_TRACE_FILE NROOT "/stream.trace"
#endif
static uint64_t native_trace_after;
static long long native_trace_number(const char *path){
 char line[40];native_line(path,line,sizeof(line));
 if(!*line||line[strspn(line,"0123456789")])return -1;
 return strtoll(line,NULL,10);
}
static void native_trace_tick(void){
 if(!native.active)return;
 uint64_t t=now();if(t<native_trace_after)return;
 native_trace_after=t+1000;
 int fd=open(STREAM_TRACE_FILE,O_WRONLY|O_APPEND|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
 if(fd<0)return;
 struct stat st;
 if(fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&st.st_nlink==1&&st.st_uid==geteuid()&&
    !(st.st_mode&0077)&&st.st_size<=65536-256){
  char line[256];
  bool pcm_live=native_pcm_live();
  int n=snprintf(line,sizeof(line),"%llu %s %u %u %d %d %d %d %lld %lld %lld %lld %lld %u %u %u %d %lld %lld\n",
   (unsigned long long)t,native_output(),native.elapsed,native.received,native.buffering,
   native.paused,native_stream_wake,native.download_recovering,
   native_trace_number("/sys/class/leds/lcd-backlight/brightness"),
   native_trace_number("/sys/devices/system/cpu/cpufreq/hotplug/cpu_num_base"),
   native_trace_number("/sys/devices/system/cpu/cpufreq/hotplug/cpu_num_limit"),
   native_trace_number("/sys/devices/system/cpu/cpu1/online"),
   native_trace_number("/sys/class/net/wlan0/statistics/rx_bytes"),
   native.pcm_buffer_ms,native.pcm_xruns,native.pcm_suspends,pcm_live&&native.pcm_latency,
   native_trace_number("/sys/class/power_supply/usb/online"),
   native_trace_number("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq"));
  if(n>0&&(size_t)n<sizeof(line))(void)write(fd,line,(size_t)n);
 }
 close(fd);
}
