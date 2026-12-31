/* SPDX-License-Identifier: MIT */
#include <ui/GraphicBuffer.h>
#include <hardware/hardware.h>
#include <hardware/hwcomposer2.h>
#include <android/dlext.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstring>
#include <sys/utsname.h>
#include <fcntl.h>
#include <unistd.h>
#include <xf86drm.h>
#include "img_import.h"
#include "kms_display_select.h"
#include "abi160/handle_evidence.h"
extern "C" struct android_namespace_t *android_get_exported_namespace(const char *);
int main(int argc,char **argv) {
 // timeout uses SIGKILL: redirected stdout must survive a blocked allocator call.
 setvbuf(stdout,nullptr,_IONBF,0);
 setvbuf(stderr,nullptr,_IONBF,0);
 struct utsname u{};uname(&u);printf("KERNEL %s\n",u.release);
 // LOAD ONLY: no HAL open is called; HWC open would create DRM/master threads.
 if(argc==3 && (!strcmp(argv[1],"--load-only")||!strcmp(argv[1],"--load-default")||!strcmp(argv[1],"--open-7.3"))) {
  bool do_open=!strcmp(argv[1],"--open-7.3");
  if(do_open&&!kms_kernel_73(u.release)){puts("REFUSE HAL open outside 7.3");return 32;}
  bool def=do_open||!strcmp(argv[1],"--load-default");
  auto getns=(android_namespace_t*(*)(const char*))dlsym(RTLD_DEFAULT,"android_get_exported_namespace");
  auto ns=getns?getns("sphal"):nullptr;printf("SPHAL_NAMESPACE %s\n",ns?"present":"absent");
  android_dlextinfo ext{};ext.flags=ANDROID_DLEXT_USE_NAMESPACE;ext.library_namespace=ns;
  void *p=def?dlopen(argv[2],RTLD_NOW|RTLD_LOCAL):(ns?android_dlopen_ext(argv[2],RTLD_NOW|RTLD_LOCAL,&ext):nullptr);
  if(!p){printf("SPHAL_LOAD_ERROR %s\n",dlerror());return 21;}
  auto m=(hw_module_t*)dlsym(p,"HMI");
  printf("HMI %s tag=%08x api=%04x id=%s open=%s\n",m?"present":"absent",m?m->tag:0,m?m->module_api_version:0,m?m->id:"",m&&m->methods&&m->methods->open?"present":"absent");
  int r=(!m||strcmp(m->id,HWC_HARDWARE_MODULE_ID)||!m->methods||!m->methods->open)?22:0;
  if(do_open&&!r){hw_device_t *dev=nullptr;r=m->methods->open(m,HWC_HARDWARE_COMPOSER,&dev);printf("HAL_OPEN rc=%d device=%s\n",r,dev?"present":"absent");if(!r&&dev){printf("HAL_DEVICE version=%08x\n",dev->version);if(dev->close){int c=dev->close(dev);printf("HAL_CLOSE rc=%d\n",c);if(c)r=c;}}}
  dlclose(p);return r;
 }
 bool prime=argc==2&&!strcmp(argv[1],"--prime-7.3");
 if(prime&&!kms_kernel_73(u.release)){puts("REFUSE PRIME on non-7.3 kernel");return 30;}
 if(!kms_kernel_73(u.release)){puts("REFUSE allocator on non-7.3 kernel");return 30;}
 if(argc!=1&&!prime){puts("USAGE: allocator_probe [--prime-7.3]");return 2;}
 int drm=-1;
 if(prime){drm=kms_display_select(nullptr);if(drm<0){perror("display DRM selection");return 31;}puts("PRIME only; never requests DRM master or performs modeset");}
 int fail=0;
 const int widths[]={720,713,127};const int heights[]={1600,319,61};const int formats[]={1,2,5,4};
 for(int i=0;i<3;i++)for(int f:formats) {
  printf("ALLOC_BEGIN w=%d h=%d format=%d\n",widths[i],heights[i],f);
  android::sp<android::GraphicBuffer> b=new android::GraphicBuffer(widths[i],heights[i],f,1,
    (uint64_t)(GRALLOC_USAGE_HW_RENDER|GRALLOC_USAGE_HW_COMPOSER|GRALLOC_USAGE_HW_FB),"drm-img-abi-probe");
  int r=b->initCheck();printf("ALLOC w=%d h=%d format=%d status=%d stride=%u\n",widths[i],heights[i],f,r,b->getStride());
  if(r){fail++;continue;}
  auto h=b->handle;img_drm_layout v{};
  size_t bytes=h?(sizeof(native_handle_t)+4*(h->numFds+h->numInts)):0;
  // Select only by the complete transported header; never reinterpret 160 as 148.
  int mode=0;const char *abi="unsupported";
  if(h&&h->version==12){
   if(bytes==160&&h->numFds==2&&h->numInts==35){mode=3;abi="ums312-113-160-static";}
   else if(bytes==148&&h->numFds==1&&h->numInts==33){mode=2;abi="ums312-148";}
   else if(bytes==184&&h->numFds==3&&h->numInts==40){mode=1;abi="hidl-184";}
  }
  printf("ABI_SELECT mode=%d name=%s\n",mode,abi);
  r=img_drm_decode(h,bytes,mode,&v);
  printf("HANDLE version=%d fds=%d ints=%d bytes=%zu decode=%d\n",h?h->version:0,h?h->numFds:0,h?h->numInts:0,bytes,r);
  if(!r) {
   printf("LAYOUT w=%u h=%u fmt=%u fourcc=%08x pitch=%u pixel_stride=%u offset=%u usage=%llx fd=%d\n",v.width,v.height,v.hal_format,v.format,v.pitch,v.pixel_stride,v.offset,(unsigned long long)v.usage,v.dma_buf_fd);
   bool ok=v.width==(unsigned)widths[i]&&v.height==(unsigned)heights[i]&&v.hal_format==(unsigned)f&&v.pixel_stride==b->getStride();
   printf("ABI_COMPARE %s\n",ok?"PASS":"FAIL");if(!ok)fail++;
   if(prime&&ok){img_drm_buffer bo{};int imp=img_drm_import(drm,&v,&bo);printf("PRIME_ADDFB rc=%d fb=%u gem=%u\n",imp,bo.fb_id,bo.gem_handle);if(imp)fail++;int rel=img_drm_release(drm,&bo);printf("PRIME_RELEASE rc=%d\n",rel);if(rel)fail++;}
  } else {
   img_handle_evidence(h,bytes);
   fail++;
  }
 }
 if(drm>=0)close(drm);
 printf("RESULT failures=%d\n",fail);return fail?1:0;
}
