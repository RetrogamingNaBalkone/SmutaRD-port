"""Verify the enemy and walking animation queues during wake-up."""
import hashlib
from pathlib import Path
import struct
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX


def trace(rd, mode=None, visible=False, order=(0,), flight=False, awake=False, item=0,repeat=0,blocked=False,scenario='idle',durations=None,stationary=False,obstacle=None):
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

    def word(at):
        return struct.unpack("<H",u.mem_read(at,2))[0]

    def call(fn, *args):
        put(stack, "I"*(1+len(args)), stop, *args)
        u.reg_write(UC_X86_REG_ESP, stack)
        u.emu_start(fn, stop, count=200000)
        assert u.reg_read(UC_X86_REG_EIP) == stop


    transition, idle, walk, face, handler, schedule, head = (
        (0x41020c,0x439c78,0x439c58,0x4152ec,0x415798,0x40e3dc,0x4399a8) if rd else
        (0x41e5f0,0x436850,0x436818,0x42339c,0x42384c,0x427da7,0x437634))
    def ptr(addr):
        return struct.unpack('<I',u.mem_read(addr,4))[0]

    # Omit world-dependent facing. Run the native state change and both registrations.
    u.mem_write(face,b'\xc3')
    delays = durations or (55,0,100)
    put(clip,'HHHHI',0,len(delays),len(delays),0,clip+12)
    for i,ms in enumerate(delays):
        put(clip+12+10*i,'HhhI',ms,0,0,clip+1024+i*4)
    actors=[player+0x1000*i for i in range(3)]
    def wake(i):
        actor=actors[i]
        for offset,table in ((0,0),(0x200,idle),(0x400,walk)):
            obj=actor+offset
            put(obj,'III',0,8,obj+0x100)
            put(obj+0x14,'I',table)
            if offset: put(obj+0x34,'I',actor)
        put(actor+0x2c+rd,'I',actor+0x200)
        put(actor+0x41c,'I',clip)
        call(transition,actor,actor+0x400)
        assert ptr(actor)==ptr(actor+0x400)==1
        assert ptr(actor+0x108)==handler
        assert ptr(head)==actor+0x400

    if mode == 'death-tail':
        # The Level 1 RD encounter at input 80 reaches this nine-node ring.
        # F5 and F6 retire on consecutive passes. Only ordering matters here.
        register,remove,loop=((0x40e2bc,0x40e374,0x40e3f8) if rd else (0x427c8d,0x427d42,0x427dcc))
        order=['A3','F8','F5','A39','F6','M39','H1','F7','D3']
        nodes={name:player+i*0x400 for i,name in enumerate(order)}
        names={v:k for k,v in nodes.items()}
        u.mem_write(stop-8,b'\xc3')
        for name in order[1:]+order[:1]:
            node=nodes[name]
            put(node,'III',0,8,node+0x100)
            call(register,node,stop-8,0,0,41)
        visits=[]
        u.hook_add(UC_HOOK_CODE,lambda *_:visits[-1].append(names[ptr(head)]),begin=loop,end=loop)
        for retiring in ('F5','F6',None):
            if retiring: put(nodes[retiring]+0x108,'I',remove)
            visits.append([])
            call(schedule)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        assert visits == [order[:-1], ['D3','A3','F8','A39','F6','M39','H1'],
                          ['F7','D3','A3','F8','A39','M39','H1']]
        print(exe.name,visits)
        return visits
    if mode == 'death':
        death, display, register, layer, worldptr, loop = (
            (0x439c18,0x415054,0x40e2bc,0x4f4e98,0x4f1434,0x40e3f8) if rd else
            (0x4367a8,0x423104,0x427c8d,0x48e518,0x48aab4,0x427dcc))
        actor = actors[0]
        state, source, world = actor+0x600, player+0x4000, player+0x6000
        put(worldptr,'I',world)
        put(world,'HHH',1,0,1)
        put(world+0x74e,'H',512)
        put(world+0x4b6c,'I',1)
        for symbol in (32,65,66,67):
            put(world+0x30e+symbol*4,'I',world+0x5000+symbol*256)
        put(layer,'B',65)
        put(layer+0x1104,'B',67 if item else 32)
        put(world+0x5000+67*256+0x18,'H',3)
        put(world+0x5000+66*256+0x18,'H',3)
        put(world+0x5000+66*256+0x74+rd,'H',10 if item==2 else 0)
        put(layer+0x2208,'B',32)
        if scenario=='drops':
            from unicorn.x86_const import UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_EDI, UC_X86_REG_ESI, UC_X86_REG_ECX
            finish,start,end,side,kind,left,top=(
                (0x4156dc,0x421d33,0x421dce,0x38,0x170,0x160,0x164) if rd else
                (0x423790,0x41cc91,0x41cd2c,0x60,0x1f4,0x1e4,0x1e8))
            put(world,"HHH",64,0,64)
            put(world+0x4b6c,"I",64)
            put(actor+0x10f+rd,"B",66)
            obj=world+0x5000+66*256
            bp=stack+0x500
            cells=(20*64+24,20*64+25)
            def placement(cell):
                # The renderer reuses one descriptor for both copies.
                if u.mem_read(layer+0x1104+cell,1)[0]!=66: return "-"
                put(bp-side,"i",512)
                put(bp-kind,"h",3)
                put(bp-left,"i",cell%64*512)
                put(bp-top,"i",cell//64*512)
                for reg,value in ((UC_X86_REG_EBP,bp),(UC_X86_REG_EBX,obj),(UC_X86_REG_EDI,cell),
                                  (UC_X86_REG_ESI,world),(UC_X86_REG_ECX,0),(UC_X86_REG_ESP,stack)):
                    u.reg_write(reg,value)
                u.emu_start(start,end,count=1000)
                assert u.reg_read(UC_X86_REG_EIP)==end
                x,z,y=struct.unpack("<iii",u.mem_read(obj+0x30+rd,12))
                return f"{x},{y},{-z}"
            rows=[]
            for key in (0,1,2,4):
                put(obj+0x74+rd,"HH",10 if key else 0,key or 10)
                for water in (0,1):
                    for floor in (0,128,768):
                        for fall in (0,75,768,2304):
                            for j,cell in enumerate(cells):
                                tile=world+0xa000+j*256
                                put(world+0x30e+(68+j)*4,"I",tile)
                                put(tile+0x18,"H",12 if water==j else 0)
                                put(tile+0x1f,"h",floor+128*j)
                                put(layer+0x2208+cell,"B",68+j)
                                put(layer+0x1104+cell,"B",32)
                            for j,cell in enumerate(cells):
                                put(layer+cell,"B",65)
                                put(actor+0x30+rd,"iii",cell%64*512+181,-470-floor-128*j-fall,20*512+371)
                                call(finish,actor)
                                assert u.mem_read(layer+cell,1)[0]==32
                                rows.append(f"{int(rd)} {key} {water} {floor} {fall} {j} "+" ".join(map(placement,cells)))
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
        if scenario=='door':
            # Symbol 67 is an open door occupied by this enemy. Invoke the
            # original close step before each actor pass, with sound stubbed.
            door=world+0x5000+67*256
            put(door+0x18,'H',7)
            put(door+0x1b,'H',24)
            put(door+0x70+rd,'hhBIh',13,0,1,1,1)
            if rd:
                put(door+0x6d,'I',clip+0x800)
                put(clip+0x800,'I',clip+0x900)
                put(clip+0x910,'I',stop-32)
                u.mem_write(stop-32,b'\xc3')
            else:
                u.mem_write(0x40a830,b'\xb8\x01\0\0\0\xc3')
        if awake:
            wake(0)
            u.mem_write(actor+0xb00,bytes(u.mem_read(actor+0x100,20)))
            put(actor+8,"I",actor+0xb00)
        else:
            put(actor,'III',0,8,actor+0xb00)
            put(actor+0x214,'I',idle)
            put(actor+0x234,'I',actor)
            put(actor+0x2c+rd,'I',actor+0x200)
        put(actor+0x10f+rd,'B',66)
        put(actor+0x11c+rd,'II',actor+0x800,actor+0x900)
        put(state,'III',0,8,state+0x100)
        put(state+0x14,'I',death)
        put(state+0x1c,'I',clip)
        put(state+0x34,'I',actor)
        put(source,'III',0,8,source+0x100)
        u.mem_write(clip+256,struct.pack('<BIBIBI',0x68,state,0x68,actor,0xb8,transition)
                    +b'\xff\xd0\x83\xc4\x08\xc3')
        u.mem_write(stop-8,b'\xc3')
        call(register,source,clip+256,0,0,41)
        visits=[]
        if repeat:
            activate,kills,sight = ((0x410668,0x439c02,0x4151b4) if rd else
                                         (0x41ea3c,0x43649e,0x423264))
            put(world,'HHH',2,0,1)
            put(world+0x4b6c,'I',2)
            put(world+0x30e+65*4,'I',actor)
            put(actor+0x18,'H',9)
            # Exercise the common transparent actor flag and a solid control.
            put(actor+0x1b,'H',8 if blocked else 0)
            put(actor+0xb8+rd,'B',65)
            put(actor+0xc0+rd,'I',256)
            put(actor+0x114+rd,'I',actor+0x200)
            put(actor+0x128+rd,'I',state)
            put(actor+0x130+rd,'H',40)
            put(actor+0x16a+rd,'I',1)
            put(layer,'BB',32,32)
            put(layer+0x1104,'BB',32,32)
            put(layer+0x2208,'BB',32,32)
            put(kills,'I',0)
            put(world+0x754,'I',player+0x5000)
            put(actor+0x118+rd,'I',actor+0x400)
            put(actor+0x400,'III',0,8,actor+0x500)
            put(actor+0x414,'I',walk)
            put(actor+0x41c,'I',clip)
            put(actor+0x434,'I',actor)
            put(walk+4,'I',stop-8)
            if scenario=='move':
                update=0x410808 if rd else 0x41ebec
                trig=0x53ca1c if rd else 0x445fb0
                put(trig+90*4,'i',32768)
                put(world+0x5000+32*256+0x1b,'H',16)
                put(actor+0x1f,'h',470)
                put(actor+0xc0+rd,'iiihh',256,-470,256,90,23)
                put(actor+0xd4+rd,'i',8)
                put(walk+4,'I',clip+512)
                # Force forward input at heading 90, using the native movement routine.
                u.mem_write(clip+512,struct.pack('<HIIBIBI',0x05c7,actor+0x22+rd,16,0x68,actor,0xb8,update)+b'\xff\xd0\x83\xc4\x04\xc3')
            u.mem_write(sight,bytes.fromhex('31c0c3'))
            damage = 0x415c40 if rd else 0x423cf8
            put(source+0x7c+rd,'H',40)
            put(source+0x200,'I',0x40000)
            u.mem_write(clip+256,struct.pack('<BIBIBIBI',0x68,source,0x68,source+0x200,
                        0x68,actor,0xb8,damage)+b'\xff\xd0\x83\xc4\x0c\xc3')
            wakes=[]
            put(actor+0x218,'I',clip+0x600)
            put(clip+0x600,'I',clip+0x610)
            if not rd:
                put(0x43547c,'I',clip+0x600)
            put(clip+(0x61c if rd else 0x620),'I',stop-32)
            u.mem_write(stop-32,b'\xc3')
            exit_idle=stop-32
            u.hook_add(UC_HOOK_CODE,lambda *_:wakes.append(tick),begin=exit_idle,end=exit_idle)
            def sensor(i):
                obj=player+0x3000+0x200*i
                put(obj+0x94+rd,'BB',65,0)
                call(activate,obj)
                assert not u.mem_read(obj+0x94+rd,1)[0]
            if scenario=='storm':
                # Same stationary enemy on consecutive independent plates.
                # Preserve native idle, state entry, getters and FL clocks.
                # Execute the real constructors up to the timer initializer's
                # return. Supply only storage for the two callback arrays.
                if not rd: put(0x49aa2c,'I',clip+0x700)
                for obj,begin,end,storage in (
                    (actor,0x40fee0 if rd else 0x41e2c4,0x40fef3 if rd else 0x41e2d7,actor+0xb00),
                    (actor+0x400,0x40f910 if rd else 0x41dae0,0x40f91f if rd else 0x41daef,actor+0x500)):
                    put(clip+0x704,'I',storage)
                    u.mem_write(0x435154 if rd else 0x4319bc,b'\xa1'+struct.pack('<I',clip+0x704)+b'\xc3')
                    put(stack,'III',stop,obj,clip)
                    u.reg_write(UC_X86_REG_ESP,stack)
                    u.emu_start(begin,end,count=1000)
                    assert u.reg_read(UC_X86_REG_EIP)==end
                    assert ptr(obj+4)==4 and ptr(obj+8)==storage
                put(actor+0xfc+rd,'H',1)
                put(actor+0x13c+rd,'I',10000)
                put(actor+0xc0+rd,'iii',256,-470,256)
                put(player+0x5000+0x30+rd,'iii',2304,-501,256)
                put(source+0x108,'I',stop-8)
                rows=[]
                for tick in range(1,21):
                    if tick<=repeat: sensor(tick-1)
                    call(schedule)
                    call(display,actor)
                    image=(ptr(actor+0x64+rd)-clip-1024)//4
                    assert ptr(actor+0x2c+rd)==actor+0x400
                    assert ptr(actor)==ptr(actor+0x400)==min(tick,repeat,3)
                    rows.append(f"plates {int(rd)} {repeat} {tick} {image} {wakes.count(tick)}")
                assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
                return rows
            if obstacle is not None:
                put(actor+0x1f,'h',obstacle)
            sensor(0)
            assert word(actor+0x12e+rd)==40 and u.mem_read(layer,1)[0]==65
            if scenario=='recall':
                # Use the level's actual death delays. The actor is kept in
                # its spawn cell with an inert walk and no line of sight.
                plate_tick,hit_tick,gap=repeat
                impacts={hit_tick:source+0x800}
                if gap: impacts[hit_tick+gap+2]=source+0x1000
                sounds=[]
                def sound(cpu,address,size,user):
                    owner=ptr(cpu.reg_read(UC_X86_REG_ESP)+4)
                    sounds.append((address,owner))
                play,halt=(0x40fb88,0x40fbc8) if rd else (0x41dd68,0x41dda8)
                for fn in (play,halt):
                    u.hook_add(UC_HOOK_CODE,sound,begin=fn,end=fn)
                rows=[]
                limit=512 if repeat==(2,3,0) else 48
                for tick in range(1,limit+1):
                    sounds.clear()
                    if tick==plate_tick: sensor(1)
                    if gap and tick==hit_tick+gap: sensor(2)
                    if tick in impacts:
                        shot=impacts[tick]
                        put(shot,'III',0,8,shot+0x100)
                        put(source+0x200,'I',0x40000)
                        call(register,shot,clip+256,0,0,41)
                    call(schedule)
                    put(source+0x108,'I',stop-8)
                    if tick in impacts: put(impacts[tick]+0x108,'I',stop-8)
                    if visible and u.mem_read(layer,1)[0]==65: call(display,actor)
                    present=int(u.mem_read(layer,1)[0]==65)
                    hp=word(actor+0x12e+rd)
                    frame=word(state+0x30) if present and not hp else -1
                    drop=int(u.mem_read(layer+0x1104,1)[0]==66)
                    died=sounds.count((play,state))
                    stops=sounds.count((halt,actor+0x800))
                    assert stops==sounds.count((halt,actor+0x900))
                    checks=[]
                    if obstacle is not None and tick in (1,2,3,8,16,24,128,512):
                        # Isolate the moving symbol from a possible stationary drop.
                        saved={p:bytes(u.mem_read(p,n)) for p,n in (
                            (world,6),(world+0x4b6c,4),(world+0x30e+68*4,8),
                            (layer,3),(layer+0x1104,3),(layer+0x2208,3),
                            (world+0x5000+32*256+0x1b,6))}
                        put(world+0x5000+32*256+0x1b,'H',16)
                        put(world+0x5000+32*256+0x1f,'h',0)
                        put(layer+0x1104,'BBB',32,32,32)
                        put(layer+0x2208,'BBB',32,32,32)
                        eye,goal=player+0x2000,player+0x2400
                        put(world,'HHH',3,0,1)
                        put(world+0x4b6c,'I',3)
                        put(world+0x30e+68*4,'II',eye,goal)
                        put((0x53ca1c if rd else 0x445fb0)+270*4,'i',-32768)
                        for h in (501,obstacle,obstacle+1):
                            put(layer,'BBB',68,saved[layer][0],69)
                            put(player+0x3400,'i',-h)
                            call(0x4169e0 if rd else 0x41181c,world,768,256,238,player+0x3400,10000)
                            checks.append(u.reg_read(UC_X86_REG_EAX)&255)
                            put(eye+0x30+rd,'iiih',256,-h,256,270)
                            put(goal+0x30+rd,'iii',1280,-501,256)
                            call(0x411630 if rd else 0x41fa14,eye,goal,270)
                            checks.append(u.reg_read(UC_X86_REG_EAX)&255)
                        for p,data in saved.items(): u.mem_write(p,data)
                    rows.append((tick,ptr(kills),hp,present,frame,drop,wakes.count(tick),died,stops,*checks))
                assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
                return rows
            # Move the first incarnation one cell away from its entry point.
            put(actor+0x30+rd,'I',768)
            put(layer,'BB',67 if blocked else 32,65)
            put(actor+0x12e+rd,'H',40 if repeat!=1 else 12)
            if scenario=='second':
                put(actor+0xa6+rd,'II',82,123)
            if repeat==1:
                put(source+0x108,'I',stop-8)
        names={source:'P',actor:'A',state:'D',actor+0x400:'W'}
        u.hook_add(UC_HOOK_CODE,lambda *_:visits.append(names[ptr(head)]),begin=loop,end=loop)
        rows=[]
        for tick in range(1,11):
            if scenario=='door':
                put(0x4399ac if rd else 0x437638,'I',clip+0x700)
                call(0x414518 if rd else 0x422324,door)
            if tick==repeat: sensor(1)
            if scenario=='second' and tick==4:
                second=source+0x800
                names[second]='Q'
                put(second,'III',0,8,second+0x100)
                put(source+0x200,'I',0x40000)
                call(register,second,clip+256,0,0,41)
            if scenario=='second' and tick==2:
                assert ptr(actor+0xa6+rd)==82 and ptr(actor+0xaa+rd)==123
            visits.clear()
            call(schedule)
            put(source+0x108,'I',stop-8)
            if scenario=='second' and tick>=4:
                put(second+0x108,'I',stop-8)
            # Both scene loops fetch this layer before the moving getter.
            static = u.mem_read(layer+0x1104,1)[0] if visible else 32
            shown = -1
            if visible and u.mem_read(layer,1)[0]==65:
                call(display,actor)
                shown = (ptr(actor+0x64+rd)-clip-1024)//4
            if repeat:
                x = ptr(actor+0x30+rd)
                a,b = u.mem_read(layer,2)
                dropped = int(u.mem_read(layer+(0x1104 if scenario=='second' else 0x1105),1)[0] == 66)
                rows.append(f"repeat {int(rd)} {repeat} {scenario} {int(blocked)} {tick} {ptr(kills)} "
                            f"{word(actor+0x12e+rd)} {x} {a} {b} {dropped} {wakes.count(tick)}")
                if repeat==2 and tick>=2 and (scenario!='second' or tick<4):
                    assert ptr(actor)==2 and ptr(state)==1 and ptr(actor+0x2c+rd)==actor+0x400
                if scenario=='second' and tick==10:
                    # The current cell is clear, the earlier one still
                    # points to the same object. Look from a third cell.
                    assert (a,b)==(32,65)
                    eye,dest=player+0x2000,player+0x2400
                    put(world,'HHH',3,0,1)
                    put(world+0x4b6c,'I',3)
                    put(world+0x30e+68*4,'I',eye)
                    put(eye+0x30+rd,'iiih',1280,-501,256,90)
                    put(layer+2,'B',68)
                    put((0x53ca1c if rd else 0x445fb0)+90*4,'i',32768)
                    for redraw in (False,True):
                        if redraw: call(display,actor)
                        call(0x4114ec if rd else 0x41f8d0,eye,9,90,dest)
                        assert u.reg_read(UC_X86_REG_EAX)==actor
                        assert ptr(dest)==256 and word(actor+0x12e+rd)==0
                    assert ptr(actor+0x64+rd)==clip+1024+8 and word(actor+0x1b)==(24 if blocked else 16)
                    assert ptr(kills)==1 and word(state+0x30)==2
                    put(actor+0x1f,'h',470)
                    put(world+0x5000+32*256+0x1b,'H',16)
                    put(world+0x5000+32*256+0x1f,'h',0)
                    for h in (470,471,501):
                        put(player+0x3400,'i',-h)
                        call(0x4169e0 if rd else 0x41181c,world,768,256,32,player+0x3400,10000)
                        move=u.reg_read(UC_X86_REG_EAX)&255
                        eye,goal=player+0x2000,player+0x2400
                        put(world,'HHH',3,0,1)
                        put(world+0x4b6c,'I',3)
                        put(world+0x30e+68*4,'II',eye,goal)
                        put(eye+0x30+rd,'iiih',256,-h,256,270)
                        put(goal+0x30+rd,'iii',1280,-501,256)
                        put(layer,'BBB',68,65,69)
                        put(layer+0x1104,'BBB',32,32,32)
                        put(layer+0x2208,'BBB',32,32,32)
                        put((0x53ca1c if rd else 0x445fb0)+270*4,'i',-32768)
                        call(0x411630 if rd else 0x41fa14,eye,goal,270)
                        assert move==int(h>470)
                        assert (u.reg_read(UC_X86_REG_EAX)&255)==int(blocked or h>470)
                    put(layer,'B',32)
                    sensor(2)
                    assert word(actor+0x1b)==(24 if blocked else 16)
                    assert word(actor+0x12e+rd)==40 and ptr(kills)==1
                continue
            present = u.mem_read(layer,1)[0] == 65
            placed = u.mem_read(layer+0x1104,1)[0] == 66
            previous = u.mem_read(layer+0x1104,1)[0] == 67
            if scenario=='door':
                assert word(door+0x79+rd)==int(present or item==2)
                rows.append(f"door {int(rd)} {int(awake)} {int(visible)} {item} {tick} {int(present)} "
                            f"{int(placed)} {int(previous)} {word(door+0x70+rd)}")
                continue
            assert previous == (item==1 or (item==2 and present))
            assert placed == (not present and item!=1)
            frame = word(state+0x30) if present else -1
            rows.append(f"{int(rd)} {int(awake)} {int(visible)} {item} {tick} {frame} {int(placed)} {int(previous)} {shown} {static}")
            if tick==1:
                assert ''.join(visits)==('PDAW' if awake else 'PAD')
            assert (not present) == (tick >= (3 if visible or awake else 4))
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return rows
    if mode:
        melee, ranged, close, sight, turn, ammo, hit, shoot = (
            (0x439c48,0x439c38,0x415124,0x4151b4,0x415220,0x4155a8,0x415664,0x4155e8) if rd else
            (0x4367fc,0x4367e0,0x4231d4,0x423264,0x4232d0,0x42365c,0x423718,0x42369c))
        actor = actors[0]
        attack = actor + 0x600
        for i in order:
            wake(i)
        def label(address):
            if address == 0x1040000:
                return "P0"
            index, offset = divmod(address-player,4096)
            return "A" + str(index) if not offset else ("W" if offset==1024 else "F")+str(index)
        visits=[]
        def record_node(cpu,address,size,data):
            visits.append(names[ptr(head)] if scenario=="first-ring" else label(ptr(head)))
        NODE=0x40e3f8 if rd else 0x427dcc
        u.hook_add(UC_HOOK_CODE,record_node,begin=NODE,end=NODE)
        put(actor+0x118+rd,'I',actor+0x400)
        put(actor+0xf8+rd,'H',0)
        put(attack,'III',0,4,attack+0x100)
        put(actor+0x404,'I',4)
        put(attack+0x14,'I',melee if mode == 'melee' else ranged)
        put(attack+0x1c,'I',clip)
        put(attack+0x34,'I',actor)
        for fn in (close,turn,ammo):
            u.mem_write(fn,b'\xb8\x01\0\0\0\xc3')
        u.mem_write(sight,b'\xa1'+struct.pack('<I',clip+512)+b'\xc3')
        shots=[]
        for fn in (hit,shoot):
            u.mem_write(fn,b'\xc3')
            u.hook_add(UC_HOOK_CODE,lambda *_: shots.append((tick,phase)),begin=fn,end=fn)
        if flight:
            # Supply an empty projectile and execute the original constructor
            # tail, as in trace-hands.py. The first fight retains the native callback.
            tail, fly, remove = ((0x4131fe,0x41322c,0x40e374) if rd else
                                 (0x42161e,0x42164c,0x427d42))
            projectile = 0x1040000
            put(projectile,'III',0,8,projectile+0x100)
            u.mem_write(hit if mode=='melee' else shoot,b'\x55\x51\x53\x56\xbb'+struct.pack('<I',projectile)+
                        b'\xb8'+struct.pack('<I',tail)+b'\xff\xe0')
            if scenario!='first-ring':
                if flight=='persistent':
                    u.mem_write(fly,bytes.fromhex("c3"))
                else:
                    u.mem_write(fly,b'\xb8'+struct.pack('<I',remove)+b'\xff\xe0')
        # Only the walk decision is scripted. Run the actual state methods,
        # actor handler, FL callbacks and scheduler in the supplied executable.
        put(walk+4,'I',clip+256)
        for i in order:
            if i:
                put(actors[i]+0x414,'I',clip+768)
                put(clip+768,'IIII',ptr(walk),stop-8,ptr(walk+8),ptr(walk+12))
        u.mem_write(clip+256,struct.pack('<BIBIBI',0x68,attack,0x68,actor,0xb8,transition)
                    +b'\xff\xd0\x83\xc4\x08\xc3')
        u.mem_write(stop-8,b'\xc3')
        rows=[]
        if scenario=="first-ring":
            # Tick 68 of the first Smuta fight. Keep the queue positions of the
            # other enemies, player and hand without invoking their world logic.
            assert not rd and mode=="melee" and flight=="persistent"
            names={actor:"A218", actor+0x400:"W218", attack:"M218", projectile:"F"}
            passive=["A220","W220","A253","W253","A252","W252","P0","H1"]
            for i,name in enumerate(passive):
                node=player+0x4000+i*0x400
                names[node]=name
                put(node,"III",0,8,node+0x100)
                call(0x427c8d,node,stop-8,0,0,41)
                if name=="W252": start=node
            put(head,"I",start)
            # Old walking clip has three ticks left, including this pass.
            put(actor+0x500,"I",2)
            put(clip+512,"I",1)
            # Keep the PE flight handler, its impact clip and its own removal.
            # First-map inputs from the two recorded launches. Use the actual
            # horizontal and vertical separation, floor and 1224-unit step.
            launches=[(63,-6),(64,-5)]
            import math
            world,target,blank=0x1010000,0x1020000,0x1021000
            flight_clip,body_clip,images,voice=0x1041000,0x1042000,0x1043000,0x1044000
            put(0x48aab4,"I",world)
            put(world,"HHH",64,0,64)
            put(world+0x74e,"H",512)
            put(world+0x4b6c,"I",64)
            put(world+0x754,"I",target)
            for i,fun in enumerate([math.sin, math.cos]):
                for h in range(361):
                    put(0x445fb0+(361*i+h)*4,"i",int(fun(h*(3.14159265359/180))*32768))
            for addr in (0x48e518,0x48f61c,0x490720):
                u.mem_write(addr,b" "*4096)
            put(world+0x30e+32*4,"III",blank,projectile,target)
            put(blank+0x1b,"H",16)
            put(blank+0x1f,"h",768)
            put(blank+0x74,"h",4096)
            put(blank+0x14,"I",blank+0x100)
            put(blank+0x120,"I",stop-8)
            put(target+0x14,"IH",target+0x200,1)
            put(target+0x20c,"I",target+0x300)
            put(target+0x220,"I",target+0x310)
            u.mem_write(target+0x300,bytes.fromhex("b8 f5 01 00 00 c3"))
            u.mem_write(target+0x310,bytes.fromhex("8b 44 24 08 c7 00 00 00 00 00 c3"))
            put(target+0x30,"iii",15121,-1289,26385)
            put(0x48e518+51*64+29,"B",34)
            put(voice,"I",voice+0x40)
            put(voice+0x4c,"I",stop-8)
            put(voice+0x54,"I",stop-8)
            for addr in (0x40a7fc,0x40a7a4):
                u.mem_write(addr,b"\xc3")
            for base,offset,periods in ((flight_clip,0,[1]),(body_clip,100,[100]*5)):
                put(base,"hhhhI",0,len(periods),len(periods),0,base+32)
                for i,ms in enumerate(periods):
                    put(base+32+10*i,"hhhI",ms,1,1,images+4*(offset+i))
            def supply(*_):
                assert ptr(projectile)==0
                u.mem_write(projectile+0x14,bytes(0xec))
                put(projectile+0x30,"iii",15563,-1068,26165)
                yaw,pitch=launches[len(shots)-1]
                put(projectile+0x3c,"h",yaw)
                put(projectile+0x42,"h",pitch)
                put(projectile+0x48,"i",-1224)
                put(projectile+0x1b,"H",0x1040)
                put(projectile+0x64,"IIIhh",images,flight_clip,voice,0,1)
                put(projectile+0x89,"II",projectile,body_clip)
                put(world+0x752,"h",1)
            contacts=[]
            u.hook_add(UC_HOOK_CODE,supply,begin=hit,end=hit)
            u.hook_add(UC_HOOK_CODE,lambda *_:contacts.append(tick),begin=target+0x310,end=target+0x310)
            for tick in range(68,102):
                visits.clear()
                phase="scheduler"
                call(schedule)
                phase="display"
                call(handler,actor)
                cursor=word(attack+0x30)
                frame=238+(0 if cursor==65535 else cursor)
                assert ptr(attack+0x20)==clip+1024+4*(frame-238)
                if tick in (81,98):
                    assert visits==["A252","W252","P0","H1","A218","M218","A220","W220","A253","W253"]
                if tick in (82,99):
                    assert visits[0]=="F"
                row=[tick,frame,100-10*len(contacts),int(tick in contacts)]
                if ptr(projectile) and word(projectile+0x1b)&0x1000 and "F" in visits:
                    x,z,y=struct.unpack("<iii",u.mem_read(projectile+0x30,12))
                    row.extend([len(shots),word(projectile+0x70),word(projectile+0x72),x,y,-z])
                rows.append(row)
            assert shots==[(81,"display"),(98,"display")],shots
            assert contacts==[82,99],(contacts,rows[-6:],visits)
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
        if scenario=='return':
            # Have the walk decision request melee, but lose sight before
            # contact. Use the actual attack, state exit and FL callbacks.
            put(clip+512,'I',0)
            for tick in range(1,151):
                phase='scheduler'
                call(schedule)
                phase='display'
                call(handler,actor)
                current=ptr(actor+0x2c+rd)
                cursor=word(current+0x30)
                rows.append(f"{int(current==attack)} {-1 if cursor==65535 else cursor} {ptr(attack)}")
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
        if durations:
            # Keep the close-range and sight predicates true for repeated attacks.
            # Count requests to the sound method separately from damage callbacks.
            put(actor+0xfc+rd,'H',int(stationary))
            calls=[]
            for site in ((0x414b33,0x414b74) if rd else (0x422927,0x422968)):
                u.hook_add(UC_HOOK_CODE,lambda *_: calls.append(tick),begin=site,end=site)
            put(clip+512,'I',1)
            for tick in range(1,101):
                phase='scheduler'
                call(schedule)
                put(walk+4,'I',stop-8)
                phase='display'
                call(handler,actor)
                count = sum(t==tick for t,_ in shots)
                if count or tick in calls:
                    rows.append((tick,calls.count(tick),count))
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
        for tick in range(1,13):
            put(clip+512,'I',int(tick in (4,5,6,7)))
            phase='scheduler'
            visits.clear()
            call(schedule)

            put(walk+4,'I',stop-8)
            if visible:
                if flight and tick == 3:
                    put(clip+512,'I',1)
                phase='display'
                call(handler,actor)
            if len(order)>1 or flight=='persistent':
                phases = [word(attack+0x30)] + [word(a+0x430) for a in actors]
                rows.append(''.join(visits)+' '+' '.join(str(x if x!=65535 else -1) for x in phases))
                continue
            assert (ptr(actor+0x2c+rd)==attack) == (tick<8)
            assert ptr(actor+1024)==int(tick==1 or tick>=8)
            assert ptr(attack)==int(tick<9)
            assert word(actor+0x430)==(65535 if tick<10 else int(tick==12))
            assert word(attack+0x30)==(65535 if tick<3 else 0 if tick<5 else 1 if tick==5 else 2)
        origin = 'display' if flight and visible else 'scheduler'
        assert shots==[(6 if mode=='melee' else 3 if origin=='display' else 4,origin)],shots
        if flight=='persistent':
            assert [int(row.split()[2]) for row in rows] == [-1]*8+[0,0,1,2],rows
            assert rows[8].startswith("F0A0W0 ") and rows[9].startswith("P0A0W0 ")
            print(exe.name,mode,"persistent flight deferred at tick 9")
        elif flight:
            assert [i+1 for i,row in enumerate(rows) if 'P0' in row] == [4]
        if rows:
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
        print(exe.name,mode,'visible',visible,'matched transition, retry and removal')
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return
    visits=[]
    def record(cpu, address, size, data):
        visits.append(actors.index(ptr(cpu.reg_read(UC_X86_REG_ESP)+4)))
    u.hook_add(UC_HOOK_CODE,record,begin=handler,end=handler)
    u.mem_write(handler,b'\xc3')
    wake(2)
    call(schedule)
    assert visits==[2]
    visits.clear()
    wake(0)
    wake(1)
    for tick in range(14):
        call(schedule)
        assert visits==[2,0,1],visits
        visits.clear()
        phase = [-1,0,0,1,2,2,2,0,0,1,2,2,2,0][tick]
        assert word(actors[0]+0x430)==phase%65536
        assert ptr(actors[0]+0x420)==clip+1024+4*max(0,phase)
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    print(exe.name, 'activation order 2,0,1 retained for 14 passes, walk phases matched')


if __name__=='__main__':
    import subprocess
    import sys
    if sys.argv[1:2]==["--first-ring"]:
        rows=trace(False,"melee",flight="persistent",scenario="first-ring",durations=[70,70,150,70,70,200])
        output=subprocess.check_output([sys.argv[2],"--first-ring",sys.argv[3]],text=True)
        params=[list(map(int,r.split()[1:])) for r in output.splitlines() if r.startswith("contact ")]
        assert params==[[15121,26385,1289,768,4096,15563,26165,1068,y,p,1224,10]
                        for y,p in ((63,-6),(64,-5))],params
        launches=[list(map(int,r.split()[1:])) for r in output.splitlines() if r.startswith("launch ")]
        assert launches==[[t,i,1,1,1,1,5,100,100,100,100,100] for i,t in enumerate((81,98),1)],launches
        actual=[list(map(int,r.split()[1:])) for r in output.splitlines() if r.startswith("tick ")]
        assert len(rows)==len(actual)==34
        for expected,observed in zip(rows,actual):
            assert expected==observed,(expected,observed)
        print("Smuta first fight: 34 ticks, launches 81/98, contacts 82/99, poses and impact clocks matched")
        sys.exit(0)
    if sys.argv[1:2]==["--drops"]:
        native=[row for rd in (False,True) for row in trace(rd,"death",scenario="drops")]
        port=subprocess.check_output([*sys.argv[2:],"--drops"],text=True).splitlines()
        assert len(native)==len(port)==384
        bad=[(a,b) for a,b in zip(native,port) if a!=b]
        print(len(native),"drop positions",len(bad),"differences",bad[:3])
        sys.exit(bool(bad))
    if sys.argv[1:2]==["--reentry"]:
        for rd in (False,True):
            for delays in ([70,70,150,70,70,200],[43]*8,[40]*10,[55,0,100],[200]*3):
                actual=subprocess.check_output([sys.argv[2],"--reentry",*map(str,delays)],text=True).splitlines()
                expected=trace(rd,"melee",durations=delays,scenario="return")
                assert len(actual)==len(expected)
                bad=[(i+1,a,b) for i,(a,b) in enumerate(zip(actual,expected)) if a!=b]
                print(rd,delays,len(bad),bad[:2],"ticks at limit",sum(r.endswith(" 3") for r in expected))
                assert not bad
        sys.exit(0)
    if sys.argv[1:]==["--death-tail"]:
        for rd in (False,True): trace(rd,"death-tail")
        sys.exit(0)
    if len(sys.argv)>1 and sys.argv[1]=='--sustained':
        lines=subprocess.check_output([*sys.argv[2:],'--sustained'],text=True).splitlines()
        cases=[]
        for line in lines:
            fields=line.split()
            if fields[0]=='clip':
                cases.append((fields,[]))
            else:
                assert fields[0]=='event'
                cases[-1][1].append(tuple(map(int,fields[1:])))
        assert len(cases)==8
        for fields,port in cases:
            native=trace(bool(int(fields[1])),'melee',True,durations=list(map(int,fields[7:])),
                         stationary=bool(int(fields[5])))
            print(fields[1:7],native)
            assert native==port,(fields,native,port)
        sys.exit(0)
    if len(sys.argv)>2:
        port = subprocess.check_output(sys.argv[2:],text=True).splitlines()
        native = []
        for rd in (False,True):
            for awake in (False,True):
                for visible in (False,True):
                    for item in (0,1,2):
                        native.extend(trace(rd,'death',visible,awake=awake,item=item))
            for awake in (False,True):
                for visible in (False,True):
                    for item in (1,2):
                        native.extend(trace(rd,'death',visible,awake=awake,item=item,scenario='door'))
            for count in range(1,7):
                native.extend(trace(rd,'death',repeat=count,scenario='storm'))
            for repeat,scenario in ((1,'idle'),(2,'idle'),(5,'idle'),(2,'second'),(2,'move')):
                for blocked in (False,True):
                    native.extend(trace(rd,'death',repeat=repeat,blocked=blocked,scenario=scenario))
        assert len(native)==len(port)==840
        for i,(a,b) in enumerate(zip(native,port)):
            assert a==b,(i,a,b)
        print("Matched 240 death, 160 doorway, 240 stationary plate and 200 repeat activation samples")
    for rd in (False,True):
        trace(rd)
        for mode in ("melee","ranged"):
            for visible in (False,True):
                trace(rd,mode,visible)

        for mode in ('ranged','melee'):
            trace(rd,mode,False,flight='persistent')
        if len(sys.argv)>1:
            expected = subprocess.check_output([sys.argv[1]],text=True).splitlines()
            actual = []
            for flight,visible in ((False,False),(True,False),(True,True)):
                for order in ((0,1,2),(1,0,2),(1,2,0)):
                    actual.extend(trace(rd,"ranged",visible,order,flight))
            assert len(actual)==len(expected)==108
            for i,(native,port) in enumerate(zip(actual,expected)):
                assert native==port,(i,native,port)
            print("Matched 108 scheduler passes and",sum(len(row.split()[0])//2 for row in actual),"node visits")
