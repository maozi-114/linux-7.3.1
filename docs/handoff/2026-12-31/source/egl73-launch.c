/* No libc headers from the musl host: bionic ABI declarations only. */
typedef unsigned long size_t;
typedef struct __sFILE FILE;
extern FILE *fopen(const char *,const char *);
extern char *fgets(char *,int,FILE *);
extern int fclose(FILE *),printf(const char *,...),puts(const char *),fflush(FILE *);
extern char *strstr(const char *,const char *);
extern int strcmp(const char *,const char *),strncmp(const char *,const char *,size_t);
extern int open(const char *,int,...),close(int),setns(int,int),unshare(int);
extern int mount(const char *,const char *,const char *,unsigned long,const void *);
extern int execv(const char *,char *const *),getpid(void),getuid(void);
extern long readlink(const char *,char *,size_t);
extern void exit(int);
#define BASE "/vendor/bin/egl73-diagnostic"
static int fail(const char *s){printf("LAUNCH_REFUSE %s\n",s);fflush(0);return 40;}
static int main2(int argc,char **argv){
 char r[256]={0};FILE *f=fopen("/proc/sys/kernel/osrelease","r");if(!f)return 41;fgets(r,sizeof(r),f);fclose(f);
 int baseline=argc==2&&!strcmp(argv[1],"--baseline-private");
 if(!baseline && (strncmp(r,"7.3",3)||(r[3]&&r[3]!='.'&&r[3]!='-'&&r[3]!='+'&&r[3]!='\n'))){puts("SKIP non-7.3: no namespace or EGL changes");return 0;}
 if(getuid())return fail("root required");
 /* Adopt init's completed UM binds, then isolate BEFORE modifying any mount. */
 int fd=open("/proc/1/ns/mnt",0x80000);if(fd<0||setns(fd,0x20000))return fail("setns init");close(fd);
 if(unshare(0x20000))return fail("unshare mount");
 if(mount(0,"/",0,0x4000|0x40000,0))return fail("make recursive private");
 char a[128]={0},b[128]={0};readlink("/proc/self/ns/mnt",a,127);readlink("/proc/1/ns/mnt",b,127);
 if(!strcmp(a,b))return fail("namespace isolation check");
 printf("PRIVATE_NS self=%s init=%s pid=%d kernel=%s",a,b,getpid(),r);fflush(0);
 if(!baseline){
  /* Verify representative actual bind targets, not only a completion flag. */
  const char *targets[]={" /vendor/lib64/libsrv_um.so "," /vendor/lib64/libIMGegl.so "," /vendor/lib64/egl ",0};
  for(int i=0;targets[i];i++){int ok=0;char line[4096];f=fopen("/proc/self/mountinfo","r");if(!f)return fail("mountinfo");while(fgets(line,sizeof(line),f))if(strstr(line,targets[i])&&strstr(line,"/etc/gpu-um113/"))ok=1;fclose(f);if(!ok)return fail(targets[i]);}
 }
 if(mount(BASE "/egl73_probe","/system/bin/surfaceflinger",0,4096,0))return fail("private probe bind");
 if(mount(0,"/system/bin/surfaceflinger",0,4096|32|1,0))return fail("private bind readonly");
 char *args[]={"/system/bin/surfaceflinger",baseline?"--baseline":0,0};
 puts("EXEC probe-only via private /system/bin/surfaceflinger; no SF instance");fflush(0);
 execv(args[0],args);return fail("exec probe");
}
__attribute__((noreturn)) void entry(unsigned long *sp){exit(main2((int)sp[0],(char **)(sp+1)));for(;;){}}
__asm__(".global _start\n_start:\nmov x0, sp\nb entry\n");
