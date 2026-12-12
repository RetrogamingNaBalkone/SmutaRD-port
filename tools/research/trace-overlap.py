"""Run native movement, then stop each collision probe at damage dispatch or the first miss."""
import hashlib, math, struct
from pathlib import Path
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EAX, UC_X86_REG_EIP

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
    for i,fun in enumerate([math.sin,math.cos]):
        for h in range(361):put(trig+(361*i+h)*4,'i',int(fun(h*(3.14159265359/180))*32768))
    for code,obj in enumerate([blank,actor,player,wall],32):put(world+0x30e+code*4,'I',obj)
    put(blank+0x1b,'H',16)
    pos=0x31 if rd else 0x30
    floor_map=0x4f70a0 if rd else 0x490720
    u.mem_write(terrain,b' '*4096);u.mem_write(floor_map,b' '*4096)
    u.mem_write(moving,b' '*4096)
    put(blank+0x1f,'h',0)
    put(actor+pos,'iii',10240,-470,10240)
    put(actor+0x1f,'h',470);put(actor+pos+14,'h',23)
    put(actor+pos+20,'i',40)
    put(actor+0xb8+rd,'B',33)
    turn=0x4152a4 if rd else 0x423354
    update=0x410808 if rd else 0x41ebec
    def read(at,fmt):
        return struct.unpack('<'+fmt,u.mem_read(at,struct.calcsize('<'+fmt)))[0]
    put(blank+0x1f,'h',512);put(blank+0x74+rd,'h',1024)
    for obj,code,y in [(actor,33,10732),(wall,35,11240)]:
        put(obj+0x1b,'H',16);put(obj+0x1f,'h',470)
        put(obj+pos,'iii',10496,-982,y);put(obj+pos+12,'h',0)
        put(obj+pos+20,'i',40)
        put(obj+pos+32,'i',64);put(obj+0xa6+rd,'i',250)
        put(obj+0xb8+rd,'B',code)
        put(moving+(y//512)*64+20,'B',code)
    shot = blank+0x1000
    put(blank+0x14,'I',blank+0x100)
    put(blank+0x120,'I',stop+0x100)
    u.mem_write(stop+0x100,b'\xc3')
    put(shot+0x64+rd,'I',blank)
    put(shot+0x89+rd,'I',player)
    put(player+0x18,'H',1)
    put(blank+0x200,'HH',64,100)
    for obj in (actor,wall):
        put(obj+0x14,'I',0x439c88 if rd else 0x43686c)
        put(obj+0x18,'H',9)
        put(obj+0x1d,'h',2)
        put(obj+0x64+rd,'I',blank+0x200)
    hit = 0x415c40 if rd else 0x423cf8
    miss = 0x413ca4 if rd else 0x421ab5
    def probe(y,z):
        put(shot+pos,'iii',10496,-z,y)
        put(shot+pos+12,'h',-90)
        put(shot+pos+18,'h',0)
        put(shot+pos+24,'i',-1)
        put(stack,'II',stop,shot)
        u.reg_write(UC_X86_REG_ESP,stack)
        saved=u.context_save()
        u.emu_start(0x41322c if rd else 0x42164c,miss,count=20000)
        end=u.reg_read(UC_X86_REG_EIP)
        assert end in (hit,miss),hex(end)
        target=read(u.reg_read(UC_X86_REG_ESP)+4,'I') if end==hit else 0
        u.context_restore(saved)
        return {actor:33,wall:35,player:34,0:32}[target]
    u.hook_add(UC_HOOK_CODE,lambda uc,*args:uc.emu_stop(),begin=hit,end=hit)
    def sample():
        # Center first, then the corners in RD. The native height check
        # uses the central floor even when the actor is in a neighbor.
        for floor in (512,600):
            put(world+0x30e+36*4,'I',blank+0x400)
            put(blank+0x400+0x1f,'h',floor)
            put(blank+0x400+0x74+rd,'h',1024)
            put(floor_map+21*64+20,'B',36)
            for y in (10496,10687,10688,10751,10752,10815,10816,11008,11199,11200,11263,11264,11327,11328,11520):
                offsets=(0,-64,64) if rd else (0,)
                codes=[read(moving+((y+dy)//512)*64+20,'B') for dy in offsets]
                selected=next((c for c in codes if c!=32),32)
                top=(floor if y//512==21 else 512)+200
                for z in (711,712,799,800):
                    actual=probe(y,z)
                    assert actual==(selected if z<top else 32),(rd,floor,y,z,codes,actual)
            put(floor_map+21*64+20,'B',32)
    sample()
    expected=[(10762,11240,[32,33,32]),(10762,11270,[32,32,35]),
              (10792,11270,[32,33,35]),(10792,11300,[32,33,35]),(10822,11300,[32,33,35])]
    for obj,result in zip([actor,wall,actor,wall,actor],expected):
        put(obj+0x22+rd,'I',16)
        call(update,obj)
        cells=[read(moving+y*64+20,'B') for y in range(20,23)]
        assert (read(actor+pos+8,'i'),read(wall+pos+8,'i'),cells)==result
        sample()
    hit = 0x412308 if rd else 0x4206b0
    u.hook_add(UC_HOOK_CODE,lambda uc,*args:uc.emu_stop(),begin=hit,end=hit)
    u.mem_write(moving,b' '*4096)
    put(moving+21*64+20,'B',34)
    put(shot+0x89+rd,'I',actor)
    put(player+0x14,'I',0x439d1c if rd else 0x436930)
    put(player+pos,'iii',10496,-1200,11008)
    put(floor_map+21*64+20,'B',36)
    for height in (300,340,460):
        put(player+0x1f,'h',height)
        for y in (10751,10752,11008,11263,11264):
            on_tile = y//512 == 21
            threshold = (600 if on_tile else 512)+height+220
            for z in (threshold-1,threshold):
                assert probe(y,z)==(34 if (rd or on_tile) and z<threshold else 32)
    print(exe.name,'five moves, 720 actor and 30 player samples verified')
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
if __name__=="__main__":
    run(False);run(True)

