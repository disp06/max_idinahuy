#include "glyphs.h"
static vita2d_texture *letters;
static int letter_theme=-1;
static int load_letters(void){
 FILE *f=fopen("app0:letters.bin","rb");
 if(!f)return 0;
 letters=vita2d_create_empty_texture_format(1024,1024,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
 if(!letters){fclose(f);return 0;}
 unsigned *pixels=vita2d_texture_get_datap(letters);
 unsigned char row[1024];
 for(int y=0;y<1024;y++){
  if(fread(row,1,sizeof(row),f)!=sizeof(row)){
   fclose(f);vita2d_free_texture(letters);letters=NULL;return 0;
  }
  for(int x=0;x<1024;x++)*pixels++=((unsigned)row[x]<<24)|(fg&0xffffff);
 }
 fclose(f);letter_theme=light;
 return 1;
}
static void update_ink(void){
 if(!letters||letter_theme==light)return;
 vita2d_wait_rendering_done();
 unsigned *pixels=vita2d_texture_get_datap(letters);
 for(int i=0;i<1024*1024;i++)pixels[i]=(pixels[i]&0xff000000)|(fg&0xffffff);
 letter_theme=light;
}
static const Glyph *lookup(unsigned ch,int size){
 int first;
 switch(size){
 case 14:first=START14;break;
 case 15:first=START15;break;
 case 16:first=START16;break;
 case 18:first=START18;break;
 case 19:first=START19;break;
 case 20:first=START20;break;
 case 30:first=START30;break;
 default:first=START21;
 }
 if(ch>=32&&ch<127)return &glyphs[first+ch-32];
 for(int pass=0;pass<2;pass++){
  int lo=pass?START0:first,hi=pass?(int)(sizeof(glyphs)/sizeof(*glyphs)):first+START15;
  while(lo<hi){
   int m=(lo+hi)/2;
   if(glyphs[m].code==ch)return &glyphs[m];
   if(glyphs[m].code<ch)lo=m+1;else hi=m;
  }
 }
 return NULL;
}
static int render_line(int x,int y,int size,unsigned ink,const char *s,int draw){
 int start=x;
 while(*s){
  int n=utf8_width((const unsigned char*)s);
  unsigned ch=(unsigned char)*s;
  if(n>1){
   ch&=127u>>n;
   for(int i=1;i<n;i++)ch=(ch<<6)|(s[i]&63);
  }
  if(ch=='\r'||ch==0xfeff){s+=n;continue;}
  if(ch=='\t')ch=' ';
  const Glyph *g=lookup(ch,size);
  if((!letters||!g)&&font){
   char one[5]={0};memcpy(one,s,n);
   if(draw)vita2d_font_draw_text(font,x,y,ink,size,one);
   x+=vita2d_font_text_width(font,size,one);
  }else{
   if(!g)g=lookup('?',size);
   if(draw&&g->h&&g->w)
    vita2d_draw_texture_part(letters,x+g->left,y+g->top,g->x,g->y,g->w,g->h);
   x+=g->advance;
  }
  s+=n;
 }
 return x-start;
}
