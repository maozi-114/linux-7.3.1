/* SPDX-License-Identifier: MIT. Display-only selection; never open GPU nodes. */
#ifndef KMS_DISPLAY_SELECT_H
#define KMS_DISPLAY_SELECT_H
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static inline int kms_kernel_73(const char *release) {
 return !strncmp(release,"7.3",3) && (!release[3] || release[3]=='.' || release[3]=='-' || release[3]=='+');
}

/* Fail closed: missing/unknown sysfs identity must not trigger PVR first-open. */
static inline int kms_display_sysfs(const char *path) {
 const char *name=strrchr(path,'/'); name=name?name+1:path;
 if(strncmp(path,"/dev/dri/card",13)||strncmp(name,"card",4)||!name[4])return 0;
 for(const char *p=name+4;*p;p++)if(*p<'0'||*p>'9')return 0;
 char link[PATH_MAX],target[PATH_MAX];
 snprintf(link,sizeof(link),"/sys/class/drm/%s/device/driver",name);
 ssize_t n=readlink(link,target,sizeof(target)-1);
 if(n<0)return 0;
 target[n]=0;
 const char *driver=strrchr(target,'/');driver=driver?driver+1:target;
 return !strcmp(driver,"sprd-drm-drv")||!strcmp(driver,"sprd-drm");
}

static inline int kms_display_open(const char *path) {
 if(!kms_display_sysfs(path)){printf("KMS_SKIP path=%s sysfs_not_sprd_display\n",path);errno=ENODEV;return -1;}
 int fd=open(path,O_RDWR|O_CLOEXEC);
 if(fd<0){printf("KMS_OPEN_ERROR path=%s errno=%d\n",path,errno);return -1;}
 drmVersionPtr v=drmGetVersion(fd);
 int match=v&&v->name&&v->name_len==4&&!memcmp(v->name,"sprd",4);
 printf("KMS_DRIVER path=%s name=%.*s\n",path,v&&v->name?(int)v->name_len:0,v&&v->name?v->name:"");
 if(v)drmFreeVersion(v);
 if(!match){close(fd);errno=ENODEV;return -1;}
 drmModeResPtr r=drmModeGetResources(fd);
 int usable=0;
 if(r){
  printf("KMS_RESOURCES path=%s crtcs=%d connectors=%d encoders=%d\n",path,r->count_crtcs,r->count_connectors,r->count_encoders);
  for(int i=0;i<r->count_connectors;i++){
   drmModeConnectorPtr c=drmModeGetConnector(fd,r->connectors[i]);
   if(!c)continue;
   printf("KMS_CONNECTOR id=%u connection=%d modes=%d encoders=%d\n",c->connector_id,c->connection,c->count_modes,c->count_encoders);
   if(c->connection==DRM_MODE_CONNECTED&&c->count_modes>0){
    for(int j=0;j<c->count_encoders;j++){
     drmModeEncoderPtr e=drmModeGetEncoder(fd,c->encoders[j]);
     if(!e)continue;
     for(int k=0;k<r->count_crtcs&&k<32;k++)if(e->possible_crtcs&(1U<<k)){
      drmModeCrtcPtr crtc=drmModeGetCrtc(fd,r->crtcs[k]);
      if(crtc){usable=1;drmModeFreeCrtc(crtc);}
     }
     drmModeFreeEncoder(e);
    }
   }
   drmModeFreeConnector(c);
  }
  drmModeFreeResources(r);
 }
 if(!usable){printf("KMS_REJECT path=%s no_connected_mode_crtc_route\n",path);close(fd);errno=ENODEV;return -1;}
 printf("KMS_SELECTED path=%s driver=sprd\n",path);
 return fd;
}

static inline int kms_display_select(const char *requested) {
 if(requested&&*requested)return kms_display_open(requested);
 glob_t paths;memset(&paths,0,sizeof(paths));
 int ret=glob("/dev/dri/card[0-9]*",0,NULL,&paths),fd=-1;
 if(!ret)for(size_t i=0;i<paths.gl_pathc;i++){
  fd=kms_display_open(paths.gl_pathv[i]);if(fd>=0)break;
 }
 globfree(&paths);
 if(fd<0)errno=ENODEV;
 return fd;
}
#endif
