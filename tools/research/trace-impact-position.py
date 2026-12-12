"""Sample the last free projectile position before the native clearance impact branch."""
import hashlib, math, struct, subprocess, sys
from pathlib import Path
import pefile
from unicorn import UC_HOOK_CODE, Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP

def burst(rd, u, put, actor, owner, pos, stack, stop, rows):
    # Skip allocation, cloning and registration. Let both native routines copy
    # position, owner, muzzle offset and angles, stopping before FL selection.
    allocate, clone, register, ready = ((0x416524,0x412f78,0x4165dc,0x4131d0) if rd else
                                        (0x41133c,0x421314,0x411418,0x4215f0))
    u.mem_write(allocate,bytes.fromhex("31 c0 c3"))
    u.mem_write(clone,b'\xb8'+struct.pack('<I',actor)+b'\xc3')
    u.mem_write(register,b'\xc3')
    u.mem_write(ready,bytes.fromhex("5e 5b c9 c3"))
    put(owner+0xfc+rd,'h',1)
    put(owner+0x169+rd,'B',33)
    put(owner+pos,'iii',10496,-101,10496)
    put(owner+pos+12,'h',137)
    put(owner+pos+18,'h',32)
    put(owner+0xbe+rd,'h',300)
    launches=[]
    def record(cpu, address, size, data):
        launches.append(bytes(cpu.mem_read(actor+pos,52)))
        assert struct.unpack('<I',cpu.mem_read(actor+0x89+rd,4))[0]==owner
    u.hook_add(UC_HOOK_CODE,record,begin=ready,end=ready)
    put(stack,'II',stop,owner)
    u.reg_write(UC_X86_REG_ESP,stack)
    u.emu_start(0x415630 if rd else 0x4236e4,stop,count=5000)
    assert u.reg_read(UC_X86_REG_EIP)==stop and len(launches)==len(rows)==12
    for i,(launch,row) in enumerate(zip(launches,rows)):
        side,speed,px,py,pz,delay=row
        assert side==512 and speed==(1224 if rd else 1024) and delay==0
        assert struct.unpack_from('<iiih4xh',launch)==(10496,-401,10496,30*i,0)
        u.mem_write(actor+pos,launch)
        put(actor+pos+24,'i',-speed)
        put(actor+0x1b,'H',0x1040)
        put(stack,'II',stop,actor)
        u.reg_write(UC_X86_REG_ESP,stack)
        contact=0x4133aa if rd else 0x421847
        u.emu_start(0x41322c if rd else 0x42164c,contact,count=200000)
        assert u.reg_read(UC_X86_REG_EIP)==contact
        x,z,y=struct.unpack('<iii',u.mem_read(actor+pos,12))
        assert (x,y,-z)==(px,py,pz),(rd,i,(x,y,-z),(px,py,pz))
    print("RD" if rd else "Smuta",len(rows),"ordered burst impacts matched")

