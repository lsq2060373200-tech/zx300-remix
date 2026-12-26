/* SPDX-License-Identifier: MIT
 * Local volume-key launcher. Loopback-only, per-boot capability for a fixed Sony desktop action. Own icx_key only while the cloud UI is active.
 */
#define _GNU_SOURCE
/* SD/exFAT inode and size fields can exceed 32 bits. Without large-file
 * offsets, lstat() returns EOVERFLOW for some directories and the folder
 * picker silently drops their whole subtree. */
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <net/if.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "zx300_launcher_keys.h"
#include "zx300_model.h"
#define BASE "/system/vendor/rockbox-zx300"
static volatile sig_atomic_t stopping, stop_sender;
static void stop(int sig,siginfo_t *info,void *context) { (void)context;stop_sender=info?info->si_pid:0;stopping=sig; }
static uint64_t now(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static bool model_ok(void)
{
    return zx300_device_model() != 0;
}
static int keyboard(void)
{
    for (int i = 0; i < 32; i++) {
        char path[64], name[128] = {0};
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) >= 0 && !strcmp(name, "icx_key")) return fd;
        close(fd);
    }
    return -1;
}
static bool return_to_sony(void)
{
    /* The supervisor validates this launch's PIDs before resuming Sony. */
    FILE *f = fopen("/tmp/zx300-launch-supervisor.pid", "r");
    long pid = 0;
    if (f) { if (fscanf(f, "%ld", &pid) != 1) pid = 0; fclose(f); }
    if (pid > 1) {
        char path[64], cmd[256] = {0};
        snprintf(path, sizeof(path), "/proc/%ld/cmdline", pid);
        int fd = open(path, O_RDONLY);
        if (fd >= 0) { ssize_t n = read(fd, cmd, sizeof(cmd)-1); if (n < 0) cmd[0] = 0; close(fd); }
        if (!strcmp(cmd, BASE "/supervisor")) return kill((pid_t)pid, SIGTERM) == 0;
    }
    return false;
}

