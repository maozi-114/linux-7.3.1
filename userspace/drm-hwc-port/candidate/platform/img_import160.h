/* SPDX-License-Identifier: MIT. Static ABI audit: abi160/DECODER-EVIDENCE.md. */
#ifndef IMG_IMPORT160_IMPL_H
#define IMG_IMPORT160_IMPL_H
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <linux/dma-buf.h>
static int img160_sync_read(int fd,uint64_t phase) {
 struct dma_buf_sync sync={0};sync.flags=phase|DMA_BUF_SYNC_READ;
 int r;do {r=ioctl(fd,DMA_BUF_IOCTL_SYNC,&sync);} while(r<0&&(errno==EINTR||errno==EAGAIN));
 return r<0?-errno:0;
}
/* fstat size is corroboration, SEEK_END is dma-buf's export-size ABI.
 * fdinfo exporter is required: regular files, sync_file and ashmem cannot pass.
 */
static int img160_fd_size(int fd,uint64_t *size,struct stat *st) {
 char path[64],line[256];int exporter=0;
 if(fd<0||fstat(fd,st))return -EBADF;
 snprintf(path,sizeof path,"/proc/self/fdinfo/%d",fd);
 FILE *f=fopen(path,"r");if(!f)return -errno;
 while(fgets(line,sizeof line,f))if(!strncmp(line,"exp_name:",9))exporter=1;
 fclose(f);if(!exporter)return -ENOTSUP;
 /* dma_buf_llseek accepts only zero-offset END/SET and does not track pos. */
 off_t end=lseek(fd,0,SEEK_END);int err=errno;
 if(end<=0)return end<0?-err:-EINVAL;
 if(st->st_size>0&&(uint64_t)st->st_size!=(uint64_t)end)return -EINVAL;
 *size=(uint64_t)end;return 0;
}
static int img160_validate_fds(int pixel,int metadata,uint64_t required,
                              uint64_t *pixel_size) {
 uint64_t ms;struct stat ps,mt;
 int r=img160_fd_size(pixel,pixel_size,&ps);if(r)return r;
 r=img160_fd_size(metadata,&ms,&mt);if(r)return r;
 if(ps.st_dev==mt.st_dev&&ps.st_ino==mt.st_ino)return -EINVAL;
 if(required>*pixel_size)return -EOVERFLOW;
 long page=sysconf(_SC_PAGESIZE);if(page<=0)return -EINVAL;
 /* 0x14840 requests 0x210; 0xbdc0 page-rounds before ion_alloc_fd. */
 uint64_t expected=((528ULL+(uint64_t)page-1)/(uint64_t)page)*(uint64_t)page;
 if(ms!=expected)return -ENOTSUP;
 /* Metadata only, read-only; never map pixels or log contents/addresses. */
 void *m=mmap(NULL,528,PROT_READ,MAP_SHARED,metadata,0);
 if(m==MAP_FAILED)return -errno;
 r=img160_sync_read(metadata,DMA_BUF_SYNC_START);
 if(r){munmap(m,528);return r;}
 uint32_t tag;memcpy(&tag,m,4);
 int end=img160_sync_read(metadata,DMA_BUF_SYNC_END);
 int unmap=munmap(m,528),unmap_err=errno;
 if(end)return end;
 if(unmap)return -unmap_err;
 /* 0x14ba0..0x14ba8 writes this standard metadata tag. */
 if(tag!=0x6d657461U)return -EINVAL;
 return 0;
}
static int img160_decode(const unsigned char *p,size_t bytes,
                         struct img_drm_layout *out) {
 struct img_drm_layout v={0};uint32_t bpp;
 if(bytes!=160||word(p,0)!=12||word(p,4)!=2||word(p,8)!=35||word(p,20)!=-1)return -EINVAL;
 /* Exactly one pixel allocation followed by standard metadata, no reserved
  * type4 allocation. This role decision comes from allocator type tags,
  * never fd size or the fact that metadata is also a dma-buf. */
 if(word(p,116)!=1||word(p,120)!=2||word(p,124)!=0||word(p,128)!=2||
    word(p,132)!=0||word(p,136)!=1||word(p,140)!=0)return -ENOTSUP;
 /* Usage is a set of producer/consumer hints, not a layout identifier.
  * Preserve it without whitelisting combinations. Determine importability
  * from the actual format, plane layout, fd roles and export bounds below.
  * Protected buffers require a secure path this backend does not provide;
  * reject before mapping metadata. GRALLOC_USAGE_PROTECTED is bit 14. */
 v.usage=(uint32_t)word(p,32);
 if(v.usage&(1ULL<<14))return -ENOTSUP;
 if(word(p,52)||word(p,56)||word(p,60)||word(p,64)!=1)return -ENOTSUP;
 v.width=(uint32_t)word(p,36);
 v.height=(uint32_t)word(p,40);v.hal_format=(uint32_t)word(p,44);
 bpp=(uint32_t)word(p,48);
 switch(v.hal_format){
 case 1:v.format=DRM_FORMAT_ABGR8888;if(bpp!=32)return -EINVAL;break;
 case 2:v.format=DRM_FORMAT_XBGR8888;if(bpp!=32)return -EINVAL;break;
 case 5:v.format=DRM_FORMAT_ARGB8888;if(bpp!=32)return -EINVAL;break;
 case 4:v.format=DRM_FORMAT_RGB565;if(bpp!=16)return -EINVAL;break;
 default:return -ENOTSUP;
 }
 if(word(p,72)||word(p,76)||word(p,84)||word(p,88)||quad(p,100)||quad(p,108))return -ENOTSUP;
 v.pixel_stride=(uint32_t)word(p,68);uint64_t off=quad(p,92);
 uint32_t vs=(uint32_t)word(p,80);
 if(!v.width||!v.height||v.width>16384||v.height>16384||
    v.pixel_stride<v.width||v.pixel_stride>32768||vs<v.height||vs>32768||
    off>UINT32_MAX||off%(bpp/8))return -EINVAL;
 v.pitch=v.pixel_stride*(bpp/8);v.offset=(uint32_t)off;
 v.dma_buf_fd=word(p,12);
 uint64_t size;int r=img160_validate_fds(v.dma_buf_fd,word(p,16),
     off+(uint64_t)vs*v.pitch,&size);
 if(r)return r;
 /* Geometry caps above ensure both allocation and visible-end sums fit u64. */
 if(off+(uint64_t)(v.height-1)*v.pitch+(uint64_t)v.width*(bpp/8)>size)return -EOVERFLOW;
 *out=v;return 0;
}
#endif
