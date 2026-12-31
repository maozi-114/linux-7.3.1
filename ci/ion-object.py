from pathlib import Path
import os,shlex,subprocess,hashlib,json
R=Path(os.environ['GITHUB_WORKSPACE']);O=R/'out';D=R/'dsh-out';D.mkdir(exist_ok=True)
expected='215b6776fac63cd07f614095d1e501ad983324ed22a0a9c2940938e09d2ad39c'
assert hashlib.sha256((O/'.config').read_bytes()).hexdigest()==expected
assert (O/'vmlinux').stat().st_size>0
assert (O/'arch/arm64/boot/Image').stat().st_size>0
cmdfile=O/'drivers/gpu/pvr/kernel/drivers/staging/imgtec/.pvr_drm.o.cmd'
line=cmdfile.read_text().splitlines()[0].split(' := ',1)[1]
a=shlex.split(line)
# Keep the restored compiler/include/config/optimization arguments, change only TU.
a=a[:a.index('-c')]
a=[x for x in a if not x.startswith(('-Wp,-MMD,','-DKBUILD_','-D__KBUILD_MODNAME=','-DPVR_','-DWINDOW_SYSTEM='))]
# pvr flags may inject its generated config; prefer non-PVR object command.
for candidate in ['drivers/dma-buf/.dma-buf.o.cmd','drivers/clk/sprd/.sharkl5-clk.o.cmd']:
 p=O/candidate
 if p.exists():
  a=shlex.split(p.read_text().splitlines()[0].split(' := ',1)[1]);a=a[:a.index('-c')]
  a=[x for x in a if not x.startswith(('-Wp,-MMD,','-DKBUILD_','-D__KBUILD_MODNAME='))];break
else:raise RuntimeError('missing generic restored object command; no rebuild fallback')
# Saved Kbuild commands execute in out; compiler remains ccache clang.
if a[0]!='ccache':a=['ccache']+a
src=R/'drivers/dma-buf/ion_compat.c'
a+=['-DKBUILD_MODFILE="drivers/dma-buf/ion_compat"','-DKBUILD_MODNAME="sprd_ion_compat"','-DKBUILD_BASENAME="ion_compat"','-c',str(src),'-o',str(D/'ion_compat.o')]
(D/'object-command.json').write_text(json.dumps(a,indent=2))
r=subprocess.run(a,cwd=O,capture_output=True,text=True);(D/'object-build.log').write_text(r.stdout+r.stderr)
assert hashlib.sha256((O/'.config').read_bytes()).hexdigest()==expected
(D/'config.sha256').write_text(expected+'\n');print(r.stdout,r.stderr);raise SystemExit(r.returncode)
