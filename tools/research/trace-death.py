"""Compare check-death output against the death handlers in both supplied PE files."""
import subprocess
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX, UC_X86_REG_EBX
from pathlib import Path
import hashlib,pefile,struct

rows = subprocess.check_output(['build/windows/check-death.exe','build/windows/smuta','build/windows/rd','--camera'],text=True)
cases = [list(map(int,row.split())) for row in rows.splitlines()]
cells=subprocess.check_output(['build/windows/check-death.exe','build/windows/smuta','build/windows/rd','--respawn'],text=True)
recover=subprocess.check_output(['build/windows/check-death.exe','build/windows/smuta','build/windows/rd','--heal'],text=True)
for rd in [False,True]:
    p=next(Path('originals').rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(p.read_bytes()).hexdigest()==digest
    image=pefile.PE(str(p)).get_memory_mapped_image()
    cpu = Uc(UC_ARCH_X86, UC_MODE_32)
    cpu.mem_map(0x400000, (len(image)+4095)&~4095)
    cpu.mem_write(0x400000,image)
    cpu.mem_map(0x100000,0x10000)
    def put(addr, value, fmt='<I'):
        cpu.mem_write(addr,struct.pack(fmt,value))
    def short(addr):
        return struct.unpack('<h',cpu.mem_read(addr,2))[0]
    entry, horizon, limit, step = ((0x411f60,0x43a18c,0x43dc70,0x43da18) if rd else
                                   (0x420308,0x435498,0x49a32c,0x49a184))
    put(0x438210 if rd else 0x436c18, 0)
    # Only stub the two sound callbacks in the private emulated image.
    if rd:
        put(0x103000,0x104000)
        for offset in (12,20):
            put(0x104000+offset,0x105000)
        cpu.mem_write(0x105000,b'\xc3')
    else:
        for addr in (0x40a7a4,0x40a7fc):
            cpu.mem_write(addr,b'\xc3')
    player=0x101000
    # Exit status takes priority over death even on the last life.
    put(0x438210 if rd else 0x436c18, 1)
    put(player+0x120+rd,1,'<h')
    cpu.mem_write(0x10f000,struct.pack('<II',0x102000,player))
    cpu.reg_write(UC_X86_REG_ESP,0x10f000)
    cpu.emu_start(entry,0x102000,count=1000)
    assert cpu.reg_read(UC_X86_REG_EIP)==0x102000 and cpu.reg_read(UC_X86_REG_EAX)&65535==3
    assert short(player+0x120+rd)==1
    put(0x438210 if rd else 0x436c18, 0)
    for hp in (0,37,100):
        put(0x106008,hp)
        put(player+0x7e+rd,99,'<h')
        cpu.mem_write(0x10f000,struct.pack('<III',0x102000,player,0x106000))
        cpu.reg_write(UC_X86_REG_ESP,0x10f000)
        end=0x4128d0 if rd else 0x420c37
        cpu.emu_start(0x4128bc if rd else 0x420c20,end,count=100)
        assert cpu.reg_read(UC_X86_REG_EIP)==end
        assert short(player+0x7e+rd)==(100 if rd else hp)
    print(p.name,"exit priority and level health matched")
    # Transfer between maps writes the 0x8c record, constructs a new player,
    # then restores the record. Isolate HUD and slot selection callbacks.
    callbacks=(0x404a24,0x412a7c,0x404a48) if rd else (0x408944,0x420ed0,0x40895c)
    saved={addr:bytes(cpu.mem_read(addr,1)) for addr in callbacks}
    for addr in callbacks: cpu.mem_write(addr,b'\xc3')
    for lives in range(1,6):
        def transfer(addr):
            cpu.mem_write(0x10f000,struct.pack('<III',0x102000,player,0x106000))
            cpu.reg_write(UC_X86_REG_ESP,0x10f000)
            cpu.emu_start(addr,0x102000,count=1000)
            assert cpu.reg_read(UC_X86_REG_EIP)==0x102000
        cpu.mem_write(player,bytes(0x200))
        put(player+0x120+rd,lives,'<h')
        put(player+0x7e+rd,37,'<h')
        cpu.mem_write(0x106000,bytes(0x8c))
        transfer(0x41297c if rd else 0x420ce4)
        assert short(0x106008)==37
        cpu.mem_write(player,bytes(0x200))
        cpu.reg_write(UC_X86_REG_EBX,player)
        cpu.emu_start(0x411ca8 if rd else 0x41ffe8,0x411cb9 if rd else 0x41fff9,count=5)
        assert short(player+0x120+rd)==5
        transfer(0x4128bc if rd else 0x420c20)
        assert short(player+0x120+rd)==5 and short(player+0x7e+rd)==(100 if rd else 37)
    for addr,original in saved.items(): cpu.mem_write(addr,original)
    print(p.name,"1..5 lives on exit, five on the next map")
    count=0
    for game,height,start,eye,*values in cases:
        if game!=rd: continue
        cpu.mem_write(player,bytes(0x200))
        put(player+0x1f,eye,'<h')
        put(player+0xc4+rd,0x103000)
        put(horizon,start,'<h')
        put(limit,height//3,'<h')
        put(step,height//40)
        put(limit+4,66,'<h')
        put(limit+8,0,'<h')
        put(limit+10,5,'<h')
        # Count Play/Stop in the emulated callbacks, keeping them silent.
        if rd:
            put(0x104000+20,0x105020)
        for index,addr in enumerate((0x105000,0x105020) if rd else (0x40a7a4,0x40a7fc)):
            cpu.mem_write(addr,bytes.fromhex('ff 05')+struct.pack('<I',0x105100+4*index)+bytes([0xc3]))
        assert len(values)==160
        stopped=False
        for tick in range(40):
            cpu.mem_write(0x10f000,struct.pack('<II',0x102000,player))
            cpu.reg_write(UC_X86_REG_ESP,0x10f000)
            cpu.emu_start(entry,0x102000,count=1000)
            assert cpu.reg_read(UC_X86_REG_EIP)==0x102000
            play,stop=struct.unpack('<II',cpu.mem_read(0x105100,8))
            cpu.mem_write(0x105100,bytes(8))
            # The PE repeats Stop at the floor. The port sends it on the first crossing.
            actual=[short(player+0x1f),short(horizon),play,int(stop and not stopped)]
            stopped=stopped or bool(stop)
            expected=values[4*tick:4*tick+4]
            assert actual==expected,(p.name,height,start,tick,actual,expected)
            count+=1
    assert count==600
    print(p.name,count,'camera and voice steps matched')
    # Original return path, including the 13-word position copy and writes
    # to the moving layer. The only additional stub is the HUD health update.
    cpu.mem_write(0x404a24 if rd else 0x408944,b'\xc3')
    world=0x106000
    put(0x4f1434 if rd else 0x48aab4,world)
    put(world,64,'<H')
    put(world+4,64,'<H')
    put(world+0x74e,512,'<H')
    put(world+0x4b6c,64)
    put(world+0x74a,player)
    layer=0x4f4e98 if rd else 0x48e518
    old=20*64+20
    mismatches=[]
    samples=0
    for line in cells.splitlines():
        game,delta,flags,lives,fraction,*actual=map(int,line.split())
        if game!=rd: continue
        dest=old+delta
        cpu.mem_write(player,bytes(0x200))
        put(player+0x1f,501,'<H')
        put(player+0x82+rd,100,'<H')
        put(player+0x120+rd,lives,'<H')
        put(player+0xc4+rd,0x103000)
        put(player+0xb8+rd,34,'<B')
        pos=player+0x30+rd
        put(pos,10496)
        put(pos+8,10496)
        put(world+0x716,dest%64*512+fraction)
        put(world+0x71e,dest//64*512+511-fraction)
        cpu.mem_write(layer,b' '*4096)
        put(layer+old,35 if flags&2 and delta else 34,'<B')
        if flags&1: put(layer+dest,33,'<B')
        put(layer+old+3,33 if flags&1 else 32,'<B')
        put(layer+old+4,36,'<B')
        def invoke(fn,*args):
            cpu.mem_write(0x10f000,struct.pack('<'+'I'*(1+len(args)),0x102000,*args))
            cpu.reg_write(UC_X86_REG_ESP,0x10f000)
            cpu.emu_start(fn,0x102000,count=10000)
            assert cpu.reg_read(UC_X86_REG_EIP)==0x102000
            return cpu.reg_read(UC_X86_REG_EAX)&65535
        assert invoke(entry,player)==0
        put(0x102100,0x800)
        invoke(0x412308 if rd else 0x4206b0,player,0x102100,0)
        status=invoke(entry,player)
        assert status==(2 if lives==1 else 1)
        x,_,y=struct.unpack('<iii',cpu.mem_read(pos,12))
        expected=[int(status==1),short(player+0x7e+rd),short(player+0x120+rd),x,y,
                  *(cpu.mem_read(layer+c,1)[0] for c in (old,dest,old+3,old+4)),0]
        if expected!=actual: mismatches.append((line,expected))
        samples+=1
    print(p.name,samples,"respawns",len(mismatches),"differences",mismatches[:2])
    assert samples==216 and not mismatches
    # Reuse the PE command, effect and death handlers on a blank map.
    blank=0x10c000
    put(world+0x30e+32*4,blank)
    put(blank+0x14,blank+0x100)
    put(blank+0x120,blank+0x200)
    cpu.mem_write(blank+0x200,b'\xc3')
    cpu.mem_write(layer+0x1104,b' '*4096)
    source=0x10d000
    put(source+0x18,8,'<H')
    put(source+0x7c+rd,1,'<H')
    put(blank+0x1b,16,'<H')
    put(blank+0x74+rd,2048,'<h')
    put(blank+0x1f,0,'<h')
    cpu.mem_write(layer+0x2208,b' '*4096)
    expected=[]
    from itertools import product
    for height,initial,fall in product((200,480,768,1080,2160),(-66,0,53),(0,1,3,7,23,40)):
        for heal in (10,40,100):
            for use in (False,True):
                cpu.mem_write(player,bytes(0x200))
                put(player+0x1f,501,'<h')
                put(player+0x82+rd,100,'<H')
                put(player+0x120+rd,3,'<H')
                put(player+0xc4+rd,0x103000)
                put(player+0xb8+rd,34,'<B')
                put(pos,10496)
                put(pos+8,10496)
                put(pos+4,-501,'<i')
                put(pos+20,150)
                put(pos+32,238)
                put(player+0x7a+rd,1,'<h')
                put(player+0x7c+rd,20,'<h')
                put(player+0xa0+rd,1,'<h')
                put(horizon,initial,'<h')
                put(limit+8,initial,'<h')
                put(limit,height//3,'<h')
                put(step,height//40)
                for i in range(fall): assert invoke(entry,player)==0
                invoke(0x4124f8 if rd else 0x420890,player,0,heal)
                for command in (0x10,0x800 if use else 0x10,0x40010):
                    put(player+0x22+rd,0)
                    put(0x102100,command)
                    invoke(0x412308 if rd else 0x4206b0,player,0x102100,source)
                    invoke(0x410808 if rd else 0x41ebec,player)
                    status=invoke(entry,player)
                    assert status==0
                    expected.append([fall,heal,int(use),short(player+0x7e+rd),short(player+0x1f),short(horizon),short(limit+8),short(player+0x120+rd)])
                put(player+0x7e+rd,0,'<H')
                status=invoke(entry,player)
                expected.append([fall,heal,int(use),status,short(player+0x120+rd)])
    observed=[list(map(int,s.split()))[1:] for s in recover.splitlines() if s.startswith(str(int(rd))+" ")]
    assert len(observed)==len(expected)==2160
    bad=[(e,o) for e,o in zip(expected,observed) if e!=o]
    print(p.name,len(expected),"healing steps",len(bad),"differences",bad[:3])
    assert not bad
    assert hashlib.sha256(p.read_bytes()).hexdigest()==digest