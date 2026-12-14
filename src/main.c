#include "app.h"
#include <vita2d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <dirent.h>
#include <sys/stat.h>
unsigned int _newlib_heap_size_user=256*1024*1024;
_Atomic int stop_requested;
_Atomic unsigned heard;
unsigned cursor;
static vita2d_font *font;
static SceKernelLwMutexWork lock;
static char last_status[512]="Press X to initialize IVONA Maxim.";
static int command,busy,ready,attempted;
static _Atomic int syncing,completed;
static int welcome=1,silent=1,installed,zoom=2,focus,pace,automatic;
static uint64_t deadline;
static const int sizes[]={16,19,21,30},seconds[]={15,30,45,60,90};
static const char *size_names[]={"Small","Medium","Regular","Large"};
static const char *intervals[]={"15 seconds","30 seconds","45 seconds","60 seconds","90 seconds"};
static size_t history[128];
static unsigned depth;
static int have_voice(void){
 struct stat st;
 return !stat(VOICE "vox_ru_maxim22i",&st)&&st.st_size==207021376L
  && !stat(VOICE "libttsivonavoice.so",&st)&&!stat(VOICE "libvoice_ru_maxim.so",&st)
  && !stat(VOICE "libtiver.so",&st)&&!stat(VOICE "certificate.txt",&st);
}
#define CHUNK_BYTES 512
static char job[4096];
static char names[128][256];
static int folders[128],file_count,selected;
static const char *test="Привет! Это Максим. Я читаю книги на PlayStation Vita без подключения к интернету.";
void logmsg(const char*fmt,...){
 char text[512];va_list ap;va_start(ap,fmt);vsnprintf(text,sizeof(text),fmt,ap);va_end(ap);
 sceKernelLockLwMutex(&lock,1,NULL);snprintf(last_status,sizeof(last_status),"%s",text);
 FILE*f=fopen(ROOT "run.log","a");if(f){fprintf(f,"[%llu] %s\n",(unsigned long long)sceKernelGetProcessTimeWide(),text);fclose(f);}
 sceKernelUnlockLwMutex(&lock,1);
}
void fatal_error(const char*fmt,...){
 stop_requested=1;
 char text[512];va_list ap;va_start(ap,fmt);vsnprintf(text,sizeof(text),fmt,ap);va_end(ap);logmsg("STOPPED: %s",text);
 sceKernelLockLwMutex(&lock,1,NULL);busy=0;ready=0;sceKernelUnlockLwMutex(&lock,1);
 sceKernelExitDeleteThread(-1);
}
static FILE *book;
static size_t book_size, position, book_start, page_end;
static char book_path[704], book_root[512]="ux0:books/", directory[512];
static char preview[8192];
static int orientation, light, accent, shift_enabled, settings, picker, setting, screen_off;
static const char *orientation_names[]={"Landscape","Portrait (buttons up)","Portrait flipped"};
static const char *accent_names[]={"Mint","Cyan","Amber","Violet","Rose","Lime"};
static const unsigned accents[]={0xffaee071,0xffedcc47,0xff55c8ff,0xffffa7be,0xffa68aff,0xff75e0bd};
static vita2d_texture *portrait;
static int width=960,height=544,dx,dy;
static unsigned fg,highlight,panel,background;
extern float _vita2d_ortho_matrix[16];

