from pathlib import Path
import subprocess,tarfile,hashlib,json
D=Path(__file__).resolve().parents[1]
__file__=str(D/'build.py')
exec((D/'build.py').read_text().split("src=[D/'candidate/drmhwctwo.cpp']")[0])
# Restore verified objects from the exact currently deployed build, never kernel.
with tarfile.open(D/'fix25/objects.tar.gz') as t:t.extractall(O)
subprocess.run([cxx,*flags,'-std=c++14','-c',str(D/'candidate/drm/resourcemanager.cpp'),'-o',str(O/'resourcemanager.o')],check=True)
objects=json.loads((D/'fix25/objects.json').read_text())
subprocess.run([cxx,'-shared','-nostdlib++','-Wl,--no-undefined','-Wl,-soname,hwcomposer.drm_img.so',*[str(O/n) for n in objects],'-L'+str(D/'device-libs'),'-Wl,--no-as-needed',*['-l:lib'+n+'.so' for n in ['ui','utils','cutils','hardware','sync','log','drm','c++']],'-o',str(O/'hwcomposer.drm_img.so')],check=True)
subprocess.run([cc,*flags,str(D/'fix25/probe.c'),'-ldl','-o',str(O/'preload_check')],check=True)
subprocess.run([str(tool/'llvm-readelf'),'-d','-Ws',str(O/'hwcomposer.drm_img.so')],stdout=(O/'elf.txt').open('w'),check=True)
p=O/'hwcomposer.drm_img.so';print('HWC_SHA256',hashlib.sha256(p.read_bytes()).hexdigest(),p.stat().st_size)
print('ONLY resourcemanager.o + diagnostic probe compiled; existing HWC objects reused; no kernel commands')
