"""Compare door shifts with the PE image routines, then check SDL map occlusion."""
from pathlib import Path
import hashlib
import struct

import numpy as np
from PIL import Image
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP


def compare(rd, rows):
    exe=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
            "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(exe)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095)
    u.mem_write(0x400000,image)
    stack,stop,sprite,source=0x1001000,0x1002000,0x1003000,0x1010000
    u.mem_map(0x1000000,0x30000)
    u.mem_write(stack,struct.pack("<II",stop,sprite))
    seen=set()
    for game,flags,w,h,step,dx,dy in rows:
        if game!=rd: continue
        if rd:
            u.mem_write(0x438e44,struct.pack("<II",0,0x3fc0))
        data=np.arange(w*h).reshape(h,w)
        data=(1+data%251).astype("<u2" if rd else "u1")
        u.mem_write(source,data.tobytes())
        u.mem_write(sprite,struct.pack("<5hII",w,h,flags,12,step,data.nbytes,source))
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x406c68 if rd else 0x409f70,stop,count=500000)
        assert u.reg_read(UC_X86_REG_EIP)==stop
        actual=u.mem_read(u.reg_read(UC_X86_REG_EAX),data.nbytes)
        expected=np.zeros_like(data)
        if step<12:
            expected[-dy:,-dx:]=data[:h+dy,:w+dx]
        assert actual==expected.tobytes(),(game,flags,w,h,step,dx,dy)
        seen.add((flags,w,h,step))
    assert len(seen)==(13 if rd else 52)
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    print(exe.name,len(seen),"image shifts matched")


log=Path("build/windows/qa-door-raster.log").read_bytes()
rows=[list(map(int,l.split())) for l in log.decode("utf16" if log.startswith(b"\xff\xfe") else "utf8").splitlines()]
for rd in (False,True):
    compare(rd,rows)

root=Path("research/evidence/doors/raster")
for symbol in (85,36,41):
    for side in (-1,1):
        for api in (0,1,2):
            for tick in range(13):
                def read(name):
                    with Image.open(root/f"{symbol}-{api}-{side}-{tick}-{name}.bmp") as image:
                        return np.array(image.convert("RGB"))
                base,enemy,clear,empty=map(read,["base","enemy","clear","empty"])
                visible=np.any(base!=enemy,axis=2)
                full=np.any(clear!=empty,axis=2)
                mask=np.any(base!=empty,axis=2)
                assert full.any() and not (visible&mask).any(),(symbol,side,api,tick)
                assert np.array_equal(enemy[visible],clear[visible])
                if tick==0: assert not visible.any()
                if tick==6: assert 0<visible.sum()<full.sum()
                if tick==12: assert not mask.any() and np.array_equal(clear,enemy)
    print("Door",symbol,"78 poses with moving viewpoint and enemy verified")

# An isolated panel with a sprite behind it, viewed obliquely from both
# sides. The close viewpoint can put an endpoint on the near clipping plane.
for symbol in (85, 36, 41):
    for angle in (-58, 31, 133, 211):
        for distance in (300, 845):
            states = []
            for step in (0, 6, 12):
                for api in (0, 1, 2):
                    file = root / f"{symbol}-angle-{angle}-{distance}-{step}-{api}.bmp"
                    with Image.open(file) as image:
                        pixels = np.array(image.convert("RGB"))
                    if api == 0:
                        if states:
                            assert not np.array_equal(states[-1], pixels), file
                        states.append(pixels)
                    else:
                        assert np.array_equal(states[-1], pixels), file
            assert states[-1].any(), (symbol, angle, distance, "missing enemy")
    print("Door", symbol, "72 angled images match")

# Both leaves project to the same inclusive column at their shared end.
# A one-column change of winner can shift the vertical texture sampling.
for symbol in (85, 36, 41):
    for angle in (-58, -31, 17, 31, 58, 133, 211, 237):
        for distance in (630, 873, 1318):
            for api in (0, 1, 2):
                file = root / f"{symbol}-pair-{angle}-{distance}-{api}.bmp"
                with Image.open(file) as image:
                    pixels = np.array(image.convert("RGB"))
                if api == 0:
                    assert pixels[:, 158:160].any(axis=2).sum() > 150, file
                    reference = pixels
                else:
                    assert np.array_equal(reference, pixels), file
    print("Door", symbol, "72 paired images match")
