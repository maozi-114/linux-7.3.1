#define _GNU_SOURCE
#include <hardware/hardware.h>
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/auxv.h>
#include <sys/utsname.h>
#include <stdlib.h>
int main(void){
 struct utsname u;uname(&u);Dl_info info={0};
 void *sym=dlsym(RTLD_DEFAULT,"hw_get_module");dladdr(sym,&info);
 printf("PRELOAD_CHECK kernel=%s uid=%d gid=%d AT_SECURE=%lu symbol=%s preload=%s ABI=%s\n",u.release,getuid(),getgid(),getauxval(AT_SECURE),info.dli_fname?info.dli_fname:"absent",getenv("LD_PRELOAD")?getenv("LD_PRELOAD"):"unset",getenv("IMG_DRM_ABI")?getenv("IMG_DRM_ABI"):"unset");
 const hw_module_t *m=NULL;int r=hw_get_module("hwcomposer",&m);
 printf("GET_MODULE rc=%d id=%s module=%s no_open=1\n",r,m?m->id:"absent",m?m->name:"absent");
 return r?1:0;
}
