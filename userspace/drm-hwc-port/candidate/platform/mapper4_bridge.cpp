/* SPDX-License-Identifier: MIT. Build separately against real VNDK30 headers. */
#define LOG_TAG "hwc-mapper4"
#include "mapper4_bridge.h"
#include "mapper4_format.h"
#include "mapper4_stride.h"
#include <hardware/gralloc.h>
#include <hardware/gralloc1.h>
#include <android/hardware/graphics/mapper/4.0/IMapper.h>
#include <gralloctypes/Gralloc4.h>
#include <cutils/native_handle.h>
#include <log/log.h>
#include <cerrno>
#include <climits>
#include <cstring>
#include <mutex>
#include <vector>
namespace {
using Mapper = android::hardware::graphics::mapper::V4_0::IMapper;
using Error = android::hardware::graphics::mapper::V4_0::Error;
using android::hardware::hidl_handle;
using android::hardware::hidl_vec;
namespace g4 = android::gralloc4;
using PlaneLayout = aidl::android::hardware::graphics::common::PlaneLayout;
static android::sp<Mapper> mapper;
static std::mutex mutex;
static int get_mapper() {
 if (!mapper) mapper = Mapper::getService("default", true);
 if (!mapper) { ALOGE("stage=mapper-getService passthrough unavailable"); return -ENODEV; }
 return 0;
}
template<class T, class Decoder>
int query(void *handle, const Mapper::MetadataType &type, T *out, Decoder decode) {
 int result = -EIO; bool called = false;
 auto ret = mapper->get(handle, type, [&](Error error, const hidl_vec<uint8_t> &data) {
  called = true;
  if (error != Error::NONE) {
   ALOGE("stage=metadata-get id=%lld hal_error=%d", (long long)type.value, int(error));
   result = error == Error::UNSUPPORTED ? -ENOTSUP : -EINVAL;
   return;
  }
  result = decode(data, out);
  if (result) ALOGE("stage=metadata-decode id=%lld status=%d", (long long)type.value, result);
 });
 if (!ret.isOk()) { ALOGE("stage=metadata-get id=%lld transport=%s", (long long)type.value, ret.description().c_str()); return -EIO; }
 return called ? result : -EIO;
}
static int free_handle(void *handle) {
 auto ret = mapper->freeBuffer(handle);
 if (!ret.isOk()) { ALOGE("stage=freeBuffer transport=%s", ret.description().c_str()); return -EIO; }
 Error e = ret;
 if (e != Error::NONE) { ALOGE("stage=freeBuffer hal_error=%d", int(e)); return -EINVAL; }
 return 0;
}
static bool same_type(const aidl::android::hardware::graphics::common::ExtendableType &a,
                      const aidl::android::hardware::graphics::common::ExtendableType &b) {
 return a.name==b.name&&a.value==b.value;
}
static uint32_t component_fourcc(const PlaneLayout &plane, bool opaque) {
 hwc_rgb_packing packing{};packing.increment=plane.sampleIncrementInBits;
 for(const auto &component:plane.components) {
  hwc_rgb_component *out=nullptr;
  if(same_type(component.type,g4::PlaneLayoutComponentType_R))out=&packing.r;
  else if(same_type(component.type,g4::PlaneLayoutComponentType_G))out=&packing.g;
  else if(same_type(component.type,g4::PlaneLayoutComponentType_B))out=&packing.b;
  else if(same_type(component.type,g4::PlaneLayoutComponentType_A))out=&packing.a;
  else return DRM_FORMAT_INVALID;
  if(out->bits)return DRM_FORMAT_INVALID;
  *out={component.offsetInBits,component.sizeInBits};
 }
 return hwc_linear_rgb_fourcc(&packing,opaque);
}
static int gralloc_pixel_stride(const native_handle_t *handle, uint32_t *stride) {
 // Use the same gralloc implementation and its standard GET_STRIDE contract.
 // The Mapper-owned imported handle stays alive throughout this call.
 static gralloc1_device_t *device = nullptr;
 static GRALLOC1_PFN_GET_STRIDE get_stride = nullptr;
 if (!device) {
  const hw_module_t *module = nullptr;
  int result = hw_get_module(GRALLOC_HARDWARE_MODULE_ID, &module);
  if (result) return result;
  hw_device_t *opened = nullptr;
  result = module->methods->open(module, GRALLOC_HARDWARE_MODULE_ID, &opened);
  if (result) return result;
  if (!opened) return -ENODEV;
  device = reinterpret_cast<gralloc1_device_t *>(opened);
  get_stride = reinterpret_cast<GRALLOC1_PFN_GET_STRIDE>(device->getFunction(device, GRALLOC1_FUNCTION_GET_STRIDE));
 }
 if (!get_stride) return -ENOTSUP;
 int32_t result = get_stride(device, handle, stride);
 if (result != GRALLOC1_ERROR_NONE) {
  ALOGE("stage=gralloc1-stride hal_error=%d", result); return -EINVAL;
 }
 return 0;
}
struct Imported {
 void *value = nullptr;
 ~Imported() { if (value) free_handle(value); }
};
/* Standard metadata does not contain plane fds. This isolated IMG adapter
 * uses only allocation-role evidence supplied in img-query-analysis/INTERFACE.md.
 * One pixel allocation can back all planes by their queried offsets. Multiple
 * pixel allocations require an association interface; never map metadata as pixels.
 */
static int pixel_fd(const native_handle_t *h, int *out) {
 if (!h || h->version != sizeof(native_handle_t) || h->numFds < 1 || h->numFds > 3 ||
     h->numInts < 0 || h->numFds + h->numInts != 37) return -EINVAL;
 const auto *p = reinterpret_cast<const unsigned char *>(h);
 auto word = [p](size_t offset) { uint32_t v; memcpy(&v, p + offset, sizeof(v)); return v; };
 uint32_t count = word(128);
 if (count != uint32_t(h->numFds)) { ALOGE("stage=fd-association allocation_count=%u fds=%d", count, h->numFds); return -ENOTSUP; }
 int pixel = -1;
 for (uint32_t i = 0; i < count; ++i) {
  uint32_t type = word(116 + i * 4);
  if (type == 1) {
   if (pixel >= 0) { ALOGE("stage=fd-association multiple pixel allocations need plane mapping"); return -ENOTSUP; }
   pixel = h->data[i];
  } else if (type != 2 && type != 4) {
   ALOGE("stage=fd-association unknown allocation role=%u", type); return -ENOTSUP;
  }
 }
 if (pixel < 0) return -EBADF;
 *out = pixel; return 0;
}
}
extern "C" int hwc_mapper4_import(const native_handle_t *raw, hwc_mapper4_buffer *out) {
 if (!raw || !out) return -EINVAL;
 std::lock_guard<std::mutex> lock(mutex);
 int rc = get_mapper(); if (rc) return rc;
 Imported imported; bool called = false; Error error = Error::NO_RESOURCES;
 hidl_handle input(raw);
 auto ret = mapper->importBuffer(input, [&](Error e, void *handle) {
  called = true; error = e; if (e == Error::NONE) imported.value = handle;
 });
 if (!ret.isOk()) { ALOGE("stage=importBuffer transport=%s", ret.description().c_str()); return -EIO; }
 if (!called || error != Error::NONE || !imported.value) { ALOGE("stage=importBuffer hal_error=%d", int(error)); return -EINVAL; }
 hwc_mapper4_buffer value{};
 uint64_t width = 0, height = 0;
 android::hardware::graphics::common::V1_2::PixelFormat requested{};
 std::vector<PlaneLayout> planes;
 uint64_t modifier = 0;
#define GET(NAME, VAR) do { rc = query(imported.value, g4::MetadataType_##NAME, &(VAR), g4::decode##NAME); if (rc) return rc; } while (0)
 GET(Width, width); GET(Height, height); GET(LayerCount, value.layer_count);
 GET(PixelFormatRequested, requested); GET(PixelFormatFourCC, value.fourcc);
 GET(PixelFormatModifier, modifier); GET(Usage, value.usage);
 GET(AllocationSize, value.allocation_size); GET(ProtectedContent, value.protected_content);
 GET(PlaneLayouts, planes);
 // Some IMG metadata blocks leave FourCC unset. Recover only from explicit
 // standard channel packing when metadata confirms uncompressed linear memory.
 if(value.fourcc==DRM_FORMAT_INVALID) {
  aidl::android::hardware::graphics::common::ExtendableType compression;
  GET(Compression, compression);
  if(modifier==DRM_FORMAT_MOD_LINEAR&&same_type(compression,g4::Compression_None)&&planes.size()==1) {
   bool opaque=requested==android::hardware::graphics::common::V1_2::PixelFormat::RGBX_8888;
   value.fourcc=component_fourcc(planes[0],opaque);
   if(value.fourcc!=DRM_FORMAT_INVALID)
    ALOGI("stage=fourcc-derived requested=%d fourcc=%08x from=standard-plane-components",int(requested),value.fourcc);
  }
  if(value.fourcc==DRM_FORMAT_INVALID) {
   ALOGE("stage=fourcc-missing requested=%d modifier=%llu planes=%zu cannot derive packing",int(requested),(unsigned long long)modifier,planes.size());
   for(size_t i=0;i<planes.size();++i) {
    ALOGE("stage=plane-evidence plane=%zu increment=%lld pitch=%lld offset=%lld",i,(long long)planes[i].sampleIncrementInBits,(long long)planes[i].strideInBytes,(long long)planes[i].offsetInBytes);
    for(const auto &c:planes[i].components)
     ALOGE("stage=component-evidence type=%s:%lld offset=%lld bits=%lld",c.type.name.c_str(),(long long)c.type.value,(long long)c.offsetInBits,(long long)c.sizeInBits);
   }
   return -ENOTSUP;
  }
 }
#undef GET
 if (!width || !height || width > UINT32_MAX || height > UINT32_MAX) return -EOVERFLOW;
 if (value.protected_content) { ALOGE("stage=protected-content secure display path unavailable"); return -ENOTSUP; }
 if (value.layer_count != 1) { ALOGE("stage=layer-count value=%llu no array-layer selection", (unsigned long long)value.layer_count); return -ENOTSUP; }
 if (planes.empty() || planes.size() > HWC_MAPPER4_MAX_PLANES) return -EOVERFLOW;
 int fd = -1;
 rc = pixel_fd(static_cast<const native_handle_t *>(imported.value), &fd); if (rc) return rc;
 value.width = uint32_t(width); value.height = uint32_t(height);
 value.hal_format = uint32_t(requested); value.plane_count = uint32_t(planes.size());
 for (size_t i = 0; i < planes.size(); ++i) {
  const auto &p = planes[i];
  if (p.strideInBytes <= 0 || uint64_t(p.strideInBytes) > UINT32_MAX ||
      p.offsetInBytes < 0 || uint64_t(p.offsetInBytes) > UINT32_MAX || p.totalSizeInBytes <= 0) {
   ALOGE("stage=plane-layout plane=%zu invalid stride/offset/size", i); return -EINVAL;
  }
  uint32_t pitch = uint32_t(p.strideInBytes);
  // Correct only the observed invalid RGB byte pitch. Valid standard metadata
  // and layouts that this packing helper cannot describe pass through unchanged.
  if (planes.size()==1 && modifier==DRM_FORMAT_MOD_LINEAR &&
      component_fourcc(p,false)!=DRM_FORMAT_INVALID && p.sampleIncrementInBits>0 &&
      uint64_t(p.strideInBytes)<width*uint64_t(p.sampleIncrementInBits)/8) {
   aidl::android::hardware::graphics::common::ExtendableType compression;
   rc=query(imported.value,g4::MetadataType_Compression,&compression,g4::decodeCompression);
   if(rc)return rc;
   if(!same_type(compression,g4::Compression_None))return -EINVAL;
   uint32_t pixels=0;
   rc=gralloc_pixel_stride(static_cast<const native_handle_t *>(imported.value),&pixels);
   if(rc)return rc;
   rc=hwc_mapper4_rgb_pitch(width,uint64_t(p.strideInBytes),pixels,uint64_t(p.sampleIncrementInBits),&pitch);
   if(rc<0)return rc;
   uint64_t minimum=(height-1)*uint64_t(pitch)+width*uint64_t(p.sampleIncrementInBits)/8;
   if(uint64_t(p.offsetInBytes)>value.allocation_size || minimum>value.allocation_size-uint64_t(p.offsetInBytes)) {
    ALOGE("stage=stride-repair allocation too small minimum=%llu offset=%lld allocation=%llu",
          (unsigned long long)minimum,(long long)p.offsetInBytes,(unsigned long long)value.allocation_size);
    return -EINVAL;
   }
   ALOGI("stage=stride-corrected metadata=%lld gralloc1_pixels=%u increment=%lld pitch_bytes=%u",
         (long long)p.strideInBytes,pixels,(long long)p.sampleIncrementInBits,pitch);
  }
  value.planes[i] = {fd, pitch, uint32_t(p.offsetInBytes), uint64_t(p.totalSizeInBytes), modifier};
 }
 value.imported_handle = imported.value; imported.value = nullptr;
 *out = value;
 return 0;
}
extern "C" int hwc_mapper4_release(hwc_mapper4_buffer *buffer) {
 if (!buffer || !buffer->imported_handle) return -EINVAL;
 std::lock_guard<std::mutex> lock(mutex);
 int rc = free_handle(buffer->imported_handle);
 if (!rc) memset(buffer, 0, sizeof(*buffer));
 return rc;
}
