"""Check non-empty input dispatch and which door receives the use bit."""
import hashlib, struct, subprocess, sys
from pathlib import Path
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP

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
    ptr,moving,terrain=(0x4f1434,0x4f4e98,0x4f5f9c) if rd else (0x48aab4,0x48e518,0x48f61c)
    put(ptr,'I',world);put(world,'H',64);put(world+4,'H',64);put(world+0x74e,'H',512);put(world+0x4b6c,'I',64);put(world+0x754,'I',player)
    u.reg_write(UC_X86_REG_ESP,stack)
    start,end=(0x42661c,0x4266a6) if rd else (0x408ebc,0x408f46)
    u.emu_start(start,end,count=200000)
    assert u.reg_read(UC_X86_REG_EIP)==end
    cells=[]
    for h in range(360):
        for pitch in (0,-33,33):
            put(actor,"iii",10496,-501,10496)
            put(actor+12,"h",h)
            put(actor+18,"h",pitch)
            put(actor+24,"i",-512)
            put(stack,"5I",stop,world,actor,1,0)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(0x416644 if rd else 0x411480,stop,count=1000)
            assert u.reg_read(UC_X86_REG_EIP)==stop
            x,z,y=struct.unpack("<iii",u.mem_read(actor,12))
            line="".join(str((x-10496+i)//512+3*((y-10496+i)//512)+5) for i in range(512))
            if not pitch: cells.append(line)
            assert cells[h]==line and z==-501
    u.mem_write(actor,bytes(52))
    for code,obj in enumerate([blank,actor,player,wall],32):put(world+0x30e+code*4,'I',obj)
    put(blank+0x1b,'H',16)
    pos=0x31 if rd else 0x30
    floor_map=0x4f70a0 if rd else 0x490720
    u.mem_write(terrain,b' '*4096);u.mem_write(floor_map,b' '*4096)
    u.mem_write(moving,b' '*4096)
    put(blank+0x1f,'h',0)

    entry, dispatch_end, after, select = ((0x40278a,0x40289d,0x4027fb,0x4027a2) if rd else
                                         (0x425a47,0x425b38,0x425ab8,0x425a5f))
    put(0x43dccc if rd else 0x49a388,"I",player)
    put(player+0x14,"I",0x439d1c if rd else 0x436930)
    put(player+pos,"iii",10496,-501,10496)
    put(player+pos+12,"h",0)  # facing +Y
    put(wall+0x14,"I",wall+0x100)
    door=0x41466c if rd else 0x422484
    put(wall+0x120,"I",door)
    put(terrain+21*64+20,"B",35)
    for mask,dead,portal in [(0,0,0),(0x400001,0,0),(1,0,0),(2,0,0),(0x800,0,0),
                             (0x200,0,0),(0x8000000,0,0),(0x800,1,0),(0x800,0,-1),(0x800,0,2)]:
        put(stack,'I',mask)
        put(player+0x12d+rd,'B',dead)
        put(player+0x133+rd,'i',portal)
        u.reg_write(UC_X86_REG_ESP,stack)
        expected = dispatch_end if not mask else select if mask&0x400000 else after if dead or portal else door
        u.emu_start(entry,expected,count=2000)
        assert u.reg_read(UC_X86_REG_EIP)==expected,(rd,mask,dead,portal)
        if expected==door:
            sp=u.reg_read(UC_X86_REG_ESP)
            assert struct.unpack("<III",u.mem_read(sp+4,12))==(wall,stack,player)
            assert struct.unpack("<I",u.mem_read(stack,4))[0]==mask|0x800
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    # A hostile impact dispatches the same mutable flag word to the panel
    # directly ahead. Preserve the native lookup, key check and health change.
    put(player+0x133+rd,"i",0)
    put(player+0x18,"H",1)
    put(actor+0x18,"H",8)
    put(actor+0x7c+rd,"h",10)
    voice=actor+0x300
    put(player+0xc4+rd,"I",voice)
    put(voice,"I",voice+0x20)
    put(voice+0x2c,"I",voice+0x40)
    for address in ((0x40e2bc,0x404d88,0x404940,0x406c38,0x404a24,voice+0x40) if rd else
                    (0x427c8d,0x40886c,0x409f40,0x408944,0x40a7a4)):
        u.mem_write(address,bytes.fromhex("31c0c3"))
    # Invoke the mobile enemy's own wrapper and the original door handler.
    # Registration is stubbed above, the door's pending count is still native.
    enemy_use=0x415cc4 if rd else 0x423d7c
    put(actor+0x18,"H",9)
    put(wall+0x18,"H",7)
    put(terrain+21*64+20,"B",32)
    notice=0x404940 if rd else 0x40886c
    u.mem_write(notice,b'\xc6\x05'+struct.pack('<I',stack+100)+b'\x01\xc3')
    u.ctl_flush_tb()
    requests=[]
    answers=[]
    for heading,offset in ((0,64),(29,64),(90,-1),(180,-64),(270,1)):
        cell=terrain+20*64+20+offset
        put(cell,"B",35)
        put(actor+pos,"iiih",10496,-470,10496,heading)
        for mode in (0,1,10):
            for mask in (0,1,2,4,8,5):
                for keys in range(8):
                    put(wall+0x74+rd,"BI",2,0)
                    put(wall+0x7f+rd,"HH",mask,mode)
                    put(actor+0x92+rd,"H",0xffff)
                    put(player+0x92+rd,"H",keys)
                    put(stack+100,"B",0)
                    requests.append(f"{int(rd)} {heading} {mode} {mask} {keys}")
                    for repeat in range(2):
                        put(stack,"II",stop,actor)
                        u.reg_write(UC_X86_REG_ESP,stack)
                        u.emu_start(enemy_use,stop,count=5000)
                        assert u.reg_read(UC_X86_REG_EIP)==stop
                        assert struct.unpack("<H",u.mem_read(actor+0x92+rd,2))[0]==keys
                        pending=struct.unpack("<I",u.mem_read(wall+0x75+rd,4))[0]
                        assert pending==(1+mode if mode!=10 and (not mask or mask&keys) else 0)
                        assert not u.mem_read(stack+100,1)[0]
                        answers.append(int(bool(pending)))
        put(cell,"B",32)
    if len(sys.argv)>1:
        out=subprocess.check_output([sys.argv[1],"--enemy"],text=True,input="\n".join(requests)+"\n")
        actual=list(map(int,out.split()))
        assert len(actual)==len(answers)
        differences=[(requests[i//2],i%2,a,b) for i,(a,b) in enumerate(zip(answers,actual)) if a!=b]
        print(exe.name,len(answers),"enemy door probes,",len(differences),"differences",differences[:2])
        assert not differences
    u.mem_write(notice,bytes.fromhex("31c0c3"))
    put(actor+0x18,"H",8)
    put(terrain+21*64+20,"B",35)
    put(player+0x92+rd,"H",0)
    u.ctl_flush_tb()
    for mode,mask,keys,flags,phase,hp,opened in [
            (0,0,0,0,2,100,1),(1,1,0,0,2,100,0),(1,1,1,0,2,100,1),
            (0,0,0,8,2,90,1),(0,0,0,8,3,90,0),(10,0,0,0,2,100,1),
            (10,0,0,8,2,100,1),(10,0,0,8,3,90,0)]:
        put(wall+0x18,"H",7)
        put(wall+0x1b,"H",flags)
        put(wall+0x74+rd,"BI",phase,0)
        put(wall+0x7f+rd,"HH",mask,mode)
        put(player+0x92+rd,"H",keys)
        put(player+0x7e+rd,"hhh",100,0,100)
        put(stack,"4I",stop,player,stack+64,actor)
        put(stack+64,"I",0x40000)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x412308 if rd else 0x4206b0,stop,count=5000)
        assert u.reg_read(UC_X86_REG_EIP)==stop
        actual=struct.unpack("<h",u.mem_read(player+0x7e+rd,2))[0]
        state,pending=struct.unpack("<BI",u.mem_read(wall+0x74+rd,5))
        assert (actual,int(state!=phase or pending>0))==(hp,opened),(rd,mode,flags,phase,actual,state,pending)
    print(exe.name,"8 incoming hits facing doors verified")
    # Use the original +0x20 methods, including the shared base handler.
    tables = ({2:0x439e84,4:0x439e38,7:0x439cb0} if rd else
              {2:0x436af8,4:0x436a94,7:0x4368a0})
    for kind,table in tables.items():
        put(wall+0x14,"IH",table,kind)
        handler=struct.unpack("<I",u.mem_read(table+0x20,4))[0]
        assert handler==(door if kind==7 else 0x4101e0 if rd else 0x41e5c4)
        for flags in ([72,64] if kind==7 else [0,8,16,24]):
            put(wall+0x1b,"H",flags)
            put(wall+0x74+rd,"BI",2,0)
            put(wall+0x7f+rd,"HH",0,10 if kind==7 else 0)
            for repeat in range(2):
                put(stack,"4I",stop,wall,stack+64,actor)
                put(stack+64,"I",0x40000)
                u.reg_write(UC_X86_REG_ESP,stack)
                u.emu_start(handler,stop,count=5000)
                assert u.reg_read(UC_X86_REG_EIP)==stop
                consumed = not struct.unpack("<I",u.mem_read(stack+64,4))[0]
                expected = (not repeat or not flags&8) if kind==7 else not flags&24
                assert consumed==expected
                if kind==7:
                    assert u.mem_read(wall+0x74+rd,1)==b'\x03'
                    assert u.mem_read(wall+0x1b,1)==bytes([flags|16])
                put(player+0x7e+rd,"hhh",100,0,100)
                put(stack,"4I",stop,player,stack+64,actor)
                put(stack+64,"I",0x40000)
                u.reg_write(UC_X86_REG_ESP,stack)
                u.emu_start(0x412308 if rd else 0x4206b0,stop,count=5000)
                assert u.reg_read(UC_X86_REG_EIP)==stop
                hp=struct.unpack("<h",u.mem_read(player+0x7e+rd,2))[0]
                shields = not flags&8 if kind==7 else expected
                assert hp==(100 if shields else 90),(kind,flags,hp)
    print(exe.name,"20 surface contacts and 20 player hits verified")

    # Run the actual registration and scheduler. An off-screen walker
    # visits before each tick, losing and regaining access during the cycle.
    register,schedule=(0x40e2bc,0x40e3dc) if rd else (0x427c8d,0x427da7)
    u.mem_write(register,image[register-0x400000:register-0x400000+3])
    put(wall,"III",0,8,wall+0x800)
    put(wall+0x14,"IH",tables[7],7)
    put(wall+0x1b,"H",66)
    put(wall+0x70+rd,"hhBIh",0,0,2,0,0)
    put(wall+0x7f+rd,"HH",4,1)
    put(wall+0x89+rd,"iH",4000,64)
    put(actor+0x18,"H",9)
    put(actor+pos,"iiih",10496,-470,10496,0)
    put(terrain+21*64+20,"B",35)
    if rd:
        put(wall+0x6d,"I",wall+0x300)
        put(wall+0x300,"I",wall+0x400)
        put(wall+0x410,"II",stop+16,stop+16)
        u.mem_write(stop+16,b'\xc3')
    else:
        for addr in (0x40a830,0x40a7dc,0x40a7fc):
            u.mem_write(addr,bytes.fromhex("31c0c3"))
    u.ctl_flush_tb()
    samples=[]
    # First cycle is unoccupied. On the second, block the initial
    # timer, the subsequent close timer, then two animation steps.
    for tick in range(740):
        if tick==616:
            put(wall+0x89+rd,"i",2000)
        put(wall+0x79+rd,"h",int(tick in (309,503,602,603)))
        put(player+0x92+rd,"H",4 if 4<=tick<10 or tick>=120 else 0)
        for fn in (enemy_use,schedule):
            put(stack,"II",stop,actor)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(fn,stop,count=20000)
            assert u.reg_read(UC_X86_REG_EIP)==stop
        frame=struct.unpack("<h",u.mem_read(wall+0x70+rd,2))[0]
        flags=u.mem_read(wall+0x1b,1)[0]
        samples.append((frame,int(bool(flags&8)),int(bool(flags&16))))
    assert samples[3]==(0,0,0) and samples[7]==(4,1,1) and samples[198]==(12,1,0) and samples[212]==(1,1,0)
    assert samples[615]==(0,0,0) and samples[616]==(1,1,0) and samples[714]==(12,1,0)
    assert samples[599]==(13,1,1) and samples[600]==(12,1,0) and samples[603]==(11,1,0)
    if len(sys.argv)>1:
        lines=subprocess.check_output([sys.argv[1],"--enemy-clock"],text=True).splitlines()
        actual=[tuple(map(int,line.split())) for line in lines]
        assert len(actual)==len(samples)
        bad=[(i,a,b) for i,(a,b) in enumerate(zip(samples,actual)) if a!=b]
        print(exe.name,len(actual),"enemy door ticks,",len(bad),"differences",bad[:3])
        assert not bad
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    print(exe.name,"10 dispatch cases and 1080 probes matched")
    return cells

if __name__=="__main__":
    expected=run(False)
    assert run(True)==expected
    if len(sys.argv)>1:
        actual=subprocess.check_output([sys.argv[1]],text=True).splitlines()
        assert len(actual)==360 and all(len(line)==512 for line in actual)
        errors=[(h,i,a,b) for h,row in enumerate(actual) for i,a in enumerate(row)
                if a!=(b:=expected[h][i])]
        print(len(errors),"differences in 184320 target cells",errors[:3])
        assert not errors
