/* SPDX-License-Identifier: MIT. C boundary; no Android C++ objects escape. */
#ifndef DRM_HWC_MAPPER4_BRIDGE_H
#define DRM_HWC_MAPPER4_BRIDGE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
struct native_handle;
#define HWC_MAPPER4_MAX_PLANES 4
struct hwc_mapper4_plane {
 int fd; /* borrowed from imported_handle until release */
 uint32_t pitch, offset;
 uint64_t size, modifier;
};
struct hwc_mapper4_buffer {
 uint32_t width, height, fourcc, hal_format;
 uint64_t usage, allocation_size, layer_count, protected_content;
 uint32_t plane_count;
 struct hwc_mapper4_plane planes[HWC_MAPPER4_MAX_PLANES];
 void *imported_handle;
};
/* On success owns one Mapper import. Release after framebuffer/GEM cleanup.
 * On failure owns no handle. No guessed legacy-layout fallback. */
int hwc_mapper4_import(const struct native_handle *, struct hwc_mapper4_buffer *);
int hwc_mapper4_release(struct hwc_mapper4_buffer *);
#ifdef __cplusplus
}
#endif
#endif
