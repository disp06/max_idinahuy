"""Prepare user-supplied IVONA assets. No downloads or license-check patches."""
import argparse,zipfile,hashlib,struct
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('voice_zip');p.add_argument('engine_apk');p.add_argument('output');a=p.parse_args()
out=Path(a.output);out.mkdir(parents=True,exist_ok=True)
with zipfile.ZipFile(a.voice_zip) as z:
 for i in z.infolist():
  if i.is_dir():continue
  name=Path(i.filename).name
  if name.startswith(('lib','vox_','lang_')) or name.endswith(('.pls','.lex')):
   data=z.read(i)
   if name.endswith('.so') and (data[:5]!=b'\x7fELF\x01' or struct.unpack_from('<H',data,18)[0]!=40):raise ValueError('32-bit ARM required: '+name)
   (out/name).write_bytes(data)
with zipfile.ZipFile(a.engine_apk) as z:b=z.read('lib/armeabi-v7a/libIvonaProxy.so')
# Reproduce this supplied proxy's ordinary initialization: its embedded
# certificate is XOR encoded, then passed unchanged to tts_load_certificate.
if len(b)!=75080:raise ValueError('Unsupported proxy version; expected supplied 1.0.0.0c')
base=0xfe2a
cert=bytes(b[base+i+13]^b[base+(i+4)%9] for i in range(0x7da))
if not cert.startswith(b'# This Certificate of Authority'):raise ValueError('Unexpected embedded certificate format')
(out/'certificate.txt').write_bytes(cert+b'\0')
for f in sorted(out.iterdir()):print(f.name,f.stat().st_size,hashlib.sha256(f.read_bytes()).hexdigest())
