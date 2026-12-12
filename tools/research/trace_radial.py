"""Run a lethal contact and native stationary burst under symbol pressure."""
import struct
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP


def compare(rd,u,put,world,actor,player,blank,pos,moving,floor_map,stack,stop,rows):
    register,schedule,head,clone,allocate,fly,idle,death,enemy=(
        (0x40e2bc,0x40e3dc,0x4399a8,0x412f78,0x416524,0x41322c,0x439c78,0x439c18,0x439c88) if rd else
        (0x427c8d,0x427da7,0x437634,0x421314,0x41133c,0x42164c,0x436850,0x4367a8,0x43686c))
    def read(at,fmt="I"):
        return struct.unpack("<"+fmt,u.mem_read(at,struct.calcsize("<"+fmt)))[0]
    def call(fn,*args):
        put(stack,"I"*(1+len(args)),stop,*args)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(fn,stop,count=500000)
        assert u.reg_read(UC_X86_REG_EIP)==stop
    flight,impact,images,voice=actor+0x2000,actor+0x2100,actor+0x2200,actor+0x2300
    for base,durations,offset in ((flight,(55,82,123),0),(impact,(41,82,41),3)):
        put(base,"hhhhI",0,3,3,0,base+32)
        for i,ms in enumerate(durations):
            put(base+32+i*10,"hhhI",ms,0,0,images+(i+offset)*16)
            put(images+(i+offset)*16,"hh",100,300)
    put(voice,"I",voice+64)
    put(voice+76,"I",voice+128)
    put(voice+84,"I",voice+144)
    for address in ((voice+128,voice+144) if rd else (0x40a7a4,0x40a7fc)):
        u.mem_write(address,b"\xc3")
    put(player+pos,"iii",2048,-501,2048)
    put(player+0x18,"H",1)
    put(moving+20*64+20,"B",33)
    from unicorn.x86_const import UC_X86_REG_EBX
    signed,rows,*retire=rows
    prototype=actor+0x3000
    if signed is not None:
        put(prototype+0x7c+rd,"h",signed)
        u.reg_write(UC_X86_REG_EBX,prototype)
        end=0x41313d if rd else 0x42155d
        u.emu_start(0x413116 if rd else 0x421536,end,count=32)
        assert u.reg_read(UC_X86_REG_EIP)==end
        assert read(prototype+0x7c+rd,"h")==abs(signed) and read(prototype+0x99+rd)==int(not rd)
    parent=actor+0x4000
    def projectile(n):
        node=parent+512*n
        u.mem_write(node,bytes(512))
        put(node,"III",0,4,node+256)
        put(node+0x1b,"H",0x1040 if n else 0x1000)
        put(node+0x18,"H",8)
        put(node+pos,"iii",10496,-10,10496)
        put(node+pos+24,"i",-(1224 if rd else 1024) if n else -12)
        put(node+0x64+rd,"IIIhh",images if n else images+16,flight,voice,0 if n else 1,0 if n else 82)
        if n:
            for offset in (0x7c,0x99):
                put(node+offset+rd,"I",read(prototype+offset+rd))
        else:
            put(node+0x7c+rd,"hh",1,1)
        put(node+0x89+rd,"III",player,impact,impact)

        return node
    # Substitute only the heap-backed clone, keeping allocation, insertion,
    # constructor, scheduling and flight callbacks from the two games.
    def make(cpu,address,size,data):
        slot=read(cpu.reg_read(UC_X86_REG_ESP)+8,"B")
        assert slot==slots[len(assigned)]
        assigned.append(slot)
        cpu.reg_write(UC_X86_REG_EAX,projectile(len(assigned)-1))
    u.mem_write(clone,b"\xc3")
    u.hook_add(UC_HOOK_CODE,make,begin=clone,end=clone)
    attempts=[]
    u.hook_add(UC_HOOK_CODE,lambda *_:attempts.append(1),begin=allocate,end=allocate)
    def init_enemy(actor,y):
        u.mem_write(actor,bytes(4096))
        for offset,table in ((0,enemy),(512,idle),(1024,death)):
            state=actor+offset
            put(state,"III",0,4,state+256)
            put(state+0x14,"I",table)
            if offset:
                put(state+0x1c,"I",flight)
                put(state+0x34,"I",actor)
        put(actor+0x18,"H",9)
        put(actor+0x1d,"H",2)
        put(actor+0x2c+rd,"I",actor+512)
        put(actor+pos,"iii",10496,-101,y)
        put(actor+0x64+rd,"I",images)
        put(actor+0xbe+rd,"h",300)
        put(actor+0xfc+rd,"h",1)
        put(actor+0x118+rd,"I",actor+2560)
        put(actor+2560+0x34,"I",actor)
        put(actor+0x11c+rd,"II",actor+1536,actor+2048)
        put(actor+0x128+rd,"I",actor+1024)
        put(actor+0x12e+rd,"H",1)
        put(actor+0x169+rd,"B",36)
        put(actor+0x10f+rd,"B",32)
    if signed is None:
        from trace_plate_flight import probe
        return probe(rd,u,put,read,call,register,schedule,head,fly,actor,player,world,
                     moving,floor_map,pos,projectile,init_enemy,images,rows,*retire)
    expected=[]
    for enclosed in (0,1,2):
        u.mem_write(floor_map,bytes([35 if enclosed==1 else 32])*4096)
        put(floor_map+20*64+20,"B",32)
        for capacity in (range(13,14 if rd else 26) if enclosed==2 else range(1,14)):
            slots=[2*i+64 for i in range(capacity-1)]+[255]
            assigned=slots[:1]
            attempts.clear()
            put(head-8,"III",0,0,0)
            for i in range(256):
                put(world+0x30e+4*i,"I",0 if i in slots else {33:actor,34:player,35:player+4096}.get(i,blank))
            put(world+0x30e+4*slots[0],"I",projectile(0))
            put(world+0x752,"H",1)
            init_enemy(actor,10496)
            if enclosed==2:
                init_enemy(actor+4096,11008)
                put(moving+21*64+20,"B",37)
                put(world+0x30e+4*37,"I",actor+4096)
            put(moving+20*64+20,"B",33)
            call(register,parent,fly,0,0,41)
            for tick in range(1,11):
                call(schedule)
                assert read(actor+0x12e+rd,"H")==0
                assert len(attempts)==(24 if enclosed==2 and not rd else 12) and assigned==slots,(attempts,assigned,slots)
                if enclosed==2:
                    assert read(actor+4096+0x12e+rd,"H")==int(rd)
                active=[]
                for rank,symbol in enumerate(slots):
                    p=read(world+0x30e+4*symbol)
                    assert p==parent+rank*512
                    if rank:
                        assert read(p+pos+12,"h")==30*((rank-1)%12)
                    if read(p+0x1b,"H")&0x400: continue
                    active.extend([rank,read(p+0x78+rd,"h"),read(p+pos,"i"),read(p+pos+8,"i"),
                                   (read(p+0x64+rd)-images)//16,read(p+0x72+rd,"h")])
                if tick==10: assert not active
                assert len(active)==6*read(world+0x752,"H")
                expected.append([int(rd),enclosed,capacity,tick,*active])
    assert len(rows)==len(expected)
    bad=[(e,a) for e,a in zip(expected,rows) if e!=a]
    print("RD" if rd else "Smuta",signed,len(expected),"burst ticks",len(bad),"differences",bad[:2])
    assert not bad
