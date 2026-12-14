#include "app.h"
#include "so_util.h"
#include <kubridge.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern so_default_dynlib imports[];
extern int imports_size;
extern void compat_init(void);
so_module mods[3];
static void *engine,*voice;
static void * (SOFT *create_engine)(void);
static int (SOFT *load_cert)(void*,const char*);
static void * (SOFT *load_voice)(void*,const char*,const char*);
static void * (SOFT *stream_start)(void*,const void*,float);
static int (SOFT *stream_synth)(void*,int16_t*,int);
static void (SOFT *stream_stop)(void*);
static int (SOFT *sample_rate)(void*);
static const char * (SOFT *err_msg)(void);
static int (SOFT *err_num)(void);
static int (SOFT *voice_param)(void*,const char*,void*);
static void *sym(const char*n) {void*p=(void*)so_symbol(&mods[0],n);if(!p)fatal_error("Missing engine API: %s",n);return p;}
/* The supplied engine also dispatches generated ARM code from its heap.
   Its ordinary mmap and cacheflush imports never see this dispatch. */
extern void ivona_generated_dispatch(void);

void ivona_prepare_generated_code(uintptr_t target) {
 uintptr_t address=target&~(uintptr_t)1;
 uintptr_t page=address&~(uintptr_t)4095;
 SceKernelMemBlockInfo info={.size=sizeof(info)};
 int result=sceKernelGetMemBlockInfoByAddr((void*)address,&info);
 if(result<0 || !(info.access&SCE_KERNEL_MEMORY_ACCESS_R)){
  fatal_error("IVONA callback is outside readable memory: %08x",(unsigned)target);
  return;
 }

 /* The same dispatch can call ordinary functions as well as generated code. */
 if(info.access&SCE_KERNEL_MEMORY_ACCESS_X)return;

 uintptr_t base=(uintptr_t)info.mappedBase;
 size_t capacity=info.mappedSize;
 if(page<base || page-base>=capacity || capacity-(page-base)<4096){
  fatal_error("IVONA callback page is outside its mapped block");
  return;
 }

 /* The generated ARM blocks in both device dumps have a two-word
    prefix. The first word is the block size. The second can be zero.
    A callback can branch across pages within the same block. */
 size_t remaining=capacity-(address-base);
 uint32_t length=0;
 uint32_t entry=0;
 if(remaining>=sizeof(entry))
  memcpy(&entry,(const void*)address,sizeof(entry));
 if(!(target&1) && address-base>=8 && (entry&0xffff0000u)==0xe92d0000u){
  uint32_t block_size;
  memcpy(&block_size,(const void*)(address-8),sizeof(block_size));
  if(block_size>=8 && block_size<=65536 && block_size-8<=remaining)
   length=block_size-8;
 }
 size_t span=4096;
 if(length!=0){
  size_t candidate=((address-page+length+4095)&~(size_t)4095);
  if(candidate<=capacity-(page-base))span=candidate;
 }
 if(span>4096)
  logmsg("IVONA generated block %08x: %u bytes across %u pages",
      (unsigned)address,(unsigned)length,(unsigned)(span/4096));

 result=kuKernelMemProtect((void*)page,span,
     KU_KERNEL_PROT_READ|KU_KERNEL_PROT_WRITE|KU_KERNEL_PROT_EXEC);
 if(result<0){
  fatal_error("IVONA callback %08x protection failed: %08x",
      (unsigned)target,(unsigned)result);
  return;
 }
 kuKernelFlushCaches((void*)page,span);
}

/* Enter at the engine's BLX r3, preserve its arguments, then use the
   original function epilogue. The engine frame pointer is callee-saved. */
__asm__(
 ".pushsection .text.ivona_generated_dispatch,\"ax\",%progbits\n"
 ".arm\n"
 ".align 2\n"
 ".global ivona_generated_dispatch\n"
 ".type ivona_generated_dispatch,%function\n"
 "ivona_generated_dispatch:\n"
 "push {r0-r3}\n"
 "mov r0,r3\n"
 "bl ivona_prepare_generated_code\n"
 "pop {r0-r3}\n"
 "blx r3\n"
 "sub sp,fp,#4\n"
 "pop {fp,pc}\n"
 ".size ivona_generated_dispatch,.-ivona_generated_dispatch\n"
 ".popsection\n"
);

