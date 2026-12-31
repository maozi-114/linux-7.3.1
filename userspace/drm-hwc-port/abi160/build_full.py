from pathlib import Path
import subprocess,hashlib,json
D=Path(__file__).resolve().parents[1]
print('USERSPACE ONLY: existing r23c toolchain/cache; no kernel commands',flush=True)
subprocess.run(['python3',str(D/'build.py')],check=True)
subprocess.run(['python3',str(D/'abi160/build_prime_probe.py')],check=True)
manifest={}
for n in ['hwcomposer.drm_img.so','libdrm_hwc_select.so','allocator_probe-final','drm_diag']:
 p=D/'out'/n;manifest[n]={'size':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest()}
(D/'out/full-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print(json.dumps(manifest,indent=2))
