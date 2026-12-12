"""Compare repeat pickup while the inventory is full, using the original player callback."""
import hashlib, subprocess, sys
from pathlib import Path
import struct
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP


def trace(rd, rows=None, plates=False):
    exe = next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    image = pefile.PE(str(exe)).get_memory_mapped_image()
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0x400000, (len(image)+4095)&~4095)
    u.mem_write(0x400000, image)
    world, player, item, sound, stack = 0x1000000, 0x1010000, 0x1020000, 0x1030000, 0x1050000
    u.mem_map(world, 0x60000)

    def put(at, fmt, *values):
        u.mem_write(at, struct.pack("<"+fmt, *values))

    def word(at):
        return struct.unpack("<H",u.mem_read(at,2))[0]

    base, layer, start, end = ((0x4f1434,0x4f5f9c,0x412cc4,0x412de3) if rd else
                                (0x48aab4,0x48f61c,0x421048,0x421152))
    put(base, "I", world)
    put(world, "HHH", 64, 0, 64)
    put(world+0x74e, "H", 512)
    put(world+0x4b6c, "I", 64)
    put(world+0x30e+33*4, "I", item)
    put(player+0xd0+rd, "I", item)
    put(player+0x118+rd, "H", 2)
    put(item+0xab+rd, "H", 2)
    put(0x4d0c0c if rd else 0x499e04, "I", item)
    # Stub only HUD and audio. Keep the actual virtual method, layer writes,
    # slot registration and action handler, stopping before floor processing.
    for addr in ((0x404ac8,0x404940,0x404ae4,0x404a48) if rd else (0x4089dc,0x40886c,0x4089f8,0x40895c)):
        u.mem_write(addr, b"\xc3")
    playing = sound+256 if rd else 0x40a830
    u.mem_write(playing, bytes.fromhex("b8 01 00 00 00 c3"))
    put(item+0x6c+rd,"I",sound)
    put(sound,"I",sound+32)
    put(sound+32+0x1c,"I",playing)
    for kind,action in ((10,52),(3,52),(3,62),(3,0)):
        table = (0x439e10 if rd else 0x436a60) if kind==10 else (0x439e5c if rd else 0x436ac4)
        put(item+0x14,"IH",table,kind)
        put(item+0x74+rd,"HH",action,20)
        put(player+0x7e+rd,"HHH",100,0,100)
        put(player+0xf4+rd,"H",20)
        put(player+0x108+rd,"H",20)
        put(layer,"B",33)
        put(stack,"II",0,player)
        u.reg_write(UC_X86_REG_ESP, stack)
        u.emu_start(start,end,count=200000)
        assert u.reg_read(UC_X86_REG_EIP)==end
        removed = u.mem_read(layer,1)[0] == 32
        assert removed == (kind == 10 or (not rd and action == 52))
        print(exe.name, kind, action, "removed" if removed else "retained")
        assert word(player+0x108+rd)==20 and word(player+0x7e+rd)==100
    put(item+0x14,"IH",0x439e5c if rd else 0x436ac4,3)
    # The static scene stores negative Z for sprites above the floor.
    # Check each key, both with and without a previous copy in inventory.
    for key in (1,2,4):
        put(item+0x74+rd,"HH",10,key)
        for z in (-5,5000):
            put(item+0x30+rd,"iii",256,z,256)
            put(player+0x30+rd,"iii",256,-125,256)
            for initial in (0,key,7^key):
                put(player+0x92+rd,"H",initial)
                put(layer,"B",33)
                put(stack,"II",0,player)
                u.reg_write(UC_X86_REG_ESP,stack)
                u.emu_start(start,end,count=200000)
                assert u.reg_read(UC_X86_REG_EIP)==end
                assert u.mem_read(layer,1)[0]==32
                assert word(player+0x92+rd)==(initial|key)
    print(exe.name,"18 key pickups at both sprite heights")
    if plates:
        # Keep both native layer reads and the plate dispatcher. Stub the
        # individual spawn and door methods after recording their calls.
        dispatch,activate,finish=((0x410668,0x4157f0,0x412f02) if rd else (0x41ea3c,0x4238a4,0x421299))
        plate,door,blank=item+0x1000,item+0x2000,item+0x3000
        for code,obj in ((32,blank),(35,plate),(36,door),(37,blank)):
            put(world+0x30e+4*code,"I",obj)
        put(plate+0x14,"IH",plate+0x200,13)
        put(plate+0x23c,"I",dispatch)
        put(plate+0x6c+rd,"I",sound)
        put(door+0x14,"I",door+0x200)
        put(door+0x220,"I",door+0x400)
        for addr in (activate,door+0x400,0x404a24 if rd else 0x408944, sound+320 if rd else 0x40a7a4):
            u.mem_write(addr,b"\xc3")
        put(sound+32+12,"I",sound+320)
        calls=[]
        def record(cpu,address,size,data):
            calls.append(address)
        for addr in (playing,dispatch,activate,door+0x400):
            u.hook_add(UC_HOOK_CODE,record,begin=addr,end=addr)
        mismatches=[]
        u.ctl_remove_cache(playing,playing+6)
        for _,level,d,cell,hp,parts,kind,action,value,symbol,signal,count,*actual in rows:
            calls.clear()
            put(item+0x18,"H",kind)
            put(item+0x1b,"H",8)
            put(item+0x74+rd,"hh",action,value)
            put(plate+0x1a,"B",symbol)
            put(plate+0x8f+rd,"Bi",36,signal)
            u.mem_write(plate+0x94+rd,b"%"*count+b"\0")
            put(player+0x7e+rd,"HHH",hp,0,100)
            put(player+0x92+rd,"H",0)
            put(player+0x128+rd,"IBBB",0,0,0,0)
            put(player+0x133+rd,"i",0)
            if action>=50:
                slot=action%10
                put(player+0xf0+rd+slot*2,"H",value)
                put(player+0x104+rd+slot*2,"H",value)
                put((0x4d0c04 if rd else 0x499dfc)+4*slot,"I",item)
            put(player+0x30+rd,"iii",cell%64*512+256,-501,cell//64*512+256)
            put(layer+cell,"B",33)
            put(layer+0x1104+cell,"B",35)
            put(stack,"II",0,player)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(start,finish,count=200000)
            assert u.reg_read(UC_X86_REG_EIP)==finish
            expected=[word(player+0x7e+rd),word(player+0x92+rd),int(u.mem_read(layer+cell,1)==b" "),
                      u.mem_read(player+0x12c+rd,1)[0],calls.count(playing)]
            assert calls==[playing]*expected[-1]+[dispatch]+[activate]*count+[door+0x400]*int(signal>0),calls
            if actual!=expected: mismatches.append((level,d,cell,hp,parts,action,expected,actual))
        print(exe.name,len(rows),"plate contacts",len(mismatches),"differences",mismatches[:4])
        assert len(rows)==(54 if rd else 26)*6*3 and not mismatches
    elif rows is not None:
        # Two adjacent copies share one paused sample. Stub only the mixer
        # query/start and HUD. The PE reads its own layer on each tick.
        put(world+0x30e+32*4,"I",item+512)
        put(item+0x1b,"H",8)
        u.mem_write(0x404a24 if rd else 0x408944,b"\xc3")
        play = sound+320 if rd else 0x40a7a4
        put(sound+32+12,"I",play)
        u.mem_write(play,b"\xc3")
        events=[]
        def capture(cpu,address,size,data):
            assert struct.unpack("<I",cpu.mem_read(cpu.reg_read(UC_X86_REG_ESP)+4,4))[0]==sound
            events.append(address)
        for address in (playing,play):
            u.hook_add(UC_HOOK_CODE,capture,begin=address,end=address)
        last=0
        mismatches=[]
        for _,trial,audible,value,hp,axis,direction,x,y,*expected in rows:
            if trial!=last:
                last=trial
                busy=False
                put(player+0x7e+rd,"HHH",hp,0,100)
                put(item+0x74+rd,"hh",0,value)
                u.mem_write(layer,b" "*4096)
                first=layer+20*64+20
                second=first+direction*(64 if axis else 1)
                for cell in (first,second):put(cell,"B",33)
            events.clear()
            u.mem_write(playing,b"\xb8"+struct.pack("<I",busy)+b"\xc3")
            u.ctl_remove_cache(playing,playing+6)
            put(player+0x12c+rd,"B",0)
            put(player+0x30+rd,"iii",x,-501,y)
            put(stack,"II",0,player)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(start,end,count=200000)
            assert u.reg_read(UC_X86_REG_EIP)==end
            busy |= audible and play in events
            observed=[word(player+0x7e+rd),u.mem_read(player+0x12c+rd,1)[0],
                      int(u.mem_read(first,1)==b" "),int(u.mem_read(second,1)==b" "),
                      events.count(playing),audible*events.count(play)]
            if expected!=observed:
                mismatches.append((trial,value,hp,x,y,expected,observed))
        assert last==200 and len(rows)==1464
        print(exe.name,len(rows),"contact ticks",len(mismatches),"differences",mismatches[:2])
        assert not mismatches
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest


if __name__=="__main__":
    if sys.argv[1:]==["--plates"]:
        output=subprocess.check_output(["build/windows/check-plate-items.exe","build/windows/smuta","build/windows/rd"],text=True)
        for rd in (False,True):
            trace(rd,[list(map(int,s.split())) for s in output.splitlines() if s.startswith(str(int(rd))+" ")],True)
    elif len(sys.argv)==4:
        output=subprocess.check_output(sys.argv[1:],text=True)
        for rd in (False,True):
            trace(rd,[list(map(int,line.split())) for line in output.splitlines() if line.startswith(f"{int(rd)} ")])
    else:
        trace(False)
        trace(True)
