from pathlib import Path
import subprocess
D=Path(__file__).resolve().parents[1]
__file__=str(D/'build.py')
exec((D/'build.py').read_text().split("src=[D/'candidate/drmhwctwo.cpp']")[0])
subprocess.run([cc,*flags,str(D/'preload_check.c'),'-L'+str(D/'device-libs'),'-l:libhardware.so','-ldl','-o',str(O/'preload_check')],check=True)
