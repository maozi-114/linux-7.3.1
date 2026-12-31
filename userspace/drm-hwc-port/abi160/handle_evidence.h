/* SPDX-License-Identifier: MIT. Evidence collection only; never selects an import fd. */
#ifndef IMG_HANDLE_EVIDENCE_H
#define IMG_HANDLE_EVIDENCE_H
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <cctype>
#include <sys/stat.h>
#include <unistd.h>
static void img_fd_evidence(int slot,int fd) {
 struct stat s{};
 int rc=fstat(fd,&s),e=errno;
 printf("FD_STAT slot=%d fd=%d rc=%d errno=%d",slot,fd,rc,rc?e:0);
 if(!rc)printf(" mode=%o size=%lld dev=%llu ino=%llu",unsigned(s.st_mode),
  (long long)s.st_size,(unsigned long long)s.st_dev,(unsigned long long)s.st_ino);
 puts("");
 char path[80],target[256];snprintf(path,sizeof path,"/proc/self/fd/%d",fd);
 ssize_t n=readlink(path,target,sizeof(target)-1);
 const char *kind="unavailable";
 if(n>=0){target[n]=0;kind=strstr(target,"dmabuf")?"dmabuf":
  strstr(target,"sync_file")?"sync_file":strstr(target,"ashmem")?"ashmem":
  strstr(target,"memfd:")?"memfd":"other";}
 printf("FD_LINK slot=%d kind=%s raw_target=redacted\n",slot,kind);
 snprintf(path,sizeof path,"/proc/self/fdinfo/%d",fd);
 FILE *f=fopen(path,"r");bool exporter=false;char line[512];
 if(f){while(fgets(line,sizeof line,f)){
  char key[48],val[128];if(sscanf(line,"%47[^:]: %127s",key,val)!=2)continue;
  bool name=!strcmp(key,"exp_name");
  bool numeric=!strcmp(key,"size")||!strcmp(key,"count")||!strcmp(key,"ino");
  if(!name&&!numeric)continue;
  bool safe=true;for(size_t i=0;val[i];++i)
   if(!(name?(isalnum((unsigned char)val[i])||strchr("_-.",val[i])):isdigit((unsigned char)val[i])))safe=false;
  if(safe){printf("FD_INFO slot=%d %s=%s\n",slot,key,val);if(name)exporter=true;}
 }fclose(f);}else printf("FD_INFO slot=%d unavailable_errno=%d\n",slot,errno);
 // dma-buf's standard SEEK_END reports export size. Never touch an unknown fd's offset.
 if(exporter){off_t before=lseek(fd,0,SEEK_CUR);off_t size=lseek(fd,0,SEEK_END);int se=errno;
  int restored=before>=0?(lseek(fd,before,SEEK_SET)==before):0;
  printf("FD_EXPORT_SIZE slot=%d bytes=%lld errno=%d position_restored=%d\n",slot,(long long)size,size<0?se:0,restored);
 }
 printf("FD_ROLE slot=%d unresolved_not_import_authorization\n",slot);
}
static void img_handle_evidence(const native_handle_t *h,size_t bytes) {
 if(!h||h->version!=12||h->numFds<0||h->numFds>3||h->numInts<0||h->numInts>61||bytes>256||bytes<12){puts("EVIDENCE_REFUSE invalid_header");return;}
 if(bytes!=12+4*size_t(h->numFds+h->numInts)){puts("EVIDENCE_REFUSE invalid_length");return;}
 const unsigned char *p=(const unsigned char*)h;
 printf("ABI_EVIDENCE schema=160-v1 bytes=%zu no_cpu_mapping=1 no_fd_selection=1\n",bytes);
 for(size_t off=0;off<bytes;off+=4){
  // Binary stores stamp at 24, a private pointer at 116 and private tail at 144/152.
  // Unknown ABI receives no raw dump at all.
  if(bytes!=160){if(off==0)puts("DUMP unsupported_size_raw_redacted");break;}
  if((off>=24&&off<32)||(off>=116&&off<124)||off>=144){printf("WORD offset=%zu redacted=stamp_or_private_pointer\n",off);continue;}
  int x;memcpy(&x,p+off,4);printf("WORD offset=%zu value=%d\n",off,x);
 }
 for(int i=0;i<h->numFds;++i)img_fd_evidence(i,h->data[i]);
 if(bytes==160)puts("ABI160_IMPORT_DISABLED reason=metadata_role_and_complete_layout_not_verified");
}
#endif