static int utf8_width(const unsigned char *p){
 int count=*p<128?1:(*p&0xe0)==0xc0?2:(*p&0xf0)==0xe0?3:4;
 for(int k=1;k<count;k++)if(!p[k]||(p[k]&0xc0)!=0x80)return 1;
 return count;
}
#include "text.h"
static void label(int x,int y,int size,unsigned color,const char *s){
 render_line(x+dx,y+dy,size,color,s,1);
}
static void box(int x,int y,int w,int h,unsigned color){
 vita2d_draw_rectangle(x+dx,y+dy,w,h,color);
}
static void fit_label(int x,int y,int size,unsigned color,const char *s){
 char line[768];size_t n=0;
 while(*s && n+5<sizeof(line)){
  int length=utf8_width((const unsigned char*)s);
  memcpy(line+n,s,length);line[n+length]=0;
  if(render_line(0,0,size,fg,line,0)>width-x-24)break;
  n+=length;s+=length;
 }
 line[n]=0;label(x,y,size,color,line);
}
static size_t wrap(const char *text,int x,int y,int lines,int size,int gap,int draw){
 const char *p=text;
 for(int l=0;l<lines&&*p;l++){
  char line[512];size_t n=0,space=0;const char *start=p;
  while(*p&&*p!='\n'&&n+5<sizeof(line)){
   int count=utf8_width((const unsigned char*)p);
   memcpy(line+n,p,count);line[n+count]=0;
   if(n && render_line(0,0,size,fg,line,0)>width-x-26)break;
   n+=count;if(*p==' ')space=n;p+=count;
  }
  if(*p&&*p!='\n'&&space&&space<n){n=space;p=start+n;}
  line[n]=0;if(draw)label(x,y,size,fg,line);y+=gap;
  if(*p=='\n')p++;
 }
 return p-text;
}
static int join_path(char *out,size_t cap,const char *dir,const char *name){
 int n=snprintf(out,cap,"%s%s",dir,name);
 return n>=0&&(size_t)n<cap;
}
static void scan_books(void){
 file_count=0;selected=0;
 DIR *d=opendir(directory);if(!d)return;
 struct dirent *e;
 while(file_count<128&&(e=readdir(d))){
  if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
  size_t n=strlen(e->d_name);
  char path[704];struct stat st;
  if(n>=sizeof(names[0]) || !join_path(path,sizeof(path),directory,e->d_name) || stat(path,&st))continue;
  int folder=S_ISDIR(st.st_mode);
  if(!folder&&(picker||!S_ISREG(st.st_mode)||n<5||strcasecmp(e->d_name+n-4,".txt")))continue;
  strcpy(names[file_count],e->d_name);folders[file_count++]=folder;
 }
 closedir(d);
}
/* Some Vita mounts reject renaming over an existing file. Preserve the
   previous record until the replacement is safely in place. */
