/* Android/Bionic ABI adapter. All engine calls remain local. */
#include "app.h"
#include "so_util.h"
#include <kubridge.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <errno.h>
#include <ctype.h>
#include <time.h>
#include <math.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <libgen.h>
extern so_module mods[3];
static uint32_t guard=0x61394721;
static int page_size=4096;
static unsigned char ctypes[257];
static const unsigned char *ctypes_ptr=ctypes;
static short lower[256],upper[256];
static const short *lower_ptr=lower,*upper_ptr=upper;
static char android_stdio[3*84];
static int *errptr(void){return &errno;}
static int no_op(void){return 0;}
static int thread_id(void){return sceKernelGetThreadId();}
static void fail_stack(void){fatal_error("Engine stack check failed");}
static void fail_abort(void){fatal_error("Engine aborted. See run.log");}
static void fail_exit(int code){fatal_error("Engine exit %d",code);}
static void fail_assert(const char*f,int l,const char*fn,const char*msg){fatal_error("Engine assertion %s:%d %s: %s",f,l,fn,msg);}
static FILE *file_ptr(FILE*f){
 uintptr_t p=(uintptr_t)f,b=(uintptr_t)android_stdio;
 if(p==b)return stdin;
 if(p==b+84)return stdout;
 if(p==b+168)return stderr;
 return f;
}
static int log_v(int priority,const char*tag,const char*fmt,va_list ap){char b[1024];vsnprintf(b,sizeof(b),fmt,ap);logmsg("%s: %s",tag?tag:"IVONA",b);return 0;}
static int log_p(int priority,const char*tag,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=log_v(priority,tag,fmt,ap);va_end(ap);return r;}
static int bridge_vfprintf(FILE*f,const char*fmt,va_list ap){return vfprintf(file_ptr(f),fmt,ap);}
static int bridge_fprintf(FILE*f,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=bridge_vfprintf(f,fmt,ap);va_end(ap);return r;}
static size_t bridge_fwrite(const void*p,size_t s,size_t n,FILE*f){return fwrite(p,s,n,file_ptr(f));}
static int bridge_fputc(int c,FILE*f){return fputc(c,file_ptr(f));}
static int bridge_fputs(const char*s,FILE*f){return fputs(s,file_ptr(f));}
static int bridge_fflush(FILE*f){return fflush(file_ptr(f));}
static void *bridge_dlopen(const char*n,int flags){
 const char *b=strrchr(n,'/');b=b?b+1:n;
 const char *names[]={"libttsivonavoice.so","libvoice_ru_maxim.so","libtiver.so"};
 for(int i=0;i<3;i++)if(!strcmp(b,names[i]))return &mods[i];
 logmsg("Unavailable library %s",n);return NULL;
}
static void *bridge_dlsym(void*h,const char*n){
 if(h)for(int i=0;i<3;i++)if(h==&mods[i])return(void*)so_symbol(&mods[i],n);
 for(int i=0;i<3;i++){uintptr_t p=so_symbol(&mods[i],n);if(p)return(void*)p;}return NULL;
}
static char *bridge_dlerror(void){return "Maxim Vita: unavailable library or symbol";}
/* Bionic 32-bit ARM struct stat64; never pass newlib's different layout. */
static int pack_stat(struct stat*s,void*out){
 unsigned char*b=out;memset(b,0,104);
 #define W32(o,v) do{uint32_t x=(v);memcpy(b+(o),&x,4);}while(0)
 #define W64(o,v) do{uint64_t x=(v);memcpy(b+(o),&x,8);}while(0)
 W64(0,s->st_dev);W32(12,s->st_ino);W32(16,s->st_mode);W32(20,s->st_nlink);W32(24,s->st_uid);W32(28,s->st_gid);W64(32,s->st_rdev);
 W64(48,s->st_size);W32(56,4096);W64(64,(s->st_size+511)/512);W32(72,s->st_atime);W32(80,s->st_mtime);W32(88,s->st_ctime);W64(96,s->st_ino);return 0;
}
static int bridge_stat(const char*p,void*out){struct stat s;if(stat(p,&s))return -1;return pack_stat(&s,out);}
static int bridge_fstat(int fd,void*out){struct stat s;if(fstat(fd,&s))return -1;return pack_stat(&s,out);}
static int bridge_open(const char*p,int flags,...){
 int f=(flags&3);if(flags&0x40)f|=O_CREAT;if(flags&0x80)f|=O_EXCL;if(flags&0x200)f|=O_TRUNC;if(flags&0x400)f|=O_APPEND;
 int fd=open(p,f,0666);
 if(fd<0){int error=errno;logmsg("Voice open failed: %s errno=%d",p,error);errno=error;}
 return fd;
}
typedef struct{void*p;size_t n;SceUID block;} Map;
static Map maps[256];
static void *bridge_mmap(void*addr,size_t len,int prot,int flags,int fd,int32_t offset){
 if(!len||(flags&0x10)){errno=EINVAL;return(void*)-1;}
 int slot=-1;for(int i=0;i<256;i++)if(!maps[i].p){slot=i;break;}
 if(slot<0){errno=ENOMEM;return(void*)-1;}
 if(len>SIZE_MAX-4095){errno=EINVAL;return(void*)-1;}
 size_t size=(len+4095)&~4095u;
 SceUID block=-1;
 void *p=NULL;
 if(prot&4){
  block=sceKernelAllocMemBlock("ivona_code",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,size,NULL);
  if(block>=0 && sceKernelGetMemBlockBase(block,&p)<0) p=NULL;
 }else p=memalign(4096,size);
 if(!p){
  if(block>=0)sceKernelFreeMemBlock(block);
  logmsg("mmap allocation failed: size=%u prot=%x block=%08x",(unsigned)size,prot,(unsigned)block);
  errno=ENOMEM;return(void*)-1;
 }
 memset(p,0,size);
 if(!(flags&0x20)){
  off_t pos=lseek(fd,0,SEEK_CUR);
  size_t done=0;
  if(pos<0 || lseek(fd,offset,SEEK_SET)<0) {
   int error=errno;
   logmsg("Voice file seek failed: fd=%d offset=%ld errno=%d",fd,(long)offset,error);
   if(block>=0)sceKernelFreeMemBlock(block);else free(p);
   errno=error;return(void*)-1;
  }
  unsigned interrupted=0;
  while(done<len){
   size_t chunk=len-done;
   if(chunk>256*1024)chunk=256*1024;
   ssize_t n=read(fd,(char*)p+done,chunk);
   if(n<0 && errno==EINTR && interrupted++<8)continue;
   if(n<0){
    int error=errno;
    lseek(fd,pos,SEEK_SET);
    if(block>=0)sceKernelFreeMemBlock(block);else free(p);
    logmsg("Voice file read failed: fd=%d offset=%ld bytes=%u errno=%d",
           fd,(long)offset,(unsigned)done,error);
    errno=error;return(void*)-1;
   }
   if(!n)break;
   interrupted=0;
   done+=(size_t)n;
  }
  lseek(fd,pos,SEEK_SET);
 }
 if(prot&4){
  int result=kuKernelMemProtect(p,size,KU_KERNEL_PROT_READ|KU_KERNEL_PROT_WRITE|KU_KERNEL_PROT_EXEC);
  if(result<0){
   sceKernelFreeMemBlock(block);
   logmsg("Cannot make IVONA mapping executable: %08x",(unsigned)result);
   errno=EACCES;return(void*)-1;
  }
  kuKernelFlushCaches(p,size);
 }
 maps[slot]=(Map){p,size,block};
 logmsg("mmap: %u bytes, prot=%x flags=%x",(unsigned)size,prot,flags);
 return p;
}
static int bridge_munmap(void*p,size_t n){
 for(int i=0;i<256;i++)if(maps[i].p==p){
  if(maps[i].block>=0)sceKernelFreeMemBlock(maps[i].block);
  else free(p);
  maps[i].p=NULL;
  return 0;
 }
 errno=EINVAL;return -1;
}
static int bridge_cacheflush(uintptr_t start, uintptr_t end, int flags){
 if(!start || end<=start || end-start>1024*1024 || end>UINTPTR_MAX-4095){
  errno=EINVAL;return -1;
 }
 uintptr_t page=start&~(uintptr_t)4095;
 size_t size=((end+4095)&~(uintptr_t)4095)-page;
 int result=kuKernelMemProtect((void*)page,size,KU_KERNEL_PROT_READ|KU_KERNEL_PROT_WRITE|KU_KERNEL_PROT_EXEC);
 if(result<0){
  logmsg("IVONA cacheflush protection failed: %08x",(unsigned)result);
  errno=EACCES;return -1;
 }
 kuKernelFlushCaches((void*)start,end-start);
 return 0;
}
/* Engine is confined to one worker. Real recursive locks cover internal use. */
static int mutex_init(uintptr_t*p,void*attr){
 SceKernelLwMutexWork*w=memalign(8,sizeof(*w));if(!w)return ENOMEM;
 int r=sceKernelCreateLwMutex(w,"ivona_mutex",SCE_KERNEL_MUTEX_ATTR_RECURSIVE,0,NULL);
 if(r<0){free(w);return EINVAL;}*p=(uintptr_t)w;return 0;
}
static int mutex_lock(uintptr_t*p){if(*p<0x10000){int r=mutex_init(p,NULL);if(r)return r;}return sceKernelLockLwMutex((void*)*p,1,NULL)<0?EINVAL:0;}
static int mutex_unlock(uintptr_t*p){return *p>=0x10000&&sceKernelUnlockLwMutex((void*)*p,1)>=0?0:EINVAL;}
static int mutex_destroy(uintptr_t*p){if(*p>=0x10000){sceKernelDeleteLwMutex((void*)*p);free((void*)*p);}*p=0;return 0;}
static int once(int*p,void(*fn)(void)){if(!*p){*p=1;fn();*p=2;}return 0;}
static void *tls[64];static unsigned tls_next;
static int key_create(unsigned*k,void(*destroy)(void*)){if(tls_next==64)return EAGAIN;*k=tls_next++;return 0;}
static int key_delete(unsigned k){if(k>=64)return EINVAL;tls[k]=NULL;return 0;}
static void *get_specific(unsigned k){return k<64?tls[k]:NULL;}
static int set_specific(unsigned k,const void*p){if(k>=64)return EINVAL;tls[k]=(void*)p;return 0;}
static int32_t bridge_time(int32_t*p){int32_t t=(int32_t)time(NULL);if(p)*p=t;return t;}
static struct tm *bridge_localtime(const int32_t*p){time_t t=*p;return localtime(&t);}
static struct tm *bridge_gmtime(const int32_t*p){time_t t=*p;return gmtime(&t);}
static struct tm *bridge_localtime_r(const int32_t*p,struct tm*out){time_t t=*p;return localtime_r(&t,out);}
static struct tm *bridge_gmtime_r(const int32_t*p,struct tm*out){time_t t=*p;return gmtime_r(&t,out);}
static int32_t bridge_mktime(struct tm*p){return(int32_t)mktime(p);}
static int bridge_clock(int id,int32_t*out){uint64_t us=sceKernelGetProcessTimeWide();out[0]=us/1000000;out[1]=(us%1000000)*1000;return 0;}
static int bridge_gettimeofday(int32_t*out,void*tz){struct timeval t;int r=gettimeofday(&t,NULL);out[0]=t.tv_sec;out[1]=t.tv_usec;return r;}
static long bridge_sysconf(int n){return 4096;}
static int bridge_strerror_r(int e,char*b,size_t n){snprintf(b,n,"%s",strerror(e));return 0;}
static int offline_socket(int a,int b,int c){errno=ENETDOWN;return -1;}
#define MATH1(n) static double SOFT soft_##n(double x){return n(x);}
#define MATH2(n) static double SOFT soft_##n(double x,double y){return n(x,y);}
#define MATHF(n) static float SOFT soft_##n(float x){return n(x);}
MATH1(log) MATH1(exp) MATH1(sqrt) MATH1(cos) MATH1(sin) MATH1(log10) MATH2(pow) MATH2(fmod)
MATHF(cosf) MATHF(sinf) MATHF(floorf) MATHF(ceilf)
static double SOFT soft_strtod(const char*s,char**e){return strtod(s,e);}
/* Keep fallback functions in the executable's text segment so resolving
   imports does not require another executable memory block. */