def crossing(u, put, world, actor, player, wall, blank, moving, terrain, floor_map, stack, stop, rows):
    # The 5x5 sample around (22,7) has a common floor and clearance.
    surfaces, probes, ahead = rows
    # The last incoming hit checks the wall in front of the player outside
    # the 5x5 flight area. Use the actual type 2 vtable and map flags.
    [(solid,flags,texture)] = ahead
    assert solid and texture>=0
    static_wall=wall+0x1000
    put(world+0x30e+36*4,'I',static_wall)
    put(static_wall+0x14,'IH',0x436af8,2)
    put(static_wall+0x1b,'H',flags)
    put(terrain+10*64+23,'B',36)
    assert len(surfaces)==25 and len(probes)==204
    put(blank+0x1f,'h',512)
    put(blank+0x74,'h',1024)
    for x,y,floor,clearance,solid,wall_flags in surfaces:
        assert (floor,clearance)==(512,1024)
        if solid:
            assert wall_flags==flags
            put(terrain+y*64+x,'B',36)
    put(player+0x14,'IH',0x436930,1)
    put(0x499d54,'I',player)
    put(actor+0x18,'H',8)
    put(actor+0x89,'I',wall)
    put(wall+0x18,'H',9)
    # Stub sound and HUD only. Keep the player callback and its use probe.
    for address in (0x408944,0x40a7a4):
        u.mem_write(address,b'\x31\xc0\xc3')
    hits=0
    for heading,z,x,y,camera,eye,hp in probes:
        cell = y//512*64+x//512
        put(moving+cell,'B',34)
        put(player+0x30,'iii',x,-camera,y)
        put(player+0x1f,'h',eye)
        put(player+0x7e,'hhh',100,0,100)
        put(actor+0x30,'iii',11520,-z,3840)
        put(actor+0x3c,'h',heading)
        put(actor+0x48,'i',-1024)
        put(actor+0x1b,'H',0x1000)
        put(actor+0x78,'h',0)
        put(actor+0x7c,'h',50)
        put(stack,'II',stop,actor)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x42164c,0x421ad1,count=200000)
        assert u.reg_read(UC_X86_REG_EIP)==0x421ad1
        actual=struct.unpack('<h',u.mem_read(player+0x7e,2))[0]
        assert actual==hp,(heading,x,y,actual,hp)
        hits+=actual<100
        put(moving+cell,'B',32)
    assert [row[3] for row in probes[:17]]==[3218,3257,3314,3389,3482,3593,3707,3821,
                                           3935,4049,4163,4277,4391,4505,4619,4733,4712]
    assert probes[-1][0]==330 and probes[-1][-1]==100
    assert hits==28, hits
    print("7-1 crossing:",hits,"damaging hits and",len(probes)-hits,"without damage matched")

