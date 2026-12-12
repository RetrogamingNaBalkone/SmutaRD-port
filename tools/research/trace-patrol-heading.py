"""Check the patrol constructor against every installed actor definition."""
from pathlib import Path
import hashlib
import struct
import subprocess
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_EBX, UC_X86_REG_ESP, UC_X86_REG_EIP

from actor_records import actor_records

def check(rd,rows):
    path=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest="caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb"
    assert hashlib.sha256(path.read_bytes()).hexdigest()==digest
    data=actor_records(rd)
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(path)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095)
    u.mem_write(0x400000,image)
    actor,state,stack=0x1000000,0x1001000,0x1002000
    u.mem_map(actor,0x3000)
    u.reg_write(UC_X86_REG_EBX,actor)
    u.mem_write(actor+0x118+rd,struct.pack("<I",state))
    u.mem_write(state+0x34,struct.pack("<I",actor))
    start,end=(0x415ae7,0x415b2b) if rd else (0x423b9b,0x423be3)
    count=patrol=0
    for game,l,d,symbol,duration,actual in rows:
        if game!=rd: continue
        _,fields=data[l,d,symbol]
        heading,ticks=int(fields[7]),int(fields[18])
        assert ticks==duration,(l,d,symbol,ticks,duration)
        u.mem_write(actor+0x3c+rd,struct.pack("<h",heading))
        u.mem_write(actor+0x112+rd,struct.pack("<h",ticks))
        u.mem_write(state+0x3c,bytes(10))
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(start,end,count=100)
        assert u.reg_read(UC_X86_REG_EIP)==end
        expected=struct.unpack("<h",u.mem_read(actor+0x3c+rd,2))[0]
        assert actual==expected,(l,d,symbol,heading,ticks,actual,expected)
        if ticks<0:
            assert struct.unpack("<iih",u.mem_read(state+0x3c,10))==(1,1,actual)
            patrol+=1
        count+=1
    assert count and hashlib.sha256(path.read_bytes()).hexdigest()==digest
    print(path.name,count,"actors",patrol,"patrol headings matched")

out=subprocess.check_output(["build/windows/check-first-fight.exe","build/windows/smuta","build/windows/rd","--headings"],text=True)
rows=[tuple(map(int,row.split())) for row in out.splitlines()]
for rd in (False,True): check(rd,rows)
