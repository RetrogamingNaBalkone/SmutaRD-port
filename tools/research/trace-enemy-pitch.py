import hashlib, math, struct, subprocess, sys
from pathlib import Path
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EAX, UC_X86_REG_EIP

def player_cases(rd, u, put, actor, player, wall, moving, terrain, floor_map, pos, shot, indices, stack, stop, aim, ready):
    # Use the actual enemy height method (scale * current image height).
    put(actor+0x14,'IH',0x439c88 if rd else 0x43686c,9)
    put(actor+0x1d,'h',1)
    put(actor+0x64+rd,'I',actor+0x400)
    put(player+0xb4+rd,'I',30)
    put(player+0xbe+rd,'h',-100)
    put(moving+20*64+20,'B',34)
    floor=wall+0x800
    put(0x1000000+0x30e+36*4,'I',floor)
    # A closed door, a registered opening, first frame, fourth frame, fully open, closing.
    barriers=[(0,flags,base) for flags in (0,8,16,24) for base in (0,500,501,502)]
    barriers += [(phase,66,0) for phase in range(1,7)]
    cases=[]
    expected=[]
    horizon,step,bounds,half,increment,owner,up,down,dispatch,stored = (
        (0x43a18c,0x43da18,0x43dc70,0x43dc78,0x43dc7a,0x43dccc,0x401734,0x4016c4,0x4027c4,0x4027ed)
        if rd else (0x435498,0x49a184,0x49a32c,0x49a334,0x49a336,0x49a388,0x424d90,0x424d20,0x425a81,0x425aaa))
    put(owner,"I",player)
    put(increment,"h",5)
    put(bounds+4,"hh",66,-66)
    def look(pixels,screen,reset=True):
        # Apply the original look command and then the pitch write at the next input dispatch.
        if reset:
            put(horizon,"h",0)
            put(half,"h",0)
        put(step,"i",screen//40)
        put(bounds,"hh",screen//3,-(screen//3))
        put(stack,"II",stop,abs(pixels))
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(up if pixels>=0 else down,stop,count=300)
        assert u.reg_read(UC_X86_REG_EIP)==stop
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(dispatch,stored,count=300)
        assert u.reg_read(UC_X86_REG_EIP)==stored
        return struct.unpack("<h",u.mem_read(horizon,2))[0]
    for sign in (-1,1):
        assert look(sign*300,768)==sign*256
        assert struct.unpack("<h",u.mem_read(half,2))[0]==sign*66
        assert look(-sign*19,768,False)==sign*237
        assert struct.unpack("<h",u.mem_read(half,2))[0]==sign*61
    def test(heading,dx,dy,base,height,range_limit,phase,flags,edge,pixels=0,screen=480,age=-1,alias=0,
             origin=(10496,10496,501)):
        x,y,z=origin
        player_cell=y//512*64+x//512
        put(moving+player_cell,'B',34)
        tx,ty=x+dx,y+dy
        cell=ty//512*64+tx//512
        put(actor+pos,'iii',tx,-base,ty)
        put(actor+0x402,'h',height)
        put(player+pos,'iiih',x,-z,y,heading)
        offset=look(pixels,screen)
        put(moving+cell,'B',33)
        put(floor_map+cell,'B',36)
        put(floor+0x1f,'h',base)
        put(wall+0x1b,'H',flags if not phase else (66,66,74,90,90,74)[phase-1])
        put(wall+0x1f,'h',edge)
        put(shot+0x1b,'H',64 if range_limit else 0)
        put(shot+0x48+rd,'I',range_limit or 1024)
        if age>=0:
            near=actor+0x1000
            put(0x1000000+0x30e+37*4,'I',near)
            put(near+0x14,'IH',0x439c88 if rd else 0x43686c,9)
            put(near+0x1b,'Hh',8 if age<3 else 24,1)
            put(near+0x64+rd,'I',near+0x400)
            put(near+0x402,'h',352 if not age else max(96,288-64*age))
            put(near+pos,'iii',10496,0,11520)
            put(near+0x12e+rd,'h',1 if not age else 0)
            put(moving+22*64+20,'B',37 if age<3 else 32)
            put(moving+21*64+20,'B',37 if alias else 32)
        put(indices,'II',1,1)
        put(stack,'IIII',stop,player,35,9)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(aim,ready,count=3000000)
        assert u.reg_read(UC_X86_REG_EIP)==ready
        pitch=struct.unpack('<h',u.mem_read(shot+pos+18,2))[0]
        cases.append(" ".join(map(str,(heading,dx,dy,base,height,range_limit,phase,flags,edge,offset,screen,age,alias,x,y,z))))
        expected.append((pitch+180)%360-180)
        put(moving+cell,'B',32)
        put(floor_map+cell,'B',32)
        put(moving+player_cell,'B',32)
    put(terrain+21*64+20,'B',35)
    for phase,flags,edge in barriers:
        test(0,0,1536,768,256,0,phase,flags,edge)
    test(0,0,1024,768,256,0,0,16,0)
    put(terrain+21*64+20,'B',32)
    for base in (0,145,146,400,401,402,640,823,840,850,860,880):
        for limit in (0,1023,1024):
            test(0,0,1024,base,255,limit,0,16,0)
    # Sample near the edges of cells, with an opaque outer border for misses.
    for i in range(64):
        for cell in (i,63*64+i,64*i,64*i+63): put(terrain+cell,'B',35)
    for heading in range(360):
        angle=math.radians(heading)
        dx,dy=round(-math.sin(angle)*2048),round(math.cos(angle)*2048)
        # Also shift the target across the sight line to exercise skipped cells.
        for offset in (-288,0,288):
            test(heading,dx+round(math.cos(angle)*offset),dy+round(math.sin(angle)*offset),
                 768,256,0,0,16,0)
    for screen in (200,480,768):
        for pixels in range(-(screen//3),screen//3+1):
            # With a target out of reach, RD also checks the uncorrected pitch.
            for base in (0,400,768,1152):
                test(0,0,1024,base,256,0,0,16,0,pixels,screen)
            test(0,0,1024,768,256,512,0,16,0,pixels,screen)
    if rd:
        # First attack on level 1, actor 63 before its death animation.
        # The two stick paths finish just south of y=59*512.
        for x,y,heading,tx,ty,offset,angle in (
                (4441,29970,336,4652,30479,0,-28),
                (4441,29970,336,4652,30479,-120,-25),
                (4171,30207,266,4714,30473,0,0),
                (4169,30201,268,4714,30473,-99,-21),
                # After rotation is sampled at the three movement steps
                # and the hand timer sees the current SDL look.
                (4441,29970,337,4652,30479,0,-28),
                (4441,29970,337,4652,30479,-120,-25),
                (4169,30202,275,4714,30473,0,-26),
                (4168,30199,277,4714,30473,-99,-21)):
            test(heading,tx-x,ty-y,128,256,1224,0,16,0,offset,origin=(x,y,649))
            assert expected[-1]==angle,(cases[-1],expected[-1],angle)
            for py in (y-1,y+1,30207,30208,30209):
                for px in (x-1,x,x+1):
                    for h in range(heading-12,heading+13):
                        test(h,tx-px,ty-py,128,256,1224,0,16,0,offset,origin=(px,py,649))
    # A shorter actor in front of an elevated target. Snapshot the
    # native image pointer at each phase, including a retained map alias.
    for pixels in (0,-80,80):
        for limit in (0,1023,1024,2048):
            for alias in (0,1):
                for age in range(6):
                    test(0,0,2048,768,256,limit,0,16,0,pixels,480,age,alias)
    return cases,expected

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
        assert u.reg_read(UC_X86_REG_EIP)==stop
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
    allocate,clone,register,ready,aim,table,indices = (
        (0x416524,0x412f78,0x4165dc,0x4131d0,0x411848,0x53d564,0x439b84) if rd else
        (0x41133c,0x421314,0x411418,0x4215f0,0x41fc2c,0x446af8,0x436378))
    shot=wall+0x1000
    pressure=len(sys.argv)>2 and sys.argv[2] in ("--pressure","--door-hostile")
    if not pressure:
        u.mem_write(allocate,bytes.fromhex("31 c0 c3"))
        u.mem_write(clone,b'\xb8'+struct.pack('<I',shot)+b'\xc3')
        u.mem_write(register,b'\xc3')
    for i,fun in enumerate([math.sin, math.cos]):
        for h in range(361):
            put(trig+(361*i+h)*4,'i',int(fun(h*(3.14159265359/180))*32768))
    angles=Path("research/evidence/effects/window-sight", "rd" if rd else "smuta","bearing-table.txt").read_bytes()
    assert hashlib.sha256(angles).hexdigest()=="ecc3103daa9083c7fd83f4489bd93f700ce02d671e1cfd1aa13386064f6b7c88"
    put(table,'101H',*map(int,angles.split()))
    put(player+0x14,'I',0x439d1c if rd else 0x436930)
    put(player+0x18,'H',1)
    sight_mode=sys.argv[2:3]==["--sight"]
    wake_mode=sys.argv[2:3]==["--wake"]
    if sys.argv[2:3] == ["--skull"]:
        lines = subprocess.check_output([sys.argv[1], *sys.argv[3:]], text=True).splitlines()
        count = 0
        for line in lines:
            game, radius, dx, dy, retreat, start, launch, hit = map(int, line.split())
            if game != rd:
                continue
            assert radius == (32000 if rd else 1500)
            put(actor+pos, 'iii', 10496, 0, 10496)
            put(actor+0x13c+rd, 'i', radius)
            def in_range(x):
                put(player+pos, 'iii', 10496-x, -501, 10496-dy)
                return bool(call(0x415124 if rd else 0x4231d4, actor))
            begin = in_range(dx)
            strike = begin and in_range(769 if retreat else dx)
            # Original predicate only. The empty test room has no intervening cover.
            assert (bool(start), bool(launch), bool(hit)) == (begin, strike, strike), line
            count += 1
        assert count == 20
        assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
        print(exe.name, count, "skull range cases passed")
        return 0
    if sys.argv[2:3]==["--pursuit"]:
        from trace_pursuit import compare
        failures=compare(rd,u,put,call,actor,player,moving,terrain,blank,wall,world,pos,sys.argv[1])
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return failures
    from trace_actor_frames import VOLLEY_TICKS, compare
    if len(sys.argv)>2 and sys.argv[2] in ("--actor-frames","--skull-chase","--descent","--route-crossing",*VOLLEY_TICKS):
        failures=compare(rd,u,put,call,actor,player,moving,terrain,blank,wall,world,pos,sys.argv[1],sys.argv[2])
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return failures
    if wake_mode:
        # Keep the actual idle test, walk entry and stationary walk callback.
        # Replace queue registration with a flag and supply the two visits per tick.
        idle,transition,enter,animate,walk = ((0x414854,0x41020c,0x414890,0x40fa70,0x4148d0) if rd else
                                             (0x422648,0x41e5f0,0x422684,0x41dc50,0x4226c4))
        state=actor+0x800
        marker=state+0x100
        u.mem_write(transition,b'\xc6\x05'+struct.pack('<I',marker)+b'\x01\xc3')
        u.mem_write(animate,b'\xc3')
        put(moving+20*64+20,'B',33)
        put(terrain+20*64+19,'B',35)
        put(world+0x30e+36*4,'I',blank+0x400)
        for y in range(14,27):
            for x in range(14,27):
                if max(abs(x-20),abs(y-20))==6:
                    put(moving+y*64+x,'B',36)
        cases,expected=[],[]
        def wake(distance,dy,heading,radius,blocked,ticks):
            cell=((10496+dy)//512)*64+(10496-distance)//512
            put(player+pos,'iii',10496-distance,-501,10496+dy)
            u.mem_write(actor,bytes(0x1000))
            put(state+0x34,'I',actor)
            put(actor+pos,'iiih',10496,-470,10496,heading)
            put(actor+0x13c+rd,'i',radius)
            put(actor+0xfc+rd,'h',1)
            put(moving+cell,'B',34)
            put(wall+0x1b,'H',0 if blocked else 16)
            start=len(expected)
            awake=False
            for tick in range(ticks):
                alert=attack=False
                if awake:
                    put(marker,"B",0)
                    for _ in range(2):
                        call(walk,state)
                        if u.mem_read(marker,1)[0]:
                            attack=True
                            break
                else:
                    call(idle,state)
                    if u.mem_read(marker,1)[0]:
                        call(enter,state)
                        alert=awake=True
                assert u.reg_read(UC_X86_REG_EIP)==stop
                expected.append(struct.unpack('<h',u.mem_read(actor+pos+12,2))[0]+1000*alert+2000*attack)
                if attack:
                    break
            cases.append(f"{int(rd)} {distance} {dy} {heading} {radius} {blocked} {len(expected)-start}")
            put(moving+cell,'B',32)
        for radius in (1024,1536,2048):
            for d in (-1,0,1):
                for dy in (0,radius-1,radius,radius+1,-radius-1):
                    for heading in (0,45,90,270):
                        for blocked in (0,1):
                            wake(radius+d,dy,heading,radius,blocked,1)
        for heading in range(360):
            wake(1536,0,heading,2048,1,7)
            wake(768,0,heading,1024,0,12)
        assert sum(v>=2000 for v in expected)==360
    elif sight_mode:
        cases,expected=[],[]
        put(moving+20*64+20,'B',33)
        put(terrain+21*64+20,'B',35)
        put(world+0x30e+36*4,'I',blank+0x400)
        for y in range(14,27):
            for x in range(14,27):
                if max(abs(x-20),abs(y-20))==6:
                    put(moving+y*64+x,'B',36)
        def probe(dx,dy,heading,height=470,flags=16,base=0,eye=501,phase=-1):
            cell=((10496+dy)//512)*64+(10496+dx)//512
            put(player+pos,'iii',round(10496+dx),-eye,round(10496+dy))
            put(actor+pos,'iiih',10496,-height,10496,heading)
            put(moving+int(cell),'B',34)
            put(wall+0x1b,'H',flags)
            put(wall+0x1f,'h',base)
            result=call(0x4151b4 if rd else 0x423264,actor)
            assert u.reg_read(UC_X86_REG_EIP)==stop
            cases.append(f"{int(rd)} {dx} {dy} {heading} {height} {flags} {base} {eye} {phase}")
            expected.append(result)
            assert result in (0,1)
            put(moving+int(cell),'B',32)
        for heading in range(360):
            angle=math.radians(heading)
            dx,dy=round(-1540*math.sin(angle)),round(1540*math.cos(angle))
            probe(dx,dy,heading)
            probe(dx,dy,(heading+16)%360)
        for flags in (0,8,16,24):
            for height in (1,470,1068):
                for base in (height-20001,height-20000,height-1,height,height+1):
                    for eye in (250,501,1536):
                        probe(0,1536,0,height,flags,base,eye)
        # The SDL movement layer changes cells at the tile boundary.
        # The PE ray receives this layer and an independent integer pose.
        for phase,door_flags in enumerate((66,66,74,90,90,74)):
            for heading in (0,5,10,15,345,350,355):
                for edge in (-256,256):
                    for delta in (-.75,-.25,0,.25,.75):
                        for forward in (1280,1536,1792):
                            probe(edge+delta,forward,heading,flags=door_flags,phase=phase)
                            probe(edge,forward+delta,heading,flags=door_flags,phase=phase)
        assert 0 < sum(expected) < len(expected)
    elif sys.argv[2:3]==["--player"]:
        cases,expected=player_cases(rd,u,put,actor,player,wall,moving,terrain,floor_map,pos,shot,indices,stack,stop,aim,ready)
    else:
        put(actor+0xb4+rd,'I',90)
        put(actor+0xbe+rd,'h',-170)
        put(actor+pos,'iiih',10496,-1238,10496,0)
        put(moving+20*64+20,'B',33)
        put(shot+0x1b,'H',64)
        put(shot+0x48+rd,'I',1024)
        cases, expected = [], []
        for dx,dy in [(0,512),(0,1024),(0,1025),(0,1280),(213,750),(-213,750),(81,947),(231,998),(235,997)]:
            for floor in (0,768,1536):
                for eye in (501,661):
                    cell=((10496+dy)//512)*64+(10496+dx)//512
                    put(player+pos,'iii',10496+dx,-floor-eye-200,10496+dy)
                    put(player+0x1f,'h',eye)
                    put(moving+cell,'B',34)
                    put(floor_map+cell,'B',35)
                    put(wall+0x1f,'h',floor)
                    put(indices,'II',1,1)
                    put(stack,"IIII",stop,actor,35,1)
                    u.reg_write(UC_X86_REG_ESP,stack)
                    u.emu_start(aim,ready,count=3000000)
                    assert u.reg_read(UC_X86_REG_EIP)==ready
                    pitch=struct.unpack('<h',u.mem_read(shot+pos+18,2))[0]
                    cases.append(f"{int(rd)} {dx} {dy} {floor} {eye}")
                    expected.append(pitch)
                    put(moving+cell,'B',32)
                    put(floor_map+cell,'B',32)
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest

    command=([sys.argv[1],sys.argv[3+rd],"--aim",str(int(rd))] if sys.argv[2:3]==["--player"]
             else [sys.argv[1],"--wake" if wake_mode else "--sight" if sight_mode else "--pitch"])
    actual=subprocess.check_output(command,input='\n'.join(cases)+'\n',text=True)
    pitches=list(map(int,actual.split()))
    assert len(pitches)==len(expected)
    if wake_mode:
        cases=[(case,t) for case in cases for t in range(int(case.split()[-1]))]
    bad=[(k,a,b) for k,a,b in zip(cases,expected,pitches) if a!=b]
    print(exe.name,len(expected),"wake samples," if wake_mode else "sight probes," if sight_mode else "vertical aim probes,",len(bad),"mismatches",bad[:3])
    return len(bad)

if __name__=="__main__":
    sys.exit(bool(run(False)+run(True)))
