from pathlib import Path
D=Path(__file__).parent/'candidate'
p=D/'include/drmdisplaycompositor.h';s=p.read_text().replace('int ApplyComposition(std::unique_ptr<DrmDisplayComposition> composition);','int ApplyComposition(std::unique_ptr<DrmDisplayComposition> composition,\n                       int *present_fence = nullptr);').replace('  void ApplyFrame(', '  int ApplyFrame(').replace('int status, bool writeback = false);','int status, bool writeback = false, int *present_fence = nullptr);');p.write_text(s)
p=D/'compositor/drmdisplaycompositor.cpp';s=p.read_text();a=s.index('void DrmDisplayCompositor::ApplyFrame(');b=s.index('\nint DrmDisplayCompositor::ApplyComposition',a);q=s[a:b].replace('void DrmDisplayCompositor::ApplyFrame(', 'int DrmDisplayCompositor::ApplyFrame(').replace('bool writeback) {','bool writeback, int *present_fence) {').replace('  if (lock.Lock())\n    return;','  int lock_ret = lock.Lock();\n  if (lock_ret)\n    return lock_ret;').replace('      return;','      return -EAGAIN;').replace('    return;','    return ret;').replace('  ++dump_frames_composited_;','  if (present_fence)\n    *present_fence = composition->take_out_fence();\n  ++dump_frames_composited_;').replace('  vsync_worker_.VSyncControl(!writeback);\n}', '  vsync_worker_.VSyncControl(!writeback);\n  return 0;\n}');s=s[:a]+q+s[b:];s=s.replace('int DrmDisplayCompositor::ApplyComposition(\n    std::unique_ptr<DrmDisplayComposition> composition) {','int DrmDisplayCompositor::ApplyComposition(\n    std::unique_ptr<DrmDisplayComposition> composition, int *present_fence) {').replace('      ApplyFrame(std::move(composition), ret);','      ret = ApplyFrame(std::move(composition), ret, false, present_fence);');p.write_text(s)
p=D/'drmhwctwo.cpp';s=p.read_text().replace('    AddFenceToRetireFence(composition->take_out_fence());\n    ret = compositor_.ApplyComposition(std::move(composition));','    int fence = -1;\n    ret = compositor_.ApplyComposition(std::move(composition), &fence);\n    if (!ret)\n      next_retire_fence_.Set(fence);\n    else if (fence >= 0)\n      close(fence);');s=s.replace('  // The retire fence returned here is for the last frame, so return it and\n  // promote the next retire fence\n  *retire_fence = retire_fence_.Release();\n  retire_fence_ = std::move(next_retire_fence_);','  // Kernel OUT_FENCE_PTR of the commit just submitted.\n  *retire_fence = next_retire_fence_.Release();');s=s.replace('  if (ret == HWC2::Error::BadLayer) {\n    // Can we really have no client or device layers?\n    *retire_fence = -1;\n    return HWC2::Error::None;\n  }\n','');p.write_text(s)
print('present path propagates CommitFrame failures and real current out fence')
p=D/'compositor/drmdisplaycompositor.cpp';s=p.read_text();s=s.replace('''        if (prop_id == 0) {
          ALOGE("Failed to get IN_FENCE_FD property id");
          ret = -ENOTSUP;
          break;
        }
        ret = drmModeAtomicAddProperty(pset, plane->id(), prop_id, fence_fd);
        if (ret < 0) {
          ALOGE("Failed to add IN_FENCE_FD property to pset: %d", ret);
          break;
        }''','''        if (prop_id == 0) {
          // Standard userspace wait fallback; never submit an unsignaled buffer.
          // EINTR is returned as an error too, so total blocking remains bounded.
          if (!test_only && sync_wait(fence_fd, 1000) < 0) {
            ret = -errno;
            ALOGE("Client target acquire wait failed: %d", ret);
            break;
          }
        } else {
          ret = drmModeAtomicAddProperty(pset, plane->id(), prop_id, fence_fd);
          if (ret < 0) {
            ALOGE("Failed to add IN_FENCE_FD property to pset: %d", ret);
            break;
          }
        }''');p.write_text(s)
