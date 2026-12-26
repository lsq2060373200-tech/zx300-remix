/* SPDX-License-Identifier: MIT. Redirect Sony to an EGL pbuffer during takeover.
 * Its Qt event loop remains alive; only the active UI submits to the real fbdev surface. */
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <dlfcn.h>
#include <pthread.h>
#include "display-lease.h"
static pthread_once_t once=PTHREAD_ONCE_INIT;
static EGLBoolean (*next_swap)(EGLDisplay,EGLSurface);
static EGLBoolean (*next_current)(EGLDisplay,EGLSurface,EGLSurface,EGLContext);
static EGLBoolean (*query_surface)(EGLDisplay,EGLSurface,EGLint,EGLint*);
static EGLBoolean (*choose_config)(EGLDisplay,const EGLint*,EGLConfig*,EGLint,EGLint*);
static EGLSurface (*create_pbuffer)(EGLDisplay,EGLConfig,const EGLint*);
static EGLBoolean (*destroy_surface)(EGLDisplay,EGLSurface);
static EGLBoolean (*destroy_context)(EGLDisplay,EGLContext);
static EGLBoolean (*terminate_display)(EGLDisplay);
static unsigned display_epoch;
static __thread unsigned buffer_epoch;
static __thread EGLSurface buffer_window;
static __thread EGLContext buffer_context;
static EGLContext (*get_context)(void);
static EGLSurface (*get_surface)(EGLint);
static struct zx_display_lease *lease;
static __thread EGLSurface buffer;
static __thread EGLDisplay buffer_display;
static void resolve(void){
 destroy_surface=dlsym(RTLD_NEXT,"eglDestroySurface");destroy_context=dlsym(RTLD_NEXT,"eglDestroyContext");terminate_display=dlsym(RTLD_NEXT,"eglTerminate");
 next_swap=dlsym(RTLD_NEXT,"eglSwapBuffers");next_current=dlsym(RTLD_NEXT,"eglMakeCurrent");
 query_surface=dlsym(RTLD_NEXT,"eglQuerySurface");choose_config=dlsym(RTLD_NEXT,"eglChooseConfig");
 create_pbuffer=dlsym(RTLD_NEXT,"eglCreatePbufferSurface");get_context=dlsym(RTLD_NEXT,"eglGetCurrentContext");get_surface=dlsym(RTLD_NEXT,"eglGetCurrentSurface");
}
/* Qt may tear down its EGL display/surface on screen-off. Never retain a
 * pbuffer handle across that lifetime, even if the display pointer is reused. */
static void forget_buffer(void){if(lease)lease->acknowledged=0;buffer=EGL_NO_SURFACE;buffer_display=EGL_NO_DISPLAY;buffer_window=EGL_NO_SURFACE;buffer_context=EGL_NO_CONTEXT;}
static void refresh_buffer(void){unsigned epoch=__sync_add_and_fetch(&display_epoch,0);if(buffer_epoch!=epoch){forget_buffer();buffer_epoch=epoch;}}
static void release_buffer(void){if(buffer&&destroy_surface)destroy_surface(buffer_display,buffer);forget_buffer();}
EGLBoolean eglDestroySurface(EGLDisplay d,EGLSurface surface){
 pthread_once(&once,resolve);refresh_buffer();if(!destroy_surface)return EGL_FALSE;
 if(d==buffer_display&&(surface==buffer_window||surface==buffer)){
  EGLSurface old=buffer;forget_buffer();if(old!=surface)destroy_surface(d,old);
 }
 return destroy_surface(d,surface);
}
EGLBoolean eglDestroyContext(EGLDisplay d,EGLContext context){
 pthread_once(&once,resolve);refresh_buffer();if(!destroy_context)return EGL_FALSE;
 EGLBoolean ok=destroy_context(d,context);if(ok&&d==buffer_display&&context==buffer_context)release_buffer();return ok;
}
EGLBoolean eglTerminate(EGLDisplay d){
 pthread_once(&once,resolve);if(!terminate_display)return EGL_FALSE;
 EGLBoolean ok=terminate_display(d);if(ok){__sync_add_and_fetch(&display_epoch,1);refresh_buffer();}return ok;
}
static bool active(void){
 static __thread uint64_t last_deadline;
 if(!lease)lease=zx_display_map(false);
 if(!lease||lease->magic!=ZX_DISPLAY_MAGIC){last_deadline=0;return false;}
 uint64_t end;if(zx_display_read(lease,&end))last_deadline=end;
 // An interrupted publication must not briefly give Sony the real screen.
 // Retain the last complete lease, but never beyond its monotonic expiry.
 uint64_t now=zx_display_ms();return last_deadline>now&&last_deadline-now<=4000;
}
static bool redirect(EGLDisplay d,EGLSurface surface,EGLContext context){
 if(!next_current||!query_surface||!choose_config||!create_pbuffer)return false;
 refresh_buffer();
 if(buffer&&(buffer_display!=d||buffer_window!=surface||buffer_context!=context))release_buffer();
 if(!buffer){EGLint id,w,h,count=0;EGLConfig config;
  if(!query_surface(d,surface,EGL_CONFIG_ID,&id)||!query_surface(d,surface,EGL_WIDTH,&w)||!query_surface(d,surface,EGL_HEIGHT,&h))return false;
  EGLint attrs[]={EGL_CONFIG_ID,id,EGL_NONE};if(!choose_config(d,attrs,&config,1,&count)||count!=1)return false;
  EGLint size[]={EGL_WIDTH,w,EGL_HEIGHT,h,EGL_NONE};buffer=create_pbuffer(d,config,size);if(!buffer)return false;buffer_display=d;buffer_window=surface;buffer_context=context;
 }
 if(buffer_display!=d||!next_current(d,buffer,buffer,context))return false;
 lease->acknowledged=lease->generation;return true;
}
EGLBoolean eglMakeCurrent(EGLDisplay d,EGLSurface draw,EGLSurface read,EGLContext context){
 pthread_once(&once,resolve);refresh_buffer();if(!next_current)return EGL_FALSE;
 if(context&&draw&&read&&active()){
  if(redirect(d,draw,context))return EGL_TRUE;
  lease->redirect_errors++;
 }
 return next_current(d,draw,read,context);
}
EGLBoolean eglSwapBuffers(EGLDisplay d,EGLSurface surface){
 pthread_once(&once,resolve);refresh_buffer();if(!next_swap)return EGL_FALSE;
 if(active()){
  EGLContext ctx=get_context?get_context():EGL_NO_CONTEXT;
  if(ctx&&redirect(d,surface,ctx)){lease->offscreen++;return next_swap(d,buffer);}
  lease->redirect_errors++;
  // The controller refuses to start the UI without a successful redirect.
 }else if(buffer&&get_surface&&get_surface(EGL_DRAW)==buffer&&get_context){
  if(!next_current(d,surface,surface,get_context()))return EGL_FALSE;
 }
 if(lease)lease->presented++;
 return next_swap(d,surface);
}
