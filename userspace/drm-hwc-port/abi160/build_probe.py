from pathlib import Path
import os, subprocess
D=Path(__file__).resolve().parents[1]
# Reuse existing NDK28 flags, captured ABI libraries and output directory.
__file__=str(D/'build.py')
exec((D/'build.py').read_text().split("src=[D/'candidate/drmhwctwo.cpp']")[0])
subprocess.run([cc,*flags,'-c',str(D/'img_import.c'),'-o',str(O/'img_import.o')],check=True)
subprocess.run([cxx,*flags,'-std=c++14',str(D/'allocator_probe.cpp'),str(O/'img_import.o'),'-nostdlib++','-Wl,--no-undefined','-L'+str(D/'device-libs'),'-l:libui.so','-l:libutils.so','-l:libc++.so','-l:libdrm.so','-ldl','-o',str(O/'allocator_probe')],check=True)
# Compile only changed HWC importer object; never deploy/open HWC.
subprocess.run([cxx,*flags,'-std=c++14','-c',str(D/'platformimg.cpp'),'-o',str(O/'platformimg-abi160.o')],check=True)
subprocess.run([cc,*flags,str(D/'drm_diag.c'),'-L'+str(D/'device-libs'),'-l:libdrm.so','-o',str(O/'drm_diag')],check=True)
print('BUILT probe + diagnostic + importer object only; ABI160 import disabled')
