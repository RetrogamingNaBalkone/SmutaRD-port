"""Trace the original hand animation states with isolated clips."""
import hashlib
from pathlib import Path
import struct
import pefile
from functools import lru_cache

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP


@lru_cache(maxsize=2)
def mapped_image(path,digest):
    return pefile.PE(str(path)).get_memory_mapped_image()


def trace(rd, duration=0, request=0, inventory=None, actors=0, full=False, pickup_at=0, action=52, repeat=None, combined=False, delay=0, revive=None, axes=False):
    exe = next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    image = mapped_image(exe,digest)
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0x400000, (len(image)+4095)&~4095)
    u.mem_write(0x400000, image)
    player, first, second, clip, stack, stop = 0x1000000, 0x1010000, 0x1020000, 0x1030000, 0x1050000, 0x1060000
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

    register, schedule, show, hide, change = (
        (0x40e2bc,0x40e3dc,0x413dc4,0x413e4c,0x412c04) if rd else
        (0x427c8d,0x427da7,0x421be4,0x421c74,0x420fb4))
    # Use the real end of the projectile constructor (push 41, register and return).
    # Provide an isolated object with an empty callback table and count flight calls.
    def launch(address, count, offset=0):
        tail = 0x4131fe if rd else 0x42161e
        handler = 0x41322c if rd else 0x42164c
        code = bytearray()
        for index in range(count):
            shot = 0x1040000 + (index + offset) * 0x200
            put(shot,"III",0,8,shot+0x100)
            # call a local shim that supplies the saved registers expected by the tail
            shim = shot + 0x80
            code.extend(b'\xb8'+struct.pack('<I',shim)+b'\xff\xd0')
            u.mem_write(shim, b'\x55\x51\x53\x56\xbb'+struct.pack('<I',shot)+
                        b'\xb8'+struct.pack('<I',tail)+b'\xff\xe0')
        u.mem_write(address,bytes(code)+bytes.fromhex("31c0c3"))
        # inc dword ptr [object + 0x40]
        u.mem_write(handler,bytes.fromhex("8b442404ff4040c3"))
    if request in (-1,-2,-3,-4,-5,-6):
        # One parent registers a burst, or two consecutive groups of three.
        for obj in (first,player): put(obj,"III",0,8,obj+0x8000)
        launch(clip, 3 if request == -3 else 12)
        if request == -3:
            launch(clip+0x100,3,3)
        u.mem_write(stop+32,b'\xc3')
        order = []
        handler = 0x41322c if rd else 0x42164c
        def record(cpu, address, size, data):
            sp = cpu.reg_read(UC_X86_REG_ESP)
            shot, = struct.unpack('<I',cpu.mem_read(sp+4,4))
            order.append((shot-0x1040000)//0x200)
        u.hook_add(UC_HOOK_CODE,record,begin=handler,end=handler)
        if request in (-2,-4,-5,-6):
            # Each flight removes itself. Vary how many persistent nodes follow it.
            remove = 0x40e374 if rd else 0x427d42
            u.mem_write(handler,b'\xb8'+struct.pack('<I',remove)+b'\xff\xe0')
        if request in (-5,-6):
            # A sleeping target registers the actor, then its death FL, before
            # the radial launches (see trace-enemy-order.py). Both stay alive
            # for the short flight window, without adding trailing nodes.
            prefix = bytearray()
            for item in (second,second+0x200):
                put(item,"III",0,8,item+0x100)
                prefix.extend(bytes.fromhex("6a296a006a0068")+struct.pack("<I",stop+32)
                              +b'\x68'+struct.pack("<I",item)+b'\xb8'+struct.pack("<I",register)
                              +bytes.fromhex("ffd083c414"))
            u.mem_write(clip+0x300,bytes(prefix)+b'\xb8'+struct.pack("<I",clip)+b'\xff\xe0')
        if request == -6:
            # Drop the parent on the same invocation, after the 12 constructor calls.
            u.mem_write(clip+12*7,b'\xb8'+struct.pack('<I',remove)+b'\xff\xe0')
        trailing = duration if request in (-4,-5,-6) else 16
        for index in range(trailing):
            item = player + 0x200 * index
            put(item,"III",0,8,item+0x8000)
            call(register,item,stop+32,0,0,41)
        call(register,first,clip+0x300 if request in (-5,-6) else clip,0,0,41)
        call(schedule)
        if request in (-5,-6):
            put(first+0x8008,'I',stop+32)
            rows = []
            for tick in range(1,6):
                if tick > 1: call(schedule)
                assert order == list(range(len(order)))
                remaining = sum(word(0x1040000+i*0x200) for i in range(12))
                assert remaining == 12-len(order)
                rows.append(f"drain {int(rd)} {int(request==-5)} {tick} {remaining}")
            assert not remaining
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
        if request == -3:
            assert order == [0,1,2]
            put(first+0x8008,'I',clip+0x100)
            order.clear()
            call(schedule)
            assert order == [3,4,5,0,1,2], order
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return
        if request == -4:
            # One persistent parent, twelve temporary objects, then trailing nodes.
            visits = min(12,(12+trailing+1)//2)
            assert order == list(range(visits)), (rd,trailing,order)
            put(first+0x8008,'I',stop+32)
            # If the sweep cut through the burst, the next sweep starts at the
            # first missed child. Now the persistent parent follows the burst.
            cursor = 0x4399a8 if rd else 0x437634
            while visits < 12:
                assert struct.unpack("<I",u.mem_read(cursor,4))[0] == 0x1040000 + visits*0x200
                visits += min(12-visits,(12-visits+trailing+2)//2)
                call(schedule)
                assert order == list(range(visits)), (rd,trailing,order)
            assert all(not word(0x1040000+i*0x200) for i in range(12))
            call(schedule)
            assert order == list(range(12)), order
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return
        assert order == list(range(12)), order
        if request == -2:
            assert all(not word(0x1040000+i*0x200) for i in range(12))
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return
        assert [word(0x1040040+i*0x200) for i in range(12)] == [1]*12
        put(first+0x8008,'I',stop+32)
        call(schedule)
        assert [word(0x1040040+i*0x200) for i in range(12)] == [2]*12
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return
    # No sound backend. The test clip has only one view direction.
    for addr in ((0x404a48,0x4100cc) if rd else (0x40895c,0x41e4b4)):
        u.mem_write(addr,bytes.fromhex("31c0c3"))
    for obj in (player,first,second):
        put(obj,"III",0,8,obj+0x8000)
    put(clip,"HHHHI",0,1,1,0,clip+12)
    put(clip+12,"HhhI",duration or 0,-40,1,clip+128)
    put(clip+128,"HH",80,60)
    for obj in (first,second):
        put(obj+0x68+rd,"I",clip)
    put(player+0xcc+rd,"II",first,second)
    put(player+0x118+rd,"HH",1,2)
    if inventory is not None:
        initial,reserve,pickup = inventory
        # Use the player's native event table. Only stub the world traversal and HUD.
        put(player+0x14,"I",0x439d1c if rd else 0x436930)
        put(0x4d09fc if rd else 0x499d54,"I",player)
        if full:
            world = 0x1041000
            put(0x4f1434 if rd else 0x48aab4,"I",world)
            put(world+0x30e,"256I",*([world+0x1000]*256))
        else:
            launch(0x411848 if rd else 0x41fc2c,1)
        put(player+0xf2+rd,"HH",20,20)
        put(player+0x106+rd,"HH",initial,max(0,reserve))
        put(player+0x118+rd,"HH",1,1)
        put(first+0xab+rd,"HH",1,2)
        put(second+0xab+rd,"HH",2,2)
        put(clip,"HHHHI",0,4,4,0,clip+12)
        for i in range(4):
            put(clip+12+i*10,"HhhI",55,i,-i,clip+128+i*4)
            put(clip+128+i*4,"HH",80,60)
        if axes:
            # Use the slot-3 clip timing from the installed levels. Keep the
            # original hand callback and ammo event, stub world traversal only.
            count,delay = (6,66) if rd else (7,50)
            put(clip,"HHHHI",0,count,count,0,clip+12)
            for i in range(count):
                put(clip+12+i*10,"HhhI",delay,0,0,clip+128+i*4)
                put(clip+128+i*4,"HH",80,60)
            put(first+0xab+rd,"HH",3,count-1)
            put(player+0xcc+rd,"III",0,0,first)
            put(player+0x118+rd,"HH",3,3)
            put(player+0xf6+rd,"H",20)
            put(player+0x10a+rd,"H",20)
            spawn=0x411848 if rd else 0x41fc2c
            u.mem_write(spawn,bytes.fromhex("31c0c3"))
            launches=[]
            def record_throw(cpu,address,size,data):
                launches.append(tick)
            u.hook_add(UC_HOOK_CODE,record_throw,begin=spawn,end=spawn)
            call(show,first)
            for tick in range(100):
                if tick >= 20:
                    call(0x413e80 if rd else 0x421c94,first)
                before=word(player+0x10a+rd)
                call(schedule)
                spent=int(bool(launches) and launches[-1]==tick)
                assert word(player+0x10a+rd)==before-spent
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return launches
        if repeat:
            at,target,gap=repeat
            third=0x1042000
            put(third,"III",0,8,third+0x8000)
            put(third+0x68+rd,"I",clip)
            put(third+0xab+rd,"HH",3,2)
            put(player+0xd4+rd,"I",third)
            put(player+0xf6+rd,"H",20)
            put(player+0x10a+rd,"H",10)
            put(player+4,"I",4)
            for i in range(4):
                put(clip+12+i*10,"Hhh",duration,-40,1)
            call(show,first)
            rows=[]
            chain={27:1,28:2,30:3,32:1,37:3,38:2,39:1,40:3}
            for tick in range(1,53):
                if tick==4 and at>4:
                    call(0x413e80 if rd else 0x421c94,first)
                if tick in (at,at+gap):
                    call(0x412a7c if rd else 0x420ed0,player,2 if tick==at else target)
                if tick in chain:
                    call(0x412a7c if rd else 0x420ed0,player,chain[tick])
                call(schedule)
                slot=word(player+0x118+rd)
                hand=(first,second,third)[slot-1]
                image,=struct.unpack('<I',u.mem_read(hand+0x64+rd,4))
                frame=(image-clip-128)//4
                shift=word(hand+0xb1+rd)
                offsets=word(hand+0xb5+rd)
                ammo=struct.unpack('<HHH',u.mem_read(player+0x106+rd,6))
                rows.append(' '.join(map(str,('repeat',int(rd),duration,at,target,gap,tick,slot,shift,offsets,frame,*ammo))))
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
        if pickup:
            put(0x4d0c0c if rd else 0x499e04,"I",second)
            put(second+0x76+rd,"H",20)
            if not reserve: put(player+0xd0+rd,"I",0)
        if combined or revive:
            # Persistent player callback runs inventory actions inside the native ring.
            put(player+4,'I',4)
            world,sound,item=0x1021000,0x1032000,second if pickup==10 else 0x1031000
            base,layer,handler,end=((0x4f1434,0x4f5f9c,0x412cc4,0x412de3) if rd else
                                    (0x48aab4,0x48f61c,0x421048,0x421152))
            put(base,"I",world)
            put(world,"HHH",64,0,64)
            put(world+0x74e,"H",512)
            put(world+0x4b6c,"I",64)
            put(world+0x30e+32*4,"II",sound+1024,item)
            put(player+0x7e+rd,"HHH",100,0,100)
            table=(0x439e10 if rd else 0x436a60) if pickup==10 else (0x439e5c if rd else 0x436ac4)
            put(item+0x14,"IH",table,pickup)
            put(item+0x74+rd,"HH",action,20 if pickup==10 else 10)
            for addr in ((0x404ac8,0x404940,0x404ae4) if rd else (0x4089dc,0x40886c,0x4089f8)):
                u.mem_write(addr,bytes.fromhex("c3"))
            playing=sound+256 if rd else 0x40a830
            u.mem_write(playing,bytes.fromhex("b8 01 00 00 00 c3"))
            put(item+0x6c+rd,"I",sound)
            put(sound,"I",sound+32)
            put(sound+32+0x1c,"I",playing)
            put(layer,"B",32)
            # Return just before floor handling, preserving the original pickup retry.
            u.mem_write(end,bytes.fromhex("5f 5e 5b c9 c3"))
            call(show,first)
            call(register,player,handler,0,0,41)
            # Each shot needs its own node until the end of the run.
            start=0x411848 if rd else 0x41fc2c
            for i in range(10):
                launch(stop+0x400+i*32,1,i)
            fired=[]
            launch_x=[]
            def dispatch(cpu,address,size,data):
                assert len(fired)<10
                cpu.reg_write(UC_X86_REG_EIP,stop+0x400+len(fired)*32)
                fired.append(tick)
                launch_x.append(struct.unpack("<i",cpu.mem_read(player+0x30+rd,4))[0])
            u.hook_add(UC_HOOK_CODE,dispatch,begin=start,end=start)
            rows=[]
            if revive:
                death,wait,swap=revive
                put(0x438210 if rd else 0x436c18,"I",0)
                put(world+0x74a,"I",player)
                put(world+0x716,"i",1024)
                put(layer+2,"B",32)
                put(player+0x120+rd,"H",5)
                put(player+0x1f,"H",501)
                put(player+0xc4+rd,"I",sound)
                put(sound+32+12,"I",playing)
                put(sound+32+20,"I",playing)
                for addr in ((0x404a24,0x401734) if rd else (0x408944,0x40a7a4,0x40a7fc,0x424d90)):
                    u.mem_write(addr,bytes.fromhex("c3"))
                for tick in range(1,33):
                    if tick==death:
                        call(0x4124f8 if rd else 0x420890,player,0,-100 & 65535)
                    if tick==swap and tick<death:
                        call(0x412a7c if rd else 0x420ed0,player,2)
                    if tick==death+wait:
                        put(stop+64,"I",0x800)
                        call(0x412308 if rd else 0x4206b0,player,stop+64,0)
                    slot=word(player+0x118+rd)
                    if (tick==4 or tick>death+wait) and word(player+0x7e+rd) and slot and word(player+0x104+rd+slot*2):
                        call(0x413e80 if rd else 0x421c94,(first,second)[slot-1])
                    call(schedule)
                    slot=word(player+0x118+rd)
                    hand=(first,second)[slot-1]
                    image,=struct.unpack('<I',u.mem_read(hand+0x64+rd,4))
                    frame=(image-clip-128)//4 if slot else -1
                    shift=word(hand+0xb1+rd) if slot else 0
                    call(0x411f60 if rd else 0x420308,player)
                    rows.append(' '.join(map(str,('revive',int(rd),initial,reserve,death,wait,swap,tick,
                                slot,word(player+0x106+rd),word(player+0x108+rd),shift,frame,len(fired),
                                word(player+0x7e+rd),word(player+0x120+rd),launch_x[-1] if fired and fired[-1]==tick else -1))))
                assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
                return rows
            for tick in range(1,21):
                if tick==pickup_at:
                    put(layer,'B',33)
                    call(0x412a7c if rd else 0x420ed0,player,2)
                slot=word(player+0x118+rd)
                if tick>=(pickup_at+delay if delay else 4) and slot and word(player+0x104+rd+slot*2):
                    call(0x413e80 if rd else 0x421c94,(first,second)[slot-1])
                call(schedule)
                slot=word(player+0x118+rd)
                hand=(first,second)[slot-1]
                image,=struct.unpack('<I',u.mem_read(hand+0x64+rd,4))
                frame=(image-clip-128)//4 if slot else -1
                shift=word(hand+0xb1+rd) if slot else 0
                rows.append(' '.join(map(str,('combined',int(rd),initial,pickup,action,reserve,pickup_at,delay,tick,
                            slot,word(player+0x106+rd),word(player+0x108+rd),shift,frame,len(fired),int(u.mem_read(layer,1)[0]==33)))))
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
        nodes=[]
        head,loop=(0x4399a8,0x40e3f8) if rd else (0x437634,0x427dcc)
        labels={first:'H',second:'N',player:'C',0x1040000:'P'}
        def visit(cpu,address,size,data):
            nodes.append(labels[struct.unpack('<I',cpu.mem_read(head,4))[0]])
        u.hook_add(UC_HOOK_CODE,visit,begin=loop,end=loop)
        call(show,first)
        u.mem_write(stop+32,bytes.fromhex('c3'))
        rows=[]
        for tick in range(16):
            if tick==2:
                for i in range(actors):
                    obj=player+0x1000*(i+1)
                    labels[obj]=chr(65+i)
                    put(obj,'III',0,8,obj+0x200)
                    call(register,obj,stop+32,0,0,41)
            nodes.clear()
            if pickup and tick == (pickup_at or 3):
                if pickup == 10: call(0x412b64 if rd else 0x420de4,player,second)
                call(0x4124f8 if rd else 0x420890,player,action,10)
            if (not pickup or pickup_at) and tick == 4: call(0x413e80 if rd else 0x421c94, first)
            if not pickup and tick == 6 and reserve == 7:
                call(0x412a7c if rd else 0x420ed0, player, 2)
            if tick: call(schedule)
            slot = word(player+0x118+rd)
            if pickup_at:
                shift = word((first if slot==1 else second)+0xb1+rd) if slot else 0
                if tick:
                    hand = first if slot==1 else second
                    image, = struct.unpack('<I',u.mem_read(hand+0x64+rd,4))
                    frame = (image-clip-128)//4 if slot else -1
                    rows.append(f"pickup {int(rd)} {initial} {pickup} {action} {reserve} {pickup_at} {tick} {slot} {word(player+0x106+rd)} {word(player+0x108+rd)} {shift} {frame}")
                continue
            if not pickup:
                if full:
                    if tick:
                        rows.append(f"queue {int(rd)} {reserve} {actors} {tick} {slot} {word(player+0x106+rd)} {word(player+0x108+rd)} {word(0x1040040)}")
                    assert not word(world+0x752) and not word(0x1040040)
                    continue
                if tick == 7 and reserve != 7:
                    assert ''.join(nodes) == ('B' if actors else '') + ('HPN' if reserve and not rd else 'HPC') + ('A' if actors else '')
                if tick == 12 and reserve != 7 and (rd or not reserve):
                    assert ''.join(nodes) == (('NABP' if reserve else 'ABP') if actors else ('CN' if reserve else 'C'))
                if tick:
                    rows.append(f"queue {int(rd)} {reserve} {actors} {tick} {slot} {word(player+0x106+rd)} {word(player+0x108+rd)} {word(0x1040040)}")
                if actors: continue
            if not pickup and reserve != 7:
                # Unlinking the hand on tick 12 shortens this isolated two-node pass.
                missed = int(tick >= 12 and (rd or not reserve))
                assert word(0x1040040) == max(0,tick-6)-missed, (rd,tick,word(0x1040040))
            if pickup:
                if tick == 15:
                    assert slot == (2 if not reserve or (rd and pickup == 3) else 1)
                    assert word(player+0x108+rd) == (min(20,reserve+10) if rd else 10)
                continue
            if reserve == 7:
                assert slot == 1 + (tick >= (10 if rd else 6))
                assert word(player+0x106+rd) == 10
                assert word(player+0x108+rd) == 7 - int(not rd and tick >= 7)
            else:
                assert word(player+0x106+rd) == 1 - int(tick >= 7)
                assert word(player+0x108+rd) == reserve
                if reserve and not rd:
                    assert slot == 1 + (tick >= 7)
                    if tick == 7: assert word(second+0xb1) == 1
                else:
                    assert slot == (1 if tick < 12 else (2 if reserve else 0))
                    if 7 <= tick < 12: assert word(first+0xb1+rd) == max(0,tick-8)
        if not pickup or pickup_at:
            assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
            return rows
    elif duration is None:
        select = 0x412a7c if rd else 0x420ed0
        activate = 0x413e80 if rd else 0x421c94
        durations = (50,50,50,50,50,20,20) if rd else (100,200,200,100)
        put(clip,"HHHHI",0,len(durations),len(durations),0,clip+12)
        for i,ms in enumerate(durations):
            put(clip+12+i*10,"HhhI",ms,i,-i,clip+128+i*4)
            put(clip+128+i*4,"HH",80,60)
        # Isolate the animation event by counting callbacks on a synthetic player.
        put(0x4d09fc if rd else 0x499d54,"I",player)
        put(player+0x14,"I",player+0x300)
        put(player+0x324,"I",player+0x400)
        u.mem_write(player+0x400,b"\xff\x05"+struct.pack("<I",player+0x500)+b"\xc3")
        put(player+0x106+rd,"HH",20,20)
        put(player+0x118+rd,"HH",1,1)
        put(first+0xad+rd,"H",2)
        call(show, first)
        for tick in range(23):
            if tick == 4 and request > 2:
                call(activate, first)
            if tick == request:
                call(select, player, 2)
            if tick:
                call(schedule)
            slot = word(player+0x118+rd)
            obj = first if slot == 1 else second
            if tick < request:
                expected = sum(tick >= n for n in ((5,7,9,11,13,14,15) if rd else (6,11,16,19))) % len(durations)
                assert word(obj+0xb3+rd) == expected
            else:
                assert slot == 1 + (tick >= request + (3 if rd else 0))
                shifts = [1,2,3,2,1] if rd else [1]
                assert word(obj+0xb1+rd) == (shifts[tick-request] if tick-request < len(shifts) else 0)
            event = tick >= (7 if rd else 11) and (request == 30 or request == 7 and not rd)
            assert word(player+0x500) == int(event)
    else:
        call(show,first)
        period = 1 + duration * 24 // 1000
        start = request + (3 - request) % period
        for tick in range(start+7):
            if tick == request:
                call(hide,first)
                call(register,player,change,0,0,41)
            if tick:call(schedule)
            slot=word(player+0x118+rd)
            obj=first if slot==1 else second
            expected = max(0, 2-tick) if tick < start else [1,2,3,2,1,0,0][tick-start]
            resolved = 3 <= tick < start+3 and request > 3 or tick >= start+6
            assert word(obj+0xb3+rd) == (0xffd8 if resolved else 0)
            assert word(obj+0xb5+rd) == int(resolved)
            assert slot == 1 + (tick >= start+3)
            assert word(obj+0xb1+rd) == expected, (rd,duration,request,tick)
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest


if __name__=="__main__":
    for rd in (False, True):
        trace(rd, request=-1)
        trace(rd, request=-2)
        trace(rd, request=-3)
        for trailing in range(17):
            trace(rd, duration=trailing, request=-4)
        for duration in (0,20,41,42,55,83,100,150):
            for request in range(3,9):
                trace(rd, duration, request)
        for request in (1,2,7,30):
            trace(rd, None, request)
        for case in [(10,7,0),(1,4,0),(1,0,0),(10,0,3),(10,3,3),(10,0,10),(10,3,10)]:
            trace(rd, inventory=case)
        print("RD" if rd else "Smuta", "48 transitions, 4 actions, 7 inventory and 20 scheduler scenarios OK")

    import subprocess,sys
    if len(sys.argv)>1 and sys.argv[1]=='--axes':
        port=subprocess.check_output(sys.argv[2:],text=True).splitlines()
        assert len(port)==2
        for rd,label in enumerate(('Smuta','RD')):
            native=trace(bool(rd),inventory=(0,0,0),axes=True)
            assert port[rd]==label+' launch ticks: '+' '.join(map(str,native)), (port[rd],native)
            print(label,'matched original throws',native)
    elif len(sys.argv)>1 and sys.argv[1]=='--revive':
        port=subprocess.check_output(sys.argv[2:]+['--revive'],text=True).splitlines()
        native=[]
        for rd in (False,True):
            for initial,reserve in ((10,7),(1,7),(1,0)):
                for death in range(1,13):
                    for wait in (1,4,12):
                        for swap in (0,3,5,8):
                            if swap>=death or (not reserve and swap): continue
                            native.extend(trace(rd,inventory=(initial,reserve,0),revive=(death,wait,swap)))
        assert len(native)==len(port)==14592
        for parts in (2,3,5,8):
            split=subprocess.check_output(sys.argv[2:]+['--revive',str(parts)],text=True).splitlines()
            assert split==port,(parts,next(((e,p) for e,p in zip(port,split) if e!=p),None))
        print("Matched 4 subdivisions")
        bad=[(e,p) for e,p in zip(native,port) if e!=p]
        print(len(native),"ticks",len(bad),"differences",bad[:2])
        for i in range(8,17):
            diff=[(e,p) for e,p in bad if e.split()[i]!=p.split()[i]]
            if diff: print(i,len(diff),diff[:1])
        assert not bad
    elif len(sys.argv)>1 and sys.argv[1]=='--repeat':
        output = subprocess.check_output(sys.argv[2:]+['--repeat'],text=True)
        port = [row for row in output.splitlines() if row.startswith('repeat ')]
        native = []
        for rd in (False,True):
            for duration in (55,100):
                for at in (1,2,3,4,5,6,7,9,12):
                    for target in (1,3):
                        for gap in range(1,8):
                            native.extend(trace(rd,duration=duration,inventory=(10,10,0),repeat=(at,target,gap)))
        assert len(native)==len(port)==26208
        mismatches = [(a,b) for a,b in zip(native,port) if a!=b]
        print(len(native),"ticks",len(mismatches),"different ticks")
        assert not mismatches,mismatches[:6]
    elif len(sys.argv)>1 and sys.argv[1] in ('--pickup','--combined'):
        combined=sys.argv[1]=='--combined'
        output = subprocess.check_output(sys.argv[2:]+[sys.argv[1]],text=True)
        port = [row for row in output.splitlines() if row.startswith(sys.argv[1][2:]+' ')]
        native = []
        for rd in (False,True):
            for initial in (10,1):
                for kind,action in ((3,52),(3,62),(10,52)):
                    for reserve in (-1,0,3,20):
                        for at in range(4 if combined else 5,11):
                            for delay in range(3 if combined else 1):
                                native.extend(trace(rd,inventory=(initial,reserve,kind),pickup_at=at,action=action,combined=combined,delay=delay))
        assert len(native)==len(port)==(20160 if combined else 4320)
        if combined:
            for parts in (2,3,5,8):
                subframes=subprocess.check_output(sys.argv[2:]+['--combined',str(parts)],text=True).splitlines()
                assert subframes==port,(parts,next(((a,b) for a,b in zip(port,subframes) if a!=b),None))
                print("Matched",len(port),"endpoints at",parts,"parts per tick")
        mismatches = [(a,b) for a,b in zip(native,port) if a!=b]
        print(len(native),"ticks",len(mismatches),"differences in",len(set(tuple(a.split()[:8 if combined else 7]) for a,b in mismatches)),"cases")
        assert not mismatches,mismatches[:6]
    elif len(sys.argv)>1 and sys.argv[1]=='--burst':
        output = subprocess.check_output(sys.argv[2:],text=True)
        port = [row for row in output.splitlines() if row.startswith('drain ')]
        native = []
        for rd in (False,True):
            for request in (-5,-6):
                native.extend(trace(rd,request=request))
        assert len(native)==20 and native==port,(native,port)
        print('Matched 20 samples of burst removal and deferred flights')
    elif len(sys.argv)>1:
        output = subprocess.check_output(sys.argv[1:]+['--queue'], text=True)
        port = [row for row in output.splitlines() if row.startswith('queue ')]
        native = []
        for rd in (False,True):
            for full in (False,True):
                for case in ((10,7,0),(1,4,0),(1,0,0)):
                    for nodes in (0,2):
                        native.extend(trace(rd,inventory=case,actors=nodes,full=full))
        assert len(native)==len(port)==360
        mismatches = [(a,b) for a,b in zip(native,port) if a!=b]
        assert not mismatches,mismatches[:6]
        print('Matched 360 hand, ammo and flight samples including full tables')
