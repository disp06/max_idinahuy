#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#define logmsg(...) do{printf(__VA_ARGS__);puts("");}while(0)
typedef int SceSize,SceUID;
static pthread_t tid;
static void *launch(void *);
static int mode;
#define sceKernelCreateThread(...) (mode==1?-10:1)
#define sceKernelStartThread(...) (mode==2?-11:-pthread_create(&tid,NULL,launch,NULL))
#define sceKernelWaitThreadEnd(...) pthread_join(tid,NULL)
#define sceKernelDeleteThread(...)
#define sceKernelDelayThread(x) usleep(x/20)
#define sceAudioOutOpenPort(...) 1
#define sceAudioOutReleasePort(...)
#define scePowerGetArmClockFrequency() 444
#define scePowerSetArmClockFrequency(x) 0
#define voice 1
#define sample_rate(v) 22050
#define utf16(...)
#define err_msg() "mock"
#define stream_stop(...)
static unsigned cursor, remaining, samples, chunks, pause_at, stall;
static _Atomic unsigned heard,stop_requested;
#define LEN 44123
static void *stream_start(int v,uint16_t *u,float f){
 if(cursor>1&&stall)usleep(100000);
 remaining=LEN;
 return &remaining;
}
static int stream_synth(void *s,int16_t *p,int n){
 if(n>remaining)n=remaining;
 for(int i=0;i<n;i++)p[i]=cursor;
 remaining-=n;
 return n;
}
static int next_text(char *s){if(cursor==chunks)return 0;cursor++;return 1;}
static int sceAudioOutOutput(int p,int16_t *pcm){
 if(!pcm)return 0;
 for(int i=0;i<1024;i++){
  assert(pcm[i]==(samples<chunks*LEN?samples/LEN+1:0));
  samples++;
 }
 usleep(2322);
 if(pause_at&&samples>=pause_at)stop_requested=1;
 return 0;
}
#include "audio.inc"
static void *launch(void *arg){playback(0,NULL);return NULL;}
int main(void){
 char t[]="test";
 for(mode=0;mode<3;mode++){
 stop_requested=samples=heard=pause_at=0;
 chunks=6;stall=1;cursor=1;
 assert(!speak_text(t)&&heard==chunks&&!gaps&&samples>=chunks*LEN);
 stall=0;chunks=20;cursor=1;samples=heard=0;
 assert(!speak_text(t)&&heard==chunks&&!gaps&&samples>=chunks*LEN);
 cursor=1;samples=heard=0;pause_at=60000;
 assert(!speak_text(t)&&heard==1&&stop_requested);
 assert(direct==(mode!=0));
 }
}
