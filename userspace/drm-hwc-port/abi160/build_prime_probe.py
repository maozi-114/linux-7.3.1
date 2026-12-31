from pathlib import Path
import subprocess,hashlib,json
D=Path(__file__).resolve().parents[1]
__file__=str(D/'build.py')
exec((D/'build.py').read_text().split("src=[D/'candidate/drmhwctwo.cpp']")[0])
cmds=[
 [cc,*flags,'-c',str(D/'img_import.c'),'-o',str(O/'img_import160.o')],
 [cxx,*flags,'-std=c++14','-c',str(D/'allocator_probe.cpp'),'-o',str(O/'allocator_probe160.o')],
 [cxx,str(O/'allocator_probe160.o'),str(O/'img_import160.o'),'-nostdlib++','-Wl,--no-undefined','-L'+str(D/'device-libs'),'-l:libui.so','-l:libutils.so','-l:libc++.so','-l:libdrm.so','-ldl','-o',str(O/'allocator_probe-final')]]
for cmd in cmds:
 print(' '.join(cmd),flush=True);subprocess.run(cmd,check=True)
manifest={'scope':'only allocator probe + decoder objects, no HWC/kernel build','files':{}}
for n in ['allocator_probe-final','allocator_probe160.o','img_import160.o']:
 b=(O/n).read_bytes();manifest['files'][n]={'size':len(b),'sha256':hashlib.sha256(b).hexdigest()}
(O/'prime-probe-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print(json.dumps(manifest,indent=2))
