/* SPDX-License-Identifier: MIT */
#ifndef IMG_ABI_MODE_H
#define IMG_ABI_MODE_H
#include <string.h>
/* Environment overrides property, including an explicit disabled/unknown value.
 * 1.13 ABI160 is deliberately unsupported pending complete fd/metadata evidence.
 * Numeric historic property "1" remains supported only as the strict 184 mode.
 */
static inline int img_abi_mode(const char *env,const char *property) {
 const char *s=env?env:property;
 if(!s)return 0;
 if(!strcmp(s,"ums312-148"))return 2;
 if(!strcmp(s,"img-hidl-184")||!strcmp(s,"1"))return 1;
 return 0;
}
#endif
