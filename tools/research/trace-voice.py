"""Exercise native sound object construction and mixer gates with stubbed allocation and audio devices."""
import hashlib
from pathlib import Path
import struct
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX


def projectile_voices(u, rd, put, obj, buf, table, count, stack, prototype):
    from unicorn.x86_const import UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_ESI
    parent, shot = obj+1024, obj+1536
    offset = 0x6c+rd
    put(parent+offset, prototype)
    start, end = (0x413040,0x41304d) if rd else (0x421414,0x421462)
    for i in range(3):
        voice, duplicate = table+768+i*32, buf+256+i*32
        put(count+4,voice,0,duplicate)
        u.reg_write(UC_X86_REG_EBP,stack-128)
        u.reg_write(UC_X86_REG_ESP,stack-512)
        u.reg_write(UC_X86_REG_ESI,parent)
        u.reg_write(UC_X86_REG_EBX,shot+i*256)
        u.emu_start(start,end,count=1000)
        assert u.reg_read(UC_X86_REG_EIP)==end
        assert u.mem_read(shot+i*256+offset,4)==struct.pack("<I",voice)
        if rd:
            assert u.mem_read(count+8,4)==u.mem_read(prototype+24,4)
            assert u.mem_read(voice+24,4)==struct.pack("<I",duplicate)
        else:
            assert u.mem_read(voice+20,4)==u.mem_read(prototype+20,4)
        yield voice


