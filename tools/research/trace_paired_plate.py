"""Replay player contact cells from the installed Smuta 3-1 in the PE timer ring."""
import struct
import subprocess
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP


def compare(u, put, call, world, player, plate, door, table, actor, voice, moving, terrain, floor_map, args):
    rows=[tuple(map(int,r.split())) for r in subprocess.check_output(args+["--pair"],text=True).splitlines()]
    assert len(rows)==288
    group=(232,241,225,222)
    spawn=((23,12,34),(21,3,34),(49,7,34),(40,7,62))
    addresses=[actor+0x1000+i*0x400 for i in range(4)]
    def bind(symbol,ptr):
        put(world+0x30e+symbol*4,"I",ptr)
    bind(86,plate)
    bind(66,door)
    put(plate+0x1a,"B",86)
    put(plate+0x6c,"I",voice)
    u.mem_write(floor_map,b" "*4096)
    for y in (8,9): put(floor_map+y*64+17,"B",86)
    put(terrain+4*64+21,"B",66)
    events=[]
    calls=[]
    def record(cpu,addr,size,data):
        arg=struct.unpack("<I",cpu.mem_read(cpu.reg_read(UC_X86_REG_ESP)+4,4))[0]
        if addr==0x4238a4:
            calls.append(group[addresses.index(arg)])
        elif addr==0x40a7a4:
            assert arg==voice
            events.append(1)
        elif addr==0x40a830:
            assert arg==voice+256
            events.append(2)
        elif addr==0x40a7fc:
            assert arg==voice+256
            events.append(3)
    for fn in (0x4238a4,0x40a7a4,0x40a830,0x40a7fc):
        u.hook_add(UC_HOOK_CODE,record,begin=fn,end=fn)
    for fn in (0x40886c,0x409f40,0x40a830,0x40a7dc,0x40a7fc,0x40a7a4):
        u.mem_write(fn,bytes.fromhex("31c0c3"))
    bad=[]
    for base in range(0,len(rows),48):
        part,start=rows[base][:2]
        put(0x437634-8,"III",0,0,0)
        u.mem_write(moving,b" "*4096)
        u.mem_write(player,bytes(0x300))
        put(player,"III",0,4,player+0x200)
        put(player+0x14,"IHB",0x436930,1,34)
        put(player+0x1f,"h",501)
        put(player+0x7e,"hhh",100,0,100)
        put(player+0xb8,"B",34)
        put(plate+0x8f,"Bi5B",66,2048,*group,0)
        for symbol,obj,(x,y,hp) in zip(group,addresses,spawn):
            bind(symbol,obj)
            u.mem_write(obj,bytes(0x200))
            put(obj+0x18,"H",9)
            put(obj+0x2c,"I",table)
            put(obj+0xc0,"iii",x*512+256,0,y*512+256)
            put(obj+0xb8,"B",symbol)
            put(obj+0x130,"h",hp)
        u.mem_write(door,bytes(0x900))
        put(door,"III",0,8,door+0x800)
        put(door+0x14,"IHB",0x4368a0,7,66)
        put(door+0x1b,"H",64)
        put(door+0x6c,"I",voice+256)
        put(door+0x74,"B",2)
        put(door+0x7f,"HH",8,0)
        put(door+0x89,"iH",0,64)
        call(0x427c8d,player,0x421048,0,0,41)
        calls.clear()
        path=[]
        for parts,first,tick,x,y,*actual in rows[base:base+48]:
            assert (parts,first)==(part,start)
            if not path or path[-1]!=(x,y): path.append((x,y))
            put(player+0x30,"iii",x*512+256,-501,y*512+256)
            events.clear()
            call(0x427da7)
            frame=struct.unpack("<h",u.mem_read(door+0x70,2))[0]
            active=0
            for symbol,(sx,sy,_) in zip(group,spawn):
                active=active*2+int(u.mem_read(moving+sy*64+sx,1)[0]==symbol)
            expected=[frame,active,int("".join(map(str,events)) or 0)]
            if expected!=actual: bad.append((part,start,tick,expected,actual))
            assert events==([1,2] if tick==0 else [2] if tick<13 else [3] if tick==13 else [])
        other=17-start
        assert path==[(17,start),(17,other),(18,other),(19,other),(18,other),(17,other),(17,start)]
        assert tuple(calls)==group
    print(len(rows),"paired plate ticks",len(bad),"differences",bad[:3])
    return len(bad)
