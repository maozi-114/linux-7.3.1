/* SPDX-License-Identifier: MIT. Included by the existing HWC platform backend. */
#ifndef HWC_MAPPER4_IMPORTER_H
#define HWC_MAPPER4_IMPORTER_H
#include "mapper4_bridge.h"
#include <dlfcn.h>
#include <array>
#include <cerrno>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
namespace android {
class Mapper4Importer final : public Importer {
 using Import = int (*)(const native_handle_t *, hwc_mapper4_buffer *);
 using Release = int (*)(hwc_mapper4_buffer *);
 struct Entry {
  hwc_mapper4_buffer info{};
  std::array<uint32_t,4> gems{};
  uint32_t fb=0;
  size_t refs=0;
 };
 DrmDevice *drm_;
 void *bridge_=nullptr;
 Import import_=nullptr;
 Release release_=nullptr;
 std::mutex mutex_;
 using Key=std::pair<dev_t,ino_t>;
 std::map<Key,Entry> entries_;
 int OpenBridge() {
  if (import_ && release_) return 0;
  if (!bridge_) bridge_=dlopen("libhwc_mapper4_bridge.so",RTLD_NOW|RTLD_LOCAL);
  if (!bridge_) { ALOGE("stage=mapper4-bridge dlopen=%s",dlerror()); return -ENODEV; }
  import_=reinterpret_cast<Import>(dlsym(bridge_,"hwc_mapper4_import"));
  release_=reinterpret_cast<Release>(dlsym(bridge_,"hwc_mapper4_release"));
  return import_&&release_?0:-ENOSYS;
 }
 int Cleanup(Entry &e) {
  if(e.fb) {
   if(drmModeRmFB(drm_->fd(),e.fb)) return -errno;
   e.fb=0;
  }
  int result=0;
  for(size_t i=0;i<e.gems.size();++i) {
   if(!e.gems[i])continue;
   uint32_t handle=e.gems[i];
   drm_gem_close close{};close.handle=handle;
   if(drmIoctl(drm_->fd(),DRM_IOCTL_GEM_CLOSE,&close)) {if(!result)result=-errno;continue;}
   for(size_t j=i;j<e.gems.size();++j)if(e.gems[j]==handle)e.gems[j]=0;
  }
  if(result)return result;
  if(e.info.imported_handle)return release_(&e.info);
  return 0;
 }
 static bool SameLayout(const hwc_mapper4_buffer &a,const hwc_mapper4_buffer &b) {
  if(a.width!=b.width||a.height!=b.height||a.fourcc!=b.fourcc||a.hal_format!=b.hal_format||
     a.plane_count!=b.plane_count||a.layer_count!=b.layer_count||a.protected_content!=b.protected_content)return false;
  for(uint32_t i=0;i<a.plane_count;++i)
   if(a.planes[i].pitch!=b.planes[i].pitch||a.planes[i].offset!=b.planes[i].offset||
      a.planes[i].modifier!=b.planes[i].modifier||a.planes[i].size!=b.planes[i].size)return false;
  return true;
 }
 public:
 explicit Mapper4Importer(DrmDevice *drm):drm_(drm){}
 ~Mapper4Importer() override {
  for(auto &entry:entries_)Cleanup(entry.second);
  // Keep the bridge loaded: singleton/HIDL objects may outlive this importer.
 }
 bool CanImportBuffer(buffer_handle_t h) override {
  std::lock_guard<std::mutex> lock(mutex_);
  if(OpenBridge())return false;
  hwc_mapper4_buffer b{};
  if(import_(h,&b))return false;
  return release_(&b)==0;
 }
 int ImportBuffer(buffer_handle_t h,hwc_drm_bo_t *bo) override {
  if(!bo)return -EINVAL;
  std::lock_guard<std::mutex> lock(mutex_);
  int r=OpenBridge();if(r)return r;
  hwc_mapper4_buffer b{};r=import_(h,&b);if(r)return r;
  struct stat st{};
  if(fstat(b.planes[0].fd,&st)) {r=-errno;release_(&b);return r;}
  Key key{st.st_dev,st.st_ino};auto it=entries_.find(key);
  if(it!=entries_.end()) {
   bool same=SameLayout(it->second.info,b);
   r=release_(&b);if(r)return r;
   if(!same)return -EINVAL;
  } else {
   auto inserted=entries_.emplace(key,Entry{});it=inserted.first;
   auto &e=it->second;e.info=b;
   std::array<uint32_t,4> pitches{},offsets{};
   std::array<uint64_t,4> modifiers{};
   bool has_modifier=false;
   for(uint32_t i=0;i<b.plane_count;++i) {
    uint32_t previous=i;
    for(uint32_t j=0;j<i;++j)if(b.planes[j].fd==b.planes[i].fd){previous=j;break;}
    if(previous<i)e.gems[i]=e.gems[previous];
    else if(drmPrimeFDToHandle(drm_->fd(),b.planes[i].fd,&e.gems[i])) {
     r=-errno;ALOGE("stage=PRIME plane=%u errno=%d",i,-r);break;
    }
    pitches[i]=b.planes[i].pitch;offsets[i]=b.planes[i].offset;modifiers[i]=b.planes[i].modifier;
    has_modifier|=modifiers[i]!=DRM_FORMAT_MOD_LINEAR&&modifiers[i]!=DRM_FORMAT_MOD_INVALID;
   }
   if(!r) {
    int rc=has_modifier?drmModeAddFB2WithModifiers(drm_->fd(),b.width,b.height,b.fourcc,
       e.gems.data(),pitches.data(),offsets.data(),modifiers.data(),&e.fb,DRM_MODE_FB_MODIFIERS):
       drmModeAddFB2(drm_->fd(),b.width,b.height,b.fourcc,e.gems.data(),pitches.data(),offsets.data(),&e.fb,0);
    if(rc) {
     r=-errno;
     ALOGE("stage=AddFB2 width=%u height=%u fourcc=%08x planes=%u allocation=%llu modifier=%llu errno=%d",
           b.width,b.height,b.fourcc,b.plane_count,(unsigned long long)b.allocation_size,
           (unsigned long long)modifiers[0],-r);
     for(uint32_t i=0;i<b.plane_count;++i) {
      struct stat pixel{};
      int stat_rc=fstat(b.planes[i].fd,&pixel);
      ALOGE("stage=AddFB2-plane plane=%u fd=%d gem=%u pitch=%u offset=%u size=%llu fd_size=%lld stat_status=%d",
            i,b.planes[i].fd,e.gems[i],pitches[i],offsets[i],(unsigned long long)b.planes[i].size,
            stat_rc?-1LL:(long long)pixel.st_size,stat_rc?-errno:0);
     }
    }
   }
   if(r){int cleanup=Cleanup(e);if(!cleanup)entries_.erase(it);return r;}
   ALOGI("stage=imported width=%u height=%u fourcc=%08x planes=%u usage=%llx",b.width,b.height,b.fourcc,b.plane_count,(unsigned long long)b.usage);
  }
  auto &e=it->second;++e.refs;
  const auto &info=e.info;
  memset(bo,0,sizeof(*bo));bo->width=info.width;bo->height=info.height;
  bo->format=info.fourcc;bo->hal_format=info.hal_format;bo->usage=info.usage;
  bo->pixel_stride=0; // Unused: reuse the bridge-owned Mapper import, do not invent a stride.
  for(uint32_t i=0;i<info.plane_count;++i) {
   bo->pitches[i]=info.planes[i].pitch;bo->offsets[i]=info.planes[i].offset;bo->gem_handles[i]=e.gems[i];
  }
  bo->fb_id=e.fb;bo->priv=&e;return 0;
 }
 buffer_handle_t GetBufferHandle(const hwc_drm_bo_t *bo) const override {
  if(!bo||!bo->priv)return nullptr;
  auto *e=static_cast<const Entry *>(bo->priv);
  return static_cast<buffer_handle_t>(e->info.imported_handle);
 }
 int ReleaseBuffer(hwc_drm_bo_t *bo) override {
  if(!bo)return -EINVAL;
  std::lock_guard<std::mutex> lock(mutex_);
  for(auto it=entries_.begin();it!=entries_.end();++it) {
   auto &e=it->second;if(bo->priv!=&e)continue;
   if(!e.refs)return -EINVAL;
   if(--e.refs==0) {int rc=Cleanup(e);if(rc)return rc;entries_.erase(it);}
   memset(bo,0,sizeof(*bo));return 0;
  }
  return -EINVAL;
 }
};
}
#endif
