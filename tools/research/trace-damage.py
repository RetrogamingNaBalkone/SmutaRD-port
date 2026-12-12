from pathlib import Path
from PIL import Image
import struct,numpy as np
d=Path("build/windows/smuta/SMUTA.DAT").read_bytes()
files={}
for i in range(struct.unpack_from('<H',d)[0]):
 n,l,o=struct.unpack_from("<16sII",d,2+i*30);n=n.split(b'\0')[0]
 if n in [b"GAMEP1",b"LIGHT1"]:files[n]=d[o:o+l]
p=np.frombuffer(files[b'GAMEP1'],np.uint8).reshape(-1,3).astype(int)
normal=set(map(tuple,p*4))
transformed=np.minimum(63,p+np.stack([p[:,0]//2,-(p[:,1]//4),-(p[:,2]//4)],axis=1))
hurt=set(map(tuple,4*transformed))
import hashlib,pefile,struct
for rd in [False,True]:
 sample=next(Path('originals').rglob("Rd.EXE" if rd else "SMUTA.EXE"))
 digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
 assert hashlib.sha256(sample.read_bytes()).hexdigest()==digest
 image=pefile.PE(str(sample)).get_memory_mapped_image()
 from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
 from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EAX
 cpu=Uc(UC_ARCH_X86,UC_MODE_32)
 cpu.mem_map(0x400000, (len(image)+4095)&~4095)
 cpu.mem_write(0x400000,image)
 cpu.mem_map(0x100000,0x10000)
 cpu.mem_write(0x101000,files[b'GAMEP1'])
 cpu.mem_write(0x10f000,struct.pack('<II',0x102000,0x101000))
 cpu.reg_write(UC_X86_REG_ESP,0x10f000)
 cpu.emu_start(0x40c1d4 if rd else 0x40439c,0x102000,count=20000)
 out=cpu.mem_read(cpu.reg_read(UC_X86_REG_EAX),768)
 assert out==transformed.astype(np.uint8).tobytes()
 print(sample.name,'palette matched')
 assert hashlib.sha256(sample.read_bytes()).hexdigest()==digest
for game in ('smuta','rd'):
 path=Path("research/evidence/effects/window-enemy",game)
 seen=[]
 for f in sorted(path.glob('shot-*.png')):
  a=Image.open(f).convert('RGB')
  if game=='smuta':
   colors=set(c for n,c in a.getcolors(100000))
   if colors<=hurt and not colors<=normal:seen.append(int(f.stem[5:]))
   else: assert colors<=normal, f.name
  elif a.getpixel((1,0))==(198,0,0):
   seen.append(int(f.stem[5:]))
   x=np.asarray(a);assert (x[::4,1::2]==[198,0,0]).all() and (x[2::4,::2]==[198,0,0]).all()
 assert seen==([24,25,26,112,113,155,156] if game=="smuta" else [17,18,146,147,148,172,173,174,197,198,199])
 print(game,seen)
 for mode in range(3):
  def frame(i):
   return np.array(Image.open(f'build/windows/damage-{game}-{mode}-{i}.bmp').convert("RGB"))
  before=frame(0)
  assert np.array_equal(before,frame(2))
  if game=='smuta':
   q=before//4
   q[:,:,0]=np.minimum(63,q[:,:,0]+q[:,:,0]//2)
   q[:,:,1:]-=q[:,:,1:]//4
   expected=q*4
  else:
   expected=before.copy()
   expected[::4,1::2]=expected[2::4,::2]=[198,0,0]
  diff=np.any(expected!=frame(1),axis=2)
  print(game,mode,diff.sum())
  assert not diff.any()