from pathlib import Path
import subprocess,tempfile
D=Path(__file__).parent
source=r'''
#define main logger_main
#include "rec-logd.c"
#undef main
#include <assert.h>
int main(void){
 char path[]="/tmp/rec-log-raw-test-XXXXXX";int fd=mkstemp(path);assert(fd>=0);unlink(path);
 assert(!ftruncate(fd,2*SLOT));
 char h[HEADER]={0};unsigned long long seq=0;
 assert(!valid_header(h,&seq));
 snprintf(h,sizeof(h),"RECLOG-RAW v1\nsequence=42\n");assert(valid_header(h,&seq)&&seq==42);
 assert(!put_at(fd,h,sizeof(h),SLOT));
 assert(!put_at(fd,"a",1,2*SLOT-1));
 assert(put_at(fd,"ab",2,2*SLOT-1)<0);
 assert(put_at(fd,"a",1,2*SLOT+1)<0);
 char b[HEADER];assert(pread(fd,b,HEADER,SLOT)==HEADER&&!memcmp(h,b,HEADER));
 assert(pread(fd,b,HEADER,0)==HEADER);for(int i=0;i<HEADER;i++)assert(!b[i]);
 close(fd);return 0;
}
'''
with tempfile.TemporaryDirectory() as td:
 p=Path(td);(p/'test.c').write_text(source)
 subprocess.run(['gcc','-Os','-Wall','-Wextra','-Werror','-I',str(D),str(p/'test.c'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
print('PASS regular sparse file only: raw header, slot isolation and 100MiB boundary rejection; no block device accessed')
for a in ['--check','--write-verify']:
 r=subprocess.run([str(D/'rec-logd'),a],capture_output=True,text=True);assert r.returncode==1;print(a,r.stdout.strip(),r.stderr.strip())