static int patch_generated_dispatch(so_module *module) {
 static const uint32_t original[]={
  0xe12fff33,0xe1a03000,0xe1a00003,0xe24bd004,0xe8bd8800
 };
 const size_t offset=0xdc8c8;
 uintptr_t address=module->text_base+offset;
 if(module->text_size<offset+sizeof(original) ||
    memcmp((const void*)address,original,sizeof(original))!=0){
  logmsg("Unsupported IVONA engine revision for generated speech code");
  return -1;
 }
 uint32_t patch[]={0xe51ff004,(uintptr_t)ivona_generated_dispatch};
 int result=kuKernelCpuUnrestrictedMemcpy((void*)address,patch,sizeof(patch));
 if(result<0 || memcmp((const void*)address,patch,sizeof(patch))!=0){
  logmsg("Cannot install IVONA generated code adapter");
  return -1;
 }
 kuKernelFlushCaches((const void*)address,sizeof(patch));
 return 0;
}

int voice_init(void){
 compat_init();
 const char *names[]={"libttsivonavoice.so","libvoice_ru_maxim.so","libtiver.so"};
 for(int i=0;i<3;i++){
  char path[256];snprintf(path,sizeof(path),VOICE "%s",names[i]);
  logmsg("Loading %s",path);
  int r=so_load(&mods[i],path,0x98000000+i*0x01000000);
  if(r<0){logmsg("Load failed %08x. Check data and kubridge.",r);return -1;}
  so_relocate(&mods[i]);
 }
 for(int i=0;i<3;i++){so_resolve(&mods[i],imports,imports_size,0);so_flush_caches(&mods[i]);}
 if(patch_generated_dispatch(&mods[0])<0)return -1;
 for(int i=0;i<3;i++){logmsg("Initializing %s",names[i]);so_initialize(&mods[i]);}
 create_engine=sym("tts_create");load_cert=sym("tts_load_certificate");load_voice=sym("tts_load_voice");
 stream_start=sym("tts_streamer_start");stream_synth=sym("tts_streamer_synth0");stream_stop=sym("tts_streamer_stop");
 sample_rate=sym("tts_voice_sample_rate");err_msg=sym("tts_errmsg");err_num=sym("tts_errno");voice_param=sym("tts_voice_param");
 engine=create_engine();if(!engine){logmsg("tts_create failed: %s",err_msg());return -1;}
 FILE*f=fopen(VOICE "certificate.txt","rb");if(!f){logmsg("Missing certificate.txt");return -1;}
 char cert[16384];size_t n=fread(cert,1,sizeof(cert)-1,f);fclose(f);cert[n]=0;
 int rc=load_cert(engine,cert);logmsg("Certificate result %d; %d %s",rc,err_num(),err_msg());
 if(!rc)return -1;
 logmsg("Checking Maxim voice database");
 FILE *database=fopen(VOICE "vox_ru_maxim22i","rb");
 if(!database){logmsg("Cannot open vox_ru_maxim22i");return -1;}
 long database_size=fseek(database,0,SEEK_END)==0 ? ftell(database) : -1;
 fclose(database);
 if(database_size!=207021376L){
  logmsg("Maxim database size %ld bytes; expected 207021376",database_size);
  return -1;
 }
 logmsg("Loading Maxim voice");
 voice=load_voice(engine,VOICE "libvoice_ru_maxim.so",VOICE "vox_ru_maxim22i");
 if(!voice){logmsg("Voice rejected: %d %s",err_num(),err_msg());return -1;}
 const char *encoding="UTF-16LE";if(voice_param(voice,"set:text_encoding",&encoding)!=1){logmsg("Cannot set UTF-16LE: %s",err_msg());return -1;}
 logmsg("Maxim loaded. Sample rate %d",sample_rate(voice));return 0;
}
static size_t utf16(const char*s,uint16_t*out,size_t cap){
 size_t n=0;const unsigned char*p=(const unsigned char*)s;
 while(*p&&n+2<cap){unsigned c=*p++;
  if(c>=0xc2&&c<=0xdf&&p[0]>=0x80&&p[0]<=0xbf){c=((c&31)<<6)|(p[0]&63);p++;}
  else if(c>=0xe0&&c<=0xef&&p[0]&&p[1]&&(p[0]&0xc0)==0x80&&(p[1]&0xc0)==0x80){c=((c&15)<<12)|((p[0]&63)<<6)|(p[1]&63);p+=2;}
  else if(c>=128)c='?';
  out[n++]=(uint16_t)c;
 }out[n]=0;return n;
}
// One producer (IVONA) and one consumer (audio port). Publish complete
// blocks only. A byte offset travels with the final audio of each chunk.
#define BLOCK 1024
#define SLOTS 512
typedef struct {
 int16_t pcm[BLOCK] __attribute__((aligned(64)));
 unsigned end;
} AudioBlock;
static AudioBlock ring[SLOTS];
static _Atomic unsigned written, played, finished, failed;
static unsigned preroll, gaps;
static int port;