#define STUB_GROUP(M, g) \
 M(g,0) M(g,1) M(g,2) M(g,3) M(g,4) M(g,5) M(g,6) M(g,7) \
 M(g,8) M(g,9) M(g,a) M(g,b) M(g,c) M(g,d) M(g,e) M(g,f)
#define ALL_STUBS(M) \
 STUB_GROUP(M,0) STUB_GROUP(M,1) STUB_GROUP(M,2) STUB_GROUP(M,3) \
 STUB_GROUP(M,4) STUB_GROUP(M,5) STUB_GROUP(M,6) STUB_GROUP(M,7) \
 STUB_GROUP(M,8) STUB_GROUP(M,9) STUB_GROUP(M,a) STUB_GROUP(M,b) \
 STUB_GROUP(M,c) STUB_GROUP(M,d) STUB_GROUP(M,e) STUB_GROUP(M,f)

static const char *missing_names[256];
static unsigned missing_count;

#define DEFINE_STUB(g,d) \
 static void missing_##g##d(void) { \
  fatal_error("Unsupported engine call: %s", missing_names[0x##g##d]); \
 }
ALL_STUBS(DEFINE_STUB)

#define STUB_ENTRY(g,d) [0x##g##d] = missing_##g##d,
static void (*const missing_stubs[])(void) = { ALL_STUBS(STUB_ENTRY) };

uintptr_t missing_import(const char *name) {
 for (unsigned i = 0; i < missing_count; i++) {
  if (strcmp(name, missing_names[i]) == 0) return (uintptr_t)missing_stubs[i];
 }
 if (missing_count == sizeof(missing_names) / sizeof(missing_names[0])) {
  fatal_error("Too many unresolved imports");
  return 0;
 }
 unsigned slot = missing_count++;
 missing_names[slot] = name;
 return (uintptr_t)missing_stubs[slot];
}
#define IMP(n) {#n,(uintptr_t)n}
#define MAP(n,f) {n,(uintptr_t)f}
so_default_dynlib imports[]={
 IMP(malloc),IMP(calloc),IMP(realloc),IMP(free),IMP(memcpy),IMP(memmove),IMP(memset),IMP(memcmp),IMP(memchr),
 IMP(strlen),IMP(strcmp),IMP(strncmp),IMP(strcasecmp),IMP(strncasecmp),IMP(strchr),IMP(strrchr),IMP(strstr),IMP(strspn),IMP(strcspn),IMP(strpbrk),IMP(strcpy),IMP(strncpy),IMP(strcat),IMP(strdup),IMP(strtok_r),
 IMP(atoi),IMP(atol),IMP(strtol),IMP(strtoul),IMP(strtoll),MAP("strtod",soft_strtod),
 IMP(snprintf),IMP(vsnprintf),IMP(sprintf),IMP(vsprintf),IMP(sscanf),IMP(printf),IMP(puts),IMP(putchar),
 IMP(fopen),IMP(fclose),IMP(fread),IMP(fseek),IMP(ftell),IMP(fgetc),IMP(fgets),
 MAP("fwrite",bridge_fwrite),MAP("fprintf",bridge_fprintf),MAP("vfprintf",bridge_vfprintf),MAP("fputc",bridge_fputc),MAP("fputs",bridge_fputs),MAP("fflush",bridge_fflush),
 MAP("open",bridge_open),IMP(close),IMP(read),IMP(write),IMP(lseek),MAP("stat",bridge_stat),MAP("fstat",bridge_fstat),MAP("mmap",bridge_mmap),MAP("munmap",bridge_munmap),MAP("madvise",no_op),MAP("cacheflush",bridge_cacheflush),
 MAP("__sF",android_stdio),MAP("__errno",errptr),MAP("__page_size",&page_size),MAP("__stack_chk_guard",&guard),MAP("__stack_chk_fail",fail_stack),
 MAP("_ctype_",&ctypes_ptr),MAP("_tolower_tab_",&lower_ptr),MAP("_toupper_tab_",&upper_ptr),
 IMP(isalnum),IMP(isalpha),IMP(isspace),IMP(isxdigit),IMP(isupper),IMP(tolower),IMP(toupper),
 MAP("pthread_mutex_init",mutex_init),MAP("pthread_mutex_lock",mutex_lock),MAP("pthread_mutex_unlock",mutex_unlock),MAP("pthread_mutex_destroy",mutex_destroy),MAP("pthread_once",once),MAP("pthread_key_create",key_create),MAP("pthread_key_delete",key_delete),MAP("pthread_getspecific",get_specific),MAP("pthread_setspecific",set_specific),
 MAP("pthread_cond_broadcast",no_op),MAP("gettid",thread_id),MAP("getpid",thread_id),MAP("getuid",no_op),MAP("geteuid",no_op),
 MAP("__cxa_atexit",no_op),MAP("__cxa_finalize",no_op),MAP("abort",fail_abort),MAP("exit",fail_exit),MAP("__assert2",fail_assert),MAP("__android_log_vprint",log_v),MAP("__android_log_print",log_p),
 MAP("dlopen",bridge_dlopen),MAP("dlsym",bridge_dlsym),MAP("dlclose",no_op),MAP("dlerror",bridge_dlerror),
 MAP("time",bridge_time),MAP("localtime",bridge_localtime),MAP("gmtime",bridge_gmtime),MAP("localtime_r",bridge_localtime_r),MAP("gmtime_r",bridge_gmtime_r),MAP("mktime",bridge_mktime),MAP("clock_gettime",bridge_clock),MAP("gettimeofday",bridge_gettimeofday),
 IMP(getenv),IMP(qsort),IMP(strerror),MAP("strerror_r",bridge_strerror_r),MAP("sysconf",bridge_sysconf),MAP("umask",no_op),IMP(basename),IMP(srand48),MAP("socket",offline_socket),
 MAP("log",soft_log),MAP("log10",soft_log10),MAP("exp",soft_exp),MAP("sqrt",soft_sqrt),MAP("cos",soft_cos),MAP("sin",soft_sin),MAP("pow",soft_pow),MAP("fmod",soft_fmod),MAP("cosf",soft_cosf),MAP("sinf",soft_sinf),MAP("ceilf",soft_ceilf),MAP("floorf",soft_floorf)
};
int imports_size=sizeof(imports);
void compat_init(void){
 for(int i=0;i<256;i++){
  unsigned char c=i;ctypes[i+1]=(isupper(c)?1:0)|(islower(c)?2:0)|(isdigit(c)?4:0)|(isspace(c)?8:0)|(ispunct(c)?16:0)|(iscntrl(c)?32:0)|(isxdigit(c)?64:0)|(c==' '?128:0);
  lower[i]=tolower(c);upper[i]=toupper(c);
 }
}
