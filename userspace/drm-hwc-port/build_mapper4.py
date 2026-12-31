"""Build ABI-isolated Mapper4 bridge using pinned, exported VNDK30 headers."""
from pathlib import Path
import os, subprocess, hashlib, json
D=Path(__file__).resolve().parent
sdk=Path(os.environ['VNDK30_SDK'])
headers=sdk/'arm64/include'
libs=sdk/'arm64/arch-arm64-armv8-a/shared/vndk-sp'
assert (headers/'frameworks/native/libs/gralloc/types/include/gralloctypes/Gralloc4.h').is_file()
assert (libs/'android.hardware.graphics.mapper@4.0.so').is_file()
tool=Path(os.environ['ANDROID_NDK_HOME'])/'toolchains/llvm/prebuilt/linux-x86_64/bin'
cxx=tool/'aarch64-linux-android30-clang++'
out=D/'out'
out.mkdir(exist_ok=True)
subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-I/usr/include/libdrm','-I'+str(D/'candidate/platform'),str(D/'abi160/test_mapper4_format.c'),'-o',str(out/'test-mapper4-format')],check=True)
subprocess.run([str(out/'test-mapper4-format')],check=True)
# Include actual exported headers; generated HIDL and stable AIDL types stay intact.
roots=set()
for h in headers.rglob('*.h'):
    parts=h.relative_to(headers).parts
    # Use the NDK's coherent libc++/Bionic toolchain headers, not SDK copies.
    if parts[:2] in [('external','libcxx'),('external','libcxxabi'),('bionic','libc')]:
        continue
    for marker in ('include','include_vndk','include_ndk','include_cpp','gen'):
        if marker in parts:
            roots.add(headers.joinpath(*parts[:parts.index(marker)+1]))
# ui/include_vndk is preferred, matching the VNDK30 libui contract.
ordered=sorted(roots,key=lambda p:(0 if 'include_vndk' in p.parts else 1,str(p)))
flags=['-std=c++17','-fPIC','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
       '-Wno-deprecated-declarations','-DANDROID','-D_LIBCPP_ABI_NAMESPACE=__1',
       '-I'+str(D/'candidate/platform'),'-I/usr/include/libdrm']
flags += ['-I'+str(p) for p in ordered]
cmd=[str(cxx),*flags,'-shared','-Wl,--no-undefined','-Wl,-soname,libhwc_mapper4_bridge.so',
     str(D/'candidate/platform/mapper4_bridge.cpp'),'-L'+str(libs),
     '-L'+str(D/'device-libs'),'-Wl,--no-as-needed',
     '-l:android.hardware.graphics.mapper@4.0.so','-l:libgralloctypes.so',
     '-l:libhidlbase.so','-l:libutils.so','-l:libcutils.so','-l:liblog.so','-l:libhardware.so',
     '-nostdlib++','-l:libc++.so','-o',str(out/'libhwc_mapper4_bridge.so')]
print('Build Mapper4 bridge with actual VNDK30 exported headers',flush=True)
subprocess.run(cmd,check=True)
manifest={}
for name in ['libhwc_mapper4_bridge.so','hwcomposer.drm_img.so']:
    p=out/name
    manifest[name]={'size':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest()}
(out/'mapper4-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print(json.dumps(manifest,indent=2),flush=True)
