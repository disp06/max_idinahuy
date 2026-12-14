/* Data sync: fetch manifest.json from the server, keep local files that match
   it, and download the rest. A download is renamed into place only after its
   size and SHA-256 match, so a corrupt transfer never replaces a good file. */
#include "app.h"
#include <psp2/net/http.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <stdint.h>

#define DATA_URL "http://79.164.215.46/max/maxim/"
#define MANIFEST_NAME "manifest.json"
#define CACHE_FILE ROOT "sync.cache"
#define MAX_FILES 64
#define MAX_PATH_LEN 160
#define HASH_LEN 64
#define IO_BUFFER_SIZE (64*1024)
#define NET_MEMORY (1024*1024)
#define HTTP_MEMORY (1024*1024)
#define ATTEMPTS 3

typedef struct{
 char path[MAX_PATH_LEN];
 unsigned long long size;
 char sha[HASH_LEN+1];
 int ok;
} file_entry;

typedef struct{uint32_t h[8];uint64_t bits;unsigned char block[64];size_t used;} sha256_state;

static file_entry files[MAX_FILES];
static int file_total;
static unsigned char io_buffer[IO_BUFFER_SIZE];
static char cache_text[16384];

static const uint32_t sha_k[64]={
 0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
 0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
 0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
 0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
 0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
 0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
 0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
 0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static uint32_t rotr32(uint32_t x,int n){return (x>>n)|(x<<(32-n));}

static void sha_init(sha256_state *s){
 static const uint32_t iv[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
 memcpy(s->h,iv,sizeof(iv));s->bits=0;s->used=0;
}

static void sha_block(sha256_state *s,const unsigned char *p){
 uint32_t w[64],a,b,c,d,e,f,g,hh,t1,t2;
 for(int i=0;i<16;i++)
  w[i]=((uint32_t)p[4*i]<<24)|((uint32_t)p[4*i+1]<<16)|((uint32_t)p[4*i+2]<<8)|(uint32_t)p[4*i+3];
 for(int i=16;i<64;i++){
  uint32_t s0=rotr32(w[i-15],7)^rotr32(w[i-15],18)^(w[i-15]>>3);
  uint32_t s1=rotr32(w[i-2],17)^rotr32(w[i-2],19)^(w[i-2]>>10);
  w[i]=w[i-16]+s0+w[i-7]+s1;
 }
 a=s->h[0];b=s->h[1];c=s->h[2];d=s->h[3];e=s->h[4];f=s->h[5];g=s->h[6];hh=s->h[7];
 for(int i=0;i<64;i++){
  t1=hh+(rotr32(e,6)^rotr32(e,11)^rotr32(e,25))+((e&f)^(~e&g))+sha_k[i]+w[i];
  t2=(rotr32(a,2)^rotr32(a,13)^rotr32(a,22))+((a&b)^(a&c)^(b&c));
  hh=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
 }
 s->h[0]+=a;s->h[1]+=b;s->h[2]+=c;s->h[3]+=d;s->h[4]+=e;s->h[5]+=f;s->h[6]+=g;s->h[7]+=hh;
}

static void sha_update(sha256_state *s,const unsigned char *p,size_t n){
 s->bits+=(uint64_t)n*8;
 while(n){
  size_t k=64-s->used;
  if(k>n)k=n;
  memcpy(s->block+s->used,p,k);
  s->used+=k;p+=k;n-=k;
  if(s->used==64){sha_block(s,s->block);s->used=0;}
 }
}

static void sha_finish(sha256_state *s,char *hex){
 unsigned char pad[72]={0x80},len[8];
 uint64_t bits=s->bits;
 size_t padding=s->used<56?56-s->used:120-s->used;
 for(int i=0;i<8;i++)len[i]=(unsigned char)(bits>>(56-8*i));
 sha_update(s,pad,padding);
 sha_update(s,len,8);
 for(int i=0;i<8;i++)sprintf(hex+8*i,"%08x",(unsigned)s->h[i]);
 hex[HASH_LEN]=0;
}

static int hash_file(const char *path,char *hex){
 FILE *f=fopen(path,"rb");
 if(!f)return 0;
 sha256_state s;
 sha_init(&s);
 size_t n;
 while((n=fread(io_buffer,1,sizeof(io_buffer),f))>0)sha_update(&s,io_buffer,n);
 int failed=ferror(f);
 fclose(f);
 if(failed)return 0;
 sha_finish(&s,hex);
 return 1;
}

static const char *json_value(const char *p,const char *key){
 char pattern[40];
 snprintf(pattern,sizeof(pattern),"\"%s\"",key);
 p=strstr(p,pattern);
 if(!p)return NULL;
 p+=strlen(pattern);
 while(*p&&*p!=':')p++;
 if(!*p)return NULL;
 p++;
 while(isspace((unsigned char)*p))p++;
 return p;
}

static const char *json_string(const char *p,const char *key,char *out,size_t cap){
 p=json_value(p,key);
 if(!p||*p!='"')return NULL;
 p++;
 size_t n=0;
 while(*p&&*p!='"'){
  if(n+1>=cap)return NULL;
  out[n++]=*p++;
 }
 if(*p!='"')return NULL;
 out[n]=0;
 return p+1;
}

static const char *json_number(const char *p,const char *key,unsigned long long *out){
 p=json_value(p,key);
 if(!p)return NULL;
 char *end;
 unsigned long long v=strtoull(p,&end,10);
 if(end==p)return NULL;
 *out=v;
 return end;
}

static int valid_entry(const file_entry *e){
 if(!e->path[0]||e->path[0]=='/'||strchr(e->path,'\\')||strchr(e->path,':')||strstr(e->path,".."))return 0;
 // The manifest is served over HTTP. Only accept the tested ARM libraries.
 static const struct {const char *name,*digest;} pins[]={
  {"voice/libtiver.so","7df535b536b148a31ad3f6ab125632f757ca09235b29b4594df21131a4466cd4"},
  {"voice/libttsivonavoice.so","6fe932b665fc7ea4a052c7a7f0f27bda1a8930a43d2b25749480771e25776f28"},
  {"voice/libvoice_ru_maxim.so","2bb8aa13ff75398912ffaaa523ad1cc0ae1e1a070c190cb38923df289ab3cb76"},
 };
 if(strncmp(e->path,"voice/",6)&&strncmp(e->path,"books/",6))return 0;
 if(strchr(e->path+6,'/'))return 0;
 for(unsigned i=0;i<sizeof(pins)/sizeof(pins[0]);i++){
  if(!strcasecmp(e->path,pins[i].name))
   return !strcmp(e->path,pins[i].name)&&e->size>0&&!strcasecmp(e->sha,pins[i].digest);
 }
 if(e->size==0||strlen(e->sha)!=HASH_LEN)return 0;
 for(int i=0;i<HASH_LEN;i++)if(!isxdigit((unsigned char)e->sha[i]))return 0;
 return 1;
}

/* Manifest entries are written as {"path":..,"size":..,"sha256":..} in that order. */
static int parse_manifest(const char *text){
 const char *p=text;
 file_total=0;
 while(file_total<MAX_FILES&&(p=strstr(p,"\"path\""))){
  file_entry *e=&files[file_total];
  p=json_string(p,"path",e->path,sizeof(e->path));
  if(p)p=json_number(p,"size",&e->size);
  if(p)p=json_string(p,"sha256",e->sha,sizeof(e->sha));
  if(!p||!valid_entry(e))return -1;
  e->ok=0;
  file_total++;
 }
 return file_total>0?0:-1;
}

static void load_cache(void){
 cache_text[0]=0;
 FILE *f=fopen(CACHE_FILE,"rb");
 if(!f)return;
 size_t n=fread(cache_text,1,sizeof(cache_text)-1,f);
 cache_text[n]=0;
 fclose(f);
}

static int cache_has(const file_entry *e){
 char line[MAX_PATH_LEN+HASH_LEN+40];
 snprintf(line,sizeof(line),"%s %llu %s\n",e->sha,e->size,e->path);
 return strstr(cache_text,line)!=NULL;
}

/* The cache lists files that already passed the hash check, so unchanged
   files are not hashed again on every launch. */
static void save_cache(void){
 FILE *f=fopen(ROOT "sync.cache.tmp","w");
 if(!f)return;
 int ok=1;
 for(int i=0;i<file_total;i++)
  if(files[i].ok&&fprintf(f,"%s %llu %s\n",files[i].sha,files[i].size,files[i].path)<0)ok=0;
 if(fclose(f)!=0)ok=0;
 if(ok){remove(CACHE_FILE);rename(ROOT "sync.cache.tmp",CACHE_FILE);}
}

static void make_parents(const char *path){
 char dir[768];
 snprintf(dir,sizeof(dir),"%s",path);
 for(char *p=dir+strlen(ROOT);*p;p++)
  if(*p=='/'){*p=0;sceIoMkdir(dir,0777);*p='/';}
}

static int local_ok(const file_entry *e,const char *path){
 struct stat st;
 if(stat(path,&st)||(unsigned long long)st.st_size!=e->size)return 0;
 if(cache_has(e)&&!strstr(e->path,".so"))return 1;
 logmsg("Verifying %s",e->path);
 char got[HASH_LEN+1];
 return hash_file(path,got)&&!strcasecmp(got,e->sha);
}

static int net_start(void){
 static int stage;
 if(stage==0){if(sceSysmoduleLoadModule(SCE_SYSMODULE_NET)<0)return -1;stage++;}
 if(stage==1){if(sceSysmoduleLoadModule(SCE_SYSMODULE_HTTP)<0)return -1;stage++;}
 int r;
 if(stage==2){
  SceNetInitParam param={0};
  param.memory=malloc(NET_MEMORY);param.size=NET_MEMORY;
  if(!param.memory)return -1;
  r=sceNetInit(&param);
  if(r<0){free(param.memory);logmsg("Network init failed %08x",(unsigned)r);return -1;}
  stage++;
 }
 if(stage==3){
  r=sceNetCtlInit();
  if(r<0){logmsg("Network control init failed %08x",(unsigned)r);return -1;}
  stage++;
 }
 r=sceHttpInit(HTTP_MEMORY);
 if(r<0){logmsg("HTTP init failed %08x",(unsigned)r);return -1;}
 return 0;
}

static int download_once(int tmpl,const char *url,const char *part,unsigned long long size,const char *sha,const char *label){
 int conn=sceHttpCreateConnectionWithURL(tmpl,url,0);
 if(conn<0){logmsg("%s: connection failed %08x",label,(unsigned)conn);return -1;}
 int req=sceHttpCreateRequestWithURL(conn,SCE_HTTP_METHOD_GET,url,0);
 if(req<0){
  logmsg("%s: request failed %08x",label,(unsigned)req);
  sceHttpDeleteConnection(conn);
  return -1;
 }
 int result=-1,status=0;
 int r=sceHttpSendRequest(req,NULL,0);
 if(r>=0)r=sceHttpGetStatusCode(req,&status);
 if(r<0)logmsg("%s: network error %08x",label,(unsigned)r);
 else if(status!=SCE_HTTP_STATUS_CODE_OK)logmsg("%s: HTTP status %d",label,status);
 else{
  FILE *f=fopen(part,"wb");
  if(!f)logmsg("Cannot write %s",part);
  else{
   sha256_state s;
   sha_init(&s);
   unsigned long long total=0;
   unsigned next=10;
   int ok=1;
   for(;;){
    int n=sceHttpReadData(req,io_buffer,sizeof(io_buffer));
    if(n<0){logmsg("%s: read error %08x",label,(unsigned)n);ok=0;break;}
    if(n==0)break;
    if(total+(unsigned)n>(size?size:65535)){logmsg("%s: oversized response",label);ok=0;break;}
    if(fwrite(io_buffer,1,(size_t)n,f)!=(size_t)n){logmsg("%s: write failed, storage may be full",label);ok=0;break;}
    sha_update(&s,io_buffer,(size_t)n);
    total+=(unsigned long long)n;
    if(size){
     unsigned pct=(unsigned)(total*100/size);
     if(pct>=next&&pct<100){logmsg("%s: %u%%",label,pct);next+=10;}
    }
   }
   if(fclose(f)!=0)ok=0;
   char got[HASH_LEN+1];
   if(ok&&size&&total!=size){logmsg("%s: got %llu bytes, expected %llu",label,total,size);ok=0;}
   if(ok&&sha){
    sha_finish(&s,got);
    if(strcasecmp(got,sha)){logmsg("%s: hash mismatch",label);ok=0;}
   }
   if(ok)result=0;
   else remove(part);
  }
 }
 sceHttpDeleteRequest(req);
 sceHttpDeleteConnection(conn);
 return result;
}

static int download(int tmpl,const char *name,const char *dest,unsigned long long size,const char *sha){
 char url[512],part[768];
 snprintf(url,sizeof(url),"%s%s",DATA_URL,name);
 snprintf(part,sizeof(part),"%s.part",dest);
 for(int attempt=1;attempt<=ATTEMPTS;attempt++){
  if(download_once(tmpl,url,part,size,sha,name)==0){
   remove(dest);
   if(rename(part,dest)==0)return 0;
   logmsg("Cannot install %s",name);
   return -1;
  }
  if(attempt<ATTEMPTS)logmsg("Retrying %s (%d/%d)",name,attempt+1,ATTEMPTS);
 }
 return -1;
}

static int sync_files(int tmpl){
 char local[768];
 int failed=0,pending=0;
 load_cache();
 for(int i=0;i<file_total;i++){
  file_entry *e=&files[i];
  snprintf(local,sizeof(local),ROOT "%s",e->path);
  e->ok=local_ok(e,local);
 }
 save_cache();
 for(int i=0;i<file_total;i++){
  file_entry *e=&files[i];
  if(e->ok)continue;
  pending++;
  snprintf(local,sizeof(local),ROOT "%s",e->path);
  make_parents(local);
  logmsg("Downloading %s",e->path);
  if(download(tmpl,e->path,local,e->size,e->sha)==0){
   logmsg("Installed %s (%llu bytes, SHA-256 OK)",e->path,e->size);
   e->ok=1;
   save_cache();
  }else failed++;
 }
 if(failed)logmsg("Data sync: %d file(s) failed. Check the network and restart.",failed);
 else if(pending)logmsg("Maxim data updated");
 else logmsg("Maxim data is up to date");
 return failed;
}

int data_sync(void){
 logmsg("Checking Maxim data on server");
 if(net_start()<0){logmsg("Data sync skipped: network unavailable");return -1;}
 int tmpl=sceHttpCreateTemplate("MaximVita/0.2.4",SCE_HTTP_VERSION_1_1,0);
 if(tmpl<0){logmsg("HTTP template failed %08x",(unsigned)tmpl);sceHttpTerm();return -1;}
 int failed=-1;
 if(download(tmpl,MANIFEST_NAME,ROOT MANIFEST_NAME,0,NULL)==0){
  FILE *f=fopen(ROOT MANIFEST_NAME,"rb");
  char *text=malloc(65536);
  size_t n=(f&&text)?fread(text,1,65535,f):0;
  if(f)fclose(f);
  if(text&&n>0){
   text[n]=0;
   if(parse_manifest(text)==0){logmsg("Manifest HTTP 200: %d files",file_total);failed=sync_files(tmpl);}
   else logmsg("Data manifest is invalid");
  }else logmsg("Cannot read data manifest");
  free(text);
 }else logmsg("Cannot fetch data manifest");
 sceHttpDeleteTemplate(tmpl);
 sceHttpTerm();
 return failed;
}