def check(rd):
    exe = next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    image = pefile.PE(str(exe)).get_memory_mapped_image()
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0x400000, (len(image)+4095)&~4095)
    u.mem_write(0x400000, image)
    obj, buf, table, count, stack, stop = range(0x1000000, 0x1006000, 4096)
    u.mem_map(obj, 0x6000)

    def put(at, *values):
        u.mem_write(at, struct.pack("<"+"I"*len(values), *values))

    def probe(fn, expected):
        put(count, 0)
        put(stack, stop, obj, 0x123400)
        u.reg_write(UC_X86_REG_ESP, stack)
        u.emu_start(fn, stop, count=500)
        assert u.reg_read(UC_X86_REG_EIP) == stop
        assert int.from_bytes(u.mem_read(count, 4), "little") == expected

    inc = b"\xff\x05" + struct.pack("<I", count)
    if not rd:
        put(obj+8, 1)
        put(obj+10, buf)
        # Run the per-symbol loader twice with a shared RIFF resource.
        # Substitute the allocator, exception setup and archive lookup.
        u.mem_map(0,4096)
        resource = table+512
        u.mem_write(resource,b"RIFF"+struct.pack("<I",40)+b"WAVEfmt "+struct.pack("<I",16)+
                    bytes(16)+b"data"+struct.pack("<I",4)+bytes(4))
        u.mem_write(0x49a69e,b"SENSOR1.WAV\0")
        put(0x49aa2c,count)
        put(0x49aa18,1)
        u.mem_write(0x42b4b4,b"\xc3")
        u.mem_write(0x40d43c,b"\xb8"+struct.pack("<I",resource)+b"\xc3")
        def run(start, end):
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(start,end,count=2000)
            assert u.reg_read(UC_X86_REG_EIP)==end
        voices=[table+i*32 for i in range(5)]
        u.mem_write(0x431988,b"\xa1"+struct.pack("<I",count+4)+b"\xc3")
        for ptr in voices:
            put(count+4,ptr)
            run(0x427851,0x42786f)
            assert u.mem_read(0x49a477,4)==struct.pack("<I",ptr)
            assert u.mem_read(ptr+20,4)==struct.pack("<I",resource)
        put(0x43547c,obj)
        put(obj,0x4376cc)
        for i in range(4): put(buf+16+20*i,0,1)
        def play(ptr,loop,ok):
            put(stack,stop,ptr,0)
            run(0x40a7dc if loop else 0x40a7a4,stop)
            assert u.reg_read(UC_X86_REG_EAX)&65535==ok
        for i,ptr in enumerate(voices):
            play(ptr,i!=0,i<4)
        for i in range(4):
            assert u.mem_read(buf+16+20*i,8)==struct.pack("<II",voices[i],2 if i else 0)
        put(stack,stop,voices[1])
        run(0x40a7fc,stop)
        play(voices[4],True,True)
        assert u.mem_read(buf+16,8)==struct.pack("<II",voices[0],0)
        assert u.mem_read(buf+36,8)==struct.pack("<II",voices[4],2)
        # Two attacks using the same RIFF. A repeated activation keeps
        # the same object. Only the dying actor's own attack is stopped.
        for i in range(4): put(buf+16+20*i,0,1)
        wake,attack,other,death = voices[:4]
        for ptr in (wake,attack,other): play(ptr,False,True)
        for ptr in (wake,attack): play(ptr,False,False)
        play(death,False,True)
        put(table+256+0x18,attack)
        put(stack,stop,table+256)
        run(0x41dda8,stop)
        for i in range(4):
            assert u.mem_read(buf+16+20*i,8)==struct.pack("<II",voices[i],int(i==1))
        play(attack,False,True)
        for i in range(4): put(buf+16+20*i,0,1)
        shots=list(projectile_voices(u,rd,put,obj,buf,table,count,stack,voices[0]))
        play(shots[0],False,True)
        play(shots[1],False,True)
        # A silent body hit, then the first wall hit, retire in that order.
        for retired in (2,0):
            put(stack,stop,shots[retired])
            run(0x40a7fc,stop)
            for i in range(2):
                assert u.mem_read(buf+16+20*i,8)==struct.pack("<II",shots[i],int(retired==i))
        # Door timer and wall impact share the fourth slot. In the late
        # shot case the door already failed once with all slots occupied.
        for late in (False,True):
            for i in range(4): put(buf+16+20*i,0,1)
            for ptr in voices[:3]: play(ptr,False,True)
            door=voices[4]
            if late:
                play(voices[3],False,True)
                play(door,True,False)
                put(stack,stop,voices[3])
                run(0x40a7fc,stop)
                play(shots[0],False,True)
                play(door,True,False)
            else:
                play(door,True,True)
                play(shots[0],False,False)
            assert u.mem_read(buf+76,8)==struct.pack("<II",shots[0] if late else door,0 if late else 2)
            put(stack,stop,shots[0])
            run(0x40a7fc,stop)
            play(door,True,late)
            assert u.mem_read(buf+76,8)==struct.pack("<II",door,2)
        put(0x49aa18,0)
        for i in range(4): put(buf+16+20*i,0,1)
        u.ctl_remove_cache(0x42877b,0x42882d)
        u.mem_write(0x42877b, inc + b"\xb8\x01\x00\x00\x00\xc3")
        for slot in range(4):
            addr = buf + 16 + 20*slot
            for sample, flags, expected in [(0x123400,0,0),(0x123400,1,1),(0x123404,0,1)]:
                put(addr, sample, flags)
                probe(0x428a2a, expected)
                assert u.reg_read(UC_X86_REG_EAX) & 0xffff == expected
        put(0x43547c, obj)
        put(obj, 0x4376cc)
        # Impact retirement passes a sample pointer to the mixer.
        for chosen in range(4):
            for slot in range(4):
                put(buf+16+20*slot,0x123400 if slot==chosen else 0x123404,0)
            put(stack,stop,0x123400)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(0x40a7fc,stop,count=500)
            assert u.reg_read(UC_X86_REG_EIP)==stop
            for slot in range(4):
                assert u.mem_read(buf+20+20*slot,4)==struct.pack("<I",int(chosen==slot))
        put(0x49aa18, 1)
        u.mem_write(0x432fba, inc + b"\xc2\x04\x00")
        for slot in range(4):
            put(buf+20+20*slot,0)
        probe(0x40a818,1)
        assert all(u.mem_read(buf+20+20*slot,4)==struct.pack("<I",1) for slot in range(4))
    else:
        # RD cache hit. All constructor calls receive the same cached
        # resource and request a fresh DirectSound buffer via vtable +0x14.
        engine, device, cached = obj+128,obj+192,obj+256
        put(0x4d0020,engine)
        put(engine+8,1)
        put(0x439904,engine)
        put(engine+10,device)
        put(device,table)
        put(0x439efc,1)
        put(0x4d0d2c,cached)
        put(cached+0x18,buf)
        u.mem_write(0x4d0c2c,b"AMAM.WAV\0")
        u.mem_write(obj+512,b"AMAM.WAV\0")
        u.mem_write(0x435120,b"\xa1"+struct.pack("<I",count+4)+b"\xc3")
        u.mem_write(0x429cf0,b"\xc3")
        put(table+0x14,table+512)
        # Capture original buffer and output address, write the dummy duplicate.
        u.mem_write(table+512,b"\x8b\x44\x24\x08\xa3"+struct.pack("<I",count+8)
                    +b"\x8b\x54\x24\x0c\xa1"+struct.pack("<I",count+12)
                    +b"\x89\x02\x31\xc0\xc2\x0c\x00")
        pool=0x1100000
        u.mem_map(pool,0x4000)
        for i in range(256):
            actorVoice, duplicate = pool+32*i,pool+8192+32*i
            put(count+4,actorVoice,0,duplicate)
            put(stack,stop,obj+512)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(0x41614c,stop,count=3000)
            assert u.reg_read(UC_X86_REG_EIP)==stop and u.reg_read(UC_X86_REG_EAX)==actorVoice
            assert u.mem_read(count+8,4)==struct.pack("<I",buf)
            assert u.mem_read(actorVoice+0x18,4)==struct.pack("<I",duplicate)
        for i in range(256):
            assert u.mem_read(pool+32*i+24,4)==struct.pack("<I",pool+8192+32*i)
        shots=list(projectile_voices(u,rd,put,obj,buf,table,count,stack,actorVoice))
        assert len(set(shots))==3
        # Record the actual DirectSound Stop receiver for each projectile.
        put(table+0x48,table+640)
        u.mem_write(table+640,b"\x8b\x44\x24\x04\xa3"+struct.pack("<I",count+16)
                    +b"\x31\xc0\xc2\x04\x00")
        for i in (2,0,1):
            duplicate=buf+256+i*32
            put(duplicate,table)
            put(stack,stop,shots[i])
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(0x40dee0,stop,count=500)
            assert u.reg_read(UC_X86_REG_EIP)==stop
            assert u.mem_read(count+16,4)==struct.pack("<I",duplicate)
        put(obj, 0x439980)
        put(obj+0x18, buf)
        put(buf, table)
        put(table+0x48,table+0x100)
        u.mem_write(table+0x100,inc+b"\xc2\x04\x00")
        probe(0x40dee0,1)
        probe(0x40def8,1)
        # GetStatus writes the fixture status into its second argument.
        put(table+0x24, table+128)
        u.mem_write(table+128, b"\x8b\x54\x24\x08\xa1" + struct.pack("<I", buf+4)
                    + b"\x89\x02\x31\xc0\xc2\x08\x00")
        for offset in (0x30, 0x34, 0x3c):
            put(table+offset, table+offset*8)
            u.mem_write(table+offset*8, inc + b"\x31\xc0\xc2" +
                        struct.pack("<H", 16 if offset == 0x30 else 8))
        for status in range(4):
            put(buf+4, status)
            probe(0x40de50, 0 if status & 1 else 3)
        # Dispatch the actual terrain action twice. DirectSound is replaced
        # at its device boundary and reports the status set by Stop or Play.
        terrain = obj+2048
        put(terrain+0x6d,obj)
        calls=[]
        def record(uc,address,size,unused):
            sp=u.reg_read(UC_X86_REG_ESP)
            assert u.mem_read(sp+4,4)==struct.pack("<I",buf)
            calls.append(address)
            if address==table+0x100:
                put(buf+4,0)
            elif address==table+0x30*8:
                put(buf+4,1)
            elif address==table+0x34*8:
                assert u.mem_read(sp+8,4)==bytes(4)
        sequence=[table+0x100,table+128,table+0x3c*8,table+0x34*8,table+0x30*8]
        for addr in sequence:
            u.hook_add(UC_HOOK_CODE,record,begin=addr,end=addr)
        u.ctl_remove_cache(table,table+4096)
        for action in (100,1000,1000,102):
            put(terrain+0x90,action)
            put(stack,stop,terrain)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(0x41051c,stop,count=500)
            assert u.reg_read(UC_X86_REG_EIP)==stop
            assert calls==(sequence if action==1000 else []),calls
            calls.clear()
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    print(exe.name, "voice checks passed")


if __name__ == "__main__":
    check(False)
    check(True)
