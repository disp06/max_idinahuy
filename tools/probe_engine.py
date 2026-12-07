"""Host ARM preflight. Executes supplied IVONA code; never substitutes a TTS engine.
Requires unicorn and pyelftools. This is not a Vita performance test.
"""
import io,struct,sys,os
from pathlib import Path
from elftools.elf.elffile import ELFFile
from unicorn import *
from unicorn.arm_const import *
U=Uc(UC_ARCH_ARM,UC_MODE_ARM)
U.mem_map(0x70000000,0x200000);U.mem_map(0x30000000,0x20000000);U.mem_map(0x60000000,0x100000)
U.reg_write(UC_ARM_REG_C1_C0_2,0xf<<20);U.reg_write(UC_ARM_REG_FPEXC,0x40000000)
heap=0x30001000;hooks={};symbols={};modules={};keys={};allocs={};files={};nextfile=1000
regs=[UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3]
def alloc(n):
 global heap
 p=heap;heap+=(n+15)&~15
 if heap>=0x50000000:raise RuntimeError('probe heap exhausted')
 allocs[p]=n;return p
def st(s):
 b=s.encode()+b'\0';p=alloc(len(b));U.mem_write(p,b);return p
def readstr(p):
 if not p:return ''
 b=bytearray()
 while len(b)<100000:
  pos=p+len(b);raw=bytes(U.mem_read(pos,min(256,4096-(pos%4096))));i=raw.find(b'\0')
  if i>=0:b+=raw[:i];break
  b+=raw
 return b.decode('latin1')
def put(p,n):U.mem_write(p,struct.pack('<I',n&0xffffffff))
def get(p):return struct.unpack('<I',U.mem_read(p,4))[0]
def callback(name):
 addr=0x60000000+len(hooks)*4;hooks[addr]=name;U.mem_write(addr,b'\x1e\xff\x2f\xe1');return addr
def load(path,base):
 e=ELFFile(io.BytesIO(Path(path).read_bytes()));segs=[s for s in e.iter_segments() if s['p_type']=='PT_LOAD']
 size=max(s['p_vaddr']+s['p_memsz'] for s in segs);U.mem_map(base,(size+4095)&~4095)
 for s in segs:U.mem_write(base+s['p_vaddr'],s.data())
 ds=e.get_section_by_name('.dynsym');own={}
 for s in ds.iter_symbols():
  if s['st_shndx']!='SHN_UNDEF':own[s.name]=base+s['st_value']
 symbols.update(own);modules[Path(path).name]=(base,e,own)
 for sec in e.iter_sections():
  if sec['sh_type']!='SHT_REL':continue
  for r in sec.iter_relocations():
   p=base+r['r_offset'];t=r['r_info_type'];s=ds.get_symbol(r['r_info_sym']);v=0
   if t==23:v=base+get(p)
   elif t in (2,21,22):
    if s['st_shndx']!='SHN_UNDEF':v=base+s['st_value']
    elif s.name in symbols:v=symbols[s.name]
    else:
     n=s.name
     if n in ['__stack_chk_guard','__page_size','__sF','_ctype_','_tolower_tab_','_toupper_tab_']:
      v=alloc(4096)
      if n=='_ctype_':
       put(v,v+128)
       for i in range(256):
        ch=chr(i);bits=(1 if 65<=i<=90 else 0)|(2 if 97<=i<=122 else 0)|(4 if 48<=i<=57 else 0)|(8 if ch in ' \t\n\v\f\r' else 0)|(16 if 33<=i<=126 and not ch.isalnum() else 0)|(32 if i<32 or i==127 else 0)|(64 if ch in '0123456789abcdefABCDEF' else 0)|(128 if i==32 else 0)
        U.mem_write(v+129+i,bytes([bits]))
      if n in ['_tolower_tab_','_toupper_tab_']:
       put(v,v+128)
       for i in range(256):
        ch=chr(i);val=(ord(ch.lower()) if 65<=i<=90 else i) if n=='_tolower_tab_' else (ord(ch.upper()) if 97<=i<=122 else i)
        U.mem_write(v+128+2*i,struct.pack('<h',val))
      if n=='__page_size':put(v,4096)
      if n=='__stack_chk_guard':put(v,0x12345678)
     else:v=callback(n)
     symbols[n]=v
    if t==2:v+=get(p)
   elif t==0:continue
   else:raise RuntimeError('relocation '+str(t))
   put(p,v)
 return own
