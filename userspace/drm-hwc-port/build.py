from pathlib import Path
import os,subprocess,json
D=Path(__file__).parent;O=D/'out';O.mkdir(exist_ok=True)
ndk=Path(os.environ['ANDROID_NDK_HOME']);tool=ndk/'toolchains/llvm/prebuilt/linux-x86_64/bin'
cc=str(tool/'aarch64-linux-android28-clang');cxx=cc+'++'
H=D/'android-headers';inc=[D,D/'candidate/include',D/'candidate/platform',Path('/usr/include/libdrm')]
for p in H.rglob('include'):
 if p.is_dir():inc.append(p)
flags=['-fPIC','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-missing-field-initializers','-DANDROID','-DHWC2_USE_CPP11','-DHWC2_INCLUDE_STRINGIFICATION','-D_LIBCPP_ABI_NAMESPACE=__1']
for p in inc:flags+=['-I'+str(p)]
# libdrm's legacy <drm/drm_fourcc.h> include convention.
shim=O/'include/drm';shim.mkdir(parents=True,exist_ok=True)
for p in Path('/usr/include/libdrm').glob('*.h'):
 q=shim/p.name
 if not q.exists():q.symlink_to(p)
for name in ['xf86drm.h','xf86drmMode.h']:
 q=O/'include'/name
 if not q.exists():q.symlink_to(Path('/usr/include')/name)
flags+=['-I'+str(O/'include')]
src=[D/'candidate/drmhwctwo.cpp']
for folder in ['compositor','drm','utils']:src+=sorted((D/'candidate'/folder).glob('*.cpp'))
src += [D/'candidate/platform/platform.cpp',D/'candidate/platform/platformimg.cpp',D/'candidate/platform/img_import.c']
objects=[]
for p in src:
 q=O/(p.stem+'.o');cmd=[cc if p.suffix=='.c' else cxx,*flags]
 if p.suffix!='.c':cmd+=['-std=c++14']
 cmd+=['-c',str(p),'-o',str(q)];print(p.name,flush=True);subprocess.run(cmd,check=True);objects.append(str(q))
libs=['ui','utils','cutils','hardware','sync','log','drm']
cmd=[cxx,'-shared','-nostdlib++','-Wl,--no-undefined','-Wl,-soname,hwcomposer.drm_img.so',*objects,'-L'+str(D/'device-libs'),'-Wl,--no-as-needed']
cmd+=['-l:'+('lib'+n+'.so') for n in libs];cmd+=['-l:libc++.so','-o',str(O/'hwcomposer.drm_img.so')]
subprocess.run(cmd,check=True)
subprocess.run([str(tool/'llvm-readelf'),'-d','-Ws',str(O/'hwcomposer.drm_img.so')],stdout=(O/'elf.txt').open('w'),check=True)
print('BUILT',O/'hwcomposer.drm_img.so')
probe=[cxx,*flags,'-std=c++14',str(D/'allocator_probe.cpp'),str(O/'img_import.o'),'-nostdlib++','-Wl,--no-undefined','-L'+str(D/'device-libs'),'-l:libui.so','-l:libutils.so','-l:libc++.so','-l:libdrm.so','-ldl','-o',str(O/'allocator_probe')]
subprocess.run(probe,check=True)
subprocess.run([cc,*flags,str(D/'drm_diag.c'),'-L'+str(D/'device-libs'),'-l:libdrm.so','-o',str(O/'drm_diag')],check=True)
subprocess.run([cc,*flags,'-shared','-Wl,--no-undefined',str(D/'service_select.c'),'-ldl','-o',str(O/'libdrm_hwc_select.so')],check=True)
