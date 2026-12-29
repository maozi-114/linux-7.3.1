/* SPDX-License-Identifier: GPL-2.0-only
 * Standalone early recovery logger. No Android/vendor/shared-library dependency.
 * Only verified p38 is used as raw text; no filesystem mount or formatting.
 */
#define _GNU_SOURCE
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/sysmacros.h>
#include <sys/utsname.h>
#include <sys/statvfs.h>
#include <sys/klog.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <linux/fs.h>
#include <sys/wait.h>

#define RAM "/dev/rec-log-ram"
#define ROOT "/rec-logs"
#define NODE "/dev/block/mmcblk0p38"
#define LIMIT (2*1024*1024)
static char dest[512]=RAM;
static int persistent, attempts;
static volatile sig_atomic_t stop;
static int heartbeat=-1;

static const char *reason="waiting for verified p38";
static void stopped(int sig) { (void)sig; stop=1; }
static int write_all(int fd,const void *buf,size_t n) {
 const char *p=buf;
 while(n) { ssize_t k=write(fd,p,n); if(k<0 && errno==EINTR)continue; if(k<=0)return -1;p+=k;n-=k; }
 return 0;
}
static int text(const char *path,char *buf,size_t n) {
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW); if(fd<0)return -1;
 ssize_t k=read(fd,buf,n-1);close(fd);if(k<0)return -1;buf[k]=0;
 while(k>0 && (buf[k-1]=='\n'||buf[k-1]=='\r'))buf[--k]=0;
 return 0;
}
static int equals(const char *path,const char *value) {char b[4096];return !text(path,b,sizeof(b))&&!strcmp(b,value);}
static int file_write(const char *path,const void *buf,size_t n) {
 int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);
 if(fd<0)return -1;
 int r=write_all(fd,buf,n);close(fd);return r;
}
static int append(const char *name,const void *buf,size_t n) {
 char path[768],old[800];struct stat st;
 snprintf(path,sizeof(path),"%s/%s",dest,name);
 if(!lstat(path,&st)&&(!S_ISREG(st.st_mode)||st.st_nlink!=1))return -1;
 if(!lstat(path,&st)&&st.st_size+(off_t)n>LIMIT) {
  snprintf(old,sizeof(old),"%s.1",path);unlink(old);if(rename(path,old))return -1;
 }
 int fd=open(path,O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC|O_NOFOLLOW,0600);
 if(fd<0)return -1;
 int r=write_all(fd,buf,n);close(fd);return r;
}
static void status(void) {
 char b[2048],u[128]="unknown",path[768];struct utsname v;uname(&v);text("/proc/uptime",u,sizeof(u));
 int n=snprintf(b,sizeof(b),"mode=%s\nreason=%s\nkernel=%s %s\nuptime=%s\nidentity_attempts=%d\n",
 persistent?"p38-raw":"RAM-only",reason,v.release,v.version,u,attempts);
 snprintf(path,sizeof(path),"%s/status.txt",RAM);file_write(path,b,(size_t)n);
 if(persistent){snprintf(path,sizeof(path),"%s/status.txt",dest);file_write(path,b,(size_t)n);}
}
static int copy(const char *from,const char *to,size_t max) {
 char b[16384];int in=open(from,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(in<0)return -1;
 struct stat st;if(fstat(in,&st)||!S_ISREG(st.st_mode)){close(in);return -1;}
 off_t start=st.st_size>(off_t)max?st.st_size-(off_t)max:0;lseek(in,start,SEEK_SET);
 int out=open(to,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC|O_NOFOLLOW,0600);if(out<0){close(in);return -1;}
 ssize_t n;size_t total=0;int r=0;
 while(total<max&&(n=read(in,b,sizeof(b)<max-total?sizeof(b):max-total))>0){if(write_all(out,b,(size_t)n)){r=-1;break;}total+=(size_t)n;}
 close(in);close(out);return r;
}
static void snapshot(const char *src,const char *name) {
 char path[768];snprintf(path,sizeof(path),"%s/%s",dest,name);copy(src,path,LIMIT);
}
/* Check the actual mounted device ID, independent of by-name spelling. */
static int already_mounted(dev_t dev) {
 FILE *f=fopen("/proc/self/mountinfo","re");if(!f)return -1;
 char line[8192];unsigned int ma,mi;int found=0;
 while(fgets(line,sizeof(line),f))if(sscanf(line,"%*u %*u %u:%u",&ma,&mi)==2&&ma==major(dev)&&mi==minor(dev)){found=1;break;}
 fclose(f);return found;
}
/* These checks run before mount(2), which may replay the ext4 journal. */
static int identity(dev_t *dev, int require_unmounted) {
 char b[4096];struct stat node;struct utsname v;uname(&v);
 if(strncmp(v.release,"7.3",3)){reason="kernel is not requested 7.3 candidate; RAM only";return -1;}
 if(!equals("/sys/class/block/mmcblk0/size","122142720")){reason="mmcblk0 capacity absent/zero/mismatch";return -1;}
 if(!equals("/sys/class/block/mmcblk0/device/cid","13014e53304a394e3810168b749dc600")){reason="CID absent/mismatch";return -1;}
 if(!equals("/sys/class/block/mmcblk0p38/partition","38")||
    !equals("/sys/class/block/mmcblk0p38/start","9793536")||
    !equals("/sys/class/block/mmcblk0p38/size","204800")){reason="p38 partition/start/size mismatch";return -1;}
 if(text("/sys/class/block/mmcblk0p38/uevent",b,sizeof(b))){reason="p38 uevent missing";return -1;}
 char *p=strstr(b,"PARTNAME=product");if(!p||(p!=b&&p[-1]!='\n')||(p[sizeof("PARTNAME=product")-1]&&p[sizeof("PARTNAME=product")-1]!='\n')){reason="p38 PARTNAME mismatch";return -1;}
 if(lstat(NODE,&node)||!S_ISBLK(node.st_mode)){reason="p38 block node absent/invalid";return -1;}
 snprintf(b,sizeof(b),"%u:%u",major(node.st_rdev),minor(node.st_rdev));
 if(!equals("/sys/class/block/mmcblk0p38/dev",b)){reason="p38 node/sysfs device ID mismatch";return -1;}
 *dev=node.st_rdev;
 if(require_unmounted && already_mounted(*dev)!=0){reason="p38 already mounted or mountinfo unreadable";return -1;}
 int fd=open(NODE,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0){reason="p38 read open failed";return -1;}
 uint64_t bytes=0;unsigned char sample[4096];
 if(ioctl(fd,BLKGETSIZE64,&bytes)||bytes!=104857600||pread(fd,sample,sizeof(sample),0)!=sizeof(sample)){close(fd);reason="p38 size/read chain verification failed";return -1;}
 close(fd);
 if(!equals("/sys/class/block/mmcblk0/ro","0")||!equals("/sys/class/block/mmcblk0p38/ro","0")){
  reason="MMC is read-only; no setrw override";return -1;
 }
 return 0;
}
static void identity_snapshot(void) {
 const char *paths[]={"/sys/class/block/mmcblk0/size","/sys/class/block/mmcblk0/device/cid",
 "/sys/class/block/mmcblk0p38/uevent","/sys/class/block/mmcblk0p38/start","/sys/class/block/mmcblk0p38/size"};
 char path[768],b[4096];snprintf(path,sizeof(path),"%s/identity-before-mount.txt",RAM);
 int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);if(fd<0)return;
 for(size_t i=0;i<sizeof(paths)/sizeof(paths[0]);i++){
  if(text(paths[i],b,sizeof(b)))strcpy(b,"unavailable");
  dprintf(fd,"%s=%s\n",paths[i],b);
 }close(fd);
}
/* Raw layout: two 50MiB slots, each a 4096B ASCII header followed by text.
 * New boot overwrites the older slot. Append-only within one boot; full stops.
 * Headers are publication records, not an atomicity or power-loss guarantee. */
