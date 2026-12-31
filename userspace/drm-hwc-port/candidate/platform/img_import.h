/* SPDX-License-Identifier: MIT */
#ifndef IMG_DRM_IMPORT_H
#define IMG_DRM_IMPORT_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Serialized native_handle_t; this interface never owns the input descriptors. */
struct img_drm_layout {
 uint32_t width, height, hal_format, format, pitch, offset, pixel_stride;
 uint64_t usage;
 int dma_buf_fd;
};
struct img_drm_buffer { uint32_t fb_id, gem_handle; };
/* Explicit ABI modes: 0 disabled, 1 strict HIDL184, 2 old UM148,
 * 3 static-audited 1.13/160 linear RGB usage6656 only. Mode3 validates fdinfo,
 * export sizes and read-only standard metadata magic; real PRIME pending.
 * Caller must keep handle/fds alive and stable through decode and import. */
int img_drm_decode(const void *handle, size_t bytes, int allow_hidl,
                   struct img_drm_layout *out);
int img_drm_import(int drm_fd, const struct img_drm_layout *layout,
                   struct img_drm_buffer *out);
int img_drm_release(int drm_fd, struct img_drm_buffer *buffer);
#ifdef __cplusplus
}
#endif
#endif
