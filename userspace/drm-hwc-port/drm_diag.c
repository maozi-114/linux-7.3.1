/* SPDX-License-Identifier: MIT. Read-only KMS enumeration, no master or commit. */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <sys/utsname.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
static void props(int fd,uint32_t id,uint32_t type){
 drmModeObjectPropertiesPtr ps=drmModeObjectGetProperties(fd,id,type);
 if(!ps){printf("PROPS_ERROR id=%u errno=%d\n",id,errno);return;}
 for(uint32_t i=0;i<ps->count_props;i++){
  drmModePropertyPtr p=drmModeGetProperty(fd,ps->props[i]);
  if(p){printf("PROPERTY obj=%u name=%s value=%llu flags=%u\n",id,p->name,(unsigned long long)ps->prop_values[i],p->flags);drmModeFreeProperty(p);}
 }
 drmModeFreeObjectProperties(ps);
}
int main(int argc,char **argv){
 struct utsname u;uname(&u);printf("KERNEL %s\n",u.release);
 if(strncmp(u.release,"7.3",3)){puts("REFUSE: diagnostic is reserved for 7.3 kernel");return 2;}
 const char *path=argc>1?argv[1]:"/dev/dri/card0";
 int fd=open(path,O_RDWR|O_CLOEXEC);if(fd<0){perror("open");return 3;}
 printf("MASTER initial=%d (no request to become master)\n",drmIsMaster(fd));
 uint64_t cap=0;int r=drmGetCap(fd,DRM_CAP_PRIME,&cap);printf("PRIME rc=%d caps=%llu errno=%d\n",r,(unsigned long long)cap,r?errno:0);
 r=drmSetClientCap(fd,DRM_CLIENT_CAP_UNIVERSAL_PLANES,1);printf("UNIVERSAL rc=%d errno=%d\n",r,r?errno:0);
 r=drmSetClientCap(fd,DRM_CLIENT_CAP_ATOMIC,1);printf("ATOMIC rc=%d errno=%d\n",r,r?errno:0);
 drmModeResPtr res=drmModeGetResources(fd);if(!res){perror("resources");close(fd);return 4;}
 for(int i=0;i<res->count_crtcs;i++)props(fd,res->crtcs[i],DRM_MODE_OBJECT_CRTC);
 for(int i=0;i<res->count_connectors;i++)props(fd,res->connectors[i],DRM_MODE_OBJECT_CONNECTOR);
 drmModePlaneResPtr planes=drmModeGetPlaneResources(fd);
 if(planes){for(uint32_t i=0;i<planes->count_planes;i++){
  drmModePlanePtr p=drmModeGetPlane(fd,planes->planes[i]);if(!p)continue;
  printf("PLANE id=%u crtcs=%x formats=",p->plane_id,p->possible_crtcs);
  for(uint32_t j=0;j<p->count_formats;j++)printf(" %08x",p->formats[j]);puts("");
  props(fd,p->plane_id,DRM_MODE_OBJECT_PLANE);drmModeFreePlane(p);
 }drmModeFreePlaneResources(planes);}
 drmModeFreeResources(res);close(fd);return 0;
}
