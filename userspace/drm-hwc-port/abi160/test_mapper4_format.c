#include <assert.h>
#include <stdio.h>
#include "mapper4_format.h"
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
 puts("PASS standard component packing: RGB/RGBX/BGRA/RGB565/RGB888/10bit and invalid layouts; no usage decisions");
 return 0;
}
