"""Compare overlapping SDL sprite captures to the original PE column routines."""
from pathlib import Path
import subprocess
import struct
import hashlib
from PIL import Image
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP


from display_colors import resource, rgb565


def compare(rd):
    game = "rd" if rd else "smuta"
    exe=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
            "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(exe)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095)
    u.mem_write(0x400000,image)
    stack,stop,sprite,out,z,table=0x1001000,0x1002000,0x1003000,0x1004000,0x1005000,0x1010000
    u.mem_map(0x1000000,0x50000)
    def put(at,fmt,*args):
        u.mem_write(at,struct.pack("<"+fmt,*args))
    put(stack,"I",stop)
    if rd:
        put(0x439f58,'I',2)
        put(0x4c3378,'hh',1,0)
        put(0x4cd1f0,'I',32)
        put(0x4c3360,'hhhh',0,0,0,1)
        put(0x4c32d0,'hhI',1,1,sprite)
        put(0x4c2690,'II',out,out+8)
        put(0x4cde78,'I',z)
        put(0x4cde74,'I',100)
        put(0x438f14,'I',4)
        put(0x438f18,'I',2)
    else:
        lut=resource(b"LIGHT1")
        palette=resource(b"GAMEP1")
        put(0x450aa0,'I',table)
        u.mem_write(table+0xa008,lut[0x6000:])
        put(0x439d8c,"hhhh",0,0,0,1)
        put(0x439cfa,"hh",1,1)
        put(0x439d00,"I",sprite)
        put(0x439da4,"hhh",1,0,0)
        put(0x4390f0,'I',out)
        put(0x4449b8,'I',z)
        put(0x443fa0,'I',4)
        put(0x443fac,"I",4)
        put(0x4449b4,"I",100)
    def draw(src,dst):
        put(sprite,"H",src)
        put(out,"H",dst)
        put(z,"I",0x7fff)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x40a3a4 if rd else 0x406e38,stop,count=10000)
        assert u.reg_read(UC_X86_REG_EIP)==stop,hex(u.reg_read(UC_X86_REG_EIP))
        return int.from_bytes(u.mem_read(out,1+rd),"little")
    color=0x7e0 if rd else lut[33]
    for layer,fg in enumerate(([0xf81f,0xffff] if rd else [123,185]),1):
        color=draw(fg,color)
        rgb=rgb565(color) if rd else tuple(4*c for c in palette[3*color:3*color+3])
        for api in range(3):
            path=f"research/evidence/effects/projection/{game}-blend-{api}-0-{layer}.bmp"
            actual=Image.open(path).convert("RGB").getpixel((320,240))
            assert actual==rgb,(game,api,layer,color,rgb,actual)
    for row in rows:
        if row[0]!=rd: continue
        if row[1]==-1:
            count=(len(row)-2)//2
            pointers=0x1040000
            put(stack,"III",stop,pointers,count)
            for i,key in enumerate(row[2:2+count]):
                put(pointers+i*4,"I",pointers+512+i*32)
                put(pointers+512+i*32+0x17,"h",key)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(0x42015c if rd else 0x41b048,stop,count=200000)
            assert u.reg_read(UC_X86_REG_EIP)==stop
            order=[(x-pointers-512)//32 for x in struct.unpack("<"+"I"*count,u.mem_read(pointers,count*4))]
            assert order==row[2+count:],(order,row)
        else:
            _,src,dst,level,result=row
            if rd: put(0x4cd1f0,'I',level)
            actual=draw(src,dst)
            assert actual==result,(game,row,actual)
    print(game,"4096 colors and 64 queues match")
    print(game,"two native blend stages match all three backends")


rows=[list(map(int,r.split())) for r in subprocess.check_output(
    ["build/windows/check-blend.exe","build/windows/smuta","build/windows/rd"]).splitlines()]
assert len(rows)==8320
for rd in (False,True):
    compare(rd)
