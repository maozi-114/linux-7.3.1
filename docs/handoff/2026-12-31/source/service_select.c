/* SPDX-License-Identifier: MIT. Process-local selection, no global property. */
#include <hardware/hardware.h>
#include <dlfcn.h>
#include <string.h>
#include <errno.h>
#include <sys/utsname.h>
#include <stdlib.h>
int hw_get_module(const char *id,const struct hw_module_t **out){
 typedef int(*get_t)(const char*,const struct hw_module_t**);
 static void *candidate;
 struct utsname u;memset(&u,0,sizeof u);int ur=uname(&u);
 const char *enable=getenv("DRM_HWC_TEST_PROCESS");
 int kernel73=!ur&&!strncmp(u.release,"7.3",3)&&(!u.release[3]||u.release[3]=='.'||u.release[3]=='-'||u.release[3]=='+');
 if(id && !strcmp(id,"hwcomposer") && kernel73 && enable&&!strcmp(enable,"1")){
  if(!out)return -EINVAL;
  if(!candidate)candidate=dlopen("/vendor/lib64/hw/hwcomposer.drm_img.so",RTLD_NOW|RTLD_LOCAL);
  if(!candidate)return -ELIBACC;
  const hw_module_t *m=dlsym(candidate,"HMI");
  if(!m||strcmp(m->id,id)||!m->methods||!m->methods->open)return -EINVAL;
  *out=m;return 0;
 }
 /* RTLD_NEXT can miss libhardware when the HWC is RTLD_LOCAL. Resolve
  * from its real library handle, not the selector's global lookup scope. */
 static void *hardware;
 if(!hardware)hardware=dlopen("libhardware.so",RTLD_NOW|RTLD_LOCAL);
 get_t next=hardware?(get_t)dlsym(hardware,"hw_get_module"):NULL;
 if(!next || next==hw_get_module)return -ELIBACC;
 return next(id,out);
}
