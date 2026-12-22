/* SPDX-License-Identifier: MIT
 * Reversible Qt render-loop selector. The original Sony ELF is untouched. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifndef ZX300_DISPLAY_LIBRARY
#define ZX300_DISPLAY_LIBRARY "/system/vendor/sony/lib/libzx300_display_r5.so"
#endif
int main(int argc,char **argv) {
    const char *original="/system/vendor/sony/bin/HgrmMediaPlayerApp";
    if(argc==2&&!strcmp(argv[1],"--check"))return access(original,X_OK)?2:0;
    char mode[32]={0};
    FILE *f=fopen("/system/vendor/sony/bin/ZX300NativeUI.mode","r");
    if(f){if(!fgets(mode,sizeof(mode),f))mode[0]=0;fclose(f);}
    if(access("/contents/ZX300_REMIX_DISABLE",F_OK)==0)mode[0]=0;
    if(!strncmp(mode,"basic\n",6)||!strcmp(mode,"basic"))setenv("QSG_RENDER_LOOP","basic",1);
    if(!strncmp(mode,"basic-paced",11)){
        setenv("QSG_RENDER_LOOP","basic",1);
        const char *old=getenv("LD_PRELOAD");char preload[1024];
        const char *gate=access(ZX300_DISPLAY_LIBRARY,R_OK)?"":ZX300_DISPLAY_LIBRARY ":";
        int n=snprintf(preload,sizeof(preload),"%s/system/vendor/sony/lib/libzx300_pacing.so%s%s",gate,old&&*old?":":"",old?old:"");
        if(n>0&&(size_t)n<sizeof(preload))setenv("LD_PRELOAD",preload,1);
    }
    if(access("/system/vendor/rockbox-zx300/libremix_qml_probe.so",R_OK)==0) {
        const char *probe="/system/vendor/rockbox-zx300/libremix_qml_probe.so";
        const char *old=getenv("LD_PRELOAD");
        if(!old||!strstr(old,probe)) {
            char preload[2048];
            int n=snprintf(preload,sizeof(preload),"%s%s%s",old&&*old?old:"",old&&*old?":":"",probe);
            if(n>0&&(size_t)n<sizeof(preload))setenv("LD_PRELOAD",preload,1);
        }
    }
    argv[0]="HgrmMediaPlayerApp";
    execv(original,argv);
    perror("Sony UI exec");return 127;
}
