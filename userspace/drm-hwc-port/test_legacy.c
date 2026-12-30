/* SPDX-License-Identifier: MIT */
#include "img_import.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
static unsigned char h[148];static void w(int o,int v){memcpy(h+o,&v,4);}
int main(void){struct img_drm_layout v;
 w(0,12);w(4,1);w(8,33);w(12,8);w(16,-1);w(20,-1);w(32,0x1a00);w(36,713);w(40,319);w(44,1);w(48,32);w(64,1);w(68,720);w(80,320);w(116,1);
 assert(!img_drm_decode(h,148,2,&v));assert(v.width==713&&v.height==319&&v.pitch==2880&&v.pixel_stride==720);
 w(44,4);w(48,16);assert(!img_drm_decode(h,148,2,&v));assert(v.pitch==1440);
 for(unsigned n=0;n<148;n++)assert(img_drm_decode(h,n,2,&v));
 w(52,1);assert(img_drm_decode(h,148,2,&v)==-ENOTSUP);w(52,0);
 w(68,700);assert(img_drm_decode(h,148,2,&v)==-EINVAL);w(68,720);
 w(44,0x104);assert(img_drm_decode(h,148,2,&v)==-ENOTSUP);
 puts("PASS live ums312-148 geometry, RGB565 pitch, short handles, compression, short stride, vendor format");return 0;}
