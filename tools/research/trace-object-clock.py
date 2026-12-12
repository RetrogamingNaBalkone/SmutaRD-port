"""Compare FL indices sampled by check-object-clock against the supplied PE schedulers."""
import hashlib
import runpy
import subprocess
import sys
from functools import lru_cache
from pathlib import Path
import struct
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EBX, UC_X86_REG_EAX


@lru_cache(None)
def trace(rd, angle, count, delays, steps):
    exe = next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    image = pefile.PE(str(exe)).get_memory_mapped_image()
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0x400000, (len(image)+4095)&~4095)
    u.mem_write(0x400000, image)
    player, clip, stack, stop = 0x1000000, 0x1030000, 0x1050000, 0x1060000
    u.mem_map(player, 0x70000)

    def put(at, fmt, *values):
        u.mem_write(at, struct.pack("<"+fmt, *values))


    obj, world = 0x1010000, 0x1020000
    start, end, schedule, draw, world_ptr, bearings = (
        (0x40ff42,0x40ffab,0x40e3dc,0x410154,0x4f1434,0x53d564) if rd else
        (0x41e324,0x41e38d,0x427da7,0x41e53c,0x48aab4,0x446af8))
    put(world_ptr,'I',world)
    put(world+0x754,'I',player)
    # Only ratios 0 and 100 are used by the axis and diagonal poses.
    put(bearings,'H',0)
    put(bearings+200,'H',45)
    put(obj,'III',0,4,obj+0x200)
    put(obj+0x1b,'H',0x800)
    put(obj+0x30+rd,'iii',1280,0,1280)
    put(obj+0x68+rd,'I',clip)
    put(clip,'HHHHI',angle,len(delays),count,0,clip+12)
    sprites = clip+0x4000
    for i in range(count):
        put(clip+12+i*10,'HhhI',delays[i%len(delays)],0,0,sprites+32*i)

    def call(fn):
        put(stack,'II',stop,obj)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(fn,stop,count=2000)
        assert u.reg_read(UC_X86_REG_EIP)==stop

    u.reg_write(UC_X86_REG_EBX,obj)
    u.reg_write(UC_X86_REG_EAX,0)
    u.reg_write(UC_X86_REG_ESP,stack)
    u.emu_start(start,end,count=2000)
    assert u.reg_read(UC_X86_REG_EIP)==end
    assert int.from_bytes(u.mem_read(obj,4),'little')==int(not angle)
    result=[]
    for step in range(steps):
        tick=step//2
        put(player+0x30+rd,'iii',1280 if tick==1 else 6400,0,1280 if tick==2 else 6400)
        if step%2: call(schedule)
        call(draw)
        index,extra=divmod(u.reg_read(UC_X86_REG_EAX)-sprites,32)
        assert 0<=index<count and not extra
        result.append(index)
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    return result


def archive_clocks(rd):
    # Read the original FL tables independently of the C++ resource decoder.
    read=runpy.run_path(str(Path(__file__).with_name("trace-impact-frames.py")))["archive_entry"]
    archive=next(Path("originals").rglob("Rd-1.dat" if rd else "SMUTA.DAT"))
    names=(("GOLDKEY.FL","BLUKEY.FL","GREENKEY.FL") if rd else
           ("CHERKL","SERDCE","APTEKA","KRUSH","KEYY","KEYB","KEYG","KREST"))
    result=set()
    for name in names:
        data=read(archive,name,rd)
        angle,n,count=struct.unpack_from("<3H",data)
        delays=tuple(struct.unpack_from("<H",data,12+10*i)[0] for i in range(count))
        assert delays==delays[:n]*(count//n)
        result.add((angle,count,delays[:n]))
    return result


if __name__=='__main__':
    rows=subprocess.check_output(sys.argv[1:],text=True).splitlines()
    failed=False
    for game in (0,1):
        total=errors=angular=timed=synthetic=0
        tables=archive_clocks(game)
        seen=set()
        for line in rows:
            rd,level,difficulty,kind,angle,n,count,instances,*values=map(int,line.split())
            if rd!=game: continue
            actual=values[n:]
            assert len(actual)==4*sum(1+ms*24//1000 for ms in values[:n])+2
            layout=angle,count,tuple(values[:n])
            if instances:
                assert layout in tables, (game,level,difficulty,layout)
                seen.add(layout)
            expected=trace(rd,*layout,len(actual))
            total+=len(actual)
            errors+=sum(a!=e for a,e in zip(actual,expected))
            if not instances: synthetic+=1
            elif angle: angular+=1
            else: timed+=1
        print(('Smuta','RD')[game],timed,'timed,',angular,'directional,',total,'samples,',errors,'differences')
        assert seen==tables
        assert synthetic==1 and (timed,angular)==((108,78),(19,0))[game]
        failed |= bool(errors)
    if failed: raise SystemExit(1)