static int replace_record(const char *tmp,const char *path){
 if(rename(tmp,path)==0)return 1;
 char backup[730];
 int len=snprintf(backup,sizeof(backup),"%s.bak",path);
 if(len<0||(size_t)len>=sizeof(backup))return 0;
 if(rename(path,backup)!=0)return 0;
 if(rename(tmp,path)==0){remove(backup);return 1;}
 rename(backup,path);
 return 0;
}
static FILE *open_record(const char *path){
 FILE *f=fopen(path,"r");
 if(f)return f;
 char backup[730];
 int len=snprintf(backup,sizeof(backup),"%s.bak",path);
 if(len<0||(size_t)len>=sizeof(backup))return NULL;
 return fopen(backup,"r");
}
static void save_settings(void){
 FILE *f=fopen(ROOT "reader.cfg.tmp","w");
 if(!f){logmsg("Could not save settings");return;}
 int ok=fprintf(f,"%d %d %d %d\n%s\n",orientation,light,accent,shift_enabled,book_root)>=0;
 if(ok)ok=fprintf(f,"MAX4 %d %d %d\n",silent,zoom,pace)>=0;
 if(fclose(f)!=0)ok=0;
 if(!ok||!replace_record(ROOT "reader.cfg.tmp",ROOT "reader.cfg"))logmsg("Could not save settings");
}
static void load_settings(void){
 FILE *f=open_record(ROOT "reader.cfg");
 if(!f)return;
 char path[512];int o,l,a,s;
 if(fscanf(f,"%d %d %d %d\n",&o,&l,&a,&s)==4&&fgets(path,sizeof(path),f)){
  path[strcspn(path,"\r\n")]=0;
  size_t n=strlen(path);
  if(n&&path[n-1]=='/'&&(!strncmp(path,"ux0:",4)||!strncmp(path,"uma0:",5)))
   strcpy(book_root,path);
  if(o>=0&&o<3)orientation=o;
  light=!!l;if(a>=0&&a<6)accent=a;shift_enabled=!!s;
  int m,z,t;
  if(fscanf(f," MAX4 %d %d %d",&m,&z,&t)==3){
   welcome=0;silent=!!m;
   if(z>=0&&z<4)zoom=z;
   if(t>=0&&t<5)pace=t;
  }
 }
 fclose(f);
}
static void save_position(void){
 if(!book)return;
 char path[720],tmp[730];
 snprintf(path,sizeof(path),"%s.pos",book_path);
 snprintf(tmp,sizeof(tmp),"%s.tmp",path);
 FILE *f=fopen(tmp,"w");
 if(!f){logmsg("Could not save bookmark");return;}
 int ok=fprintf(f,"%u\n",(unsigned)position)>=0;
 if(fclose(f)!=0)ok=0;
 if(!ok||!replace_record(tmp,path))logmsg("Could not save bookmark");
}
static int read_window(size_t offset,char *out,size_t capacity){
 if(fseek(book,(long)offset,SEEK_SET)!=0)return 0;
 size_t count=fread(out,1,capacity-1,book);
 if(ferror(book)){clearerr(book);return 0;}
 out[count]=0;
 return 1;
}
static void refresh_preview(void){
 if(!read_window(position,preview,sizeof(preview))){
  preview[0]=0;logmsg("Could not read book");
 }
}
static void sync_position(int forward){
 if(position<book_start)position=book_start;
 if(position>=book_size)return;
 if(fseek(book,(long)position,SEEK_SET)!=0)return;
 int c=fgetc(book);
 while(position>book_start&&c!=EOF&&(c&0xc0)==0x80){
  if(forward){position++;c=fgetc(book);}
  else {position--;if(fseek(book,(long)position,SEEK_SET)!=0)break;c=fgetc(book);}
 }
}
static void open_book(void){
 if(!file_count)return;
 if(folders[selected]){
  char next[512];
  if(join_path(next,sizeof(next)-1,directory,names[selected])){
   strcat(next,"/");strcpy(directory,next);scan_books();
  }
  return;
 }
 if(picker||!join_path(book_path,sizeof(book_path),directory,names[selected]))return;
 FILE *f=fopen(book_path,"rb");
 if(!f){logmsg("Cannot open book");return;}
 long n=fseek(f,0,SEEK_END)==0?ftell(f):-1;
 if(n<0||fseek(f,0,SEEK_SET)!=0){fclose(f);logmsg("Cannot read book size");return;}
 unsigned char bom[3];
 book_start=fread(bom,1,3,f)==3&&!memcmp(bom,"\xef\xbb\xbf",3)?3:0;
 depth=focus=automatic=0;book=f;book_size=(size_t)n;position=book_start;page_end=position;
 char saved[720];snprintf(saved,sizeof(saved),"%s.pos",book_path);
 f=open_record(saved);
 if(f){unsigned off;if(fscanf(f,"%u",&off)==1&&off<=book_size)position=off;fclose(f);}
 sync_position(1);refresh_preview();logmsg("Opened %s",names[selected]);
}
// The UI owns book. Read ahead through a separate handle so preview seeks are safe.
int next_text(char *out){
 if(!book || cursor>=book_size)return 0;
 FILE *input=fopen(book_path,"rb");
 if(!input)return -1;
 size_t count=fseek(input,cursor,SEEK_SET)==0?fread(out,1,CHUNK_BYTES,input):0;
 int failed=ferror(input);
 fclose(input);
 if(!count||failed)return -1;
 out[count]=0;
 size_t n=strlen(out),limit=n,cut=0;
 for(size_t i=0;i<limit;i++){
  if(strchr(".!?\n",out[i]))cut=i+1;
 }
 if(cut>=CHUNK_BYTES/2)n=cut;
  if(n==limit&&cursor+n<book_size&&n){
  for(size_t j=n;j>n/2;j--)if(out[j-1]==' '){n=j;break;}
  size_t i=n-1;
  while(i&&((unsigned char)out[i]&0xc0)==0x80)i--;
  unsigned char first=out[i];
  size_t expected=first<128?1:(first&0xe0)==0xc0?2:(first&0xf0)==0xe0?3:4;
  if(n-i<expected)n=i;
 }
 if(!n)return -1;
 out[n]=0;cursor+=n;return 1;
}
static void parent_directory(void){
 size_t n=strlen(directory);
 if(!picker&&!strcmp(directory,book_root)){scan_books();return;}
 if(n&&directory[n-1]=='/')directory[--n]=0;
 char *slash=strrchr(directory,'/');
 if(slash)slash[1]=0;
 else {char *colon=strchr(directory,':');if(colon){colon[1]='/';colon[2]=0;}}
 scan_books();
}
static void projection(int w,int h){
 memset(_vita2d_ortho_matrix,0,16*sizeof(float));
 _vita2d_ortho_matrix[0]=2.0f/w;_vita2d_ortho_matrix[5]=-2.0f/h;
 _vita2d_ortho_matrix[10]=-2.0f;_vita2d_ortho_matrix[12]=-1;
 _vita2d_ortho_matrix[13]=1;_vita2d_ortho_matrix[14]=1;_vita2d_ortho_matrix[15]=1;
}
static void draw_reader(const char *status,int active){
 width=orientation?544:960;height=orientation?960:544;
 background=light?0xfff3f5f7:0xff000000;
 fg=light?0xff18212b:0xffe6edf2;
 panel=light?0xffe0e7eb:0xff151b20;
 highlight=accents[accent];update_ink();
 unsigned motion=(unsigned)(sceKernelGetProcessTimeWide()/45000000)%8;
 const int shifts[8][2]={{0,0},{1,0},{2,1},{1,2},{0,2},{-1,1},{-2,0},{-1,-1}};
 dx=shift_enabled?shifts[motion][0]:0;dy=shift_enabled?shifts[motion][1]:0;
 if(orientation)vita2d_start_drawing_advanced(portrait,0);
 else vita2d_start_drawing();
 projection(width,height);
 vita2d_set_clear_color(background);vita2d_clear_screen();
 int fs=silent?sizes[zoom]:21,gap=fs+6;
 if(book&&silent&&focus&&!settings){
  page_end=position+wrap(preview,24,fs+16,(height-36)/gap,fs,gap,1);
  box(24,height-10,(int)((width-48)*(uint64_t)position/(book_size?book_size:1)),2,highlight);
  goto finish;
 }
 box(20,20,width-40,2,highlight);box(20,20,2,53,highlight);
 label(34,56,30,fg,welcome?"HELLO, READER":settings&&!picker?"SETTINGS":"MAXIM / READER");
 label(34,81,16,fg,silent?"SELF-READING   /   0.2.4":"RUSSIAN VOICE   /   0.2.4");
 if(welcome){
  label(32,134,21,fg,"Hello! I'm Maxim, your offline reader.");
  label(32,166,18,fg,"You can call me Max. How do you want to read?");
  box(24,203,width-48,84,panel);box(24,203,4,84,highlight);
  label(42,236,20,fg,installed?"X    Use the installed Russian voice":"X    Download Russian TTS");
  label(42,266,16,fg,installed?"Ready to read aloud offline.":"Wi-Fi required once. Allow 250 MiB free.");
  box(24,299,width-48,84,panel);
  label(42,332,20,fg,"O    Read on my own");
  label(42,362,16,fg,"No downloads. Just open a UTF-8 TXT book.");
  label(32,427,18,fg,"Press START later to change modes or get TTS.");
  label(32,464,18,fg,"Thanks for reading with Max!");
  goto finish;
 }
 if(settings&&!picker){
  const char *labels[]={"Book folder","Orientation","Theme","Accent","Burn-in shift","Reading mode","Russian TTS","Text size","Auto-turn"};
  const char *values[]={book_root,orientation_names[orientation],light?"Light":"True black",accent_names[accent],shift_enabled?"On":"Off",silent?"Self-reading":"Read aloud",syncing?"Downloading...":installed?"X   Check / repair":"X   Download",size_names[zoom],intervals[pace]};
  for(int i=0;i<9;i++){
   int y=120+i*37;
   if(i==setting){box(20,y-25,width-40,34,panel);box(20,y-25,3,34,highlight);}
   label(32,y,19,fg,labels[i]);fit_label(197,y,18,fg,values[i]);
  }
 }else if(book&&!picker){
  fit_label(24,115,19,fg,strrchr(book_path,'/')+1);
  page_end=position+wrap(preview,24,150,(height-245)/gap,fs,gap,1);
  int progress=book_size?(int)((uint64_t)position*100/book_size):0;
  box(24,height-109,width-48,2,panel);
  box(24,height-109,(width-48)*progress/100,2,highlight);
 }else{
  fit_label(24,118,18,fg,directory);
  if(!file_count)label(24,154,18,fg,picker?"No subfolders":"No TXT files in this folder");
  int rows=(height-270)/32,first=selected>=rows?selected-rows+1:0;
  for(int i=first;i<file_count&&i<first+rows;i++){
   int y=151+(i-first)*32;
   if(i==selected){box(20,y-22,width-40,30,panel);box(20,y-22,3,30,highlight);}
   if(folders[i])label(30,y,16,fg,"DIR");
   fit_label(folders[i]?75:32,y,19,fg,names[i]);
  }
 }
 box(20,height-96,width-40,1,highlight);
 if(book&&silent&&!settings&&!syncing){
  char info[128];snprintf(info,sizeof(info),"%u%%    %s    Auto-turn: %s    %s",book_size?(unsigned)(position*100ull/book_size):0,size_names[zoom],automatic?intervals[pace]:"Off",page_end>=book_size?"End of book":"");
  label(24,height-73,15,fg,info);
 }else fit_label(24,height-73,15,fg,status);
 const char *hint=picker?"Square: choose folder   X: enter   O: back":
 settings?"D-pad: change    X: select    O / START: close":
 book&&silent?"Left/Right: page   Up/Down: size   X: focus":
 !book&&silent?"X: open   O: parent   START: settings":
 book?(active?"Triangle: pause   Select: display":"X: read   Triangle: save   Left/Right: page"):
 "X: open   Square: sample   O: parent   Start: settings";
 fit_label(24,height-43,16,fg,hint);
 if(picker)label(24,height-20,14,fg,"L / R: storage mount   START: cancel");
 else if(book&&silent&&!settings)label(24,height-20,14,fg,"Square: auto-turn   O: close   START: settings");
 else if(settings)label(24,height-20,14,fg,"Text size and auto-turn apply to self-reading.");
 else if(!settings)label(24,height-20,14,fg,"SELECT / DISPLAY");
 finish:
 vita2d_end_drawing();
 if(orientation){
  vita2d_wait_rendering_done();vita2d_start_drawing();projection(960,544);
  vita2d_clear_screen();
  vita2d_draw_texture_rotate_hotspot(portrait,480,272,
      orientation==1?1.570796327f:-1.570796327f,272,480);
  vita2d_end_drawing();
 }
 vita2d_swap_buffers();
}
static int worker(SceSize size,void*arg){
 for(;;){sceKernelLockLwMutex(&lock,1,NULL);int c=command;command=0;sceKernelUnlockLwMutex(&lock,1);
  if(!c){sceKernelDelayThread(20000);continue;}

  if(c==1){
   int r=voice_init();
   sceKernelLockLwMutex(&lock,1,NULL);
   ready=(r==0);
   sceKernelUnlockLwMutex(&lock,1);
   if(r==0&&!stop_requested&&job[0])speak_text(job);
  }else if(c==2&&!stop_requested)speak_text(job);
  sceKernelLockLwMutex(&lock,1,NULL);
  busy=0;
  sceKernelUnlockLwMutex(&lock,1);
 }
 return 0;
}
static int sync_worker(SceSize size,void*arg){
  completed=data_sync()==0?1:-1;
  sceKernelExitDeleteThread(0);
  return 0;
}
static void download_voice(void){
 if(syncing){logmsg("Download already running");return;}
 syncing=1;
 SceUID t=sceKernelCreateThread("data_sync",sync_worker,0x10000100,512*1024,0,0,NULL);
 if(t<0||sceKernelStartThread(t,0,NULL)<0){
  if(t>=0)sceKernelDeleteThread(t);
  syncing=0;logmsg("Cannot start data sync");
 }
}
static void queue_speech(int which){
 sceKernelLockLwMutex(&lock,1,NULL);
 command=which;busy=1;
 sceKernelUnlockLwMutex(&lock,1);
}
static unsigned directional_buttons(unsigned buttons){
 if(!orientation)return buttons;
 unsigned mapped=buttons&~(SCE_CTRL_UP|SCE_CTRL_DOWN|SCE_CTRL_LEFT|SCE_CTRL_RIGHT);
 const unsigned physical[]={SCE_CTRL_RIGHT,SCE_CTRL_LEFT,SCE_CTRL_UP,SCE_CTRL_DOWN};
 const unsigned logical[]={SCE_CTRL_UP,SCE_CTRL_DOWN,SCE_CTRL_LEFT,SCE_CTRL_RIGHT};
 for(int i=0;i<4;i++)if(buttons&physical[i])mapped|=logical[i^(orientation==2)];
 return mapped;
}
static void handle_settings(unsigned pressed){
 if(picker){
  if(pressed&(SCE_CTRL_LTRIGGER|SCE_CTRL_RTRIGGER)){
   const char *mount=!strncmp(directory,"ux0:",4)?"uma0:/":"ux0:/";
   DIR *d=opendir(mount);
   if(d){closedir(d);strcpy(directory,mount);scan_books();}
  }
  if(pressed&SCE_CTRL_SQUARE){
   DIR *d=opendir(directory);
   if(!d){logmsg("Book folder is unavailable");return;}
   closedir(d);strcpy(book_root,directory);picker=0;save_settings();return;
  }
  if(pressed&SCE_CTRL_CIRCLE){
   if(!strcmp(directory,"ux0:/")||!strcmp(directory,"uma0:/"))picker=0;
   else parent_directory();
  }
  if(pressed&SCE_CTRL_START)picker=0;
  if((pressed&SCE_CTRL_UP)&&selected>0)selected--;
  if((pressed&SCE_CTRL_DOWN)&&selected+1<file_count)selected++;
  if(pressed&SCE_CTRL_CROSS)open_book();
  return;
 }
 if(pressed&(SCE_CTRL_CIRCLE|SCE_CTRL_START)){
  settings=0;strcpy(directory,book_root);scan_books();return;
 }
 if(pressed&SCE_CTRL_UP)setting=(setting+8)%9;
 if(pressed&SCE_CTRL_DOWN)setting=(setting+1)%9;
 if(setting==6&&(pressed&SCE_CTRL_CROSS)){download_voice();return;}
 if(setting==0&&(pressed&SCE_CTRL_CROSS)){
  picker=1;strcpy(directory,book_root);scan_books();return;
 }
 int step=(pressed&SCE_CTRL_RIGHT)?1:(pressed&SCE_CTRL_LEFT)?-1:0;
 if(pressed&SCE_CTRL_CROSS)step=1;
 if(!step||!setting)return;
 depth=0;
 switch(setting){
 case 1:
  if(!portrait){logmsg("Portrait render target is unavailable");return;}
  orientation=(orientation+3+step)%3;break;
 case 2:light=!light;break;
 case 3:accent=(accent+6+step)%6;break;
 case 4:shift_enabled=!shift_enabled;break;
 case 5:
  if(silent&&!installed){setting=6;logmsg("Press X to install Russian TTS");return;}
  silent=!silent;focus=automatic=0;break;
 case 7:zoom=(zoom+4+step)%4;break;
 case 8:pace=(pace+5+step)%5;break;
 }
 save_settings();
}