err=alloc(4)
def dispatch(uc,addr,size,user):
 n=hooks.get(addr)
 if n is None:return
 a,b,c,d=[U.reg_read(r) for r in regs];v=0
 if n in ['malloc','calloc']:
  v=alloc(a if n=='malloc' else a*b)
 elif n=='realloc':
  v=alloc(b)
  if a:U.mem_write(v,bytes(U.mem_read(a,min(allocs.get(a,0),b))))
 elif n in ['free','__cxa_atexit','__cxa_finalize','pthread_mutex_lock','pthread_mutex_unlock','pthread_mutex_init','pthread_mutex_destroy','pthread_cond_broadcast','pthread_key_delete','srand48']:pass
 elif n in ['gettid','getpid']:v=1
 elif n=='pthread_key_create':put(a,len(keys)+1);keys[len(keys)+1]=0
 elif n=='pthread_getspecific':v=keys.get(a,0)
 elif n=='pthread_setspecific':keys[a]=b
 elif n=='pthread_once':
  if not get(a):
   put(a,1);U.reg_write(UC_ARM_REG_PC,b);return
 elif n=='__errno':v=err
 elif n in ['memcpy','memmove']:U.mem_write(a,bytes(U.mem_read(b,c)));v=a
 elif n=='memcmp':
  x,y=bytes(U.mem_read(a,c)),bytes(U.mem_read(b,c));v=(x>y)-(x<y)
 elif n=='memset':U.mem_write(a,bytes([b&255])*c);v=a
 elif n=='strlen':v=len(readstr(a).encode('latin1'))
 elif n in ['strcmp','strncmp','strcasecmp','strncasecmp']:
  x,y=readstr(a),readstr(b)
  if 'casecmp' in n:x,y=x.lower(),y.lower()
  if n.startswith('strn'):x,y=x[:c],y[:c]
  v=(x>y)-(x<y)
 elif n in ['strcpy','strncpy']:
  raw=readstr(b).encode('latin1')+b'\0'
  if n=='strncpy':raw=raw[:c].ljust(c,b'\0')
  U.mem_write(a,raw);v=a
 elif n in ['strstr','strpbrk','strrchr','strspn','strcspn']:
  x=readstr(a);y=chr(b&255) if n=='strrchr' else readstr(b)
  if n=='strstr':i=x.find(y);v=a+i if i>=0 else 0
  elif n=='strrchr':i=x.rfind(y);v=a+i if i>=0 else 0
  elif n=='strpbrk':v=next((a+i for i,z in enumerate(x) if z in y),0)
  else:v=next((i for i,z in enumerate(x) if (z not in y if n=='strspn' else z in y)),len(x))
 elif n in ['strtol','strtoul','atoi','atol']:
  import re
  x=readstr(a);m=re.match(r'\s*[+-]?[0-9]+',x);v=int(m[0]) if m else 0
  if n.startswith('strt') and b:put(b,a+(len(m[0]) if m else 0))
 elif n=='memchr':
  raw=bytes(U.mem_read(a,c));i=raw.find(bytes([b&255]));v=a+i if i>=0 else 0
 elif n=='strcat':
  x=readstr(a);raw=readstr(b).encode('latin1')+b'\0';U.mem_write(a+len(x),raw);v=a
 elif n=='strdup':v=alloc(len(readstr(a))+1);U.mem_write(v,readstr(a).encode('latin1')+b'\0')
 elif n=='strtod':
  import re
  x=readstr(a);m=re.match(r'\s*[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?',x)
  val=float(m[0]) if m else 0.0
  if b:put(b,a+(len(m[0]) if m else 0))
  raw=struct.pack('<d',val);v=struct.unpack_from('<I',raw)[0];U.reg_write(UC_ARM_REG_R1,struct.unpack_from('<I',raw,4)[0])
 elif n=='qsort':
  from functools import cmp_to_key
  tmp=alloc(b*c);U.mem_write(tmp,bytes(U.mem_read(a,b*c)))
  saved=U.context_save();sp=U.reg_read(UC_ARM_REG_SP)
  def compare(x,y):
   U.reg_write(UC_ARM_REG_R0,tmp+x*c);U.reg_write(UC_ARM_REG_R1,tmp+y*c);U.reg_write(UC_ARM_REG_SP,sp-8192);U.reg_write(UC_ARM_REG_LR,0x600ff000)
   U.emu_start(d,0x600ff000,count=1000000);r=U.reg_read(UC_ARM_REG_R0);U.context_restore(saved);return r if r<0x80000000 else r-0x100000000
  order=sorted(range(b),key=cmp_to_key(compare));U.mem_write(a,b''.join(bytes(U.mem_read(tmp+i*c,c)) for i in order));U.context_restore(saved)
 elif n=='strchr':
  x=readstr(a);i=x.find(chr(b&255));v=a+i if i>=0 else 0
 elif n in ['sprintf','snprintf']:
  import re
  limit=b if n=='snprintf' else 100000
  fmt=readstr(c if n=='snprintf' else b);args=[a,b,c,d];sp=U.reg_read(UC_ARM_REG_SP);idx=[3 if n=='snprintf' else 2]
  def nextarg():
   i=idx[0];idx[0]+=1;return args[i] if i<len(args) else get(sp+4*(i-len(args)))
  def subfmt(m):
   spec=m[0]
   if spec=='%%':return '%'
   if '*' in spec:
    for _ in range(spec.count('*')):spec=spec.replace('*',str(nextarg()),1)
   kind=spec[-1]
   if kind in 'fFeEgG':
    idx[0]=(idx[0]+1)&~1;val=struct.unpack('<d',struct.pack('<II',nextarg(),nextarg()))[0];return spec%val
   x=nextarg()
   if kind=='s':
    try:val=readstr(x)
    except Exception:raise RuntimeError('format '+repr(fmt)+' invalid string pointer '+hex(x))
   elif kind=='c':val=chr(x&255)
   elif kind in 'di':val=x if x<0x80000000 else x-0x100000000
   else:val=x
   try:return spec.replace('l','')%val
   except Exception:raise RuntimeError('unsupported print format '+spec)
  result=re.sub(r'%[-+ #0-9.*l]*[sdiuxXcfFeEgG%]',subfmt,fmt)
  raw=result.encode('latin1');U.mem_write(a,raw[:max(0,limit-1)]+b'\0');v=len(raw)
 elif n=='sscanf':
  fmt=readstr(b)
  if fmt=='%x%c':
   import re
   x=readstr(a);m=re.match(r'\s*[0-9a-fA-F]+',x);v=0
   if m:
    put(c,int(m[0],16));v=1
    if len(x)>len(m[0]):U.mem_write(d,x[len(m[0])].encode());v=2
  else:raise RuntimeError('unsupported scanf format '+fmt)
 elif n=='vsnprintf':
  fmt=readstr(c)
  import re
  at=[d]
  def arg():
   x=get(at[0]);at[0]+=4;return x
  def sub(m):
   spec=m[0];limit=arg() if '*' in spec else None;x=arg()
   if spec.endswith('s'):return readstr(x)[:limit] if limit is not None else readstr(x)
   return str(x)
  result=re.sub(r'%[.*0-9l+-]*[sdux]',sub,fmt)
  print('FORMAT:',result[:180],flush=True)
  raw=result.encode()[:max(0,b-1)]+b'\0';U.mem_write(a,raw);v=len(raw)-1
 elif n in ['stat','fstat']:
  try:
   info=os.stat(readstr(a)) if n=='stat' else os.fstat(a)
   raw=bytearray(104);struct.pack_into('<Q',raw,48,info.st_size);struct.pack_into('<I',raw,16,info.st_mode);struct.pack_into('<I',raw,56,4096);U.mem_write(b,bytes(raw));v=0
  except OSError:v=-1;put(err,2)
 elif n=='open':
  path=readstr(a);print('OPEN:',path,flush=True)
  try:v=os.open(path,os.O_RDONLY)
  except OSError:v=-1;put(err,2)
 elif n=='close':os.close(a)
 elif n=='read':
  raw=os.read(a,c);U.mem_write(b,raw);v=len(raw)
 elif n=='mmap':
  sp=U.reg_read(UC_ARM_REG_SP);fd=get(sp);offset=get(sp+4);v=alloc(b)
  if not d&0x20:
   pos=os.lseek(fd,0,os.SEEK_CUR);os.lseek(fd,offset,os.SEEK_SET);raw=os.read(fd,b);U.mem_write(v,raw);os.lseek(fd,pos,os.SEEK_SET)
  print('MMAP:',b,flush=True)
 elif n in ['munmap','madvise','cacheflush']:pass
 elif n=='sysconf':v=4096
 elif n=='fopen':
  path=readstr(a);print('FOPEN:',path,flush=True)
  try:
   f=open(path,'rb');v=alloc(128);files[v]=f
  except OSError:v=0;put(err,2)
 elif n=='fclose':files.pop(a).close()
 elif n=='fread':
  raw=files[d].read(b*c);U.mem_write(a,raw);v=len(raw)//b if b else 0
 elif n=='fseek':
  offset=b if b<0x80000000 else b-0x100000000;files[a].seek(offset,c)
 elif n=='ftell':v=files[a].tell()
 elif n=='fgetc':
  raw=files[a].read(1);v=raw[0] if raw else -1
 elif n=='strerror_r':
  raw=os.strerror(a).encode()[:c-1]+b'\0';U.mem_write(b,raw)
 elif n=='clock_gettime':
  import time
  t=time.monotonic();put(b,int(t));put(b+4,int(t%1*1000000000))
 elif n in ['log','log10','exp','sqrt','cos','sin','pow','fmod','cosf','sinf','floorf','ceilf']:
  import math
  isfloat=n.endswith('f') and n not in ['fmod'];name=n[:-1] if isfloat else n
  x=struct.unpack('<f',struct.pack('<I',a))[0] if isfloat else struct.unpack('<d',struct.pack('<II',a,b))[0]
  y=struct.unpack('<d',struct.pack('<II',c,d))[0]
  val=getattr(math,name)(x,y) if n in ['pow','fmod'] else getattr(math,name)(x)
  raw=struct.pack('<f' if isfloat else '<d',val);v=struct.unpack_from('<I',raw)[0]
  if not isfloat:U.reg_write(UC_ARM_REG_R1,struct.unpack_from('<I',raw,4)[0])
 elif n in ['isalnum','isalpha','isspace','isxdigit','isupper','tolower','toupper']:
  ch=chr(a&255)
  if n=='tolower':v=ord(ch.lower()) if 65<=a<=90 else a
  elif n=='toupper':v=ord(ch.upper()) if 97<=a<=122 else a
  elif n=='isxdigit':v=int(ch in '0123456789abcdefABCDEF')
  else:v=int(getattr(ch,n)())
 elif n=='getenv':v=0
 elif n=='time':v=1796600000
 elif n=='__android_log_vprint':print('ENGINE LOG:',readstr(b),readstr(c),flush=True)
 elif n=='dlopen':
  target=Path(readstr(a)).name;print('DLOPEN:',target,flush=True)
  if target in modules:v=modules[target][0]
  else:raise RuntimeError('Missing module '+target)
 elif n=='dlsym':v=symbols.get(readstr(b),0);print('DLSYM:',readstr(b),hex(v),flush=True)
 elif n=='dlclose':pass
 elif n=='dlerror':v=0
 else:raise RuntimeError(f'Unsupported import {n} args={a:x},{b:x},{c:x},{d:x} caller={U.reg_read(UC_ARM_REG_LR):x}')
 U.reg_write(UC_ARM_REG_R0,v&0xffffffff);U.reg_write(UC_ARM_REG_PC,U.reg_read(UC_ARM_REG_LR))
