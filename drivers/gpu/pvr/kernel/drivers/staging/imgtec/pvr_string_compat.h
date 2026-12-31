/* Preserve legacy strlcpy source-length return semantics. */
#ifndef PVR_STRING_COMPAT_H
#define PVR_STRING_COMPAT_H
#include <linux/string.h>
static inline size_t pvr_strlcpy(char *dst, const char *src, size_t size)
{
 size_t len = strlen(src);
 if (size) {
  size_t count = len < size - 1 ? len : size - 1;
  memcpy(dst, src, count);
  dst[count] = '\0';
 }
 return len;
}
#endif
