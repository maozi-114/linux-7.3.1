/* SPDX-License-Identifier: GPL-2.0-only
 * Standalone early recovery logger. No Android/vendor/shared-library dependency.
 * Only the verified existing p38 ext4 is mounted; no formatting or raw writes.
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
#include <sys/wait.h>

#define RAM "/dev/rec-log-ram"
#define ROOT "/rec-logs"
#define NODE "/dev/block/mmcblk0p38"
#define LIMIT (2*1024*1024)
static char dest[512]=RAM;
static int persistent, attempts;
static volatile sig_atomic_t stop;
static int heartbeat=-1;
static const unsigned char expected_uuid[16]={0x5b,0x07,0xc6,0x75,0x97,0x84,0x5e,0xa4,0xb8,0x8b,0x5c,0x7c,0xff,0x9b,0x14,0x2c};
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
 persistent?"p38-ext4":"RAM-only",reason,v.release,v.version,u,attempts);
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
 char b[4096];struct stat node;unsigned char sb[1024];struct utsname v;uname(&v);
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
 ssize_t n=pread(fd,sb,sizeof(sb),1024);close(fd);
 if(n!=sizeof(sb)||sb[56]!=0x53||sb[57]!=0xef||memcmp(sb+104,expected_uuid,16)||memcmp(sb+120,"product\0",8)){
  reason="ext4 magic/UUID/label read or identity mismatch";return -1;
 }
 if(!equals("/sys/class/block/mmcblk0/ro","0")||!equals("/sys/class/block/mmcblk0p38/ro","0")){
  reason="MMC is read-only; no setrw override";return -1;
 }
 return 0;
}
static int enter_persistent(void) {
 dev_t dev;struct stat st;char boot[80],path[768];
 attempts++;if(identity(&dev,1))return -1;
 if(lstat(ROOT,&st)){if(errno!=ENOENT||mkdir(ROOT,0700)){reason="cannot create /rec-logs";return -1;}}
 else if(!S_ISDIR(st.st_mode)){reason="/rec-logs is not a directory";return -1;}
 if(mount(NODE,ROOT,"ext4",MS_NOSUID|MS_NODEV|MS_NOEXEC|MS_NOATIME,"errors=remount-ro,commit=5")){
  reason="verified p38 ext4 mount failed";return -1;
 }
 if(stat(ROOT,&st)||st.st_dev!=dev){umount(ROOT);reason="mounted device ID mismatch";return -1;}
 struct statvfs fs;if(statvfs(ROOT,&fs)||fs.f_bavail*fs.f_frsize<16*1024*1024){
  umount(ROOT);reason="less than 16 MiB free; retaining RAM only";return -1;
 }
 if(text("/proc/sys/kernel/random/boot_id",boot,sizeof(boot))){umount(ROOT);reason="boot ID unavailable";return -1;}
 for(char *p=boot;*p;p++)if(!((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f')||*p=='-')){umount(ROOT);reason="invalid boot ID";return -1;}
 snprintf(dest,sizeof(dest),"%s/boot-%s",ROOT,boot);
 /* Never follow an old directory or replace any original filesystem file. */
 if(mkdir(dest,0700)){strcpy(dest,RAM);umount(ROOT);reason="boot directory exists/create failed";return -1;}
 const char *names[]={"initial-dmesg.txt","dmesg.log.1","dmesg.log","kernel-version.txt","identity-before-mount.txt"};
 for(size_t i=0;i<sizeof(names)/sizeof(names[0]);i++){
  char from[768];snprintf(from,sizeof(from),"%s/%s",RAM,names[i]);snprintf(path,sizeof(path),"%s/%s",dest,names[i]);copy(from,path,!strcmp(names[i],"initial-dmesg.txt")?8*1024*1024:LIMIT);
 }
 persistent=1;reason="CID/capacity/GPT sysfs/ext4 identity matched; ext4 mounted";
 snapshot("/proc/mounts","mounts.txt");status();return 0;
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
static int write_verify(void) {
 dev_t dev;struct stat st;struct statvfs fs;
 if(identity(&dev,0)||stat(ROOT,&st)||!S_ISDIR(st.st_mode)||st.st_dev!=dev||
    statvfs(ROOT,&fs)||(fs.f_flag&ST_RDONLY)){
  fprintf(stderr,"REFUSE: verified p38 must already be RW mounted at /rec-logs: %s\n",reason);return 1;
 }
 char path[256];snprintf(path,sizeof(path),ROOT "/.rw-check-%ld.bin",(long)getpid());
 unsigned char *a=NULL,*b=NULL;
 if(posix_memalign((void **)&a,4096,4096)||posix_memalign((void **)&b,4096,4096)){free(a);free(b);return 1;}
 for(size_t i=0;i<4096;i++)a[i]=(unsigned char)((i*73+19)^((i>>4)&255));
 int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_SYNC,0600);
 int r=1;if(fd<0)goto done;
 if(write_all(fd,a,4096)||fsync(fd)){close(fd);goto done;}
 close(fd);
 /* Direct read avoids satisfying the verification from page cache. */
 fd=open(path,O_RDONLY|O_DIRECT|O_NOFOLLOW);
 if(fd<0)goto done;
 ssize_t n=pread(fd,b,4096,0);close(fd);
 if(n!=4096||memcmp(a,b,4096))goto done;
 fd=open(ROOT,O_RDONLY|O_DIRECTORY);if(fd<0)goto done;
 if(fsync(fd)||syncfs(fd)){close(fd);goto done;}close(fd);r=0;
 done:
 printf("%s: 4096-byte file offset=0, fsync + O_DIRECT readback; file=%s\n",r?"FAIL":"PASS",path);
 free(a);free(b);return r;
}
int main(int argc,char **argv) {
 if(argc==2&&!strcmp(argv[1],"--write-verify"))return write_verify();
 /* Read-only CLI is useful for later target review; never mounts or writes p38. */
 if(argc==2&&!strcmp(argv[1],"--check")){
  dev_t dev;int r=identity(&dev,0);printf("%s: %s\n",r?"REFUSE":"MATCH",r?reason:"CID/capacity/p38/ext4 identity verified");return r?1:0;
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
 close(hb[0]);heartbeat=hb[1];
 int kmsg=-1;char b[16384];time_t last=0,next_attempt=0;int mounted_attempts=0;
 status();
 while(!stop){
  if(write(heartbeat,".",1)<0&&errno==EPIPE)break;
  struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
  time_t now=ts.tv_sec;
  if(!persistent&&mounted_attempts<30&&now>=next_attempt){
   identity_snapshot();enter_persistent();mounted_attempts++;next_attempt=now+2;status();
  }
  if(now-last>=5){
   if(persistent){
    snapshot(RAM "/dmesg.log.1","dmesg.log.1");
    snapshot(RAM "/dmesg.log","dmesg.log");
    snapshot(RAM "/dmesg-fallback.txt","dmesg-fallback.txt");
   }
   snapshot("/proc/uptime","uptime.txt");
   snapshot("/tmp/recovery.log","recovery.log");
   if(0){ /* RAM collector owns fallback snapshots. */
    int n=klogctl(3,b,sizeof(b));if(n>0){char p[768];snprintf(p,sizeof(p),"%s/dmesg-fallback.txt",dest);file_write(p,b,(size_t)n);}
   }
   if(persistent){
    int failed=0;
    int fd=open(dest,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(fd>=0){failed=syncfs(fd)!=0;close(fd);}else failed=1;
    struct statvfs fs;
    if(failed||statvfs(ROOT,&fs)||(fs.f_flag&ST_RDONLY)||fs.f_bavail*fs.f_frsize<8*1024*1024){
     /* Keep old logs; never delete other boots or original build.prop. */
     persistent=0;strcpy(dest,RAM);reason="sync/filesystem/space failure; switched to RAM";mounted_attempts=30;
    }
   }
   status();last=now;
  }
  struct pollfd pfd={.fd=kmsg,.events=POLLIN};poll(&pfd,kmsg>=0?1:0,250);
 }
 if(persistent){snapshot("/tmp/recovery.log","recovery.log");status();int fd=open(dest,O_RDONLY|O_DIRECTORY);if(fd>=0){syncfs(fd);close(fd);}}
 if(kmsg>=0)close(kmsg);
 return 0;
}