int main(void){
 sceIoMkdir(ROOT,0777);sceIoMkdir("ux0:books",0777);
 sceKernelCreateLwMutex(&lock,"maxim_ui",0,0,NULL);
 FILE *f=fopen(ROOT "run.log","w");if(f)fclose(f);
 logmsg("Maxim Vita 0.2.4 reader");
 sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
 vita2d_init_advanced(2*1024*1024);
 fg=0xffe6edf2;
 int atlas_ok=load_letters();
 logmsg("Text atlas %s",atlas_ok?"ready":"unavailable");
 font=vita2d_load_font_file("app0:font.ttf");
 if(!font&&!atlas_ok)sceKernelExitProcess(1);
 portrait=vita2d_create_empty_texture_rendertarget(544,960,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
 load_settings();if(!portrait)orientation=0;
 strcpy(directory,book_root);scan_books();
 installed=have_voice();
 if(!installed)silent=1;
 logmsg("Books: %s",book_root);
  SceUID th=sceKernelCreateThread("ivona_worker",worker,0x10000100,2*1024*1024,0,0,NULL);
 if(th<0)logmsg("Cannot create voice worker %08x",th);
 else if(sceKernelStartThread(th,0,NULL)<0){th=-1;logmsg("Cannot start voice worker");}
 unsigned prev=0;int playing=0;int pending=0;uint64_t last_tick=0;
 for(;;){
  SceCtrlData pad={0};sceCtrlPeekBufferPositive(0,&pad,1);
  unsigned pressed=directional_buttons(pad.buttons&~prev);prev=pad.buttons;
  sceKernelLockLwMutex(&lock,1,NULL);
  int b=busy,r=ready,s=syncing;char status[512];strcpy(status,last_status);
   int can=!silent&&installed&&th>=0&&(r||!attempted)&&!s;
  sceKernelUnlockLwMutex(&lock,1);
  if(completed){
   int ok=completed>0;completed=0;syncing=0;installed=have_voice();
   if(ok&&installed){
    if(!book){silent=0;save_settings();}
    logmsg(silent?"TTS ready. Choose Read aloud in Settings.":"Russian voice ready");
   }else if(!installed){silent=1;save_settings();logmsg("TTS incomplete. Retry in Settings.");}
  }
  if(welcome){
   if(pressed&(SCE_CTRL_CROSS|SCE_CTRL_CIRCLE)){
    welcome=0;silent=!(pressed&SCE_CTRL_CROSS)||!installed;save_settings();
    if((pressed&SCE_CTRL_CROSS)&&!installed)download_voice();
   }
   pressed=0;
  }
  if(pending){
   unsigned played=heard;
   if(played>position){position=played;refresh_preview();save_position();}
   if(!b){playing=0;pending=0;}
  }
  if(b&&(pressed&SCE_CTRL_START)){stop_requested=1;playing=0;settings=1;setting=5;}
  if(pressed&SCE_CTRL_SELECT){
   automatic=0;
   int result=screen_off?scePowerRequestDisplayOn():scePowerRequestDisplayOff();
   if(result>=0)screen_off=!screen_off;
   else logmsg("Display power request failed: %08x",(unsigned)result);
   pressed=0;
  }
  if(screen_off)pressed&=SCE_CTRL_TRIANGLE;
  if(pressed&SCE_CTRL_TRIANGLE){
   stop_requested=1;playing=0;
   if(book){save_position();logmsg("Bookmark saved");}
  }
  if(!b){
   if(settings)handle_settings(pressed);
   else if(pressed&SCE_CTRL_START){automatic=0;settings=1;setting=5;}
   else if(!book){
    if(pressed&SCE_CTRL_CIRCLE)parent_directory();
    if((pressed&SCE_CTRL_UP)&&selected>0)selected--;
    if((pressed&SCE_CTRL_DOWN)&&selected+1<file_count)selected++;
    if(pressed&SCE_CTRL_CROSS)open_book();
    if((pressed&SCE_CTRL_SQUARE)&&can){
     cursor=0;stop_requested=0;snprintf(job,sizeof(job),"%s",test);
     attempted=1;queue_speech(r?2:1);b=1;
    }
   }else if(pressed&SCE_CTRL_CIRCLE){
    if(focus){focus=0;automatic=0;}
    else{automatic=0;playing=0;save_position();fclose(book);book=NULL;}
   }else{
    uint64_t tick=sceKernelGetProcessTimeWide();
    if(silent){
     if(pressed&SCE_CTRL_CROSS){focus=!focus;depth=0;}
     if(pressed&SCE_CTRL_SQUARE){automatic=!automatic;focus=0;depth=0;}
     if(pressed&(SCE_CTRL_UP|SCE_CTRL_DOWN)){
      if((pressed&SCE_CTRL_UP)&&zoom<3)zoom++;
      if((pressed&SCE_CTRL_DOWN)&&zoom>0)zoom--;
      depth=0;save_settings();
     }
     if(pressed)deadline=tick+seconds[pace]*1000000ull;
     if(automatic&&tick>=deadline)pressed|=SCE_CTRL_RIGHT;
    }
    if(pressed&(SCE_CTRL_LEFT|SCE_CTRL_RIGHT)){
     playing=0;deadline=tick+seconds[pace]*1000000ull;
     if(pressed&SCE_CTRL_RIGHT){
      if(page_end>position&&page_end<book_size){
       if(depth==128){memmove(history,history+1,127*sizeof(size_t));depth--;}
       history[depth++]=position;position=page_end;
      }else{automatic=0;focus=0;}
     }else if(depth)position=history[--depth];
     else{
      size_t distance=page_end>position?page_end-position:600;
      position=position>distance?position-distance:book_start;
     }
     sync_position(!!(pressed&SCE_CTRL_RIGHT));refresh_preview();save_position();
    }
    if((pressed&SCE_CTRL_CROSS)&&can){depth=0;playing=1;stop_requested=0;}
   }
   if(!b&&playing&&book&&can){
    cursor=position;heard=position;
    pending=next_text(job)>0;
    if(!pending)playing=0;
    else{attempted=1;stop_requested=0;queue_speech(r?2:1);b=1;}
   }
  }
  uint64_t now=sceKernelGetProcessTimeWide();
  if((b||playing||s||automatic)&&now-last_tick>=1000000){
   sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);last_tick=now;
  }
  if(screen_off)sceKernelDelayThread(20000);
  else draw_reader(status,b||playing);
 }
}
