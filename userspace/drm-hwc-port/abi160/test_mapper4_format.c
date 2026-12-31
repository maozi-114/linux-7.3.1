#include <assert.h>
#include <stdio.h>
#include "mapper4_format.h"
#include "mapper4_stride.h"
int main(void) {
 struct hwc_rgb_packing p={32,{0,8},{8,8},{16,8},{24,8}};
 assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_ABGR8888);
 assert(hwc_linear_rgb_fourcc(&p,1)==DRM_FORMAT_XBGR8888);
 p.a.bits=0;assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_XBGR8888);
 p=(struct hwc_rgb_packing){32,{16,8},{8,8},{0,8},{24,8}};
 assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_ARGB8888);
 p=(struct hwc_rgb_packing){16,{11,5},{5,6},{0,5},{0,0}};
 assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_RGB565);
 p=(struct hwc_rgb_packing){24,{0,8},{8,8},{16,8},{0,0}};
 assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_BGR888);
 p=(struct hwc_rgb_packing){32,{0,10},{10,10},{20,10},{30,2}};
 assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_ABGR2101010);
 assert(hwc_linear_rgb_fourcc(&p,1)==DRM_FORMAT_XBGR2101010);
 p.g.offset=9;assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_INVALID);
 p=(struct hwc_rgb_packing){32,{0,8},{8,8},{16,8},{20,8}};
 assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_INVALID);
 p=(struct hwc_rgb_packing){0,{0,8},{8,8},{16,8},{24,8}};
 assert(hwc_linear_rgb_fourcc(&p,0)==DRM_FORMAT_INVALID);
 uint32_t pitch=0;
 assert(hwc_mapper4_rgb_pitch(412,416,416,32,&pitch)==1 && pitch==1664);
 assert(hwc_mapper4_rgb_pitch(412,1664,0,32,&pitch)==0 && pitch==1664);
 assert(hwc_mapper4_rgb_pitch(412,416,416,16,&pitch)==1 && pitch==832);
 assert(hwc_mapper4_rgb_pitch(412,416,416,24,&pitch)==1 && pitch==1248);
 assert(hwc_mapper4_rgb_pitch(412,416,448,32,&pitch)==-EINVAL);
 assert(hwc_mapper4_rgb_pitch(412,400,400,32,&pitch)==-EINVAL);
 assert(hwc_mapper4_rgb_pitch(412,416,416,31,&pitch)==-EINVAL);
 assert(hwc_mapper4_rgb_pitch(412,UINT32_MAX,0,32,&pitch)==0 && pitch==UINT32_MAX);
 assert(hwc_mapper4_rgb_pitch(412,UINT64_C(1)<<32,0,32,&pitch)==-EOVERFLOW);
 puts("PASS standard component packing and gralloc1 pixel-to-byte stride reconciliation; no usage decisions");
 return 0;
}
