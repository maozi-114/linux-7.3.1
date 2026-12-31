from pathlib import Path
import subprocess
R=Path('/var/minis/workspace/kernel-port');D=R/'drm-hwc-port';F=D/'fix26';H=F/'headers';(H/'hardware').mkdir(parents=True,exist_ok=True);(H/'sys').mkdir(exist_ok=True)
# ABI declarations only; module layout taken from the existing Android header.
(H/'hardware/hardware.h').write_text('typedef struct hw_module_t { unsigned tag; unsigned short module_api_version,hal_api_version; const char *id,*name,*author; struct hw_module_methods_t *methods; void *dso; unsigned long reserved[25]; } hw_module_t; struct hw_module_methods_t { int (*open)(const hw_module_t*,const char*,void**); };\n')
(H/'dlfcn.h').write_text('#define RTLD_NOW 2\n#define RTLD_LOCAL 0\n#define NULL ((void*)0)\nextern void *dlopen(const char*,int); extern void *dlsym(void*,const char*);\n')
(H/'string.h').write_text('extern void *memset(void*,int,unsigned long); extern int strcmp(const char*,const char*); extern int strncmp(const char*,const char*,unsigned long);\n')
(H/'stdlib.h').write_text('extern char *getenv(const char*);\n')
(H/'errno.h').write_text('#define EINVAL 22\n#define ELIBACC 79\n')
(H/'sys/utsname.h').write_text('struct utsname { char sysname[65],nodename[65],release[65],version[65],machine[65],domainname[65]; }; extern int uname(struct utsname*);\n')
L=R/'gpu-vendor-reference/um-compat/link-libs/lib64'
cmd=['clang','--target=aarch64-linux-android28','-fuse-ld=lld','-nostdlib','-nostdinc','-I'+str(H),'-fPIC','-O2','-Wall','-Wextra','-Werror','-shared','-Wl,--no-undefined',str(D/'service_select.c'),'-L'+str(L),'-lc','-ldl','-o',str(F/'libdrm_hwc_select.so')]
print(' '.join(cmd),flush=True);subprocess.run(cmd,check=True)