def invalid(uc,access,address,size,value,user):
 print('BAD MEMORY',hex(address),'PC',hex(U.reg_read(UC_ARM_REG_PC)),flush=True);return False
U.hook_add(UC_HOOK_MEM_INVALID,invalid)
U.hook_add(UC_HOOK_CODE,dispatch,begin=0x60000000,end=0x600fffff)
def call(addr,*args):
 for r,v in zip(regs,args):U.reg_write(r,v)
 U.reg_write(UC_ARM_REG_SP,0x701ff000);U.reg_write(UC_ARM_REG_LR,0x600ff000)
 U.emu_start(addr,0x600ff000,count=300000000)
 if U.reg_read(UC_ARM_REG_PC)!=0x600ff000:raise RuntimeError('instruction limit reached')
 return U.reg_read(UC_ARM_REG_R0)
if __name__=='__main__':
 root=Path(sys.argv[1])
 for name,base in [('libttsivonavoice.so',0x10000000),('libvoice_ru_maxim.so',0x11000000),('libtiver.so',0x12000000)]:load(root/name,base)
 try:
  for name,(base,e,own) in modules.items():
   sec=e.get_section_by_name('.init_array')
   if sec:
    for p in range(base+sec['sh_addr'],base+sec['sh_addr']+sec['sh_size'],4):
     fn=get(p)
     if fn not in (0,0xffffffff):call(fn)
  print('Constructors completed',flush=True)
  engine=call(symbols['tts_create']);print('tts_create:',hex(engine),flush=True)
  if not engine:
   print('Engine error:',call(symbols['tts_errno']),readstr(call(symbols['tts_errmsg'])))
  else:
   cert=st((root/'certificate.txt').read_text().rstrip('\0'))
   print('Certificate result:',call(symbols['tts_load_certificate'],engine,cert),flush=True)
   voice=call(symbols['tts_load_voice'],engine,st(str(root/'libvoice_ru_maxim.so')),st(str(root/'vox_ru_maxim22i')))
   print('tts_load_voice:',hex(voice),flush=True)
   if not voice:print('Engine error:',call(symbols['tts_errno']),readstr(call(symbols['tts_errmsg'])))
   if voice:
    enc=alloc(4);put(enc,st('UTF-16LE'))
    print('Set encoding:',call(symbols['tts_voice_param'],voice,st('set:text_encoding'),enc),flush=True)
    raw='Привет! Это Максим.'.encode('utf-16le')+b'\0\0';text=alloc(len(raw));U.mem_write(text,raw)
    stream=call(symbols['tts_streamer_start'],voice,text,0xbf800000)
    print('Stream:',hex(stream),flush=True)
    if stream:
     buf=alloc(2048);n=call(symbols['tts_streamer_synth0'],stream,buf,1024);print('First PCM samples:',n,flush=True)
     call(symbols['tts_streamer_stop'],stream)
   call(symbols['tts_destroy'],engine);print('tts_destroy completed')
 except Exception as ex:
  import traceback;traceback.print_exc();print('PROBE STOPPED:',ex,flush=True);sys.exit(1)