static char cloud_prefix[80];
static int cloud_listener(void)
{
    unsigned char random[32];char token[65];
    int rng=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
    if(rng<0)return -1;
    ssize_t n=read(rng,random,sizeof(random));close(rng);
    if(n!=sizeof(random))return -1;
    for(unsigned i=0;i<sizeof(random);i++)snprintf(token+2*i,3,"%02x",random[i]);
    int s=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
    struct sockaddr_in a={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    socklen_t len=sizeof(a);
    if(s<0)return -1;
    /* Accommodate Qt's parallel cover loads and a control/status request. */
    if(bind(s,(struct sockaddr*)&a,sizeof(a))||listen(s,8)||getsockname(s,(struct sockaddr*)&a,&len)){close(s);return -1;}
    int f=open("/tmp/zx300-cloud-endpoint",O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
    if(f<0){close(s);return -1;}
    dprintf(f,"%u %s\n",ntohs(a.sin_port),token);close(f);
    snprintf(cloud_prefix,sizeof(cloud_prefix),"/%s/",token);
    return s;
}
static pid_t sony_pid(void)
{
    DIR *d=opendir("/proc");if(!d)return 0;
    struct dirent *e;pid_t result=0;
    while((e=readdir(d))) {
        char *end;long p=strtol(e->d_name,&end,10);if(*end||p<=1)continue;
        char path[64],comm[64]={0};snprintf(path,sizeof(path),"/proc/%ld/comm",p);
        FILE *f=fopen(path,"r");if(!f)continue;
        if(fgets(comm,sizeof(comm),f)&&!strcmp(comm,"HgrmMediaPlayer\n"))result=p;
        fclose(f);if(result)break;
    }
    closedir(d);return result;
}
static bool audio_idle(void)
{
    /* Native A2DP bypasses ALSA. A connected PCM socket means Sony is busy. */
    FILE *bt=fopen("/proc/net/unix","r");if(!bt)return false;
    char socket_line[512];bool bt_busy=false;
    while(fgets(socket_line,sizeof(socket_line),bt)){
        unsigned long ref,protocol,flags,type,state;char addr[40],inode[40],path[160];
        if(sscanf(socket_line,"%39s %lx %lx %lx %lx %lx %39s %159s",addr,&ref,&protocol,&flags,&type,&state,inode,path)==8 &&
           type==1&&state==3&&!strcmp(path,"@pst::services::bttransmitterservice"))bt_busy=true;
    }fclose(bt);if(bt_busy)return false;
    bool found=false;
    for(int i=0;i<8;i++) {
        char path[96],line[48];snprintf(path,sizeof(path),"/proc/asound/card0/pcm%dp/sub0/status",i);
        FILE *f=fopen(path,"r");if(!f)continue;
        found=true;bool closed=fgets(line,sizeof(line),f)&&!strcmp(line,"closed\n");fclose(f);
        if(!closed)return false;
    }
    return found;
}
#define ZX_ANALYZER
#ifdef ZX300_RUST_LITE
/* Reuse the existing UI identity check. Never enumerate /proc on an art request. */
static pid_t sony_ui_pid;
#define ZX_SONY_UI_PID sony_ui_pid
#endif
#include "native-cloud/analyzer_link.h"
#include "native-cloud/service.h"
#include "native-cloud/analyzer_service.h"
#define ZX_WAVE
#include "native-cloud/wave_stats.h"
#include "native-cloud/http.h"

/* WiFi follows the cloud session: entering (or waking the active UI after an
 * idle disconnect) restores the saved network, while exiting drops it. A dark
 * screen with no playback drops it after one minute. While that minute is
 * being counted (or the disconnect script is still running), keep the CPU
 * awake briefly so suspend cannot postpone the timer or the teardown. */
static bool net_was_active,net_exit_pending,net_idle_pending,net_idle_done;
static bool net_screen_dark,net_wake_held;
static bool net_bt_off_sent;
static bool net_auto_disconnect,net_connect_desire,net_connect_cancelled;
static int net_connect_attempts;
static uint64_t net_screen_next,net_idle_since,net_connect_retry_at;
static pid_t net_disconnect_pid,net_connect_pid;

static bool net_screen_is_off(void){
    FILE *fp=fopen("/sys/class/leds/lcd-backlight/brightness","r");
    if(!fp)return false;
    int level=-1;int n=fscanf(fp,"%d",&level);fclose(fp);
    return n==1&&level==0;
}
static bool net_wifi_status(const char *state){
    char line[64];native_line("/tmp/zx300-pan-r22/status",line,sizeof(line));
    return !strcmp(line,state);
}
static bool net_wifi_ipv4(void){
    int s=socket(AF_INET,SOCK_DGRAM,0);if(s<0)return false;
    struct ifreq ifr;memset(&ifr,0,sizeof ifr);strncpy(ifr.ifr_name,"wlan0",IFNAMSIZ-1);
    bool up=ioctl(s,SIOCGIFADDR,&ifr)==0;
    if(up){const struct sockaddr_in *a=(const struct sockaddr_in *)&ifr.ifr_addr;up=a->sin_addr.s_addr!=0;}
    close(s);return up;
}
static bool net_wifi_gateway(unsigned int *gw_out){
    FILE *f=fopen("/proc/net/route","r");if(!f)return false;
    char line[512],iface[IFNAMSIZ],dest[32],gwhex[32];bool found=false;
    if(fgets(line,sizeof line,f)){
        while(fgets(line,sizeof line,f)){
            if(sscanf(line,"%15s %31s %31s",iface,dest,gwhex)!=3)continue;
            if(strcmp(iface,"wlan0")||strcmp(dest,"00000000"))continue;
            unsigned int gw=(unsigned int)strtoul(gwhex,NULL,16);
            if(!gw)continue;
            *gw_out=gw;found=true;break;
        }
    }
    fclose(f);return found;
}
/* 1 reachable, 0 unreachable, -1 no wlan0 default route. A TCP SYN tests a
 * real round trip here: the RST from a closed gateway port still proves the
 * data path is alive, unlike a cached ARP entry or blocked ICMP echo. */
static int net_wifi_health(void){
    unsigned int gw=0;if(!net_wifi_gateway(&gw))return -1;
    struct sockaddr_in sa;memset(&sa,0,sizeof sa);sa.sin_family=AF_INET;sa.sin_addr.s_addr=gw;
    const int ports[]={53,80,443};
    for(size_t i=0;i<sizeof ports/sizeof ports[0];i++){
        int s=socket(AF_INET,SOCK_STREAM,0);if(s<0)continue;
        int flags=fcntl(s,F_GETFL,0);if(flags<0){close(s);continue;}
        fcntl(s,F_SETFL,flags|O_NONBLOCK);
        sa.sin_port=htons((unsigned short)ports[i]);
        int rc=connect(s,(struct sockaddr*)&sa,sizeof sa);bool ok=false;
        if(rc==0)ok=true;
        else if(errno==EINPROGRESS){
            struct pollfd p={s,POLLOUT,0};
            if(poll(&p,1,300)>0){
                int err=0;socklen_t len=sizeof err;
                if(getsockopt(s,SOL_SOCKET,SO_ERROR,&err,&len)==0&&(err==0||err==ECONNREFUSED))ok=true;
            }
        }else if(errno==ECONNREFUSED)ok=true;
        close(s);if(ok)return 1;
    }
    return 0;
}
static bool net_wifi_connected(void){return net_wifi_status("connected")&&net_wifi_ipv4();}
static bool net_wifi_saved(void){
    FILE *f=fopen(WIFI_CONF,"r");if(!f)return false;
    char line[256];bool found=false;
    while(fgets(line,sizeof(line),f))if(strstr(line,"network=")){found=true;break;}
    fclose(f);return found;
}
static void net_connect_cancel(void){
    net_connect_desire=false;net_auto_disconnect=false;net_connect_attempts=0;
    if(net_connect_pid&&!net_connect_cancelled){
        kill(net_connect_pid,SIGTERM);
        net_connect_cancelled=true;
        puts("wifi: auto connect cancelled");
    }
}
static void net_connect_reap(void){
    if(!net_connect_pid)return;
    int status;pid_t p=waitpid(net_connect_pid,&status,WNOHANG);
    if(p!=net_connect_pid)return;
    bool cancelled=net_connect_cancelled;
    net_connect_pid=0;net_connect_cancelled=false;
    if(!cancelled&&net_wifi_connected()){
        net_connect_desire=false;net_connect_attempts=0;net_auto_disconnect=false;
        puts("wifi: auto connect ready");
    }else if(!cancelled&&net_connect_desire){
        net_connect_attempts++;
        if(net_connect_attempts<3){
            net_connect_retry_at=now()+(uint64_t)net_connect_attempts*5000;
            printf("wifi: auto connect retry %d\n",net_connect_attempts);
        }else{
            net_connect_desire=false;
            puts("wifi: auto connect failed");
        }
    }
}
static void net_wake_set(bool hold){
    if(hold==net_wake_held)return;
    if(power_write(hold,"zx300_wifi_idle"))net_wake_held=hold;
}
static void net_wifi_policy_tick(void){
    uint64_t t=now();
    if(net_disconnect_pid&&native.jobs[0].pid!=net_disconnect_pid)net_disconnect_pid=0;
    net_connect_reap();
    bool bluetooth=false; /* Bluetooth audio may coexist with WiFi. */
    if(!native.active){
        if(net_was_active){
            net_was_active=false;net_exit_pending=true;net_idle_pending=false;
            net_idle_since=0;net_idle_done=false;
            if(net_connect_desire||net_connect_pid)net_connect_cancel();
            net_auto_disconnect=false;
            puts("wifi: exit disconnect");
        }
    }else if(!net_was_active){
        net_was_active=true;net_exit_pending=false;net_idle_pending=false;
        net_idle_since=0;net_idle_done=false;net_screen_next=0;
        net_auto_disconnect=false;net_connect_retry_at=0;net_connect_attempts=0;
        if(bluetooth){
            net_connect_desire=false;
            if(net_connect_pid)net_connect_cancel();
            puts("wifi: Bluetooth radio, autoconnect suppressed");
        }else if(net_wifi_connected()){
            if(net_wifi_health()!=0){
                net_connect_desire=false;
            }else{
                net_connect_desire=true;net_connect_attempts=1;net_connect_retry_at=0;
                puts("wifi: entry repair");
            }
        }else{
            net_connect_desire=true;net_connect_attempts=0;net_connect_retry_at=0;
            puts("wifi: entry connect");
        }
    }
    if(bluetooth){
        if(net_connect_desire||net_connect_pid)net_connect_cancel();
        net_auto_disconnect=false;
        /* Sony A2DP and Bluetooth PAN both own the shared radio.  The
         * audio-output/PAN paths also power WMT off; this covers boot or
         * legacy paths where the module was already loaded.  Send the off
         * request once, never in a retry loop. */
        if(!net_bt_off_sent&&!native.jobs[0].pid&&access("/sys/class/net/wlan0",F_OK)==0){
            if(native_job_start(0,"wifi-off","wifi-off","",true)){
                net_disconnect_pid=native.jobs[0].pid;
                net_bt_off_sent=true;
                puts("wifi: Bluetooth radio wifi-off");
            }
        }
    }else{
        net_bt_off_sent=false;
    }
    if((net_connect_desire||net_connect_pid||net_auto_disconnect)&&
       native.jobs[0].pid&&native.jobs[0].pid!=net_disconnect_pid&&
       !strncmp(native.jobs[0].kind,"wifi-",5))net_connect_cancel();
    bool playing=false;
    if(native.active){
        bool was_dark=net_screen_dark;
        if(t>=net_screen_next){net_screen_next=t+500;net_screen_dark=net_screen_is_off();}
        if(!bluetooth&&was_dark&&!net_screen_dark){
            if(net_auto_disconnect){
                net_auto_disconnect=false;net_connect_desire=true;net_connect_attempts=1;net_connect_retry_at=0;
                puts("wifi: wake reconnect");
            }else if(net_wifi_connected()&&net_wifi_health()==0){
                net_connect_desire=true;net_connect_attempts=1;net_connect_retry_at=0;
                puts("wifi: wake repair");
            }
        }
        playing=native_playback_pending()&&!native.paused;
        if(playing&&net_auto_disconnect){
            net_auto_disconnect=false;net_connect_desire=true;net_connect_attempts=0;net_connect_retry_at=0;
            puts("wifi: playback reconnect");
        }
        if(!net_screen_dark||playing){
            net_idle_since=0;net_idle_done=false;net_idle_pending=false;
        }else if(!net_idle_done){
            if(!net_idle_since)net_idle_since=t;
            if(t-net_idle_since>=60000){
                net_idle_done=true;
                if(net_wifi_status("connected")){
                    net_idle_pending=true;net_auto_disconnect=true;
                    puts("wifi: screen off idle disconnect");
                }
            }
        }
    }
    if(native.active&&!bluetooth&&net_connect_desire&&!net_connect_pid&&!net_connect_cancelled&&
       !native.jobs[0].pid&&t>=net_connect_retry_at){
        if(net_wifi_connected()){
            net_connect_desire=false;net_connect_attempts=0;
            puts("wifi: auto connect ready");
        }else if(!net_wifi_saved()){
            net_connect_desire=false;net_connect_attempts=0;
            puts("wifi: auto connect skipped (no saved network)");
        }else{
            const char *verb=net_connect_attempts?"wifi-connect":"wifi-resume";
            pid_t p=native_spawn(BASE "/network/wifictl.sh",verb,"",NROOT "/wifi-auto.out",NROOT "/wifi-auto.err");
            if(p>0){net_connect_pid=p;printf("wifi: auto connect started (%s)\n",verb);}
            else {net_connect_attempts++;net_connect_retry_at=t+3000;puts("wifi: auto connect spawn failed");}
        }
    }
    if((net_exit_pending||net_idle_pending)&&!net_disconnect_pid&&!net_connect_pid){
        if(native_job_start(0,"wifi-disconnect","wifi-disconnect","",true)){
            net_disconnect_pid=native.jobs[0].pid;
            net_exit_pending=false;net_idle_pending=false;
            puts("wifi: auto disconnect started");
        }
    }
    bool want_wake=net_exit_pending||net_idle_pending||net_disconnect_pid!=0||
        (native.active&&net_screen_dark&&!net_idle_done&&!playing);
    net_wake_set(want_wake);
}

static void keyboard_lost(int *fd,struct launcher_keys *keys)
{
    /* The grab belongs to the open file description, never the fd number.
     * Give up playback before accepting another input source or session. */
    if(native.active||native.player)native_close();
    launcher_keys_reset(keys,*fd);
    if(*fd>=0)close(*fd);
    *fd=-1;
}

int main(void)
{
    if (geteuid() != 0 || !model_ok()) return 2;
    int lock = open("/tmp/zx300-launcher.lock", O_CREAT | O_RDWR, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) return 0;
    /* Retain the lock in the daemon, not in shell children. */
    fcntl(lock, F_SETFD, FD_CLOEXEC);
    signal(SIGHUP,SIG_IGN); /* Survive the ADB/boot parent closing during daemon startup. */
    if (daemon(0, 0)) return 2;
    FILE *pidfile = fopen("/tmp/zx300-launcher.pid", "w");
    if (!pidfile) return 2;
    fprintf(pidfile, "%d\n", getpid()); fclose(pidfile);
    int log = open("/data/rockbox-zx300/launcher.log", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (log >= 0) { dup2(log, 1); dup2(log, 2); if (log > 2) close(log); }
    setvbuf(stdout, NULL, _IOLBF, 0);
    struct sigaction sa={0};sa.sa_sigaction=stop;sa.sa_flags=SA_SIGINFO;sigemptyset(&sa.sa_mask);sigaction(SIGTERM,&sa,NULL);sigaction(SIGINT,&sa,NULL);
    signal(SIGPIPE, SIG_IGN); umask(077);
    mkdir(NROOT,0700); chmod(NROOT,0700);
    native_load_volume();
    int listener=cloud_listener();
    pid_t injected=0,inject_child=0,inject_target=0;uint64_t inject_after=now();
    int fd = -1; struct launcher_keys keys={0}; pid_t child = 0;
    puts("ZX300 launcher ready: tap volume + - + - within 4 seconds; repeat to return");
    while (!stopping) {
        if(inject_child) {
            int status;pid_t p=waitpid(inject_child,&status,WNOHANG);
            if(p==inject_child){if(WIFEXITED(status)&&!WEXITSTATUS(status))injected=inject_target;inject_child=0;}
        }
        if(listener>=0 && !child && !inject_child && !native.active && !native.player && now()>=inject_after && access("/tmp/zx300-launch-session",F_OK)!=0) {
            pid_t sony=sony_pid();inject_after=now()+10000;
#ifdef ZX300_RUST_LITE
            sony_ui_pid=sony;
#endif
            if(sony && sony!=injected) {
                inject_target=sony;inject_child=fork();
                if(!inject_child){execl("/system/xbin/busybox","busybox","sh",BASE "/sony-cloud-entry.sh",NULL);_exit(127);}
                if(inject_child<0)inject_child=0;
            }
        }
        native_db_scan_reap();
        native_prefetch_tick();native_tick();
        net_wifi_policy_tick();
        az_drain();wave_tick();
        /* Do not allow /open to race an existing UI reload. */
        if(listener>=0)cloud_accept(listener,child||inject_child||fd<0);
        if(!native.active)keys.passing_power=false;
        if(fd>=0 && keys.grabbed!=(native.active&&!keys.passing_power)) {
            if(!launcher_keys_grab(&keys,fd,native.active,&native.hold,native.key_down)){
                keyboard_lost(&fd,&keys);
                continue;
            }
            /* Close the gap between /open's first idle check and the grab.
             * An already playing decoder may own PCM during power handoff. */
            if(native.active&&!native.player&&!audio_idle()){native_close();continue;}
        }
        if (child) {
            int status;
            if (waitpid(child, &status, WNOHANG) == child) {
                printf("session exited: %d\n", status); child = 0;
            }
        }
        if (fd < 0) {
            fd = keyboard();
            if (fd < 0) { sleep(1); continue; }
            if(!launcher_keys_sync(&keys,fd,&native.hold,native.key_down)){
                keyboard_lost(&fd,&keys);
                continue;
            }
        }
        /* Local cover requests arrive in bursts. Wake on the next pending
         * request instead of charging 50 ms per image. Still accept only one
         * per pass, so playback, input and the analyzer keep their turn. */
        struct pollfd wake[2]={{fd,POLLIN,0},{listener,POLLIN,0}};
        if (poll(wake, (native.active || az_until>now())?2:1, 50) < 0 && errno != EINTR) {perror("keyboard poll");break;}
        struct pollfd p=wake[0];
        if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) {keyboard_lost(&fd,&keys);continue;}
        struct input_event e;
        int rc;
        while ((rc=launcher_key_read(fd,&e))>0) {
            enum launcher_key_action action=launcher_key_route(&keys,native.active,&e);
            if(action==ZX_KEY_RESYNC){
                if(!launcher_keys_sync(&keys,fd,&native.hold,native.key_down))rc=-1;
                break;
            }
            if(action==ZX_KEY_HANDOFF){
                /* ZX300 uses a separate Sony power device. Preserve the
                 * older shared-key handoff, with no duplicate media keys. */
                if(ioctl(fd,EVIOCGRAB,0)<0){rc=-1;break;}
                keys.grabbed=false;keys.passing_power=true;
                int output=-1;
                char link[64],path[128];snprintf(link,sizeof(link),"/proc/self/fd/%d",fd);
                ssize_t length=readlink(link,path,sizeof(path)-1);
                if(length>0){path[length]=0;output=open(path,O_WRONLY|O_CLOEXEC);
                    if(output>=0){struct input_event ev[2];memset(ev,0,sizeof(ev));ev[0]=e;ev[1].type=EV_SYN;ssize_t sent=write(output,ev,sizeof(ev));(void)sent;close(output);}}
                continue;
            }
            if(action==ZX_KEY_CLOUD)native_key(e.code,e.value);
            if(action==ZX_KEY_SHORTCUT)hotkey_event(&keys.shortcut,e.code,e.value,now());
        }
        if(rc<0){keyboard_lost(&fd,&keys);continue;}
        if (!native.active&&!keys.dropped&&hotkey_tick(&keys.shortcut, now())) {
            if (return_to_sony()) puts("return requested by keys");
            else if (child) puts("launch is still preparing");
            else if (access("/contents/ROCKBOX_DISABLE", F_OK) == 0)
                puts("launch disabled by /contents/ROCKBOX_DISABLE");
            else {
                puts("launch requested by keys");
                child = fork();
                if (!child) {
                    close(fd);
                    execl("/system/xbin/busybox", "busybox", "sh", BASE "/run.sh", NULL);
                    _exit(127);
                }
                if (child < 0) { perror("fork"); child = 0; }
            }
        }
    }
    printf("launcher exit signal=%d sender=%d\n",(int)stopping,(int)stop_sender);
    native_close();for(int i=0;i<2;i++)native_cancel(&cache_saves[i].pid); cJSON_Delete(native.queue);
    net_wake_set(false);
    if (child) return_to_sony();
    launcher_keys_reset(&keys,fd);
    if (fd >= 0) close(fd);
    if(listener>=0)close(listener);
    unlink("/tmp/zx300-cloud-endpoint");
    unlink("/tmp/zx300-launcher.pid");
    return 0;
}
