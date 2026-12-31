#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <hardware/hardware.h>
int main(void) {
 void *h=dlopen("/vendor/lib64/hw/hwcomposer.drm_img.so",RTLD_NOW|RTLD_LOCAL);
 if(!h){printf("HWC_DLOPEN_FAIL %s\n",dlerror());return 2;}
 typedef int (*get_t)(const char*,const hw_module_t**);
 get_t selector=(get_t)dlsym(RTLD_DEFAULT,"hw_get_module");
 void *lib=dlopen("libhardware.so",RTLD_NOW|RTLD_LOCAL);
 get_t real=lib?(get_t)dlsym(lib,"hw_get_module"):0;
 const hw_module_t *m=0;
 int r=selector?selector("gralloc",&m):-999;
 printf("LOCAL_HWC_SELECTOR_GRALLOC rc=%d id=%s\n",r,m?m->id:"null");
 m=0;r=real?real("gralloc",&m):-999;
 printf("LOCAL_HWC_DIRECT_GRALLOC rc=%d id=%s\n",r,m?m->id:"null");
 return 0;
}
