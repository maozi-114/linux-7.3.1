from pathlib import Path
import subprocess,tarfile,hashlib,json
D=Path(__file__).resolve().parents[1]
__file__=str(D/'build.py')
exec((D/'build.py').read_text().split("src=[D/'candidate/drmhwctwo.cpp']")[0])
# Restore verified objects from the exact currently deployed build, never kernel.
with tarfile.open(D/'fix25/objects.tar.gz') as t:t.extractall(O)
# Regression varies usage independently of layout; protected content remains unsupported.
subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-I/usr/include/libdrm','-I'+str(D),str(D/'abi160/test160.c'),'-o',str(O/'test160-host')],check=True)
subprocess.run([str(O/'test160-host')],check=True)
subprocess.run([cxx,*flags,'-std=c++14','-c',str(D/'candidate/drm/resourcemanager.cpp'),'-o',str(O/'resourcemanager.o')],check=True)
# The archived img_import.o predates this usage fix; replace it before linking.
subprocess.run([cc,*flags,'-c',str(D/'candidate/platform/img_import.c'),'-o',str(O/'img_import.o')],check=True)
objects=json.loads((D/'fix25/objects.json').read_text())
subprocess.run([cxx,'-shared','-nostdlib++','-Wl,--no-undefined','-Wl,-soname,hwcomposer.drm_img.so',*[str(O/n) for n in objects],'-L'+str(D/'device-libs'),'-Wl,--no-as-needed',*['-l:lib'+n+'.so' for n in ['ui','utils','cutils','hardware','sync','log','drm','c++']],'-o',str(O/'hwcomposer.drm_img.so')],check=True)
subprocess.run([cc,*flags,str(D/'fix25/probe.c'),'-ldl','-o',str(O/'preload_check')],check=True)
subprocess.run([str(tool/'llvm-readelf'),'-d','-Ws',str(O/'hwcomposer.drm_img.so')],stdout=(O/'elf.txt').open('w'),check=True)
p=O/'hwcomposer.drm_img.so';print('HWC_SHA256',hashlib.sha256(p.read_bytes()).hexdigest(),p.stat().st_size)
print('ONLY resourcemanager.o + img_import.o + diagnostic probe compiled; other HWC objects reused; host decoder regression passed; no kernel commands')
