/*
 * Copyright (C) 2018 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#define LOG_TAG "hwc-resource-manager"

#include "resourcemanager.h"

#include <cutils/properties.h>
#include <log/log.h>
#include <sstream>
#include <string>
#include "kms_display_select.h"

namespace android {

ResourceManager::ResourceManager() : num_displays_(0), gralloc_(NULL) {
}

int ResourceManager::Init() {
  char path_pattern[PROPERTY_VALUE_MAX];
  // Empty/default and legacy card% both discover actual primary nodes.
  // Explicit paths still pass the same sysfs + driver + KMS route checks.
  property_get("hwc.drm.device", path_pattern, "");
  int ret = -ENODEV;
  if (path_pattern[0] && strcmp(path_pattern, "/dev/dri/card%")) {
    ret = AddDrmDevice(std::string(path_pattern));
  } else {
    glob_t paths{};
    if (!glob("/dev/dri/card[0-9]*", 0, nullptr, &paths)) {
      for (size_t i = 0; i < paths.gl_pathc; ++i) {
        if (!kms_display_sysfs(paths.gl_pathv[i]))
          continue;
        ret = AddDrmDevice(paths.gl_pathv[i]);
        if (!ret && num_displays_)
          break;
      }
    }
    globfree(&paths);
  }

  if (!num_displays_) {
    ALOGE("Failed to initialize any displays");
    return ret ? ret : -ENODEV;
  }

  // IMG imports mapper-owned dma-bufs directly; it never uses a legacy
  // gralloc_module_t. In a RTLD_LOCAL HWC, the process selector may not see
  // libhardware through RTLD_NEXT. Do not load an unused legacy HAL here.
  ALOGI("IMG resource initialization complete: %u displays", num_displays_);
  return 0;
}

int ResourceManager::AddDrmDevice(std::string path) {
  std::unique_ptr<DrmDevice> drm = std::make_unique<DrmDevice>();
  int displays_added, ret;
  std::tie(ret, displays_added) = drm->Init(path.c_str(), num_displays_);
  if (ret)
    return ret;
  std::shared_ptr<Importer> importer;
  importer.reset(Importer::CreateInstance(drm.get()));
  if (!importer) {
    ALOGE("Failed to create importer instance");
    return -ENODEV;
  }
  importers_.push_back(importer);
  drms_.push_back(std::move(drm));
  num_displays_ += displays_added;
  return ret;
}

DrmConnector *ResourceManager::AvailableWritebackConnector(int display) {
  DrmDevice *drm_device = GetDrmDevice(display);
  DrmConnector *writeback_conn = NULL;
  if (drm_device) {
    writeback_conn = drm_device->AvailableWritebackConnector(display);
    if (writeback_conn)
      return writeback_conn;
  }
  for (auto &drm : drms_) {
    if (drm.get() == drm_device)
      continue;
    writeback_conn = drm->AvailableWritebackConnector(display);
    if (writeback_conn)
      return writeback_conn;
  }
  return writeback_conn;
}

DrmDevice *ResourceManager::GetDrmDevice(int display) {
  for (auto &drm : drms_) {
    if (drm->HandlesDisplay(display))
      return drm.get();
  }
  return NULL;
}

std::shared_ptr<Importer> ResourceManager::GetImporter(int display) {
  for (unsigned int i = 0; i < drms_.size(); i++) {
    if (drms_[i]->HandlesDisplay(display))
      return importers_[i];
  }
  return NULL;
}

const gralloc_module_t *ResourceManager::gralloc() {
  return gralloc_;
}
}  // namespace android
