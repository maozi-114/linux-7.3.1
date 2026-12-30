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
 struct utsname u;uname(&u);
 if(id && !strcmp(id,"hwcomposer") && !strncmp(u.release,"7.3",3) && getenv("DRM_HWC_TEST_PROCESS")){
  if(!candidate)candidate=dlopen("/vendor/lib64/hw/hwcomposer.drm_img.so",RTLD_NOW|RTLD_LOCAL);
  if(!candidate)return -ELIBACC;
  const hw_module_t *m=dlsym(candidate,"HMI");
  if(!m||strcmp(m->id,id)||!m->methods||!m->methods->open)return -EINVAL;
  *out=m;return 0;
 }
 get_t next=(get_t)dlsym(RTLD_NEXT,"hw_get_module");return next?next(id,out):-ELIBACC;
}
