"""Check enemy sound bindings and the order of native wake and death requests."""
import hashlib
from pathlib import Path
import struct
import subprocess
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EBX, UC_X86_REG_EBP, UC_X86_REG_ESP, UC_X86_REG_EIP
from actor_records import actor_records


def check(rd,rows):
    data=actor_records(rd)
    path=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest="caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb"
    assert hashlib.sha256(path.read_bytes()).hexdigest()==digest
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(path)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095)
    u.mem_write(0x400000,image)
    actor,states,table,stack,stop=range(0x1000000,0x1005000,4096)
    u.mem_map(actor,0x5000)
    def put(addr,value):
        u.mem_write(addr,struct.pack("<I",value))
    def get(addr):
        return int.from_bytes(u.mem_read(addr,4),"little")
    def run(start, until, arg=0):
        put(stack,stop)
        put(stack+4,arg)
        u.reg_write(UC_X86_REG_EBP,stack-128)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.reg_write(UC_X86_REG_EBX,actor)
        u.emu_start(start,until,count=500)
        assert u.reg_read(UC_X86_REG_EIP)==until

    # Skip FL loading, timer setup, orientation and radial projectiles.
    stubs=([0x40f9f0,0x40f8c4,0x40f4b0,0x40fa70,0x415630,0x40f8f0,0x415680] if rd else
           [0x41dbd0,0x41da94,0x4269f7,0x41dc50,0x4236e4,0x41dac0,0x423734])
    for addr in stubs:
        u.mem_write(addr,b"\xc3")
    calls=[]
    def record(uc,addr,size,user):
        calls.append((ports.index(addr),get(u.reg_read(UC_X86_REG_ESP)+4)))
    ports=[table+512+16*j for j in range(4)] if rd else [0x40a7a4,0x40a7dc,0x40a7fc,0x40a818]
    for j,addr in enumerate(ports):
        put(table+12+4*j,addr)
        u.mem_write(addr,b"\xc3")
        u.hook_add(UC_HOOK_CODE,record,begin=addr,end=addr)
    for j in range(6):
        put(actor+0x114+rd+4*j,states+128*j)
        put(states+128*j+0x34,actor)
    start,end=(0x415b2b,0x415c2c) if rd else (0x423be3,0x423ce4)
    seen=set()
    for row in rows:
        game,l,d,symbol=map(int,row[:4])
        if game!=rd: continue
        key=l,d,symbol
        sound,fields=data[key]
        names=[sound,fields[11],fields[12]]
        assert row[4:7]==names,(key,names,row)
        assert key not in seen
        seen.add(key)
        ptrs=[table+1024+64*j for j in range(3)]
        for addr,offset in zip(ptrs,(0x6c,0x107,0x10b)):
            put(addr,table)
            put(actor+offset+rd,addr)
        for j in (0,2,3,5):
            put(states+128*j+0x28,3)
            put(states+128*j+0x18,0)
        run(start,end)
        calls.clear()
        for j,index in [(0,0),(2,1),(3,1),(5,2)]:
            s=states+128*j
            assert get(s+0x28)==0 and get(s+0x18)==ptrs[index]
            run(0x40fb88 if rd else 0x41dd68,stop,s)
        assert calls==[(0,ptrs[i]) for i in (0,1,1,2)]
        calls.clear()
        run(0x41482c if rd else 0x422620,stop,states)
        run(0x414cfc if rd else 0x422af0,stop,states+5*128)
        assert calls==[(0,ptrs[0]),(0,ptrs[2]),(2,ptrs[1]),(2,ptrs[1])],calls
        # Both stops address the same attack voice. SDL coalesces them.
        expected=[b"%d:%d:"%(ptrs.index(p)+1,op)+names[ptrs.index(p)] for op,p in calls[:-1]]
        assert row[7:]==expected,(key,row,expected)
    assert seen and hashlib.sha256(path.read_bytes()).hexdigest()==digest
    print(path.name,len(seen),"placed enemies matched, including wake, both attack bindings and death")


out=subprocess.check_output(["build/windows/check-enemy-voices.exe","build/windows/smuta","build/windows/rd"])
rows=[line.split() for line in out.splitlines()]
for rd in (False,True): check(rd,rows)
