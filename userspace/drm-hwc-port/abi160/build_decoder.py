from pathlib import Path
import os,subprocess
D=Path(__file__).resolve().parents[1]
__file__=str(D/'build.py')
exec((D/'build.py').read_text().split("src=[D/'candidate/drmhwctwo.cpp']")[0])
for src,compiler,target in [('img_import.c',cc,'img_import160.o'),('platformimg.cpp',cxx,'platformimg160.o')]:
 subprocess.run([compiler,*flags,*(['-std=c++14'] if src.endswith('cpp') else []),'-c',str(D/src),'-o',str(O/target)],check=True)
print('BUILT ONLY img_import160.o + platformimg160.o; no probe/HWC link/deploy')