def impact_clock(rd,u,put,world,actor,player,pos,stack,stop,clocks):
    # Let the original choose the FL at contact. Only the player height
    # and consumption of the hit command are supplied by the target.
    put(player+0x14,"IH",player+0x200,1)
    put(player+0x20c,"I",player+0x300)
    put(player+0x220,"I",player+0x310)
    u.mem_write(player+0x300,bytes.fromhex("b8 f5 01 00 00 c3"))
    u.mem_write(player+0x310,bytes.fromhex("8b 44 24 08 c7 00 00 00 00 00 c3"))
    put((0x4f4e98 if rd else 0x48e518)+20*64+20,"B",34)
    flight,impact,images,voice=actor+0x1000,actor+0x2000,actor+0x3000,actor+0x4000
    release=0x40e374 if rd else 0x427d42
    silence=voice+0x100 if rd else 0x40a7fc
    play=voice+0x200 if rd else 0x40a7a4
    put(voice,"I",voice+0x40)
    put(voice+0x4c,"I",play)
    put(voice+0x54,"I",silence)
    events=[]
    def record(cpu,addr,size,data):
        arg=struct.unpack("<I",cpu.mem_read(cpu.reg_read(UC_X86_REG_ESP)+4,4))[0]
        assert arg==(actor if addr==release else voice)
        events.append(addr)
    for addr in (play,silence,release):
        u.mem_write(addr,b"\xc3")
        u.hook_add(UC_HOOK_CODE,record,begin=addr,end=addr)
    total=0
    for row in clocks:
        game,kind,body,single=row[:4]
        assert game==rd
        cursor=4
        for base,offset in ((flight,0),(impact,100)):
            count=row[cursor]
            put(base,"hhhhI",0,count,count,0,base+32)
            for i,ms in enumerate(row[cursor+1:cursor+count+1]):
                put(base+32+10*i,"hhhI",ms,1,1,images+4*(offset+i))
            cursor+=1+count
        delay=row[cursor]
        u.mem_write(actor,bytes(0x200))
        put(actor+pos,"iii",10496,-256 if body else 0,10496)
        put(actor+pos+24,"i",-150)
        put(actor+0x1b,"H",0x1000+64*single)
        put(actor+0x64+rd,"IIIhh",images,flight,voice,0,delay)
        put(actor+0x89+rd,"I",actor)
        put(actor+rd+(0x8d if body else 0x91),"I",impact)
        put(world+0x752,"h",1)
        events.clear()
        expected=row[cursor+1:]
        assert expected and len(expected)%3==0
        for tick in range(len(expected)//3+1):
            put(stack,"II",stop,actor)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(0x41322c if rd else 0x42164c,stop,count=20000)
            assert u.reg_read(UC_X86_REG_EIP)==stop
            retired=tick==len(expected)//3
            assert events==([] if body else [play])+([silence,release] if retired else []),(row[:4],tick,events)
            flags=struct.unpack("<H",u.mem_read(actor+0x1b,2))[0]
            assert flags&0x1400==(0x400 if retired else 0x1000)
            if not retired:
                sprite=struct.unpack("<I",u.mem_read(actor+0x64+rd,4))[0]
                phase,left=struct.unpack("<hh",u.mem_read(actor+0x70+rd,4))
                actual=[(sprite-images)//4,phase,left]
                assert actual==expected[tick*3:tick*3+3],(row[:4],delay,tick,actual,expected[tick*3:tick*3+3])
            total+=1
    assert total>0
    print("RD" if rd else "Smuta",len(clocks),"impact sequences,",total,"callbacks matched")

def barrels(rd,u,put,world,actor,wall,blank,pos,terrain,floor_map,stack,stop,rows):
    # Keep both native virtual dispatches and the map write. Supply the FL
    # height and replace the audio device with a counter for the wall sample.
    cell=20*64+20
    table=0x439e5c if rd else 0x436ac4
    put(wall+0x14,'IH',table,3)
    put(wall+0x74+rd,'hh',0,-30)
    put(wall+0x64+rd,'I',blank+0x500)
    put(wall+0x1d,'h',1)
    put(world+0x30e+36*4,'I',blank+0x400)
    put(floor_map+cell+1,'B',36)
    put(actor+0x91+rd,'I',0x1234)
    sample=blank+0x600
    put(actor+0x6c+rd,'I',sample)
    put(sample,'I',sample+4)
    put(sample+16,'I',stop+0x300)
    audio=stop+0x300 if rd else 0x40a7a4
    u.mem_write(audio,b'\xc3')
    sounds=[]
    def play(cpu,address,size,data):
        sounds.append(struct.unpack('<II',cpu.mem_read(cpu.reg_read(UC_X86_REG_ESP)+4,8)))
    u.hook_add(UC_HOOK_CODE,play,begin=audio,end=audio)
    for _,height,x,rise,pitch,z,*expected in rows:
        sounds.clear()
        put(terrain+cell,'BB',35,35)
        put(blank+0x41f,'h',rise)
        put(blank+0x502,'h',height)
        put(actor+pos,'iiih4xh',x,-z,10496,270,pitch)
        put(actor+pos+24,'i',-12)
        put(actor+0x95+rd,'I',0)
        put(actor+0x78+rd,'h',0)
        put(stack,'II',stop,actor)
        u.reg_write(UC_X86_REG_ESP,stack)
        end=0x413cc0 if rd else 0x421ad1
        u.emu_start(0x41322c if rd else 0x42164c,end,count=20000)
        assert u.reg_read(UC_X86_REG_EIP)==end
        assert u.mem_read(terrain+cell+1,1)==b'#' and all(s==(sample,0) for s in sounds)
        clip=struct.unpack('<I',u.mem_read(actor+0x95+rd,4))[0]
        result=[int(u.mem_read(terrain+cell,1)==b' '),int(clip==0x1234),len(sounds),
                struct.unpack('<i',u.mem_read(actor+pos,4))[0] if clip else 0]
        assert expected==result,(rd,height,x,rise,pitch,z,expected,result)
    assert len(rows)==180
    print("RD" if rd else "Smuta",len(rows),"barrel contacts matched")

def run(rd, rows=None, samples=None, clocks=None, contacts=None, radial=None):
    exe=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(exe)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095);u.mem_write(0x400000,image)
    world,actor,player,wall,blank=0x1000000,0x1010000,0x1020000,0x1030000,0x1040000
    stack,stop=0x1050000,0x1060000
    u.mem_map(world,0x70000)
    def put(at,fmt,*args):u.mem_write(at,struct.pack("<"+fmt,*args))
    ptr,moving,terrain,trig=(0x4f1434,0x4f4e98,0x4f5f9c,0x53ca1c) if rd else (0x48aab4,0x48e518,0x48f61c,0x445fb0)
    put(ptr,'I',world);put(world,'H',64);put(world+4,'H',64);put(world+0x74e,'H',512);put(world+0x4b6c,'I',64);put(world+0x754,'I',player)
    for i,fun in enumerate([math.sin,math.cos]):
        for h in range(361):put(trig+(361*i+h)*4,'i',int(fun(h*(3.14159265359/180))*32768))
    for code,obj in enumerate([blank,actor,player,wall],32):put(world+0x30e+code*4,'I',obj)
    put(blank+0x1b,'H',16)
    pos=0x31 if rd else 0x30
    floor_map=0x4f70a0 if rd else 0x490720
    u.mem_write(terrain,b' '*4096);u.mem_write(floor_map,b' '*4096)
    u.mem_write(moving,b' '*4096)
    put(blank+0x1f,'h',0)
    put(blank+0x74+rd,'h',1024)
    put(blank+0x14,'I',blank+0x100)
    put(blank+0x120,'I',stop+0x100)
    u.mem_write(stop+0x100,b'\xc3')
    put(actor+0x64+rd,'I',blank)
    if radial is not None:
        from trace_radial import compare
        compare(rd,u,put,world,actor,player,blank,pos,moving,floor_map,stack,stop,radial)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return
    if contacts is not None:
        barrels(rd,u,put,world,actor,wall,blank,pos,terrain,floor_map,stack,stop,contacts)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return
    if clocks is not None:
        impact_clock(rd,u,put,world,actor,player,pos,stack,stop,clocks)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return
    if samples is not None:
        crossing(u,put,world,actor,player,wall,blank,moving,terrain,floor_map,stack,stop,samples)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return
    if rows is not None:
        u.mem_write(floor_map,bytes([35])*4096)
        put(floor_map+20*64+20,'B',32)
        burst(rd,u,put,actor,player,pos,stack,stop,rows)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return
    for y in range(64):
        for x in range(64):
            if not (19<=x<=21 and 19<=y<=21):put(floor_map+y*64+x,'B',35)
    for yaw,pitch in [(0,0),(-1,-1),(1,1),(90,0),(179,-1),(270,1),(44,-17),(211,13),(327,28)]:
        put(actor+pos,'iii',10496,-401,10496)
        put(actor+pos+12,'h',yaw-90)
        put(actor+pos+18,'h',pitch)
        put(actor+pos+24,'i',-1500)
        put(stack,'II',stop,actor);u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x41322c if rd else 0x42164c,0x4133aa if rd else 0x421847,count=200000)
        assert u.reg_read(UC_X86_REG_EIP)==(0x4133aa if rd else 0x421847)
        x,z,y=struct.unpack('<iii',u.mem_read(actor+pos,12))
        # Reuse the native effect billboard constructor with a fixed camera.
        # The first DESTROY frame is 43x30 at scale 6, or 64x64 at scale 2.
        width,height,win=(640,480,26) if rd else (1024,768,8)
        base=0x53d6c4 if rd else 0x44ebc8
        put(base,'i',128)
        put(base+8,'hhiiiiH',width//2-1,height//2-1,0,0,width-1,height-1,win)
        put(base+40,'iiiii',-32768,0,10496,-501,10496)
        put(0x43a030 if rd else 0x4356e4,'h',int(width*4096/320))
        put(stack,'I',stop)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x4243a4 if rd else 0x40d8b0,stop,count=100)
        # Skip the runtime vertex array initializer. All coordinates are written below.
        u.mem_write(0x435394 if rd else 0x431b68,bytes([195]))
        if not rd:put(0x49aa2c,'I',player+0x200)
        u.mem_write(player,bytes(0x100))
        put(stack,'8I',stop,player,actor+pos,128 if rd else 180,128 if rd else 258,8,blank,0)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x424a88 if rd else 0x40df9c,stop,count=10000)
        assert u.reg_read(UC_X86_REG_EIP)==stop
        rect=struct.unpack('<ii',u.mem_read(player+0x19,8))+struct.unpack('<ii',u.mem_read(player+0x31,8))
        print(int(rd),yaw,pitch,x,y,-z,rect)
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
if __name__=="__main__":
    if sys.argv[1:] in (["--shared"],["--key-contact"]):
        keys=sys.argv[1]=="--key-contact"
        output=subprocess.check_output(["build/windows/check-death.exe","build/windows/smuta","build/windows/rd",sys.argv[1]],text=True)
        for rd in (False,True):
            rows=[list(map(int,s.split()))[1:] for s in output.splitlines() if s.startswith(str(int(rd))+" ")]
            assert len(rows)==(1512 if keys else 204)
            run(rd,radial=(None,rows,"key" if keys else "shared"))
    elif sys.argv[1:] in (["--retire-player"],["--plate-flight"],["--door-step"]):
        output=subprocess.check_output(["build/windows/check-radial.exe","build/windows/smuta","build/windows/rd",sys.argv[1]],text=True)
        for rd in (False,True):
            samples=[list(map(int,line.split()[1:])) for line in output.splitlines() if int(line.split()[0])==rd]
            rows=[[row[1:] for row in samples if row[0]==parts] for parts in (1,2,3,4,5,7,11)]
            for split in rows[1:]:
                assert rows[0]==split,[(a,b) for a,b in zip(rows[0],split) if a!=b][:3]
            run(rd,radial=(None,rows[0],"door" if sys.argv[1]=="--door-step" else sys.argv[1]=="--retire-player"))
    elif sys.argv[1:]==["--radial"]:
        output=subprocess.check_output(["build/windows/check-radial.exe","build/windows/smuta","build/windows/rd"],text=True)
        for rd in (False,True):
            import runpy
            maps=runpy.run_path(str(Path(__file__).with_name("check-campaign-paths.py")))
            damage={}
            for game,level,difficulty,data in maps["scripts"](Path("build/windows/smuta"),Path("build/windows/rd")):
                if (game=="rd")!=rd: continue
                defs,_,_=maps["decode"](data,not rd)
                damage[level,difficulty]=int(defs[ord("6")][9])
            assert len(damage)==(11 if rd else 30)
            assert set(damage.values())==({6} if rd else {-10,-50})
            groups=output.split("damage ")[1:]
            selected=[g.splitlines() for g in groups if g.startswith(f"{int(rd)} ")]
            assert len(selected)==(1 if rd else 2)
            for group in selected:
                _,level,amount=map(int,group[0].split())
                signed=damage[level,1]
                assert abs(signed)==amount
                run(rd,radial=(signed,[list(map(int,line.split()[1:])) for line in group[1:]]))
    elif sys.argv[1:]==["--barrels"]:
        output=subprocess.check_output(["build/windows/check-death.exe","build/windows/smuta","build/windows/rd","--barrels"],text=True)
        for rd in (False,True):
            run(rd,contacts=[list(map(int,line.split())) for line in output.splitlines() if line.startswith(f"{int(rd)} ")])
    elif sys.argv[1:]==["--clock"]:
        output=subprocess.check_output(["build/windows/check-impact-clock.exe","build/windows/smuta","build/windows/rd"],text=True)
        for rd in (False,True):
            run(rd,clocks=[list(map(int,line.split())) for line in output.splitlines() if line.startswith(f"{int(rd)} ")])
    elif sys.argv[1:]==["--burst"]:
        output=subprocess.check_output(["build/windows/check-gameplay.exe","build/windows/smuta","build/windows/rd"],text=True)
        for rd in (False,True):
            rows=[list(map(int,line.split()[2:])) for line in output.splitlines() if line.startswith(f"burst {int(rd)} ")]
            run(rd,rows)
        plate=[list(map(int,line.split()[2:])) for line in output.splitlines() if line.startswith("plate 0 ")]
        print("7-1 plate fixture")
        run(False,plate)
        samples = [[list(map(int,line.split()[1:])) for line in output.splitlines()
                    if line.startswith(prefix)] for prefix in ("surface ","cross ","ahead ")]
        run(False,samples=samples)
    else:
        run(False);run(True)
