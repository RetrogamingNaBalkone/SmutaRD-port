"""Exercise three successive damage callbacks on the same actor in both PE images."""
from pathlib import Path
import hashlib
import struct
import subprocess
import numpy as np
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EBX, UC_X86_REG_ESI, UC_X86_REG_EDI,
                               UC_X86_REG_ESP, UC_X86_REG_EIP)


def check(rd, rows):
    exe=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
            "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(exe)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095)
    u.mem_write(0x400000,image)
    actor,packet,shot,table,stack,stop=range(0x1000000,0x1006000,4096)
    u.mem_map(actor,0x6000)
    def put(addr,value,fmt="I"):
        u.mem_write(addr,struct.pack("<"+fmt,value))
    def get(addr,size):
        return int.from_bytes(u.mem_read(addr,size),"little")

    # Isolate the damage portion after facing-cell dispatch. Replace the HUD,
    # sound backend and death transition, retaining the actual health update.
    start,end,hud=(0x41242d,0x41247a,0x404a24) if rd else (0x4207c4,0x420811,0x408944)
    enemy,death=(0x415c40,0x41020c) if rd else (0x423cf8,0x41e5f0)
    sound=table+64 if rd else 0x40a7a4
    put(table,table)
    put(table+12,sound)
    put(shot+0x18,8,"H")
    put(shot+0x7c+rd,7,"H")
    calls=[]
    def record(cpu,addr,size,user):
        target=get(cpu.reg_read(UC_X86_REG_ESP)+4,4)
        assert target==(table if addr==sound else actor)
        calls.append(addr)
    for addr in [hud,sound,death]:
        u.mem_write(addr,b"\xc3")
        if addr!=hud:
            u.hook_add(UC_HOOK_CODE,record,begin=addr,end=addr)
    seen=set()
    for game,player,hp,parts,*actual in rows:
        if game!=rd: continue
        key=player,hp,parts
        assert key not in seen
        seen.add(key)
        calls.clear()
        u.mem_write(actor,bytes(4096))
        hpaddr=actor+rd+(0x7e if player else 0x12e)
        put(hpaddr,hp,"H")
        if player:
            put(actor+rd+0x82,100,"H")
            put(actor+rd+0xc4,table)
        else:
            put(actor+rd+0x132,1,"H")
        consumed=0
        for _ in range(3):
            put(packet,0x40000)
            u.mem_write(stack,struct.pack("<4I",stop,actor,packet,shot))
            for reg,val in [(UC_X86_REG_EBX,actor),(UC_X86_REG_ESI,packet),
                            (UC_X86_REG_EDI,shot),(UC_X86_REG_ESP,stack)]:
                u.reg_write(reg,val)
            until=end if player else stop
            u.emu_start(start if player else enemy,until,count=500)
            assert u.reg_read(UC_X86_REG_EIP)==until
            consumed+=get(packet,4)==0
        remaining=get(hpaddr,2)
        deaths=calls.count(death)
        # A living actor can wake in the visible pass, outside this callback.
        assert deaths<=actual[3]<=1-player
        expected=[remaining,consumed,calls.count(sound),deaths,deaths,
                  get(actor+0x12c+rd,1) if player else 0]
        assert actual[:3]+actual[4:]==expected,(rd,key,actual,expected)
    assert len(seen)==48
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    print(exe.name,len(seen),"sequences matched")

    def pcm(n):
        path=Path("build/windows/multiple")/(("rd" if rd else "smuta")+str(n)+".pcm")
        data=np.fromfile(path,dtype="<i2").reshape(-1,2)
        start=np.flatnonzero(data.any(axis=1))[0]//1024
        assert start<=2 and len(data)>=(start+14)*1024
        return data[start*1024:(start+14)*1024]
    single=pcm(1)
    assert np.any(single) and np.array_equal(single,pcm(3))
    print(exe.name,len(single),"stereo frames for one and three hurt requests matched")


output=subprocess.check_output(["build/windows/check-multiple.exe","build/windows/smuta","build/windows/rd"])
rows=[list(map(int,line.split())) for line in output.splitlines()]
assert len(rows)==96
for rd in (False,True):
    check(rd,rows)