static unsigned previous;
static int direct;
static void consume_block(void){
 AudioBlock *b=&ring[played%SLOTS];
 int r=sceAudioOutOutput(port,b->pcm);
 if(r<0){failed=1;logmsg("PCM output error %08x",(unsigned)r);return;}
 if(previous)heard=previous;
 previous=b->end;
 played++;
}
static void publish_block(void){
 written++;
 if(direct&&!stop_requested&&!failed)consume_block();
}
static int playback(SceSize size,void *arg){
 int buffering=1;
 while(!stop_requested){
  unsigned done=finished, available=written-played;
  if(!available && done)break;
  if(!available && !buffering){buffering=1;gaps++;}
  if(buffering && !done && available<preroll){
   sceKernelDelayThread(3000);
   continue;
  }
  buffering=0;
  consume_block();
  if(failed)break;
 }
 return 0;
}

static AudioBlock *reserve_block(void){
 while(written-played>=SLOTS && !stop_requested && !failed)
  sceKernelDelayThread(4000);
 if(stop_requested||failed)return NULL;
 AudioBlock *b=&ring[written%SLOTS];
 b->end=0;
 return b;
}

int speak_text(char *text){
 if(!voice)return -1;
 int rate=sample_rate(voice);
 if(rate<=0||rate>48000)return -1;
 port=sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM,BLOCK,rate,SCE_AUDIO_OUT_MODE_MONO);
 if(port<0){logmsg("Audio port failed %08x",port);return -1;}
 written=played=finished=failed=0;
 gaps=0;
 preroll=(rate*3+BLOCK-1)/BLOCK;
 previous=0;
 // Use the same user priority as the running synthesis worker.
 SceUID th=sceKernelCreateThread("maxim_pcm",playback,0x10000100,64*1024,0,0,NULL);
 int start=th<0?th:sceKernelStartThread(th,0,NULL);
 direct=start<0;
 if(direct){
  logmsg("PCM thread %s failed %08x, direct playback",th<0?"create":"start",(unsigned)start);
  if(th>=0)sceKernelDeleteThread(th);
 }
 logmsg("%s at %d Hz",direct?"Direct playback":"Buffering",rate);
 int old_clock=scePowerGetArmClockFrequency();
 int boosted=old_clock>0 && old_clock<444 && scePowerSetArmClockFrequency(444)>=0;
 int rc=1,used=0;
 AudioBlock *b=NULL;
 int16_t pcm[BLOCK] __attribute__((aligned(64)));
 while(rc>0&&!stop_requested&&!failed){
  uint16_t u[4096];utf16(text,u,4096);
  void *stream=stream_start(voice,u,-1.0f);
  if(!stream){logmsg("Start failed: %s",err_msg());rc=-1;break;}
  while(!stop_requested&&!failed){
   if(!b)b=reserve_block();
   if(!b)break;
   int n=stream_synth(stream,pcm,BLOCK);
   if(n<0||n>BLOCK){logmsg("Synthesis failed: %s",err_msg());rc=-1;break;}
   int offset=0;
   while(offset<n){
    if(!b)b=reserve_block();
    if(!b)break;
    int take=n-offset<BLOCK-used?n-offset:BLOCK-used;
    memcpy(b->pcm+used,pcm+offset,take*sizeof(*pcm));
    used+=take;offset+=take;
    if(used==BLOCK){
     if(offset==n&&n<BLOCK)b->end=cursor;
     publish_block();b=NULL;used=0;
    }
   }
   if(n<BLOCK){if(b)b->end=cursor;break;}
  }
  stream_stop(stream);
  if(rc<0||stop_requested||failed)break;
  rc=next_text(text);
  if(rc<0)logmsg("Cannot read next text");
 }
 if(!stop_requested&&!failed&&b&&(used||b->end)){
  memset(b->pcm+used,0,(BLOCK-used)*sizeof(*b->pcm));
  publish_block();
 }
 finished=1;
 if(!direct){
  sceKernelWaitThreadEnd(th,NULL,NULL);
  sceKernelDeleteThread(th);
 }
 if(played && sceAudioOutOutput(port,NULL)<0)failed=1;
 if(previous&&!failed&&!stop_requested)heard=previous;
 sceAudioOutReleasePort(port);
 if(boosted)scePowerSetArmClockFrequency(old_clock);
 logmsg("PCM blocks %u, rebuffer events %u, %s",(unsigned)played,gaps,
        failed?"audio error":rc<0?"speech error":stop_requested?"paused":"complete");
 return failed||rc<0?-1:0;
}
