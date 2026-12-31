/* SPDX-License-Identifier: MIT. Derive missing FourCC from standard RGB layout.
 * This describes pixel packing, not accepted usage values or tested buffers.
 */
#ifndef HWC_MAPPER4_FORMAT_H
#define HWC_MAPPER4_FORMAT_H
#include <stdint.h>
#include <stddef.h>
#include <drm_fourcc.h>
struct hwc_rgb_component { int64_t offset, bits; };
struct hwc_rgb_packing {
 int64_t increment;
 struct hwc_rgb_component r, g, b, a;
};
static inline int hwc_component_is(struct hwc_rgb_component c,int64_t off,int64_t bits) {
 return c.offset==off&&c.bits==bits;
}
/* PixelFormatRequested RGBX_8888 explicitly ignores the alpha byte. All other
 * alpha decisions come from the actual channel descriptors, not usage hints. */
static inline uint32_t hwc_linear_rgb_fourcc(const struct hwc_rgb_packing *p,
                                            int opaque_alpha) {
 struct packing { uint32_t fourcc; int bits,ro,rb,go,gb,bo,bb,ao,ab; };
 static const struct packing formats[]={
  {DRM_FORMAT_ABGR8888,32,0,8,8,8,16,8,24,8},
  {DRM_FORMAT_ARGB8888,32,16,8,8,8,0,8,24,8},
  {DRM_FORMAT_BGRA8888,32,8,8,16,8,24,8,0,8},
  {DRM_FORMAT_RGBA8888,32,24,8,16,8,8,8,0,8},
  {DRM_FORMAT_ABGR2101010,32,0,10,10,10,20,10,30,2},
  {DRM_FORMAT_ARGB2101010,32,20,10,10,10,0,10,30,2},
  {DRM_FORMAT_BGRA1010102,32,2,10,12,10,22,10,0,2},
  {DRM_FORMAT_RGBA1010102,32,22,10,12,10,2,10,0,2},
  {DRM_FORMAT_RGB565,16,11,5,5,6,0,5,0,0},
  {DRM_FORMAT_BGR565,16,0,5,5,6,11,5,0,0},
  {DRM_FORMAT_RGB888,24,16,8,8,8,0,8,0,0},
  {DRM_FORMAT_BGR888,24,0,8,8,8,16,8,0,0},
 };
 for(size_t i=0;i<sizeof(formats)/sizeof(formats[0]);++i){
  const struct packing *f=&formats[i];
  if(p->increment!=f->bits||!hwc_component_is(p->r,f->ro,f->rb)||
     !hwc_component_is(p->g,f->go,f->gb)||!hwc_component_is(p->b,f->bo,f->bb))continue;
  if(f->ab==0){if(p->a.bits==0)return f->fourcc;continue;}
  if(p->a.bits!=0&&!hwc_component_is(p->a,f->ao,f->ab))continue;
  if(p->a.bits&&!opaque_alpha)return f->fourcc;
  switch(f->fourcc){
   case DRM_FORMAT_ABGR8888:return DRM_FORMAT_XBGR8888;
   case DRM_FORMAT_ARGB8888:return DRM_FORMAT_XRGB8888;
   case DRM_FORMAT_BGRA8888:return DRM_FORMAT_BGRX8888;
   case DRM_FORMAT_RGBA8888:return DRM_FORMAT_RGBX8888;
   case DRM_FORMAT_ABGR2101010:return DRM_FORMAT_XBGR2101010;
   case DRM_FORMAT_ARGB2101010:return DRM_FORMAT_XRGB2101010;
   case DRM_FORMAT_BGRA1010102:return DRM_FORMAT_BGRX1010102;
   case DRM_FORMAT_RGBA1010102:return DRM_FORMAT_RGBX1010102;
  }
 }
 return DRM_FORMAT_INVALID;
}
#endif
