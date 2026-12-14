from PIL import Image,ImageFont,ImageDraw
from fontTools.ttLib import TTFont
path='assets/font.ttf'
cmap=TTFont(path).getBestCmap()
basic=sorted(set(range(32,127))|set(range(0x400,0x460))|set(map(ord,'«»–—…„“”‘’№ ')))
extra=sorted({c for c in cmap if (160<=c<=0x52f or 0x2000<=c<=0x206f or c in [0x20ac,0x20bd,0x2116])}-set(basic))
im=Image.new('L',(1024,1024))
draw=ImageDraw.Draw(im)
x=y=h=0
with open('src/glyphs.h','w') as f:
 print('typedef struct {unsigned short code,x,y; signed char left,top; unsigned char w,h,advance;} Glyph;',file=f)
 print('static const Glyph glyphs[]={',file=f)
 for size in [14,15,16,18,19,20,21,30,0]:
  font=ImageFont.truetype(path,size or 21,layout_engine=ImageFont.Layout.BASIC)
  print('#define START%d %d'%(size,([14,15,16,18,19,20,21,30,0].index(size))*len(basic)),file=f)
  for c in basic if size else extra:
   ch=chr(c)
   l,t,r,b=font.getbbox(ch,anchor='ls')
   w=r-l;hh=b-t
   if x+w+2>1024:x=0;y+=h;h=0
   assert y+hh+2<=1024,(size,c,y)
   draw.text((x+1-l,y+1-t),ch,font=font,fill=255,anchor='ls')
   print('{%d,%d,%d,%d,%d,%d,%d,%d},'%(c,x+1,y+1,l,t,w,hh,round(font.getlength(ch))),file=f)
   x+=w+2;h=max(h,hh+2)
 print('};',file=f)
print(y+h)
open('assets/letters.bin','wb').write(im.tobytes())
