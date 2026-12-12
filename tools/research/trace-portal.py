import hashlib, math, struct, subprocess, sys
from pathlib import Path
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EAX

def run(rd,mode,spawn_on_exit=False,steps=False):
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
    def call(fn,*args):
        put(stack,"I"*(1+len(args)),stop,*args);u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(fn,stop,count=2000000)
        return u.reg_read(UC_X86_REG_EAX)&0xffff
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
    dest,table=0x1061000,0x1062000
    edge=0x438e98 if rd else 0x43408c
    put(edge,"ii",512,384)
    put(0x4d09fc if rd else 0x499d54,"I",player)
    put(world+0x30e+36*4,"I",dest)
    put(player+pos,"iii",10240,-501,10240)
    put(player+0x1f,"h",501)
    put(player+0xb8+rd,"B",34)
    put(wall+0x14,"I",table)
    put(wall+0x18,"HB",13,35)
    put(wall+0x8f+rd,"Bi",36,0 if mode in ("water","stride","order") else mode)
    put(table+0x3c,"I",0x410668 if rd else 0x41ea3c)
    put(dest+pos,"iii",12288,0,12288)
    put(dest+0x18,"HB",13,36)
    u.mem_write(floor_map+20*64+20,b'#')
    u.mem_write(floor_map+24*64+24,b'$')
    for surface in (wall,dest,blank):
        put(surface+0x1b,"H",16)
        put(surface+0x74+rd,"h",2048)
    put(player+pos+32,'i',238)
    put(player+0x18,"H",1)
    # Last movement was forward, now at rest. The retained command invokes support checks.
    put(player+0xb0+rd,"I",16)
    # Exercise the native player handler with one damage event and a movement bit.
    # Record the sound request, bypass the HUD and forward interaction lookup.
    flags,voice,count = actor+0x200,actor+0x300,actor+0x400
    put(actor+0x18,"H",8)
    put(actor+0x7c+rd,"h",7)
    put(player+0xc4+rd,"I",voice)
    put(voice,"I",voice+0x20)
    put(voice+0x2c,"I",voice+0x40)
    audio = voice+0x40 if rd else 0x40a7a4
    u.mem_write(audio, b"\xff\x05"+struct.pack("<I",count)+b"\xc3")
    for addr in ((0x416644,0x404a24) if rd else (0x411480,0x408944)):
        if addr in (0x416644,0x411480) and sys.argv[2:] in (["--coast-door"],["--coast-block"]): continue
        u.mem_write(addr,bytes.fromhex("31c0c3"))
    if sys.argv[2:]==["--lethal"]:
        # Run the scheduled player before the death handler. Preserve
        # both heights, including the position committed before death.
        expected=[]
        item=actor+0x800
        put(world+0x30e+37*4,"I",item)
        put(item+0x14,"IHB",0x439e5c if rd else 0x436ac4,3,37)
        put(item+0x1b,"H",16)
        put(item+0x74+rd,"hh",0,-10)
        put(item+0x6c+rd,"I",voice)
        put(voice+0x20+0x1c,"I",voice+0x60)
        u.mem_write(voice+0x60 if rd else 0x40a830,bytes.fromhex("b8 01 00 00 00 c3"))
        for addr in ((0x404940,0x404ae4,0x404a48,0x404ac8) if rd else (0x40886c,0x4089f8,0x40895c,0x4089dc,0x40a7fc)):
            u.mem_write(addr,b"\xc3")
        put(voice+0x34,"I",voice+0x80)
        u.mem_write(voice+0x80,b"\xc3")
        put(0x438210 if rd else 0x436c18,"I",0)
        put(world+0x74a,"I",player)
        put(world+0x716,"iii",8448,-501,8448)
        put(world+0x716+32,"i",238)
        put(dest+pos,"iii",12544,0,12544)
        put(dest+0x14,"I",table)
        put(dest+0x8f+rd,"Bi",35,-1)
        put(0x43da18 if rd else 0x49a184,"i",12)
        put(0x43dc70 if rd else 0x49a32c,"hhhhhh",160,-160,66,-66,0,5)
        cases=[(0,t) for t in (3,10,12,13,14,16,30)]+[(1,t) for t in (2,3,7,10,24,32)]
        cases += [(2,t) for t in (2,7,12,13,14,30)]
        for contact,delay in cases:
            arrival=contact==1
            wait=25+delay if arrival else delay
            u.mem_write(player,bytes(0x200))
            put(player+0x18,"H",1)
            put(player+0xc4+rd,"I",voice)
            put(player+0x1f,"h",501)
            put(player+pos,"iii",10496,-501,10496)
            put(player+pos+32,"i",238)
            put(player+0x7e+rd,"hhh",10,0,100)
            put(player+0x120+rd,"h",5)
            put(player+0xb8+rd,"B",34)
            put(player+0xb0+rd,"I",16)
            u.mem_write(moving,b" "*4096)
            put(moving+20*64+20,"B",34)
            put(terrain+20*65,"B",32)
            put(terrain+24*65,"B",32)
            if contact==2:
                # The fatal tick ended with movement onto the plate.
                # Lower the logical eye before the first floor sample.
                # Exercise the native ring with an impact ahead of the player.
                # Replay the measured lifetime of the type 2 impact (checked
                # by the C++ driver), stubbing the actual image updates.
                register,schedule,head,remove=(
                    (0x40e2bc,0x40e3dc,0x4399a8,0x40e374) if rd else
                    (0x427c8d,0x427da7,0x437634,0x427d42))
                put(head-8,"III",0,0,0)
                hit=player+0x1000
                put(player,"III",0,8,player+0x800)
                put(hit,"III",0,8,hit+0x800)
                u.mem_write(stop-8,b"\xc3")
                call(register,player,0x412cc4 if rd else 0x421048,0,0,41)
                call(register,hit,stop-8,0,0,41)
                put(player+pos,"i",10257)
                put(player+0x7e+rd,"h",0)
                call(0x411f60 if rd else 0x420308,player)
            else:
                put(terrain+(24 if arrival else 20)*65,"B",37)
            def read(offset,fmt="h"):
                return struct.unpack("<"+fmt,u.mem_read(player+offset,struct.calcsize(fmt)))[0]
            for tick in range(1,wait+53):
                if tick==wait:
                    put(flags,"I",0x800)
                    call(0x412308 if rd else 0x4206b0,player,flags,0)
                if contact==2:
                    if tick==(17 if rd else 19): put(hit+0x808,"I",remove)
                    call(schedule)
                else:
                    call(0x412cc4 if rd else 0x421048,player)
                status=call(0x411f60 if rd else 0x420308,player)
                expected.append((contact,wait,tick,status,read(0x7e+rd),read(pos,"i"),read(pos+8,"i"),-read(pos+4,"i"),read(0x133+rd,"i")))
        output=subprocess.check_output([sys.argv[1],"build/windows/smuta","build/windows/rd"],text=True)
        for parts in (1,3,5):
            actual=[tuple(map(int,s.split()[2:])) for s in output.splitlines() if s.startswith(f"{int(rd)} {parts} ")]
            assert len(actual)==len(expected)
            bad=[(e,a) for e,a in zip(expected,actual) if e!=a]
            print(exe.name,parts,len(expected),"lethal portal ticks",len(bad),"differences",bad[:2])
            assert not bad
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return 0
    if sys.argv[2:3]==["--pair"]:
        from trace_paired_plate import compare
        failures=compare(u,put,call,world,player,wall,dest,table,actor,voice,moving,terrain,floor_map,
                         [sys.argv[1],*sys.argv[3:]])
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return failures
    if mode=="order":
        # Pick up a trap, trigger a plate and move into the adjacent cell
        # in one original callback. The HUD and mixer remain stubbed out.
        item,enemy=actor+0x800,actor+0x900
        put(world+0x30e+37*4,"I",item)
        put(world+0x30e+33*4,"I",enemy)
        put(item+0x14,"IHB",0x439e5c if rd else 0x436ac4,3,37)
        put(item+0x74+rd,"hh",0,-10)
        put(item+0x6c+rd,"I",voice)
        put(voice+0x20+0x1c,"I",voice+0x60)
        u.mem_write(voice+0x60 if rd else 0x40a830,bytes.fromhex("b8 01 00 00 00 c3"))
        for addr in ((0x404940,0x404ae4,0x404a48) if rd else (0x40886c,0x4089f8,0x40895c)):
            u.mem_write(addr,b"\xc3")
        put(enemy+0x18,"H",9)
        put(enemy+0x2c+rd,"I",table)
        put(enemy+0xc0+rd,"iii",10496,0,11008)
        put(enemy+0xb8+rd,"B",33)
        put(enemy+0x130+rd,"h",40)
        put(player+0x14,"I",0x439d1c if rd else 0x436930)
        put(player+0x44+rd,"i",150)
        put(player+0x7a+rd,"h",1)
        put(player+0x7c+rd,"h",20)
        put(player+0xa0+rd,"h",1)
        put(player+0x7e+rd,"hhh",100,0,100)
        cell=20*64+20
        baseline=bytes(u.mem_read(player,0x200))
        template=bytes(u.mem_read(enemy,0x200))
        rows=[]
        for offset in (0,1):
            for obstacle in (0,8,16,24):
                for pickup in (0,8,16):
                    for y in (10477,10478,10479,10495,10496,10500,10513,10715,10716,10733,10734,10740,10751):
                        for running in (0,1):
                            u.mem_write(player,baseline)
                            u.mem_write(enemy,template)
                            u.mem_write(moving,b' '*4096)
                            put(moving+cell,"B",34)
                            put(terrain+cell,"B",37 if pickup else 32)
                            put(item+0x1b,"H",pickup)
                            put(wall+0x94+rd,"BB",33 if obstacle else 0,0)
                            put(enemy+0x1b,"H",obstacle)
                            put(enemy+0xc0+rd+8,"i",10496+offset*512)
                            put(enemy+0x1f,"h",470)
                            put(player+pos,"iii",10496,-501,y)
                            put(player+0x22+rd,"I",16 | (running<<13))
                            call(0x412cc4 if rd else 0x421048,player)
                            x,z,end=struct.unpack("<iii",u.mem_read(player+pos,12))
                            hp=struct.unpack("<h",u.mem_read(player+0x7e+rd,2))[0]
                            rows.append((offset,obstacle,pickup,y,running,end,-z,hp,int(u.mem_read(terrain+cell,1)[0]==37),
                                         int(u.mem_read(moving+cell+offset*64,1)[0]==33)))
        out=subprocess.check_output([sys.argv[1],"--contact-order",str(int(rd))],text=True)
        actual=[tuple(map(int,line.split())) for line in out.splitlines()]
        assert len(actual)==len(rows)*3
        bad=[(e,a) for e,a in zip(rows*3,actual) if e!=a]
        print(exe.name,len(actual),"plate contact samples",len(bad),"differences",bad[:2])
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return len(bad)
    if mode=="stride":
        u.mem_write(floor_map,b' '*4096)
        put(player+0x44+rd,"i",150)
        put(player+0x7a+rd,"h",1)
        put(player+0x7c+rd,"h",20)
        put(player+0xa0+rd,"h",1)
        put(player+0xb0+rd,"I",0)
        baseline=bytes(u.mem_read(player,0x200))
        expected=[]
        directions=(16,32,0x80000,0x100000)
        for key in directions:
            for change in (0,)+directions:
                for run in (0,1,2,3):
                    for hold in (1,4,8):
                        u.mem_write(player,baseline)
                        u.mem_write(moving,b' '*4096)
                        put(moving+20*64+20,'B',34)
                        put(player+pos,"iii",10496,-501,10496)
                        for tick in range(24):
                            mask=key if tick<hold else change if tick<hold+7 else 0
                            sprint=(run>>(tick>=hold))&1
                            put(player+0x22+rd,"I",mask | (sprint<<13))
                            call(0x412cc4 if rd else 0x421048,player)
                            x,z,y=struct.unpack("<iii",u.mem_read(player+pos,12))
                            expected.append((key,change,run,hold,tick,x,y,-z))
        out=subprocess.check_output([sys.argv[1],"--stride",str(int(rd))],text=True)
        rows=[tuple(map(int,line.split())) for line in out.splitlines()]
        assert len(rows)==len(expected)*3
        bad=[(e,a) for e,a in zip(expected*3,rows) if e!=a]
        print(exe.name,len(rows),"keyboard samples",len(bad),"differences",bad[:2])
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return len(bad)
    if steps and mode not in (1000,"water"):
        # Keep the actual order of floor dispatch, bob and support checks.
        baseline=bytes(u.mem_read(player,0x200))
        expected=[]
        put(dest+pos,"iii",12544,0,12544)
        for phase in range(16):
            for walking in (0,1):
                u.mem_write(player,baseline)
                u.mem_write(moving,b' '*4096)
                put(moving+20*64+20,'B',34)
                eye=501+20*min(phase,16-phase)
                put(player+pos,"iii",10496,-eye,10496)
                put(player+0x1f,"h",eye)
                put(player+0x22+rd,"I",16*walking)
                put(player+0x7c+rd,"h",20)
                put(player+0xa0+rd,"h",phase+1 if phase<8 else 7-phase)
                for tick in range(1,85):
                    if tick>68: put(player+0x22+rd,"I",16)
                    call(0x412cc4 if rd else 0x421048,player)
                    def read(offset,fmt):
                        return struct.unpack("<"+fmt,u.mem_read(player+offset,struct.calcsize(fmt)))[0]
                    expected.append((phase,walking,tick,read(pos,"i")//512,read(0x1f,"h"),
                                     -read(pos+4,"i"),read(0x133+rd,"i")))
        actual=subprocess.check_output([sys.argv[1],"--portal-step",str(int(rd))],text=True)
        rows=[tuple(map(int,line.split())) for line in actual.splitlines()]
        assert len(rows)==len(expected)
        bad=[(a,b) for a,b in zip(expected,rows) if a!=b]
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        print(exe.name,len(rows),"portal steps,",len(bad),"differences",bad[:3])
        return len(bad)
    if mode in (1000,"water"):
        put(wall+0x18,"H",12)
        put(wall+0x8f+rd,"hh",1000,1)
        put(wall+0x6c+rd,"I",voice)
        put(table+0x3c,"I",0x41051c if rd else 0x41e914)
        reset=voice+0x60 if rd else 0x40a818
        put(voice+0x38,"I",reset)
        u.mem_write(reset,b"\xff\x05"+struct.pack("<I",count+4)+b"\xc3")
        flag=0x438210 if rd else 0x436c18
        if mode==1000 and spawn_on_exit:
            blocked=sys.argv[2]=="--coast-block"
            door=blocked or sys.argv[2]=="--coast-door"
            plate=door or sys.argv[2]=="--coast-plate"
            if plate:
                put(wall+0x18,"H",13)
                put(table+0x3c,"I",0x410668 if rd else 0x41ea3c)
                put(dest+0x14,"I",table)
                put(table+0x20,"I",table+0x100)
            if door:
                # A non-interactive blank symbol, plus the real facing probe.
                put(blank+0x14,"I",blank+0x200)
                put(blank+0x220,"I",blank+0x300)
                u.mem_write(blank+0x300,bytes.fromhex("31c0c3"))
                register,schedule,head,handle,action=(
                    (0x40e2bc,0x40e3dc,0x4399a8,0x412cc4,0x412308) if rd else
                    (0x427c8d,0x427da7,0x437634,0x421048,0x4206b0))
                for addr in ((0x404940,0x404d88,0x406c38) if rd else (0x40886c,0x409f40,0x40a830,0x40a7dc)):
                    u.mem_write(addr,bytes.fromhex("31c0c3"))
                put(player,"III",0,4,player+0x200)
                put(player+0x14,"I",0x439d1c if rd else 0x436930)
                put(player+0x7e+rd,"hhh",100,0,100)
                put(terrain+21*64+20,"B",36)
                put(floor_map+24*64+24,"B",32)
                put(actor+0x18,"H",9)
                put(actor+0x2c+rd,"I",table)
                enemy_cell=22*64+20 if blocked else 3*64+3
                put(actor+0x1b,"H",8)
                put(actor+0x1f,"h",470)
                put(actor+0xc0+rd,"iii",10496 if blocked else 1792,0,11520 if blocked else 1792)
                put(actor+0xb8+rd,"B",33)
                put(actor+0x130+rd,"h",10)
                enemy=bytes(u.mem_read(actor,0x200))
                def prepare_panel():
                    put(head-8,"III",0,0,0)
                    u.mem_write(actor,enemy)
                    u.mem_write(dest,bytes(0x900))
                    put(dest,"III",0,8,dest+0x800)
                    put(dest+0x14,"IHB",0x439cb0 if rd else 0x4368a0,7,36)
                    put(dest+0x1b,"H",66)
                    put(dest+0x74+rd,"B",2)
                    put(dest+0x7f+rd,"HH",4,1)
                    put(dest+0x89+rd,"iH",2000,64)
                    if rd:
                        put(dest+0x6d,"I",dest+0x300)
                        put(dest+0x300,"I",dest+0x400)
                        put(dest+0x410,"II",dest+0x500,dest+0x500)
                        u.mem_write(dest+0x500,b"\xc3")
                    call(register,player,handle,0,0,41)
            elif plate:
                # Record the door and enemy calls without running their timers.
                for addr,counter in ((table+0x100,count+4),(0x4157f0 if rd else 0x4238a4,count+8)):
                    u.mem_write(addr,b"\xff\x05"+struct.pack("<I",counter)+b"\xc3")
            put(player+0x44+rd,"i",150)
            put(player+0x7a+rd,"h",1)
            put(player+0x7c+rd,"h",20)
            put(player+0xa0+rd,"h",1)
            put(player+0xb0+rd,"I",0)
            baseline=bytes(u.mem_read(player,0x200))
            expected=[]
            for distance in (1,18,19,64,128,189,190,256,320,384,512,640,768):
                for hold in (3,4,6,8):
                    for running in (0,1):
                        u.mem_write(player,baseline)
                        u.mem_write(moving,b' '*4096)
                        if plate:
                            put(wall+0x8f+rd,"BiBB",36,2048,33,0)
                            put(count+8,"I",0)
                        y=10240-distance
                        put(moving+(y//512)*64+20,'B',34)
                        put(player+pos,"iii",10496,-501,y)
                        if door: prepare_panel()
                        for tick in range(186 if door else 16):
                            command=(16 | (running<<13)) if tick<hold or (door and 16<=tick<34) else 0
                            if blocked and 75<=tick<96: command=32
                            put(player+0x22+rd,"I",0 if door else command)
                            put(count,"II",0,0)
                            put(flag,"I",0)
                            if door:
                                if command:
                                    put(flags,"I",command)
                                    call(action,player,flags,0)
                                call(schedule)
                                x,z,y=struct.unpack("<iii",u.mem_read(player+pos,12))
                                frame=struct.unpack("<h",u.mem_read(dest+0x70+rd,2))[0]
                                clear=int(bool(u.mem_read(dest+0x1b,1)[0]&16))
                                active=int(u.mem_read(moving+enemy_cell,1)[0]==33)
                                expected.append((distance,hold,running,tick,y,-z,frame,clear,active))
                                continue
                            call(0x412cc4 if rd else 0x421048,player)
                            x,z,y=struct.unpack("<iii",u.mem_read(player+pos,12))
                            play,reset_count,exited=struct.unpack("<III",u.mem_read(count,8)+u.mem_read(flag,4))
                            assert play==reset_count
                            if plate: exited=struct.unpack("<I",u.mem_read(count+8,4))[0]
                            expected.append((distance,hold,running,tick,y,-z,play,exited))
            out=subprocess.check_output([sys.argv[1],sys.argv[2],str(int(rd))],text=True)
            rows=[tuple(map(int,line.split())) for line in out.splitlines()]
            assert len(rows)==len(expected)*3
            bad=[(e,a) for e,a in zip(expected*3,rows) if e!=a]
            assert any(row[-2] for row in expected) and any(row[-1] for row in expected)
            if door:
                length=186
                braking=0
                for start in range(0,len(expected),length):
                    turns=expected[start:start+length]
                    onset=next(i for i,t in enumerate(turns) if t[8])
                    braking+=int(turns[0][1]<=onset<16)
                    assert next(i for i,t in enumerate(turns) if t[6])==onset
                    assert next(i for i,t in enumerate(turns) if t[7])==onset+3
                    assert all(t[8] for t in turns[onset:])
                    if blocked:
                        assert turns[74][4]==11025 and turns[96][4]//512<21
                    else:
                        assert turns[74][4]//512>21
                    assert turns[74][6:8]==(13,1)
                    assert turns[-1][6:8]==(0,0),turns[-1]
                assert braking==22
                print(exe.name,"doors",len(expected)//length,"activated while braking",braking)
            else: print(exe.name,sys.argv[2],"sound calls",sum(row[-2] for row in expected),
                  "during braking",sum(row[-2] for row in expected if row[3]>=row[1]))
            print(exe.name,len(rows),sys.argv[2]+" samples",len(bad),"differences",bad[:2])
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return len(bad)
        if sys.argv[2:]==["--water-death"]:
            # The player timer and the death routine share the mutable eye height.
            # Stub the hurt sample independently of the surface restart counter.
            put(0x43da18 if rd else 0x49a184,"i",12)
            put(0x43dc70 if rd else 0x49a32c,"hhhhhh",160,-160,66,-66,0,5)
            if not rd: u.mem_write(0x40a7fc,b"\xc3")
            put(voice+0x34,"I",voice+0x80)
            u.mem_write(voice+0x80,b"\xc3")
            u.mem_write(floor_map,b'#'*4096)
            # Put a second water tile with the exit action downstream.
            put(dest+0x14,"IHB",table,12,36)
            put(dest+0x6c+rd,"I",voice)
            put(dest+0x8f+rd,"hh",1000,1)
            baseline=bytes(u.mem_read(player,0x200))
            expected=[]
            for action,value in ((100,500),(100,-500),(102,500),(102,-500),(1000,1),(100,720)):
                put(wall+0x8f+rd,"hh",action,value)
                put(floor_map+20*65+1,"B",36 if value==720 else 35)
                for height in (125,501,726):
                    u.mem_write(player,baseline)
                    u.mem_write(moving,b' '*4096)
                    put(moving+20*65,"B",34)
                    put(player+pos,"iii",10496,-height,10496)
                    put(player+0x120+rd,"h",5)
                    for tick in range(32):
                        put(flag,"I",0)
                        put(count,"II",0,0)
                        call(0x412cc4 if rd else 0x421048,player)
                        x,z,y=struct.unpack("<iii",u.mem_read(player+pos,12))
                        reset_count=struct.unpack("<I",u.mem_read(count+4,4))[0]
                        status=call(0x411f60 if rd else 0x420308,player)&65535
                        expected.append((action,value,height,tick,x,y,-z,reset_count,int(status==3)))
                        if status==3: break
            crossings=[r[3]+1 for r in expected if r[1]==720 and r[-1]]
            print(exe.name,"downstream exits",crossings)
            out=subprocess.check_output([sys.argv[1],"--water-death",str(int(rd))],text=True)
            actual=[tuple(map(int,row.split())) for row in out.splitlines()]
            for parts in (1,3,5):
                rows=[r[1:] for r in actual if r[0]==parts]
                bad=[(e,a) for e,a in zip(expected,rows) if e!=a]
                print(exe.name,parts,len(expected),len(rows),len(bad),"differences",bad[:2])
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return sum([r[1:] for r in actual if r[0]==parts]!=expected for parts in (1,3,5))
        if mode=="water" and steps:
            put(dest+0x18,"H",0)
            u.mem_write(floor_map,b'$'*(20*64)+b'#'*(44*64))
            put(player+0x44+rd,"h",150)
            put(player+0x7a+rd,"h",1)
            put(player+0x7c+rd,"h",20)
            baseline=bytes(u.mem_read(player,0x200))
            expected=[]
            for value in (500,-500):
                put(wall+0x8f+rd,"hh",100,value)
                for phase in range(16):
                    for running in (0,1):
                        u.mem_write(player,baseline)
                        u.mem_write(moving,b' '*4096)
                        put(moving+19*64+20,'B',34)
                        eye=501+20*min(phase,16-phase)
                        put(player+pos,"iii",10496,-eye,9984)
                        put(player+0x1f,"h",eye)
                        put(player+0xa0+rd,"h",phase+1 if phase<8 else 7-phase)
                        for tick in range(20):
                            put(player+0x22+rd,"I",16 | (running<<13))
                            call(0x412cc4 if rd else 0x421048,player)
                            x,z,y=struct.unpack("<iii",u.mem_read(player+pos,12))
                            expected.append((value,phase,running,tick,x,y,-z))
            out=subprocess.check_output([sys.argv[1],"--stream",str(int(rd))],text=True)
            actual=[tuple(map(int,row.split())) for row in out.splitlines()]
            assert len(actual)==len(expected)
            bad=[(e,a) for e,a in zip(expected,actual) if e!=a]
            print(exe.name,len(expected),"stream samples",len(bad),"differences",bad[:5])
            for parts in (1,2,3,4,5,7,11):
                out=subprocess.check_output([sys.argv[1],"--stream",str(int(rd)),str(parts)],text=True)
                frames=[tuple(map(int,row.split())) for row in out.splitlines()]
                assert len(frames)==len(expected)
                differences=[(e,a) for e,a in zip(expected,frames) if e!=a]
                print(parts,"parts,",len(frames),"playFrame samples,",len(differences),"differences",differences[:2])
                bad.extend(differences)
            for ms in (8,16,33,41,70,110,150):
                out=subprocess.check_output([sys.argv[1],"--stream",str(int(rd)),str(-ms)],text=True)
                frames=[tuple(map(int,row.split())) for row in out.splitlines()]
                assert len(frames)==len(expected)//20
                differences=[(e,a) for e,a in zip(expected[19::20],frames) if e!=a]
                print(ms,"ms,",len(frames),"endpoints,",len(differences),"differences",differences[:1])
                bad.extend(differences)
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return len(bad)
        if mode=="water":
            baseline=bytes(u.mem_read(player,0x200))
            expected=[]
            for action,value in ((100,500),(100,-500),(102,500),(102,-500),(1000,1)):
                put(wall+0x8f+rd,"hh",action,value)
                for eye in (501,661):
                    for height in (eye,eye+225,eye//4,eye//4+1):
                        u.mem_write(player,baseline)
                        put(player+0x1f,"h",eye)
                        put(player+pos,"iii",9984,-eye,10496)
                        for tick in range(10):
                            if tick in (0,1,6,7,9):
                                u.mem_write(moving,b' '*4096)
                                put(moving+20*64+(20 if tick in (1,7) else 19),"B",34)
                            if tick in (1,7): put(player+pos,"iii",10496,-height,10496)
                            if tick in (6,9): put(player+pos,"iii",9984,-eye,10496)
                            put(count,"II",0,0)
                            put(flag,"I",0)
                            call(0x412cc4 if rd else 0x421048,player)
                            x,z,y=struct.unpack("<iii",u.mem_read(player+pos,12))
                            play,reset_count,exited=struct.unpack("<III",u.mem_read(count,8)+u.mem_read(flag,4))
                            assert play==reset_count==int(action==1000 and tick not in (0,6,9))
                            expected.append((action,value,eye,height,tick,x,y,-z,play,reset_count,exited))
            expected=[sample for i in range(0,len(expected),10) for _ in range(3) for sample in expected[i:i+10]]
            out=subprocess.check_output([sys.argv[1],"--water-audio",str(int(rd))],text=True)
            actual=[tuple(map(int,row.split())) for row in out.splitlines()]
            assert len(actual)==len(expected)
            bad=[(e,a) for e,a in zip(expected,actual) if e!=a]
            print(exe.name,len(expected),"floor samples",len(bad),"differences",bad[:5])
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return len(bad)
        if steps:
            cases,expected=[],[]
            put(dest+0x1f,"h",64)
            for ox,oy in ((1,1),(-1,1),(1,-1),(-1,-1)):
                neighbor=floor_map+(20+oy)*64+20+ox
                put(neighbor,"B",36)
                for distance in (159,160,169,170,171,237,238):
                    x=10496+ox*(256-distance)
                    y=10496+oy*(256-distance)
                    for height in (124,125,126,188,189,190,500,501,502,564,565,566):
                        put(player+pos,"iii",x,-height,y)
                        put(player+0x1f,"h",501)
                        put(flag,"I",0)
                        call(0x412cc4 if rd else 0x421048,player)
                        cases.append(f"{ox} {oy} {x} {y} {height}")
                        expected.append(struct.unpack("<I",u.mem_read(flag,4))[0])
                put(neighbor,"B",32)
            rows=subprocess.check_output([sys.argv[1],"--exit-corner",str(int(rd))],
                                         input="\n".join(cases)+"\n",text=True)
            actual=list(map(int,rows.split()))
            assert len(actual)==len(expected)
            bad=[row for row in zip(cases,expected,actual) if row[1]!=row[2]]
            print(exe.name,len(rows.split()),"exit corners",len(bad),"differences",bad[:3])
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return len(bad)
        snapshots=0
        for eye in (500,501,521,661):
            for height in (eye+1,eye,eye-1,eye//4+1,eye//4,eye//4-1):
                for x in (10239,10240,10496,10751,10752):
                    put(player+pos,"iii",x,-height,10496)
                    put(player+0x1f,"h",eye)
                    put(count,"II",0,0)
                    put(flag,"I",0)
                    call(0x412cc4 if rd else 0x421048,player)
                    on=10240<=x<10752
                    change=height<eye if rd else height==eye//4
                    got=struct.unpack("<III",u.mem_read(count,8)+u.mem_read(flag,4))
                    assert got==(on,on,on and change),(eye,height,x,got)
                    snapshots+=1
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        print(exe.name,snapshots,"exit height, tile edge and audio requests OK")
        return
    if mode >= 0:
        # Keep the original player and plate handlers. Observe their outgoing
        # calls without requiring an enemy scheduler, door animation or mixer.
        from unicorn import UC_HOOK_CODE
        dispatch = 0x410668 if rd else 0x41ea3c
        spawn = 0x4157f0 if rd else 0x4238a4
        door = table+0x100
        put(dest+0x14,"I",table)
        put(table+0x20,"I",door)
        put(wall+0x6c+rd,"I",voice)
        put(wall+0x94+rd,"4B",33,201,33,0)
        put(world+0x30e+201*4,"I",actor+0x900)
        events=[]
        def record(cpu, address, size, data):
            sp=cpu.reg_read(UC_X86_REG_ESP)
            arg=struct.unpack("<I",cpu.mem_read(sp+4,4))[0]
            if address==door:
                ptr,source=struct.unpack("<II",cpu.mem_read(sp+8,8))
                assert (arg,source)==(dest,wall)
                assert struct.unpack("<i",cpu.mem_read(ptr,4))[0]==mode
                assert cpu.mem_read(wall+0x94+rd,1)==b"\0"
            events.append((address,arg))
        for fn in (spawn,door,audio,dispatch):
            if fn!=dispatch: u.mem_write(fn,b"\xc3")
            u.hook_add(UC_HOOK_CODE,record,begin=fn,end=fn)
        put(player+0x7e+rd,"hhh",100,0,100)
        for x in (20,20,21,20,20):
            put(player+pos,"i",512*x)
            call(0x412cc4 if rd else 0x421048,player)
        expected=[(dispatch,wall),(spawn,actor),(spawn,actor+0x900),(spawn,actor)]
        if mode: expected.extend([(door,dest),(audio,voice)])
        assert events==expected+[(dispatch,wall)],events
        assert u.mem_read(wall+0x90+rd,5)==bytes(5)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        print(exe.name,mode,"plate dispatch order, repeated symbol, re-entry OK")
        return
    def hit(tick):
        state=struct.unpack('<i',u.mem_read(player+0x133+rd,4))[0]
        assert state == (-1 if 1<=tick<25 else 2 if 25<=tick<49 else 0)
        saved=u.mem_read(player,0x200)
        put(player+0x7e+rd,"hhh",100,0,100)
        put(flags,"I",0x40010)
        put(count,"I",0)
        call(0x412308 if rd else 0x4206b0,player,flags,actor)
        hp=struct.unpack('<h',u.mem_read(player+0x7e+rd,2))[0]
        sound=struct.unpack('<I',u.mem_read(count,4))[0]
        command=struct.unpack('<I',u.mem_read(flags,4))[0]
        assert (hp,sound,command)==((100,0,0) if state else (93,1,16)),(tick,state,hp,sound,command)
        u.mem_write(player,bytes(saved))
    # Put a damage pickup on the arrival tile. Keep the two native layer
    # lookups, pickup action, removal and portal callback intact.
    item = actor+0x800
    put(world+0x30e+37*4,"I",item)
    put(item+0x14,"IHB",0x439e5c if rd else 0x436ac4,3,37)
    put(item+0x1b,"H",16)
    put(item+0x74+rd,"hh",0,-10)
    put(item+0x6c+rd,"I",voice)
    put(voice+0x20+0x1c,"I",voice+0x60)
    u.mem_write(voice+0x60 if rd else 0x40a830, bytes.fromhex("b8 01 00 00 00 c3"))
    for addr in ((0x404940,0x404ae4,0x404a48) if rd else (0x40886c,0x4089f8,0x40895c)):
        u.mem_write(addr,b"\xc3")
    arrival=terrain+24*64+24
    put(arrival,"B",37)
    put(player+0x7e+rd,"hhh",100,0,100)
    # A second object occupies the exit before transfer or is placed by
    # the portal's own activation list. Keep the original spawn routine.
    enemy=actor+0x900
    put(world+0x30e+33*4,"I",enemy)
    put(enemy+0x18,"H",9)
    put(enemy+0x2c+rd,"I",table)
    put(enemy+0xc0+rd,"iii",12288,0,12288)
    put(enemy+0xb8+rd,"B",33)
    put(enemy+0x130+rd,"h",40)
    src=moving+20*64+20
    dst=moving+24*64+24
    put(src,"B",34)
    if spawn_on_exit:
        put(wall+0x94+rd,"BB",33,0)
    else:
        put(dst,"B",33)
    from unicorn import UC_HOOK_MEM_WRITE
    from unicorn.x86_const import UC_X86_REG_EIP
    writes=[]
    def record_write(cpu,access,address,size,value,data):
        if address in (src,dst):
            writes.append((cpu.reg_read(UC_X86_REG_EIP),address,value))
    u.hook_add(UC_HOOK_MEM_WRITE,record_write,begin=src,end=dst)
    hit(0)
    observations=[]
    for tick in range(52):
        writes.clear()
        call(0x412cc4 if rd else 0x421048,player)
        hp=struct.unpack('<h',u.mem_read(player+0x7e+rd,2))[0]
        assert (hp,u.mem_read(arrival,1)[0]) == ((100,37) if tick<25 else (90,32)), (tick,hp)
        layers=u.mem_read(src,1)[0],u.mem_read(dst,1)[0]
        assert layers==((34,32 if spawn_on_exit else 33) if tick<24 else (32,34)),(tick,layers)
        if tick==24:
            at=int(spawn_on_exit)
            if spawn_on_exit:
                assert writes[0][1:]==(dst,33),writes
                assert struct.unpack("<h",u.mem_read(enemy+0x12e+rd,2))[0]==40
            assert writes[at:at+2]==[(0x41223a if rd else 0x4205e2,src,32),
                                    (0x4122fb if rd else 0x4206a3,dst,34)],writes
        hit(tick+1)
        height=struct.unpack('<h',u.mem_read(player+0x1f,2))[0]
        x=struct.unpack('<i',u.mem_read(player+pos,4))[0]
        light=struct.unpack('<i',u.mem_read(edge,4))[0]
        z=struct.unpack('<i',u.mem_read(player+pos+4,4))[0]
        assert z == -height,(tick,z,height)
        step=struct.unpack('<i',u.mem_read(edge+4,4))[0]
        assert step==(384 if tick<24 or mode==-1 else 30000)
        observations.append((height,x,light))
    for tick,(height,x,light) in enumerate(observations,1):
        expected=501-16*(tick-1) if tick<25 else min(501,125+16*(tick-25))
        assert (height,x,light)==(expected,10240 if tick<25 else 12288,512 if tick<25 or mode==-1 else 30000)
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    print(exe.name,mode,"spawn" if spawn_on_exit else "occupied","52 native portal ticks with arrival trap and 53 damage probes verified")
if __name__=="__main__":
    if sys.argv[2:]==["--lethal"]:
        sys.exit(sum(run(rd,-1) for rd in (False,True)))
    if sys.argv[2:3]==["--pair"]:
        sys.exit(bool(run(False,2048)))
    if sys.argv[2:]==["--contact-order"]:
        sys.exit(bool(sum(run(rd,"order") for rd in (False,True))))
    if sys.argv[2:] in (["--coast"],["--coast-plate"],["--coast-door"],["--coast-block"]):
        sys.exit(bool(sum(run(rd,1000,spawn_on_exit=True) for rd in (False,True))))
    if sys.argv[2:]==["--stride"]:
        sys.exit(bool(sum(run(rd,"stride") for rd in (False,True))))
    if sys.argv[2:]==["--stream"]:
        sys.exit(bool(sum(run(rd,"water",steps=True) for rd in (False,True))))
    if sys.argv[2:] in (["--water-audio"],["--water-death"]):
        sys.exit(bool(sum(run(rd,"water") for rd in (False,True))))
    if len(sys.argv)>1:
        sys.exit(bool(sum(run(rd,m,steps=True) for rd in (False,True) for m in (-1,1000))))
    for mode in (-1,-2,0,2048,1000):
        run(False,mode);run(True,mode)
        if mode<0:
            run(False,mode,True);run(True,mode,True)
