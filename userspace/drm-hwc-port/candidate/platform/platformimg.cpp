/* SPDX-License-Identifier: MIT */
#define LOG_TAG "hwc-img-linear"
#include "platform.h"
#include "drmdevice.h"
#include "img_import.h"
#include "img_abi_mode.h"
#include <log/log.h>
#include <cutils/properties.h>
#include <cstring>
#include <cstdlib>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include <tuple>
#include "mapper4_importer.h"
namespace android {
class ImgImporter final : public Importer {
 struct Entry { img_drm_buffer buffer{}; img_drm_layout layout{}; size_t refs=0; };
 using Key=std::pair<dev_t,ino_t>;
 DrmDevice *drm_;
 int enabled_;
 std::mutex lock_;
 std::map<Key,Entry> buffers_;
 int Decode(buffer_handle_t h,img_drm_layout *v) {
  if(!h || h->version!=sizeof(native_handle_t))return -EINVAL;
  if(enabled_==3 && h->numFds==2 && h->numInts==35)
   return img_drm_decode(h,160,3,v);
  if(enabled_==2 && h->numFds==1 && h->numInts==33)
   return img_drm_decode(h,148,2,v);
  if(enabled_==1 && h->numFds==3 && h->numInts==40)
   return img_drm_decode(h,184,1,v);
  return -ENOTSUP;
 }
 public:
 explicit ImgImporter(DrmDevice *d):drm_(d) {
  char value[PROPERTY_VALUE_MAX];
  property_get("vendor.hwc.img.hidl_abi_verified",value,"0");
  enabled_=img_abi_mode(getenv("IMG_DRM_ABI"),value);
 }
 bool CanImportBuffer(buffer_handle_t h) override {
  img_drm_layout v{};return Decode(h,&v)==0;
 }
 int ImportBuffer(buffer_handle_t h,hwc_drm_bo_t *bo) override {
  img_drm_layout v{};int r=Decode(h,&v);if(r)return r;
  struct stat st{};if(fstat(v.dma_buf_fd,&st))return -errno;
  std::lock_guard<std::mutex> guard(lock_);
  Key key{st.st_dev,st.st_ino};auto i=buffers_.find(key);
  if(i==buffers_.end()) {
   Entry e;e.layout=v;r=img_drm_import(drm_->fd(),&v,&e.buffer);
   if(r){ALOGE("IMG PRIME/AddFB2 failed: %d",r);return r;}
   i=buffers_.emplace(key,e).first;
  } else {
   auto old=i->second.layout;old.dma_buf_fd=v.dma_buf_fd;
   if(memcmp(&old,&v,sizeof(v)))return -EINVAL;
  }
  auto &e=i->second;++e.refs;
  memset(bo,0,sizeof(*bo));bo->width=v.width;bo->height=v.height;
  bo->hal_format=v.hal_format;bo->format=v.format;bo->usage=v.usage;
  bo->pixel_stride=v.pixel_stride;bo->pitches[0]=v.pitch;
  bo->offsets[0]=v.offset;bo->gem_handles[0]=e.buffer.gem_handle;
  bo->fb_id=e.buffer.fb_id;bo->priv=&e;return 0;
 }
 int ReleaseBuffer(hwc_drm_bo_t *bo) override {
  std::lock_guard<std::mutex> guard(lock_);
  for(auto i=buffers_.begin();i!=buffers_.end();++i) {
   if(&i->second!=bo->priv)continue;
   if(!i->second.refs)return -EINVAL;
   if(--i->second.refs==0) {
    int r=img_drm_release(drm_->fd(),&i->second.buffer);
    if(r){ALOGE("IMG release failed: %d",r);return r;}
    buffers_.erase(i);
   }
   memset(bo,0,sizeof(*bo));return 0;
  }
  return -EINVAL;
 }
};
Importer *Importer::CreateInstance(DrmDevice *drm) {
 const char *backend=getenv("IMG_BUFFER_INFO");
 if(backend&&!strcmp(backend,"mapper4"))return new Mapper4Importer(drm);
 return new ImgImporter(drm);
}
std::unique_ptr<Planner> Planner::CreateInstance(DrmDevice *) {
 std::unique_ptr<Planner> p(new Planner);p->AddStage<PlanStageGreedy>();return p;
}
}