#define SLOT (50ULL*1024*1024)
#define HEADER 4096
static int put_at(int fd,const void *data,size_t n,uint64_t off){
 if(off>2*SLOT||n>2*SLOT-off)return -1;
 const char *p=data;while(n){ssize_t k=pwrite(fd,p,n,(off_t)off);if(k<0&&errno==EINTR)continue;if(k<=0)return -1;p+=k;n-=k;off+=(size_t)k;}return 0;
}
static int valid_header(const char *b,unsigned long long *seq){
 return !strncmp(b,"RECLOG-RAW v1\n",14)&&sscanf(b+14,"sequence=%llu",seq)==1&&*seq<0x7fffffffffffffffULL;
}
static int raw_worker(void){
 dev_t dev;int fd=-1;uint64_t base=0,used=0;unsigned long long seq=0,q[2]={0,0};
 char boot[80],head[HEADER],old[2][HEADER+1],buf[16384];struct utsname u;uname(&u);
 for(int i=0;i<30&&!stop;i++){
  attempts++;identity_snapshot();if(!identity(&dev,1))break;
  status();write(heartbeat,".",1);poll(NULL,0,2000);
 }
 if(identity(&dev,1)){status();return 1;}
 if(text("/proc/sys/kernel/random/boot_id",boot,sizeof(boot)))return 1;
 for(char *p=boot;*p;p++)if(!((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f')||*p=='-'))return 1;
 fd=open(NODE,O_RDWR|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return 1;
 struct stat st;uint64_t bytes=0;
 if(fstat(fd,&st)||!S_ISBLK(st.st_mode)||st.st_rdev!=dev||ioctl(fd,BLKGETSIZE64,&bytes)||bytes!=2*SLOT||already_mounted(dev)!=0){close(fd);return 1;}
 for(int i=0;i<2;i++){memset(old[i],0,sizeof(old[i]));if(pread(fd,old[i],HEADER,(off_t)(i*SLOT))!=HEADER){close(fd);return 1;}if(!valid_header(old[i],&q[i]))q[i]=0;}
 base=q[0]<=q[1]?0:SLOT;seq=(q[0]>q[1]?q[0]:q[1])+1;
 persistent=1;reason="raw p38 identity verified; bounded append-only slot";status();
 /* Invalidate selected old slot before replacing any payload. */
 memset(head,0,sizeof(head));if(put_at(fd,head,sizeof(head),base)||fdatasync(fd))goto fail;
 const char *names[]={"kernel-version.txt","identity-before-mount.txt","initial-dmesg.txt","dmesg.log.1","dmesg.log","dmesg-fallback.txt","recovery.log","uptime.txt"};
 time_t last=0;
 while(!stop){
  write(heartbeat,".",1);struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
  if(ts.tv_sec-last<5){poll(NULL,0,250);continue;}last=ts.tv_sec;
  /* Repeated bounded snapshots are explicitly delimited; do not imply lossless streaming. */
  snapshot("/tmp/recovery.log","recovery.log");snapshot("/proc/uptime","uptime.txt");
  for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++){
   char path[768],tag[256];snprintf(path,sizeof(path),RAM "/%s",names[i]);
   int in=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(in<0)continue;
   if(fstat(in,&st)||!S_ISREG(st.st_mode)){close(in);continue;}
   int n=snprintf(tag,sizeof(tag),"\n--- snapshot uptime=%ld source=%s ---\n",(long)ts.tv_sec,names[i]);
   if(used+(size_t)n>SLOT-HEADER){close(in);goto full;}
   if(put_at(fd,tag,(size_t)n,base+HEADER+used)){close(in);goto fail;}used+=(size_t)n;
   size_t cap=!strcmp(names[i],"initial-dmesg.txt")?8*1024*1024:LIMIT;
   while(cap){ssize_t k=read(in,buf,sizeof(buf)<cap?sizeof(buf):cap);if(k<=0)break;
    if(used+(size_t)k>SLOT-HEADER){close(in);goto full;}
    if(put_at(fd,buf,(size_t)k,base+HEADER+used)){close(in);goto fail;}used+=(size_t)k;cap-=(size_t)k;
   }close(in);
  }
  /* Flush data first, then publish bounded length/sequence in text header. */
  if(fdatasync(fd))goto fail;
  memset(head,0,sizeof(head));snprintf(head,sizeof(head),"RECLOG-RAW v1\nsequence=%llu\nslot_offset=%llu\ntext_offset=4096\nvalid_length=%llu\nkernel=%s %s\nboot_id=%s\npolicy=older-slot-replaced-on-boot;append-only;stop-when-full\n",seq,(unsigned long long)base,(unsigned long long)used,u.release,u.version,boot);
  if(put_at(fd,head,sizeof(head),base)||fdatasync(fd))goto fail;
 }
 close(fd);return 0;
 full: reason="raw slot full; stopped without wrap; RAM collection continues";persistent=0;status();close(fd);return 0;
 fail: reason="raw IO failure; RAM collection continues; no retry";persistent=0;status();close(fd);return 1;
}
int main(int argc,char **argv) {
 if(argc==2&&!strcmp(argv[1],"--write-verify")){fprintf(stderr,"REFUSE: raw mode has no file write test\n");return 1;}
 /* Read-only CLI is useful for later target review; never mounts or writes p38. */
 if(argc==2&&!strcmp(argv[1],"--check")){
  dev_t dev;int r=identity(&dev,0);printf("%s: %s\n",r?"REFUSE":"MATCH",r?reason:"CID/capacity/p38/block read identity verified");return r?1:0;
 }
 umask(0077);signal(SIGPIPE,SIG_IGN);signal(SIGTERM,stopped);signal(SIGINT,stopped);
 if(mkdir(RAM,0700)&&errno!=EEXIST)return 1;
 struct stat st;if(lstat(RAM,&st)||!S_ISDIR(st.st_mode))return 1;
 snapshot("/proc/version","kernel-version.txt");
 /* klogctl READ_ALL is non-destructive and includes the retained boot ring. */
 int len=klogctl(10,NULL,0);if(len>0&&len<=8*1024*1024){
  char *b=malloc((size_t)len+1);if(b){int n=klogctl(3,b,len);if(n>0){char p[768];snprintf(p,sizeof(p),"%s/initial-dmesg.txt",RAM);file_write(p,b,(size_t)n);}free(b);}
 }
 /* The collector owns bounded RAM files. A single disposable worker owns
  * all block IO, mount, recovery.log sampling and syncfs. No worker restart:
  * even an uninterruptible MMC operation cannot accumulate processes. */
 int hb[2];if(pipe2(hb,O_NONBLOCK|O_CLOEXEC))return 1;
 pid_t worker=fork();if(worker<0)return 1;
 if(worker>0){
  close(hb[1]);
  int kmsg=open("/dev/kmsg",O_RDONLY|O_NONBLOCK|O_CLOEXEC);
  if(kmsg>=0)lseek(kmsg,0,SEEK_SET);
  char buf[16384];struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
  time_t alive=t.tv_sec,fallback=0;int active=1;
  while(!stop){
   for(int i=0;kmsg>=0&&i<256;i++){
    ssize_t n=read(kmsg,buf,sizeof(buf));
    if(n>0){append("dmesg.log",buf,(size_t)n);continue;}
    if(n<0&&errno==EPIPE){append("dmesg.log","kernel ring overrun\n",20);continue;}break;
   }
   clock_gettime(CLOCK_MONOTONIC,&t);
   if(kmsg<0&&t.tv_sec-fallback>=5){
    int n=klogctl(3,buf,sizeof(buf));if(n>0)file_write(RAM "/dmesg-fallback.txt",buf,(size_t)n);
    fallback=t.tv_sec;
   }
   ssize_t n=read(hb[0],buf,sizeof(buf));if(n>0)alive=t.tv_sec;
   if(active&&(n==0||t.tv_sec-alive>15)){
    kill(worker,SIGKILL);active=0;
    const char *msg="mode=RAM-only\nreason=persistence worker exited or exceeded 15s IO deadline; no restart\n";
    file_write(RAM "/status.txt",msg,strlen(msg));
   }
   waitpid(worker,NULL,WNOHANG);
   struct pollfd f={.fd=kmsg,.events=POLLIN};poll(&f,kmsg>=0?1:0,250);
  }
  kill(worker,SIGKILL);waitpid(worker,NULL,WNOHANG);close(hb[0]);if(kmsg>=0)close(kmsg);return 0;
 }
 close(hb[0]);heartbeat=hb[1];return raw_worker();
}
