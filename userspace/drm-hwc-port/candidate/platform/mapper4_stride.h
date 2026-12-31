/* SPDX-License-Identifier: MIT. Reconcile invalid IMG byte-stride metadata
 * with the implementation's standard gralloc1 pixel-stride query. */
#ifndef HWC_MAPPER4_STRIDE_H
#define HWC_MAPPER4_STRIDE_H
#include <stdint.h>
#include <limits.h>
#include <errno.h>
static inline int hwc_mapper4_rgb_pitch(uint64_t width, uint64_t metadata_pitch,
                                       uint64_t pixel_stride, uint64_t increment_bits,
                                       uint32_t *pitch) {
 if (!width || !increment_bits || increment_bits % 8) return -EINVAL;
 uint64_t bytes=increment_bits/8;
 if (width>UINT32_MAX/bytes) return -EOVERFLOW;
 uint64_t minimum=width*bytes;
 if (metadata_pitch>=minimum) {
  if(metadata_pitch>UINT32_MAX)return -EOVERFLOW;
  *pitch=(uint32_t)metadata_pitch;return 0;
 }
 if(metadata_pitch!=pixel_stride || pixel_stride<width)return -EINVAL;
 if(pixel_stride>UINT32_MAX/bytes)return -EOVERFLOW;
 *pitch=(uint32_t)(pixel_stride*bytes);return 1;
}
#endif
