#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdarg.h>
#include <sys/ioctl.h>
#include <linux/dma-buf.h>
static int sync_start,sync_end,sync_fail,sync_retry,unmaps;
#if defined(__GLIBC__)
int ioctl(int fd,unsigned long req,...) {
#else
int ioctl(int fd,int req,...) {
#endif
 va_list ap;va_start(ap,req);struct dma_buf_sync *s=va_arg(ap,struct dma_buf_sync*);va_end(ap);
 assert(fd==6&&(unsigned)req==(unsigned)DMA_BUF_IOCTL_SYNC);
 assert(s->flags==(DMA_BUF_SYNC_READ|DMA_BUF_SYNC_START)||s->flags==(DMA_BUF_SYNC_READ|DMA_BUF_SYNC_END));
 if(sync_retry){errno=sync_retry==2?EINTR:EAGAIN;sync_retry--;return -1;}
 int end=!!(s->flags&DMA_BUF_SYNC_END);if(end)sync_end++;else sync_start++;
 if(sync_fail==(end?2:1)){errno=EIO;return -1;}return 0;
}
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
static uint64_t pixel_size=720ULL*320*4,meta_size=4096;
static uint32_t metadata[132];static int noexport,badstat,seekfail,mapfail,alias,prime_calls,prime_fd=-1;
int fstat(int fd,struct stat *s){if(badstat||fd<0){errno=EBADF;return -1;}memset(s,0,sizeof(*s));s->st_size=fd==5?pixel_size:meta_size;s->st_dev=1;s->st_ino=alias?1:fd;return 0;}
static unsigned seek_end_calls,seek_invalid_calls;
off_t lseek(int fd,off_t off,int whence){if(off||(whence!=SEEK_END&&whence!=SEEK_SET)){seek_invalid_calls++;errno=EINVAL;return -1;}if(seekfail){errno=ESPIPE;return -1;}if(whence==SEEK_END){seek_end_calls++;return (off_t)(fd==5?pixel_size:meta_size);}return 0;}
FILE *fopen(const char *p,const char *mode){(void)p;(void)mode;static char yes[]="exp_name: mock-ion\n";static char no[]="pos: 0\n";return fmemopen(noexport?no:yes,noexport?sizeof(no)-1:sizeof(yes)-1,"r");}
void *mmap(void *a,size_t n,int prot,int flags,int fd,off_t off){(void)a;(void)n;(void)prot;(void)flags;(void)off;if(mapfail||fd!=6){errno=EINVAL;return MAP_FAILED;}return metadata;}
int munmap(void *a,size_t n){assert(a==metadata&&n==528);unmaps++;return 0;}
int drmPrimeFDToHandle(int d,int b,uint32_t *g){(void)d;prime_calls++;prime_fd=b;*g=7;return 0;}
int drmModeAddFB2(int d,uint32_t w,uint32_t h,uint32_t f,const uint32_t g[4],const uint32_t p[4],const uint32_t o[4],uint32_t *fb,uint32_t flags){(void)d;(void)w;(void)h;(void)f;(void)g;(void)p;(void)o;(void)flags;*fb=9;return 0;}
int drmModeRmFB(int d,uint32_t fb){(void)d;(void)fb;return 0;}
int drmIoctl(int fd,unsigned long r,void *a){(void)fd;(void)r;(void)a;return 0;}
#include "../img_import.c"
static unsigned char h[160];
static void w(int o,int v){memcpy(h+o,&v,4);}
static void init(void){memset(h,0,sizeof h);w(0,12);w(4,2);w(8,35);w(12,5);w(16,6);w(20,-1);w(32,6656);w(36,713);w(40,319);w(44,1);w(48,32);w(64,1);w(68,720);w(80,320);w(116,1);w(120,2);w(128,2);w(136,1);metadata[0]=0x6d657461;}
static int decode(void){struct img_drm_layout v;return img_drm_decode(h,sizeof h,3,&v);}
int main(void){struct img_drm_layout v;struct img_drm_buffer b={0};assert(lseek(5,0,SEEK_CUR)==-1&&errno==EINVAL);assert(lseek(5,1,SEEK_END)==-1&&errno==EINVAL);assert(lseek(5,0,SEEK_SET)==0);seek_invalid_calls=0;init();assert(!decode());assert(seek_end_calls==2&&seek_invalid_calls==0);assert(!img_drm_decode(h,160,3,&v));assert(v.pitch==2880&&v.offset==0&&v.pixel_stride==720&&v.dma_buf_fd==5);assert(!img_drm_import(0,&v,&b));assert(prime_calls==1&&prime_fd==5);assert(!img_drm_release(0,&b));
 /* The same buffer layout must decode identically across usage hints,
  * not just the three values seen in a particular boot. */
 uint32_t seed=0x1284abcdU;
 for(unsigned u=0;u<164;u++){
  seed=seed*1664525U+1013904223U;
  uint32_t usage=u<32?(1U<<u):u==32?0:u==33?0x1a00U:
                 u==34?0x1b00U:u==35?0x0b00U:seed;
  usage&=~0x4000U;
  for(int fmt=1;fmt<=5;fmt++){
   if(fmt==3)continue;
   init();w(44,fmt);w(48,fmt==4?16:32);
   struct img_drm_layout expected;assert(!img_drm_decode(h,160,3,&expected));
   w(32,usage);assert(!img_drm_decode(h,160,3,&v));
   assert(v.usage==usage);expected.usage=usage;
   assert(!memcmp(&v,&expected,sizeof(v)));
  }
  init();w(32,usage);w(52,1);assert(decode()==-ENOTSUP);
  init();w(32,usage);w(120,4);assert(decode()==-ENOTSUP);
  init();w(32,usage);pixel_size--;assert(decode()==-EOVERFLOW);pixel_size++;
  init();w(32,usage|0x4000U);
  int before_sync=sync_start,before_unmaps=unmaps;
  assert(decode()==-ENOTSUP);
  assert(sync_start==before_sync&&unmaps==before_unmaps);
 }
 init();
 for(size_t n=0;n<160;n++)assert(img_drm_decode(h,n,3,&v));
 int fields[]={20,44,48,52,56,60,64,72,76,84,88,100,104,108,112,116,120,124,128,132,136,140};
 for(unsigned i=0;i<sizeof(fields)/sizeof(fields[0]);i++){int o=fields[i];int saved=word(h,o);w(o,saved+7);assert(decode());w(o,saved);}
 w(12,6);w(16,5);assert(decode());init();alias=1;assert(decode());alias=0;
 pixel_size--;assert(decode()==-EOVERFLOW);pixel_size++;meta_size=527;assert(decode());meta_size=4096;
 metadata[0]=0x72657376;assert(decode());metadata[0]=0x6d657461;
 noexport=1;assert(decode()==-ENOTSUP);noexport=0;seekfail=1;assert(decode());seekfail=0;mapfail=1;assert(decode());mapfail=0;badstat=1;assert(decode());badstat=0;
 w(68,712);assert(decode());w(68,720);w(80,318);assert(decode());w(80,320);
 w(92,4);assert(decode()==-EOVERFLOW);pixel_size+=4;assert(!decode());w(96,1);assert(decode());
 init();int ss=sync_start,se=sync_end,um=unmaps;sync_fail=1;assert(decode()==-EIO);assert(sync_start==ss+1&&sync_end==se&&unmaps==um+1);
 sync_fail=2;assert(decode()==-EIO);assert(sync_start==ss+2&&sync_end==se+1&&unmaps==um+2);
 sync_fail=0;sync_retry=2;assert(!decode());assert(sync_retry==0);
 assert(img_drm_decode(h,160,2,&v));assert(img_drm_decode(h,160,1,&v));
 assert(prime_calls==1);puts("PASS sync: START/END READ ioctl, EINTR/EAGAIN retry, fail-closed cleanup, no pixel mmap, legacy mode rejects160");puts("PASS static160: RGB, explicit fd0 PRIME, metadata role/magic/length, swapped fd, alias, short handle, type/count/layer/usage/FBC/plane, export bounds and syscall failures; mock only");return 0;}
