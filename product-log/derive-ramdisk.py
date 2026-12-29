#!/usr/bin/env python3
"""Offline derivation only. Copies original first; never accesses a device node."""
from pathlib import Path
import hashlib,json,struct,subprocess,shutil,difflib
D=Path(__file__).resolve().parent;R=D.parent
source=R/'evidence/recovery/lz4/ramdisk.original.cpio'
backup=D/'backup';backup.mkdir(exist_ok=True)
for src in [source,R/'ramdisk.cpio.lz4']:
 dst=backup/src.name
 if dst.exists():assert dst.read_bytes()==src.read_bytes(),str(dst)
 else:shutil.copyfile(src,dst)
data=source.read_bytes()
def parse(data):
 pos=0;items=[]
 while pos+110<=len(data):
  start=pos;h=data[pos:pos+110];assert h[:6] in (b'070701',b'070702')
  v=[int(h[i:i+8],16) for i in range(6,110,8)];ns=v[11];name=data[pos+110:pos+110+ns-1].decode();pos=(pos+110+ns+3)&~3
  payload=data[pos:pos+v[6]];pos=(pos+v[6]+3)&~3
  items.append([name,v,payload,data[start:pos]])
  if name=='TRAILER!!!':break
 return items
items=parse(data);assert len({x[0] for x in items})==len(items)
root={n.lstrip('./'):(n,v,b,raw) for n,v,b,raw in items}
assert b'import /init.rec-logs.rc' not in root['init.rc'][2]
changes={};changes[root['init.rc'][0]]=b'import /init.rec-logs.rc\n'+root['init.rc'][2]
# Remove p38 from TWRP's product and generated product_image ownership.
# Keep the exact original lines commented for review/restoration.
count=0
for name,v,b,raw in items:
 if 'fstab' not in name:continue
 lines=b.decode().splitlines(True);new=[]
 for line in lines:
  if not line.lstrip().startswith('#') and ('/by-name/product ' in line or '/mmcblk0p38 ' in line):
   count+=1;new.append('# rec-logd owns independent p38; original: '+line)
  else:new.append(line)
 if ''.join(new)!=b.decode():changes[name]=''.join(new).encode()
assert count>=1
add={'init.rec-logs.rc':(0o100644,(D/'init.rec-logs.rc').read_bytes()),
     'sbin/rec-logd':(0o100750,(D/'rec-logd').read_bytes()),
     'sbin/rec-log-check.sh':(0o100750,(D/'rec-log-check.sh').read_bytes())}
assert not set(add)&set(root)
def entry(name,v,payload):
 v=v[:];v[6]=len(payload);v[11]=len(name.encode())+1;v[12]=0
 h=b'070701'+''.join(f'{x:08x}' for x in v).encode();a=h+name.encode()+b'\0';a+=b'\0'*((-len(a))%4)
 a+=payload;a+=b'\0'*((-len(a))%4);return a
out=b''
for name,v,b,raw in items:
 if name=='TRAILER!!!':
  for i,(n,(mode,payload)) in enumerate(add.items()):
   values=[0x100000+i,mode,0,0,1,0,0,0,0,0,0,0,0];out+=entry(n,values,payload)
 if name in changes:out+=entry(name,v,changes[name])
 else:out+=raw
out+=b'\0'*((-len(out))%512)
(D/'ramdisk.product-logs.cpio').write_bytes(out)
import lzma
packed=lzma.compress(out,format=lzma.FORMAT_XZ,check=lzma.CHECK_CRC32,filters=[{'id':lzma.FILTER_LZMA2,'dict_size':8*1024*1024,'preset':6}])
(D/'ramdisk.product-logs.cpio.xz').write_bytes(packed)
assert hashlib.sha256(lzma.decompress(packed)).digest()==hashlib.sha256(out).digest()
assert {n.lstrip('./') for n in changes}=={'init.rc','etc/recovery.fstab'}
assert set(add)=={'init.rec-logs.rc','sbin/rec-logd','sbin/rec-log-check.sh'}
# Round-trip archive and unchanged-entry proof; no extraction of untrusted paths.
new={n:(v,b) for n,v,b,raw in parse(out)}
for n,v,b,raw in items:
 if n not in changes:assert new[n]==(v,b),n
assert all(new[n][1]==p for n,(_,p) in add.items())
patch=''
for n,b in changes.items():
 patch+=''.join(difflib.unified_diff(root[n.lstrip('./')][2].decode().splitlines(True),b.decode().splitlines(True),fromfile='a/'+n,tofile='b/'+n))
for n in ['init.rec-logs.rc','sbin/rec-log-check.sh']:
 patch+=''.join(difflib.unified_diff([],add[n][1].decode().splitlines(True),fromfile='/dev/null',tofile='b/'+n))
(D/'ramdisk-product-logs.patch').write_text(patch)
manifest={'original_entries':len(items),'new_entries':len(new),'changed_original_entries':list(changes),'added_entries':list(add),'fstab_rows_disabled':count,'unchanged_entries_verified':len(items)-len(changes),'files':{}}
for p in [*backup.iterdir(),D/'rec-logd',D/'ramdisk.product-logs.cpio',D/'ramdisk.product-logs.cpio.xz']:
 manifest['files'][str(p.relative_to(D))]={'size':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest()}
(D/'ramdisk-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n');print(json.dumps(manifest,indent=2))
