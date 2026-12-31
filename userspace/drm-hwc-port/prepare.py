from pathlib import Path
import shutil
D=Path(__file__).parent;S=D/'upstream';T=D/'candidate'
shutil.copytree(S,T,dirs_exist_ok=True)
for n in ['platformimg.cpp','img_import.c','img_import.h']:shutil.copy2(D/n,T/'platform'/n)
p=T/'drmhwctwo.cpp';s=p.read_text();a=s.index('  size_t avail_planes =',s.index('HWC2::Error DrmHwcTwo::HwcDisplay::ValidateDisplay'));b=s.index('\nHWC2::Error DrmHwcTwo::HwcLayer::SetCursorPosition',a)
s=s[:a]+'''  // Minimal backend: SF owns all rendering; only client target is scanned out.
  // Do not import arbitrary layers or run a test commit before SF provides it.
  if (primary_planes_.empty() && overlay_planes_.empty())
    return HWC2::Error::NoResources;
  for (auto &entry : layers_) {
    auto &layer = entry.second;
    layer.set_validated_type(HWC2::Composition::Client);
    if (layer.sf_type() != HWC2::Composition::Client)
      ++*num_types;
  }
  return *num_types ? HWC2::Error::HasChanges : HWC2::Error::None;
}
''' + s[b:]
s=s.replace('int32_t /*format*/,','int32_t format,',1).replace('  // TODO: Validate format can be handled by either GL or planes','  if (format != HAL_PIXEL_FORMAT_RGBA_8888 &&\n      format != HAL_PIXEL_FORMAT_RGBX_8888 &&\n      format != HAL_PIXEL_FORMAT_BGRA_8888 &&\n      format != HAL_PIXEL_FORMAT_RGB_565)\n    return HWC2::Error::Unsupported;\n\n  // Buffer metadata and actual plane support are checked during presentation.',1)
p.write_text(s)
p=T/'compositor/drmdisplaycompositor.cpp';s=p.read_text();s=s.replace('          ALOGE("Failed to get IN_FENCE_FD property id");\n          break;','          ALOGE("Failed to get IN_FENCE_FD property id");\n          ret = -ENOTSUP;\n          break;',1)
# Do not run post-commit work or publish uninitialized out_fences after add-property failure.
s=s.replace('  if (pset)\n    drmModeAtomicFree(pset);\n\n  if (!test_only', '  if (pset)\n    drmModeAtomicFree(pset);\n  if (ret)\n    return ret;\n\n  if (!test_only',1)
p.write_text(s)
p=T/'Android.bp';s=p.read_text();s+='''
// IMG backend uses existing vendor HIDL composer 2.1 service, VNDK28 build.
cc_library_shared {
    name: "hwcomposer.drm_img",
    defaults: ["hwcomposer.drm_defaults"],
    whole_static_libs: ["drm_hwcomposer"],
    srcs: ["platform/platformimg.cpp", "platform/img_import.c"],
    // Pie GraphicBufferMapper uses full dimensions/usage signature.
}
''';p.write_text(s)
# Keep display selection reproducible when regenerating candidate from upstream.
for n in ['drmdevice.cpp', 'resourcemanager.cpp']:
 shutil.copy2(D/'display-selection'/n,T/'drm'/n)
shutil.copy2(D/'kms_display_select.h',T/'include/kms_display_select.h')
print('prepared candidate; ABI enable property defaults to false')
