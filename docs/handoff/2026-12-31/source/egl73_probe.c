/* Diagnostic only. No injected symbols, properties, or synthesized EGL results.
 * Built with host clang --target=aarch64-linux-android28 and existing bionic DSOs.
 * Auto execution uses a private bind to /system/bin/surfaceflinger (system config).
 */
typedef unsigned long size_t;
typedef void *P;
/* Bionic stdio.h defines FILE as the opaque struct __sFILE. */
typedef struct __sFILE FILE;
extern int printf(const char *, ...);
extern int puts(const char *);
extern int fflush(FILE *);
extern FILE *fopen(const char *, const char *);
extern char *fgets(char *, int, FILE *);
extern int fclose(FILE *);
extern int strcmp(const char *,const char *);
extern char *strstr(const char *,const char *);
extern P dlopen(const char *, int);
extern P dlsym(P,const char *);
extern char *dlerror(void);
extern void exit(int);
extern int __system_property_get(const char *,char *);
static P (*getDisplay)(P);
static int (*initialize)(P,int*,int*),(*getError)(void),(*bindAPI)(unsigned);
static const char *(*queryString)(P,int);
static int (*chooseConfig)(P,const int*,P*,int,int*);
static int (*getConfigAttrib)(P,P,int,int*);
static P (*createContext)(P,P,P,const int*);
static int (*destroyContext)(P,P),(*queryContext)(P,P,int,int*);
static int (*makeCurrent)(P,P,P,P);
static P (*getProcAddress)(const char*);
static int has(const char *s,const char *e) { return s && strstr(s,e)!=0; }
static void dump(const char *path) { char s[2048]; FILE *f=fopen(path,"r"); if(!f)return; int n=0; while(fgets(s,sizeof(s),f)) if(strstr(s,"r-xp")&&(strstr(s,"libEGL")||strstr(s,"libIMG")||strstr(s,"libsrv_um")||strstr(s,"libGLES")||strstr(s,"surfaceflinger"))&&n++<16) printf("LOADED %s",s); fclose(f); }
static void props(void) { const char *keys[]={"ro.build.fingerprint","ro.vndk.version","ro.hardware.egl","ro.opengles.version","debug.renderengine.backend","ro.surface_flinger.protected_contents","ro.surface_flinger.supports_background_blur",0}; char v[256];for(int i=0;keys[i];i++){v[0]=0;__system_property_get(keys[i],v);printf("PROP %s=%s\n",keys[i],v);} }
static P trial(P d,P c,P share,int es,int priority,int protect,const char *tag) {
 int a[9],n=0;a[n++]=0x3098;a[n++]=es;
 if(priority){a[n++]=0x3100;a[n++]=priority;}
 if(protect){a[n++]=0x32c0;a[n++]=1;}a[n++]=0x3038;
 printf("TRY %s config=%p share=%p attrs=",tag,c,share);for(int i=0;i<n;i++)printf("0x%x,",a[i]);puts("");fflush(0);
 getError(); P x=createContext(d,c,share,a);int err=getError();
 printf("RESULT %s context=%p error=0x%x\n",tag,x,err);fflush(0);
 if(x){int v=0;getError();int ok=queryContext(d,x,0x3098,&v);printf("QUERY version ok=%d value=%d error=0x%x\n",ok,v,getError());if(priority){getError();ok=queryContext(d,x,0x3100,&v);printf("QUERY priority ok=%d value=0x%x error=0x%x\n",ok,v,getError());}}
 return x;
}
static int main2(int argc,char **argv) {
 int baseline=argc>1&&!strcmp(argv[1],"--baseline");
 char release[256]={0};FILE *f=fopen("/proc/sys/kernel/osrelease","r");if(f){fgets(release,sizeof(release),f);fclose(f);}
 if(!baseline && !(release[0]=='7'&&release[1]=='.'&&release[2]=='3'&&(release[3]=='.'||release[3]=='-'||release[3]=='+'||release[3]=='\n'||!release[3])))return 0;
 printf("KERNEL %sMODE %s\n",release,baseline?"explicit-current-kernel-baseline":"7.3-auto");props();
 P dlAndroid=dlopen("/system/lib64/libdl_android.so",2);
 P (*ns)(const char*)=dlAndroid?(P(*)(const char*))dlsym(dlAndroid,"android_get_exported_namespace"):0;
 printf("NAMESPACE default=%p sphal=%p vndk=%p\n",ns?ns("default"):0,ns?ns("sphal"):0,ns?ns("vndk"):0);
 if(!ns||!ns("sphal")){puts("REFUSE: system/SPHAL namespace unavailable");return 11;}
 P l=dlopen("/system/lib64/libEGL.so",2);if(!l){printf("DLOPEN %s\n",dlerror());return 12;}
#define LOAD(n,s) n=(__typeof__(n))dlsym(l,s);if(!n){printf("MISSING %s %s\n",s,dlerror());return 13;}
 LOAD(getDisplay,"eglGetDisplay") LOAD(initialize,"eglInitialize") LOAD(getError,"eglGetError") LOAD(bindAPI,"eglBindAPI") LOAD(queryString,"eglQueryString") LOAD(chooseConfig,"eglChooseConfig") LOAD(getConfigAttrib,"eglGetConfigAttrib") LOAD(createContext,"eglCreateContext") LOAD(destroyContext,"eglDestroyContext") LOAD(queryContext,"eglQueryContext") LOAD(makeCurrent,"eglMakeCurrent") LOAD(getProcAddress,"eglGetProcAddress")
 getError();P d=getDisplay(0);printf("GETDISPLAY %p error=0x%x\n",d,getError());int ma=0,mi=0;getError();int ok=initialize(d,&ma,&mi);int err=getError();printf("INITIALIZE ok=%d version=%d.%d error=0x%x\n",ok,ma,mi,err);fflush(0);if(!ok)return 14;
 const char *ext=queryString(d,0x3055);printf("EGL_VENDOR=%s\nEGL_VERSION=%s\nEGL_EXTENSIONS=%s\n",queryString(d,0x3053),queryString(d,0x3054),ext);fflush(0);
 getError();ok=bindAPI(0x30a0);printf("BIND_API ok=%d error=0x%x\n",ok,getError());
 int priority=has(ext,"EGL_IMG_context_priority")?0x3101:0;
 int nc=has(ext,"EGL_KHR_no_config_context"),pc=has(ext,"EGL_EXT_protected_content");
 printf("FLAGS no_config=%d protected=%d priority_high=0x%x realtime=%d surfaceless=%d\n",nc,pc,priority,has(ext,"EGL_NV_context_priority_realtime"),has(ext,"EGL_KHR_surfaceless_context"));
 /* Exercise SF's no-config path before optional config enumeration: the
  * 1.13 driver crashed inside IMGeglChooseConfig in seq26. */
 if(nc){
  puts("NO_CONFIG_CONTEXTS_BEGIN");fflush(0);
  for(int es=3;es>=2;es--)for(int pr=0;pr<3;pr++){
   int p=pr==0?0:pr==1?0x3101:0x3102;if(pr&&!priority)continue;
   P x=trial(d,0,0,es,p,0,"pre-config-no-config");
   if(x)destroyContext(d,x);
  }
  puts("NO_CONFIG_CONTEXTS_END");fflush(0);
 }
 puts("CHOOSE_CONFIG_BEGIN");fflush(0);
 P cfg=0;int count=0;int attrs[]={0x3024,8,0x3023,8,0x3022,8,0x3021,8,0x3040,4,0x3033,1,0x3038};getError();ok=chooseConfig(d,attrs,&cfg,1,&count);printf("CHOOSE RGBA8888 ES2 pbuffer ok=%d count=%d config=%p error=0x%x\n",ok,count,cfg,getError());
 if(cfg){int keys[]={0x3028,0x3040,0x3033,0x3024,0x3023,0x3022,0x3021};for(int i=0;i<7;i++){int v=0;getError();ok=getConfigAttrib(d,cfg,keys[i],&v);printf("CONFIG_ATTR key=0x%x ok=%d value=0x%x error=0x%x\n",keys[i],ok,v,getError());}}
 P chosen=nc?0:cfg;
 int sfpriority=has(ext,"EGL_NV_context_priority_realtime")&&priority?0x3357:priority;
 P prot=0;if(pc){prot=trial(d,chosen,0,3,sfpriority,1,"sf-protected-es3");if(!prot&&nc)prot=trial(d,chosen,0,2,sfpriority,1,"sf-protected-es2-fallback");}
 P regular=trial(d,chosen,prot,3,sfpriority,0,"sf-unprotected-es3");if(!regular&&nc)regular=trial(d,chosen,prot,2,sfpriority,0,"sf-unprotected-es2-fallback");
 if(regular){if(has(ext,"EGL_KHR_surfaceless_context")){getError();ok=makeCurrent(d,0,0,regular);printf("MAKECURRENT surfaceless ok=%d error=0x%x\n",ok,getError());if(ok){const unsigned char *(*gls)(unsigned)=(const unsigned char *(*)(unsigned))getProcAddress("glGetString");if(gls)printf("GL_VENDOR=%s\nGL_RENDERER=%s\nGL_VERSION=%s\n",gls(0x1f00),gls(0x1f01),gls(0x1f02));makeCurrent(d,0,0,0);}}destroyContext(d,regular);}
 if(prot)destroyContext(d,prot);
 for(int conf=0;conf<2;conf++){if(conf&&!cfg)continue;if(!conf&&!nc)continue;for(int es=3;es>=2;es--)for(int pr=0;pr<4;pr++){int p=pr==0?0:pr==1?0x3101:pr==2?0x3102:0x3357;if(pr&&!priority)continue;if(pr==3&&!has(ext,"EGL_NV_context_priority_realtime"))continue;P x=trial(d,conf?cfg:0,0,es,p,0,conf?"matrix-config":"matrix-no-config");if(x)destroyContext(d,x);}}
 dump("/proc/self/maps");puts("COMPLETE");fflush(0);return regular?0:20;
}
__attribute__((noreturn)) void entry(unsigned long *sp) { int rc=main2((int)sp[0],(char **)(sp+1));exit(rc);for(;;){} }
__asm__(".global _start\n_start:\nmov x0, sp\nb entry\n");
