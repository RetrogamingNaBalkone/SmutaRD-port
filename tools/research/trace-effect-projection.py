"""Check both PE camera initializers and visible billboard edges against addEffect."""
import hashlib
import math
from pathlib import Path
import struct
import subprocess
import sys
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_FPCW, UC_X86_REG_EBX, UC_X86_REG_EBP


def enemies(rd,u,put,call,stack,stop,obj,pos,rows):
    # Execute the type 9 path with a selected frame, leaving the enemy vtable,
    # scaled dimensions and original constructor in place. Stub allocation.
    actor,sprite,lookup=pos,pos+0x200,pos+0x400
    put(actor+0x14,"IH",0x439c88 if rd else 0x43686c,9)
    put(actor+0x64+rd,"I",sprite)
    u.mem_write(0x435120 if rd else 0x431988,b"\xb8"+struct.pack("<I",obj)+b"\xc3")
    put(0x43a030 if rd else 0x4356e4,'h',8192)
    put(0x43a18c if rd else 0x435498,'h',0)
    put(stack,'IIIhh',stop,0,128,640,480)
    put(stack+32,'hhiiih',26 if rd else 8,0,512,-501,512,270)
    call(0x429850 if rd else 0x40a940)
    call(0x4243a4 if rd else 0x40d8b0)
    put(0x438ea4 if rd else 0x434098,"4h",0,639,0,479)
    put(0x439f58 if rd else 0x435924,"I",2 if rd else 1)
    if not rd: put(0x434094,"I",lookup)
    total=0
    bad=[]
    for row in rows:
        game,mode,width,height,scale,eye,flags,edge,step,dist,*actual=row
        put(0x438e98 if rd else 0x43408c,"ii",edge,step)
        put(actor+0x1b,"hhh",flags,scale,eye)
        put(actor+0x30+rd,"iii",512+dist,-eye,512)
        put(sprite,"hhh",width,height,0)
        u.reg_write(UC_X86_REG_EBX,actor)
        u.reg_write(UC_X86_REG_EBP,stack+0x500)
        call(*((0x422042,0x42212f) if rd else (0x41d008,0x41d0f5)))
        assert u.mem_read(obj+0x16,1)[0]&1,row
        rect=[v for off in (0x19,0x31) for v in struct.unpack("<ii",u.mem_read(obj+off,8))]
        put(sprite+4,"h",flags|8)
        put(stack,"6I",stop,0,obj+0x19,sprite,0,4)
        # Intercept the first raster column after calculation of the light level.
        call(*((0x40869c,0x40a3a4) if rd else (0x4026e4,0x406e38)))
        value=struct.unpack("<I",u.mem_read(0x4cd1f0 if rd else 0x4390d0,4))[0]
        level=value if rd else (value-lookup-8)//512
        expected=[] if rd and level==0 else [level]+rect
        if expected!=actual: bad.append((row,expected))
        total+=1
    print("RD" if rd else "Smuta",total,"enemy projections and light levels,",len(bad),"differences",bad[:2])
    assert total and {r[1] for r in rows}=={1,2,3}
    return len(bad)


def compare(rd):
    exe=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
            "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(exe)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095)
    u.mem_write(0x400000,image)
    stack,stop,obj,pos=0x1001000,0x1002000,0x1003000,0x1004000
    u.mem_map(0x1000000,0x5000)
    def put(at,fmt,*args):
        u.mem_write(at,struct.pack("<"+fmt,*args))
    def call(fn,end=stop):
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(fn,end,count=200000)
        assert u.reg_read(UC_X86_REG_EIP)==end
    # Unicorn starts with PC=0 (single precision). Use the x87 extended precision default.
    u.reg_write(UC_X86_REG_FPCW,0x37f)
    call(*((0x42661c,0x4266a6) if rd else (0x408ebc,0x408f46)))
    u.mem_write(0x435394 if rd else 0x431b68,b"\xc3")
    if not rd: put(0x49aa2c,'I',obj+0x200)
    w,h,window=(640,480,26) if rd else (1024,768,8)
    put(0x43a030 if rd else 0x4356e4,'h',int(w*4096/320))
    requests=[]
    reference=[]
    for deg in range(360):
        r=math.radians(deg)
        for horizon in (0,-37,43):
            put(0x43a18c if rd else 0x435498,'h',horizon)
            put(stack,'IIIhh',stop,0,128,w,h)
            put(stack+32,'hhiiih',window,0,10496,-501,10496,(deg-90)%360)
            call(0x429850 if rd else 0x40a940)
            call(0x4243a4 if rd else 0x40d8b0)
            for distance,side,down,wide,tall in [(129,0,25,87,65),(128,0,25,87,65),
                    (301,49,100,258,180),(768,-301,64,128,128),(1291,481,143,93,123),
                    (4200,211,91,97,128),(601,1210,0,200,180),(921,0,1560,64,64)]:
                dx=round(math.cos(r)*distance+math.sin(r)*side)
                dy=round(math.sin(r)*distance-math.cos(r)*side)
                put(pos,'iii',10496+dx,down-501,10496+dy)
                put(stack,'8I',stop,obj,pos,tall,wide,8,pos,0)
                call(0x424a88 if rd else 0x40df9c)
                requests.append((w,h,deg,window if rd else 4*window,horizon,dx,dy,down,wide,tall))
                if u.mem_read(obj+0x16,1)[0]&1:
                    depths=[struct.unpack("<i",u.mem_read(obj+off,4))[0] for off in (0x21,0x2d,0x39,0x45)]
                    assert len(set(depths))==1
                    # The 3D backends clip geometry at 128, unlike the PE's 2D vertices.
                    reference.append((max(129,depths[0]),)+tuple(v for off in (0x19,0x31)
                                           for v in struct.unpack("<ii",u.mem_read(obj+off,8))))
                else:
                    reference.append(None)
    result=subprocess.check_output([sys.argv[1]],input="".join(" ".join(map(str,row))+"\n" for row in requests),text=True)
    actual=[None if row=="-" else tuple(map(int,row.split())) for row in result.splitlines()]
    assert len(reference)==len(actual)
    bad=[(row,a,b) for row,a,b in zip(requests,reference,actual) if a!=b]
    print(exe.name,len(actual),"projections",sum(bool(v) for v in reference),"visible",len(bad),"differences",bad[:2])
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    errors=len(bad)
    if len(sys.argv)>2:
        output=subprocess.check_output([sys.argv[2],"build/windows/smuta","build/windows/rd"],text=True)
        rows=[list(map(int,line.split())) for line in output.splitlines() if line.startswith(f"{int(rd)} ")]
        errors+=enemies(rd,u,put,call,stack,stop,obj,pos,rows)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    return errors


if __name__=="__main__":
    assert compare(False)+compare(True)==0

