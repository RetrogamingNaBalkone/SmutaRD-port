import hashlib, struct, subprocess, sys
from pathlib import Path
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_EBP

def run(rd):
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
    for code,obj in enumerate([blank,actor,player,wall],32):put(world+0x30e+code*4,'I',obj)
    put(blank+0x1b,'H',16)
    pos=0x31 if rd else 0x30
    floor_map=0x4f70a0 if rd else 0x490720
    u.mem_write(terrain,b' '*4096);u.mem_write(floor_map,b' '*4096)
    u.mem_write(moving,b' '*4096)
    put(blank+0x1f,'h',0)
    put(wall+0x18,'H',9)
    put(wall+0x1b,'H',8)
    put(wall+0x1f,'h',470)
    put(player+8,'i',-501)
    if "--static" in sys.argv:
        put(player+0x7a+rd,"h",1)
        put(player+pos+32,"i",238)
        put(player+0xb8+rd,"B",34)
        put(player+0x18,"H",1)
        put(player+0x1f,"h",501)
        put(blank+0x74+rd,"h",2048)
        put(trig+90*4,"i",32768)
        put(trig+270*4,"i",-32768)
        put(player+0x14,"I",0x439d1c if rd else 0x436930)
        put(actor+pos,"iiih",10496,-470,10496,270)
        obstacle=20*64+21
        cases,expected=[],[]
        for kind,flags,base in ((3,8,0),(3,24,0),(3,2072,0),(6,2056,45),(6,8,0),(6,24,0),(3,0,0),(3,16,470)):
            put(wall+0x18,"H",kind)
            put(wall+0x1b,"H",flags)
            put(wall+0x1f,"h",base)
            for phase in range(5 if kind==3 else 1):
                # Before contact, after removal, after replacing by a key,
                # after removing that key, and after breaking a barrel.
                # Native input here is the resulting symbol. C++ executes
                # each removal and replacement through the gameplay loop.
                put(terrain+obstacle,"B",35 if phase in (0,2) else 32)
                if phase==2:
                    put(wall+0x1b,"H",2072)
                    put(wall+0x1f,"h",0)
                for x in (10496,10513,10514):
                    put(player+pos,"iiih",x,-501,10496,90)
                    call(0x410f70 if rd else 0x41f354,player,200,0)
                    end=struct.unpack("<i",u.mem_read(player+pos,4))[0]
                    u.mem_write(moving,b' '*4096)
                    put(player+8,"i",-470)
                    allowed=call(0x4169e0 if rd else 0x41181c,world,10800,10496,100,player+8,470)
                    cases.append(f"{kind} {flags} {base} {phase} {x}")
                    put(player+pos,"iii",12032,-501,10496)
                    put(moving+20*64+20,"B",33)
                    put(moving+20*64+23,"B",34)
                    seen=call(0x4151b4 if rd else 0x423264,actor)
                    u.mem_write(moving,b' '*4096)
                    expected.append((end,allowed,seen))
        rows=subprocess.check_output([sys.argv[1],sys.argv[3+rd],str(int(rd)),"--static"],
                                     input="\n".join(cases)+"\n",text=True)
        actual=[tuple(map(int,row.split())) for row in rows.splitlines()]
        assert len(actual)==len(expected)
        bad=[r for r in zip(cases,expected,actual) if r[1]!=r[2]]
        print(exe.name,len(expected),"stationary layer",len(bad),"differences",bad[:3])
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return len(bad)
    if "--radius" in sys.argv:
        from unicorn import UC_HOOK_CODE
        from unicorn.x86_const import (UC_X86_REG_ECX,UC_X86_REG_EDX,UC_X86_REG_ESI,
                                       UC_X86_REG_EDI,UC_X86_REG_EIP)
        # Native constructors, descriptor reader, TMap player branch and
        # restore. Stub unrelated allocation, stream operations, timers and UI.
        desc=actor+0x800
        put(desc,"HBhh",1,34,4,501)
        if not rd: put(0x49aa2c,"I",actor+0x900)
        stubs=((0x40e220,0x429fc4,0x40e2bc,0x430e00,0x41614c,0x404a24,0x404a48)
               if rd else (0x427be8,0x429054,0x427c8d,0x42e838,0x41d9de,0x408944,0x40895c))
        for fn in stubs: u.mem_write(fn,b"\xc3")
        # Populated as in the first maps. Stream extraction returns the stream.
        words=iter([270 if not rd else 180,7]+[100]*11+[0]*3)
        def extract(cpu,address,size,data):
            sp=cpu.reg_read(UC_X86_REG_ESP)
            stream,out=struct.unpack("<II",cpu.mem_read(sp+4,8))
            if address in (0x430ec4,0x42e8f8): put(out,"i",150)
            else: put(out,"h",next(words))
            cpu.reg_write(UC_X86_REG_EAX,stream)
        for fn in ((0x430ec4,0x431258) if rd else (0x42e8f8,0x42ec88)):
            u.mem_write(fn,b"\xc3")
            u.hook_add(UC_HOOK_CODE,extract,begin=fn,end=fn)
        def word(obj,offset): return struct.unpack("<i",u.mem_read(obj+offset,4))[0]
        call(0x411c80 if rd else 0x41ffc0,player,desc,34)
        radii=[word(player,pos+32)]
        call(word(word(player,0x14),4),player,desc)
        radii.append(word(player,pos+32))
        bp=stack+512
        put(bp+8,"I",world)
        put(bp-(8 if rd else 0x6c),"i",512)
        for reg,val in ((UC_X86_REG_EAX,player),(UC_X86_REG_EBX,20),(UC_X86_REG_ESI,20),
                        (UC_X86_REG_ECX,1300),(UC_X86_REG_EDX,1),(UC_X86_REG_EDI,world),
                        (UC_X86_REG_EBP,bp),(UC_X86_REG_ESP,stack)):
            u.reg_write(reg,val)
        u.emu_start(0x417ffc if rd else 0x412e5c,0x418083 if rd else 0x412ee3)
        radii.append(word(world,0x736))
        put(player+pos+32,"i",-1)
        u.reg_write(UC_X86_REG_EAX,world)
        u.emu_start(0x41a10c if rd else 0x4152e0,0x41a122 if rd else 0x4152f6)
        radii.append(word(player,pos+32))
        assert struct.unpack("<iii",u.mem_read(player+pos,12))==(10496,-501,10496)
        put(blank+0x74+rd,"h",2048)
        put(terrain+1301,"B",35)
        put(player+pos+12,"h",90)
        put(trig+90*4,"i",32768)
        put(trig+(361+90)*4,"i",0)
        probes=[]
        def record(cpu,address,size,data):
            sp=cpu.reg_read(UC_X86_REG_ESP)
            probes.append(word(sp,data))
        for fn,off in ((0x4167f8 if rd else 0x411634,16),(0x4177ec if rd else 0x412628,32)):
            u.hook_add(UC_HOOK_CODE,record,off,fn,fn)
        call(0x410f70 if rd else 0x41f354,player,150,0)
        assert radii==[238]*4 and probes==[170,238,170]*3
        assert word(player,pos)==10513
        for rise in (128,612):
            put(terrain+1301,"B",32)
            put(wall+0x18,"H",0)
            put(wall+0x1b,"H",16)
            put(wall+0x1f,"h",rise)
            put(wall+0x74+rd,"h",2048)
            put(blank+0x18,"H",12)
            put(floor_map+1301,"B",35)
            put(player+pos,"iii",10496,-125,10496)
            call(0x411238 if rd else 0x41f61c,player,10516,10496)
            assert word(player,pos)==10513
        print(exe.name,radii,probes,word(player,pos))
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return 0
    drops="--drop" in sys.argv
    walking=drops or "--water-walk" in sys.argv or "--corner-walk" in sys.argv
    water="--water" in sys.argv or "--water-walk" in sys.argv
    corner="--corner" in sys.argv or "--corner-walk" in sys.argv
    if drops or corner or "--ledges" in sys.argv or water:
        # Flat half-planes, first-level drops and the boundary of the low passage test.
        put(player+0x7a+rd,"h",1)
        put(player+pos+32,"i",238)
        put(player+0xb8+rd,"B",34)
        put(player+0x18,"H",1)
        put(wall+0x18,"H",0)
        put(wall+0x1b,"H",16)
        u.mem_write(floor_map+21*64,b'#'*(43*64))
        cases=[]
        expected=[]
        if walking:
            put(trig+361*4,"i",32768)
            put(player+pos+12,"h",0)
        if water:
            put(actor+0x18,"H",12)
            put(actor+0x1b,"H",16)
            u.mem_write(floor_map,b'!'*(21*64))
        surfaces=[(768+h,768,2048) for h in (0,100,125,126,500,501,612,640,660,661)] if water else (
                                  (1536,768,2048),(192,128,2048),(1536,768,1024),
                                    (768,768,610),(768,768,611),(768,768,770),(768,768,771))
        if drops:
            surfaces=[(768+h,768,2048) for h in (64,75,150,224,225,226,500,501,502,512,576,600,640,768,1002,1024,1536,2304)]
            surfaces.extend((768+h,768,c) for h in (64,125,225,500,768) for c in (610,611,770,771))
        if corner:
            surfaces=[(768+h,768,mask) for mask in (1,2,4,8,7,11,13,14,9,6) for h in (128,501,768)]
        for high,low,clearance in surfaces:
            if corner:
                for row in range(19,23):
                    for col in range(19,23):
                        bit=2*(row>=21)+(col>=21)
                        put(floor_map+row*64+col,"B",35 if clearance & (1<<bit) else 32)
            put(wall+0x1f,"h",high)
            lower=actor if water else blank
            put(lower+0x1f,"h",low)
            put(wall+0x74+rd,"h",2048)
            put(lower+0x74+rd,"h",2048 if corner else clearance)
            if drops:
                if clearance==2048:
                    # Walk out of a dip as the eye moves through a bob cycle.
                    for phase in range(16):
                        eye=501+20*min(phase,16-phase)
                        put(player+0x1f,"h",eye)
                        for stride in (19,38,52):
                            for delta in (-20,0,20):
                                x,y,z=10500,21*512-239,low+eye+delta
                                put(player+pos,"iii",x,-z,y)
                                call(0x410f70 if rd else 0x41f354,player,(-4*stride)&0xffffffff,0)
                                nx,nz,ny=struct.unpack("<iii",u.mem_read(player+pos,12))
                                cases.append(f"{high} {low} {clearance} {phase} {x} {y} {z} 0 {stride}")
                                expected.append((nx,ny,-nz))
                                put(moving+(ny//512)*64+nx//512,"B",32)
                for phase in (0,4,8):
                    eye=501+phase*20
                    put(player+0x1f,"h",eye)
                    for stride in (19,38,52):
                        for delay in (0,1,2,4,8):
                            x,y,z=10500,21*512+200,high+eye
                            put(player+pos,"iii",x,-z,y)
                            steps=371//(3*stride)+1
                            for dy in [-stride]*steps+[0]*delay+[stride]*(steps+1):
                                call(0x410f70 if rd else 0x41f354,player,(-4*dy)&0xffffffff,0)
                                nx,nz,ny=struct.unpack("<iii",u.mem_read(player+pos,12))
                                cases.append(f"{high} {low} {clearance} {phase} {x} {y} {z} 0 {dy}")
                                expected.append((nx,ny,-nz))
                                x,y,z=nx,ny,-nz
                            put(moving+(y//512)*64+x//512,"B",32)
                continue
            if corner:
                directions=((49,31),(31,49),(44,44),(-44,44),(44,-44),(-44,-44))
                if walking:
                    # Native Q15 sine/cosine for 45, 135, 225 and 315 degrees.
                    directions=[]
                    for angle,sn,cs in ((45,23170,23170),(135,23170,-23170),
                                        (225,-23170,-23170),(315,-23170,23170)):
                        put(trig+4*angle,"i",sn)
                        put(trig+4*(361+angle),"i",cs)
                        directions.append(((62*sn)>>15,-((62*cs)>>15)))
                for phase in (0,8):
                    eye=501+20*phase
                    put(player+0x1f,"h",eye)
                    offsets=(-239,-238,-198,-171,-170,-169,0,169,170,171,198,237,238)
                    for a in offsets:
                        for b in offsets:
                            x,y=21*512+a,21*512+b
                            # Start standing on the native support. The wider
                            # collision square may already overlap a high tile.
                            upper=any(clearance & (1<<(2*(b+j>=0)+(a+i>=0)))
                                      for i,j in ((-170,-170),(-170,170),(170,-170)))
                            z=eye+(high if upper else low)
                            for index,(dx,dy) in enumerate(directions):
                                put(player+pos,"iii",x,-z,y)
                                if walking:
                                    put(player+pos+12,"h",45+index*90)
                                    call(0x410f70 if rd else 0x41f354,player,248,0)
                                else:
                                    call(0x411238 if rd else 0x41f61c,player,x+dx,y+dy)
                                nx,nz,ny=struct.unpack("<iii",u.mem_read(player+pos,12))
                                cases.append(f"{high} {low} {clearance} {phase} {x} {y} {z} {dx} {dy}")
                                expected.append((nx,ny,-nz))
                                put(moving+(ny//512)*64+nx//512,"B",32)
                continue
            for phase in range(16):
                eye=501+20*min(phase,16-phase)
                put(player+0x1f,"h",eye)
                for offset in (-240,-239,-238,-237,-172,-171,-170,-169,-161,-160,-159,-1,0,1,159,160,161,169,170,171):
                    y=21*512+offset
                    for dy in (-52,0,52):
                        x=10500
                        # A fully immersed player and the last two heights
                        # of a falling approach at the bank's upper edge.
                        heights=(high+eye,)
                        if water and offset < -170:
                            # A level shore has no vertical face. At high==low
                            # the exact edge height would put the eye in the floor.
                            heights=(low+eye//4,high+1) + ((high,) if high>low else ())
                        for z in heights:
                            put(player+pos,"iii",x,-z,y)
                            if walking:
                                call(0x410f70 if rd else 0x41f354,player,(-4*dy)&0xffffffff,0)
                            else:
                                call(0x411238 if rd else 0x41f61c,player,x,y+dy)
                            nx,nz,ny=struct.unpack("<iii",u.mem_read(player+pos,12))
                            cases.append(f"{high} {low} {clearance} {phase} {x} {y} {z} 0 {dy}")
                            expected.append((nx,ny,-nz))
                            put(moving+(ny//512)*64+nx//512,"B",32)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        mode=("--corner" if corner else "--water" if water else "--ledges")+("-walk" if walking else "")
        if drops: mode="--drop"
        rows=subprocess.check_output([sys.argv[1],mode,str(int(rd))],input="\n".join(cases)+"\n",text=True)
        actual=[tuple(map(int,row.split())) for row in rows.splitlines()]
        assert len(actual)==len(expected)
        bad=[(case,native,port) for case,native,port in zip(cases,expected,actual) if native!=port]
        from collections import Counter
        print(exe.name,len(expected),mode,len(bad),"mismatches",Counter(" ".join(c.split()[:3]) for c,_,_ in bad),bad[:3])
        return len(bad)
    cases=[]
    expected=[]
    for ox,oy in ((1,0),(-1,0),(0,1),(0,-1),(1,1),(-1,-1),(1,-1),(-1,1)):
        obstacle=(20+oy)*64+20+ox
        put(moving+obstacle,'B',35)
        for a,b in ((0,0),(65,0),(-65,0),(0,65),(0,-65),(65,65),(-65,-65),(65,-65),(-65,65)):
            x,y=10500+a,10500+b
            for dx,dy in ((52,0),(-52,0),(0,52),(0,-52),(49,31),(-49,31),(49,-31),(-49,-31),
                          (31,49),(31,-49),(-31,49),(-31,-49),(44,44),(-44,-44),(44,-44),(-44,44)):
                put(player,'ii',x,y)
                call(0x4177ec if rd else 0x412628,world,player,player+4,x+dx,y+dy,player+8,501,238)
                cases.append(f"{ox} {oy} {x} {y} {dx} {dy}")
                expected.append(struct.unpack('<ii',u.mem_read(player,8)))
        put(moving+obstacle,'B',32)
    # Door timing fixture in check-world.cpp. Only the passage flag varies.
    put(wall+0x18,'H',7)
    put(wall+0x1f,'h',128)
    put(terrain+21*64+21,'B',35)
    for flags in (0,8,24):
        put(wall+0x1b,'H',flags)
        for eye in (128,129,470):
            put(player,'iii',10624,11008,-eye)
            call(0x4177ec if rd else 0x412628,world,player,player+4,10720,11008,player+8,501,64)
            assert struct.unpack('<ii',u.mem_read(player,8))==(
                10720 if flags&16 and eye>128 else 10687,11008)
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    actual=subprocess.check_output([sys.argv[1]],input='\n'.join(cases)+'\n',text=True)
    actual=[tuple(map(int,row.split())) for row in actual.splitlines()]
    assert len(actual)==len(expected)
    bad=[(case,native,port) for case,native,port in zip(cases,expected,actual) if native!=port]
    print(exe.name,len(expected),"movement probes,",len(bad),"mismatches",bad[:2])
    failures=len(bad)
    cases,expected=[],[]
    u.mem_write(terrain,b' '*4096)
    put(terrain+20*64+20,'B',35)
    put(wall+0x1f,'h',0)
    put(0x4399ac if rd else 0x437638,'I',blank+0x700)
    if rd:
        put(wall+0x6d,'I',blank+0x800)
        put(blank+0x800,'I',blank+0x900)
        put(blank+0x910,'I',stop-32)
        put(stop-32,'B',0xc3)
    else:
        u.mem_write(0x40a830,bytes.fromhex('b801000000c3'))
    for sx,sy in ((1,0),(-1,0),(0,1),(0,-1),(1,1),(-1,-1),(-1,1),(1,-1)):
        for distance in (-239,-238,-237,237,238,239,-171,-170,-169,-100,-1,0,1,100,169,170,171):
            x,y=[20*512+256+s*(256+distance) for s in (sx,sy)]
            put(player+pos,'iii',x,-501,y)
            put(wall+0x1b,'H',24)
            put(wall+0x70+rd,'hhBIh',13,0,1,1,0)
            # Original post-move bookkeeping, then the pending close callback.
            u.reg_write(UC_X86_REG_EBX,player)
            u.reg_write(UC_X86_REG_EBP,stack+512)
            u.emu_start(0x4113b0 if rd else 0x41f794,0x411460 if rd else 0x41f844)
            call(0x414518 if rd else 0x422324,wall)
            frame=struct.unpack('<h',u.mem_read(wall+0x70+rd,2))[0]
            assert frame in (12,13)
            for dx,dy in ((0,0),(52,0),(-52,0),(0,52),(0,-52),(44,44),(-44,44),(44,-44),(-44,-44)):
                put(player,'iii',x,y,-501)
                call(0x4177ec if rd else 0x412628,world,player,player+4,x+dx,y+dy,player+8,501,238)
                cases.append(f"{x} {y} {dx} {dy}")
                expected.append((frame,*struct.unpack('<ii',u.mem_read(player,8))))
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    actual=subprocess.check_output([sys.argv[1],"--door-edge"],input='\n'.join(cases)+'\n',text=True)
    actual=[tuple(map(int,row.split())) for row in actual.splitlines()]
    assert len(actual)==len(expected)
    bad=[(case,native,port) for case,native,port in zip(cases,expected,actual) if native!=port]
    print(exe.name,len(expected),"door edge probes,",len(bad),"mismatches",bad[:4])
    return failures+len(bad)

if __name__=="__main__":
    sys.exit(bool(run(False)+run(True)))
