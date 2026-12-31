/* SPDX-License-Identifier: MIT
 * Layout audited against IMG_native_handle_t, HIDL variant (3 fds/40 ints).
 * No physical addresses, guessed compression modifiers or CPU mappings.
 */
#include "img_import.h"
#include <errno.h>
#include <string.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
static int word(const unsigned char *p, size_t off) {
 int v; memcpy(&v,p+off,4); return v;
}
static uint64_t quad(const unsigned char *p, size_t off) {
 uint64_t v; memcpy(&v,p+off,8); return v;
}
#include "img_import160.h"
int img_drm_decode(const void *handle, size_t bytes, int allow_hidl,
                   struct img_drm_layout *out) {
 const unsigned char *p=handle;
 struct img_drm_layout v={0};
 uint32_t bpp;
 if (!p || !out || bytes<12) return -EINVAL;
 /* Both legacy and HIDL have 40 ints: count alone cannot select ABI. */
 if (!allow_hidl) return -ENOTSUP;
 if (allow_hidl==3) return img160_decode(p,bytes,out);
 if (allow_hidl==2) {
  /* ums312 live allocator: v12, 1 transported fd, 33 ints; unused fd
   * slots are ints at 16/20. Usage is 32 bits; stride is PIXELS.
   * Verified against 12 allocations, 3 geometries, 4 RGB formats. */
  if(bytes!=148||word(p,0)!=12||word(p,4)!=1||word(p,8)!=33||
     word(p,16)!=-1||word(p,20)!=-1)return -EINVAL;
  v.width=(uint32_t)word(p,36);v.height=(uint32_t)word(p,40);
  v.hal_format=(uint32_t)word(p,44);bpp=(uint32_t)word(p,48);
  v.usage=(uint32_t)word(p,32);v.dma_buf_fd=word(p,12);
  if(word(p,52)||word(p,56)||word(p,60)||word(p,64)!=1||
     word(p,116)!=1||(v.usage&(1ULL<<14)))return -ENOTSUP;
  switch(v.hal_format){
   case 1:v.format=DRM_FORMAT_ABGR8888;if(bpp!=32)return -EINVAL;break;
   case 2:v.format=DRM_FORMAT_XBGR8888;if(bpp!=32)return -EINVAL;break;
   case 5:v.format=DRM_FORMAT_ARGB8888;if(bpp!=32)return -EINVAL;break;
   case 4:v.format=DRM_FORMAT_RGB565;if(bpp!=16)return -EINVAL;break;
   default:return -ENOTSUP;
  }
  v.pixel_stride=(uint32_t)word(p,68);
  /* Legacy reserved/plane offsets must all be zero for this single RGB plane. */
  for(size_t i=72;i<80;i+=4)if(word(p,i))return -ENOTSUP;
  for(size_t i=84;i<116;i+=4)if(word(p,i))return -ENOTSUP;
  if(v.dma_buf_fd<0||!v.width||!v.height||v.width>16384||v.height>16384||
     v.pixel_stride<v.width||v.pixel_stride>32768||word(p,80)<(int)v.height)
   return -EINVAL;
  v.pitch=v.pixel_stride*(bpp/8);v.offset=0;*out=v;return 0;
 }
 if (allow_hidl!=1 || word(p,0)!=12 || word(p,4)!=3 || word(p,8)!=40 || bytes!=184)
  return -EINVAL;
 v.width=(uint32_t)word(p,40); v.height=(uint32_t)word(p,44);
 v.hal_format=(uint32_t)word(p,48); bpp=(uint32_t)word(p,52);
 v.usage=quad(p,32);
 /* Reject vendor remaps, FBC headers, YUV, multiple suballocs/layers. */
 if (word(p,56)||word(p,60)||word(p,64)||word(p,68)!=1 ||
     word(p,156)!=1 || word(p,164)!=1 || (v.usage & (1ULL<<14)))
  return -ENOTSUP;
 switch (v.hal_format) {
 case 1: v.format=DRM_FORMAT_ABGR8888; if(bpp!=32)return -EINVAL;break;
 case 2: v.format=DRM_FORMAT_XBGR8888; if(bpp!=32)return -EINVAL;break;
 case 5: v.format=DRM_FORMAT_ARGB8888; if(bpp!=32)return -EINVAL;break;
 case 4: v.format=DRM_FORMAT_RGB565; if(bpp!=16)return -EINVAL;break;
 default:return -ENOTSUP;
 }
 v.dma_buf_fd=word(p,12); v.pitch=(uint32_t)word(p,72);
 uint64_t off=quad(p,96);
 if (v.dma_buf_fd<0 || !v.width || !v.height || v.width>16384 ||
     v.height>16384 || word(p,84)<(int)v.height ||
     v.pitch < (uint64_t)v.width*(bpp/8) || v.pitch%(bpp/8) ||
     off>0xffffffffULL) return -EINVAL;
 v.offset=(uint32_t)off;v.pixel_stride=v.pitch/(bpp/8);
 *out=v;return 0;
}
int img_drm_release(int fd, struct img_drm_buffer *b) {
 int err=0;
 if(!b)return -EINVAL;
 if(b->fb_id) {
  if(drmModeRmFB(fd,b->fb_id))return -errno;
  b->fb_id=0;
 }
 if(b->gem_handle) {
  struct drm_gem_close c={0};c.handle=b->gem_handle;
  if(drmIoctl(fd,DRM_IOCTL_GEM_CLOSE,&c))err=-errno;
  else b->gem_handle=0;
 }
 return err;
}
int img_drm_import(int fd,const struct img_drm_layout *v,
                   struct img_drm_buffer *out) {
 struct img_drm_buffer b={0};
 uint32_t handles[4]={0},pitches[4]={0},offsets[4]={0};
 if(!v||!out||out->fb_id||out->gem_handle)return -EINVAL;
 if(drmPrimeFDToHandle(fd,v->dma_buf_fd,&b.gem_handle))return -errno;
 handles[0]=b.gem_handle;pitches[0]=v->pitch;offsets[0]=v->offset;
 if(drmModeAddFB2(fd,v->width,v->height,v->format,handles,pitches,
                   offsets,&b.fb_id,0)) {
  int err=-errno; int cleanup=img_drm_release(fd,&b);
  if(cleanup){*out=b;return cleanup;}return err;
 }
 *out=b;return 0;
}
