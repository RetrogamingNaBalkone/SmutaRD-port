"""Compare native cell order in a chamber, level starts and two opening encounters."""
import hashlib, subprocess, sys
from pathlib import Path
import struct
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX, UC_X86_REG_EBX


def trace(rd, maps):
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


    init,scene,done,exception,grid,depth,cells,size,table = (
        (0x422e80,0x4209b8,0x420c3d,0x42c8f0,0x4f5f9c,0x4f142c,0x4fd670,0x501670,0x53b680) if rd else
        (0x4103f4,0x41b890,0x41bb93,0x42b4b4,0x48f61c,0x48aaac,0x495d50,0x499d50,0x44f9c0))
    u.mem_write(exception,b'\xc3')
    def execute(entry,end,*args):
        put(stack,'I'*(1+len(args)),stop,*args)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(entry,end,count=4000000)
        assert u.reg_read(UC_X86_REG_EIP)==end
    execute(init,stop,512)
    world=clip
    put(world,'HHH',64,0,64)
    put(world+0x74e,'HH',512,256)
    put(world+0x4b6c,'I',64)
    put(world+0x30e+32*4,'II',player+512,player+1024)
    put(player+1024+0x1b,'H',2)
    u.mem_write(grid,bytes(32+int(x in (1,62) or y in (1,62) or x==38 and 24<=y<=36)
                            for y in range(64) for x in range(64)))
    rows=[]
    for limit,x,y in ((8,16640,16640),(64,16640,16640),(17,16384,16385),(64,18321,13209)):
        put(depth,'I',limit)
        for yaw in (0,30,45,90,137,180,254,270,359):
            put(player,'iiih',x,-501,y,(yaw+270)%360)
            execute(scene,done,world,player,player+256)
            length=int.from_bytes(u.mem_read(size,4),'little')
            row=struct.unpack('<'+'I'*length,u.mem_read(cells,length*4))
            assert 0<length<=4096 and len(set(row))==length
            rows.append(row)
    alert,melee,base=((0x4151ec,0x415124,0x4f1434) if rd else (0x42329c,0x4231d4,0x48aab4))
    actor,target=player+0x2000,player+0x3000
    # Run the actual door constructor and opening flag writes.
    initialize,opened=((0x414373,0x414492) if rd else (0x42217c,0x422296))
    for raw in (64,72,80,88):
        put(actor+0x1b,"H",raw)
        u.reg_write(UC_X86_REG_EBX,actor)
        u.emu_start(initialize,0x414398 if rd else 0x42219b,count=20)
        flags=int.from_bytes(u.mem_read(actor+0x1b,2),"little")
        assert flags==(raw & ~(24 if rd else 16)) | (0 if raw&8 else 2)
        u.emu_start(opened,opened+11,count=5)
        assert not u.mem_read(actor+0x1b,1)[0]&2
    def distance_check(entry,ax,ay,radius,px,py):
        prev=bytes(u.mem_read(base,4))
        put(base,"I",world)
        put(world+0x754,"I",target)
        put(actor+0x30+rd,"iii",ax,0,ay)
        put(actor+0x13c+rd,"i",radius)
        put(target+0x30+rd,"iii",px,0,py)
        execute(entry,stop,actor)
        u.mem_write(base,prev)
        return u.reg_read(UC_X86_REG_EAX)
    # Sleeping positions and alert radii in Smuta 1, in world units.
    sentries={218:(15104,25856,8000),220:(15104,21248,8000),253:(11520,28416,4000),252:(17152,23808,4000)}
    near={}
    first={}
    wakes={}
    for game,l,d,limit,x,y,yaw,flags,*actual in maps:
        if int(game)!=rd: continue
        if l=="1" and d=="1": start_flags=flags
        if l=="fight":
            occupants={int(k):int(v) for k,v in (s.split(":") for s in flags.rstrip(",").split(",") if s!="-")}
            flags=start_flags
            sounds,images,_=actual.pop(0).split("-")
            events=[int(s) for s in sounds.split(",") if s]
            poses=[int(s) for s in images.split(",") if s]
        assert len(flags)==4096
        u.mem_write(grid,bytes(32+int(f) for f in flags))
        put(depth,'I',int(limit))
        put(player,'iiih',int(x),-501,int(y),(int(yaw)+270)%360)
        execute(scene,done,world,player,player+256)
        length=int.from_bytes(u.mem_read(size,4),'little')
        expected=struct.unpack('<'+'I'*length,u.mem_read(cells,length*4))
        actual=tuple(map(int,actual))
        if expected!=actual:
            print(game,l,d,len(expected),len(actual),set(expected)^set(actual))
        assert expected==actual
        if l=="fight":
            assert [c for c in expected if c in poses]==poses
            visit=[occupants[c] for c in expected if c in occupants]
            for symbol in visit:
                first.setdefault(symbol,int(d))
            for symbol in events:
                assert symbol in visit and symbol not in wakes,(d,visit,events)
            assert [s for s in visit if s in events]==events
            for symbol in events:
                wakes[symbol]=int(d)
            if not rd:
                for symbol,(ax,ay,radius) in sentries.items():
                    if symbol in visit and symbol not in near and distance_check(alert,ax,ay,radius,int(x),int(y)):
                        near[symbol]=int(d)
    if not rd:
        assert near=={218:-8},near
        assert wakes==near
    else:
        assert wakes=={62:24,63:24}
    for delta in (-1,0,1):
        assert distance_check(alert,12032,10496,1536,10496+delta,10496)==(delta>0)
        assert distance_check(melee,11264,10496,1536,10496+delta,10496)==(delta>=0)
    print(rd,[(s,first[s],t) for s,t in wakes.items()])
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    return rows,struct.unpack('<720i',u.mem_read(table,2880))


if __name__=='__main__':
    output=subprocess.check_output(sys.argv[1:],text=True).splitlines()
    maps=[line.split() for line in output[396:]]
    assert len(maps)==41+53+44
    rows,steps=trace(False,maps)
    assert trace(True,maps)==(rows,steps)
    actual=[tuple(map(int,line.split())) for line in output[:396]]
    assert actual[:360]==list(zip(steps[:360],steps[360:]))
    assert len(actual)==360+len(rows)
    for i,(a,b) in enumerate(zip(rows,actual[360:])):
        if a!=b:
            first=next((k for k,(x,y) in enumerate(zip(a,b)) if x!=y),min(len(a),len(b)))
            print(i,len(a),len(b),first,a[first:first+5],b[first:first+5])
    assert rows==actual[360:]
    print('360 directions and',sum(map(len,rows)),'ordered visits match both games, 41 level starts verified')
