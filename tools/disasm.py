import sys
from elftools.elf.elffile import ELFFile
from capstone import Cs,CS_ARCH_ARM,CS_MODE_ARM,CS_MODE_THUMB
with open(sys.argv[1],'rb') as f:
 e=ELFFile(f)
 syms=e.get_section_by_name('.dynsym')
 for name in sys.argv[2:]:
  s=syms.get_symbol_by_name(name)[0];a=s['st_value'];size=s['st_size'];start=a&~1
  seg=next(s for s in e.iter_segments() if s['p_type']=='PT_LOAD' and s['p_vaddr']<=start<s['p_vaddr']+s['p_filesz'])
  data=seg.data()[start-seg['p_vaddr']:start-seg['p_vaddr']+size]
  print('\n',name,hex(a),size)
  for i in Cs(CS_ARCH_ARM,CS_MODE_THUMB if a&1 else CS_MODE_ARM).disasm(data,start):print(hex(i.address),i.mnemonic,i.op_str)
