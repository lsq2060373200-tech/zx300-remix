/* SPDX-License-Identifier: MIT. Exact ZX300 family IDs from Rockbox nwz-db. */
#ifndef ZX300_REMIX_MODEL_H
#define ZX300_REMIX_MODEL_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
static unsigned zx300_model_from_cmdline(const char *line) {
 const char *key="icx_pm_helper.icx_modelid=";
 const char *p=strstr(line,key);
 if(!p||(p!=line&&!isspace((unsigned char)p[-1])))return 0;
 p+=strlen(key);char *end;unsigned long id=strtoul(p,&end,0);
 if(end==p||(*end&&!isspace((unsigned char)*end)))return 0;
 /* 0x21000008 is the WM1Z id reported by Walkman One on ZX300 hardware. */
 return id==0x23000004||id==0x23000006||id==0x23000007||id==0x21000008?(unsigned)id:0;
}
static unsigned zx300_device_model(void) {
 char line[2048]={0};FILE *f=fopen("/proc/cmdline","r");if(!f)return 0;
 char *ok=fgets(line,sizeof(line),f);fclose(f);if(!ok)return 0;
 return zx300_model_from_cmdline(line);
}
#endif
