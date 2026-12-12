"""Queue a player and a projectile, then step onto a summoning plate."""
from unicorn import UC_HOOK_CODE


def probe(rd,u,put,read,call,register,schedule,head,fly,actor,player,world,
          moving,floor_map,pos,projectile,init_enemy,images,rows,retire=False):
    handle=0x412cc4 if rd else 0x421048
    dispatch=0x410668 if rd else 0x41ea3c
    activate=0x4157f0 if rd else 0x4238a4
    plate=player+0x2000
    put(world+0x30e+35*4,"I",plate)
    put(plate+0x14,"IHB",plate+0x200,13,35)
    put(plate+0x1b,"H",16)
    put(plate+0x74+rd,"h",1024)
    put(plate+0x23c,"I",dispatch)
    put(0x4d09fc if rd else 0x499d54,"I",player)
    for addr in ((0x404a24,) if rd else (0x408944,)):
        u.mem_write(addr,bytes.fromhex("31c0c3"))
    order=[]
    def record(cpu,addr,size,data):
        order.append({handle:"P",fly:"F",activate:"A"}[addr])
    for addr in (handle,fly,activate):
        u.hook_add(UC_HOOK_CODE,record,begin=addr,end=addr)
    def reset():
        put(head-8,"III",0,0,0)
        u.mem_write(player,bytes(0x400))
        put(player,"III",0,4,player+0x200)
        put(player+0x14,"IH",0x439d1c if rd else 0x436930,1)
        put(player+0x1f,"h",501)
        put(player+pos,"iii",2304,-501,2304)
        put(player+pos+32,"i",238)
        put(player+0xb8+rd,"B",34)
        put(player+0x7e+rd,"hhh",100,0,100)
        put(plate+0x94+rd,"BB",33,0)
        put(moving+20*64+20,"B",32)
        put(moving+4*64+4,"B",34)
        put(floor_map+4*64+4,"B",32)
        init_enemy(actor,10496)
        put(actor+0xc0+rd,"iii",10496,-101,10496)
        put(actor+0xb8+rd,"B",33)
        put(actor+0x130+rd,"h",40)
        put(actor+0x12e+rd,"h",40)
    expected=[]
    if retire in ("shared","key"):
        keys=retire=="key"
        key=plate+0x800
        voice=actor+0x2300
        if keys:
            put(world+0x30e+66*4,"I",key)
            put(key+0x14,"IHB",0x439e5c if rd else 0x436ac4,3,66)
            put(key+0x1b,"HH",16,2)
            put(key+0x64+rd,"I",images)
            put(key+0x6c+rd,"I",voice)
            put(key+0x74+rd,"HH",10,2)
            put(key+0xab+rd,"H",2)
            put(0x4d0c0c if rd else 0x499e04,"I",key)
            for addr in ((0x404940,0x404ac8,0x404ae4,0x404a48) if rd else (0x40886c,0x4089dc,0x4089f8,0x40895c)):
                u.mem_write(addr,b"\xc3")
            playing=voice+164 if rd else 0x40a830
            u.mem_write(playing,bytes.fromhex("b8 01 00 00 00 c3"))
            put(voice+64+0x1c,"I",playing)
        cell=20*64+20
        for row in rows:
            item,hp,arrival,move,z,*_=row if keys else [2,100]+row
            reset()
            put(player+pos,"iii",10496,-501,10496)
            put(player+0x7c+rd,"h",20)
            put(player+0xa0+rd,"h",1)
            put(player+0xc4+rd,"I",actor+0x2300)
            if keys:
                put(key+0x74+rd,"hh",10,2)
                put(actor+0x10f+rd,"B",66)
                put(actor+0x130+rd,"h",1)
                put(actor+0x12e+rd,"h",0)
                put(player+0xd0+rd,"I",key)
                put(player+0x118+rd,"H",2)
                put(player+0x92+rd,"H",4)
                put(player+0x7e+rd,"h",hp)
                put(player+0x12d+rd,"B",int(not hp))
                put(floor_map+cell,"B",35)
                put(moving+0x1104+cell,"B",32)
            put(moving+cell,"B",34 if arrival else 33)
            if arrival<3:
                call(0x4156dc if rd else 0x423790,actor)
                assert read(moving+cell,"B")==32
            if not arrival: put(moving+cell,"B",34)
            if keys:
                assert read(moving+0x1104+cell,"B")==66
                if item!=2: put(key+0x74+rd,"hh",0,item)
                put(player+0x22+rd,"I",16 if move else 0)
                call(register,player,handle,0,0,41)
            elif move:
                put(player+0x22+rd,"I",(0,16,0,32,0x100000)[move])
                call(0x410808 if rd else 0x41ebec,player)
            shot=projectile(0)
            put(shot+pos,"iii",10496,-z,10496)
            put(shot+0x89+rd,"I",actor)
            put(shot+0x7c+rd,"hh",7,3)
            put(world+0x30e+64*4,"I",shot)
            put(world+0x752,"H",1)
            call(register,shot,fly,0,0,41)
            order.clear()
            call(schedule)
            if keys: assert order==["F","P","A"],order
            expected.append([arrival,move,z,read(player+0x7e+rd,"h"),int(read(shot+0x78+rd,"h")==0)])
            if keys:
                expected[-1][:0]=[item,hp]
                expected[-1].extend([read(player+0x92+rd,"H"),int(read(moving+0x1104+cell,"B")==66),
                                     read(actor+0x12e+rd,"h"),int(read(moving+cell,"B")==33)])
        bad=[pair for pair in zip(expected,rows) if pair[0]!=pair[1]]
        print("RD" if rd else "Smuta",len(expected),retire,len(bad),"differences",bad[:4])
        assert not bad
        return
    if retire=="door":
        from trace_door_step import compare
        return compare(rd,u,put,read,call,register,schedule,handle,fly,actor,player,world,
                       moving,pos,projectile,reset,order,rows)
    if retire:
        dest=plate+0x400
        put(world+0x30e+36*4,"I",dest)
        put(dest+pos,"iii",6400,0,6400)
        put(dest+0x18,"HB",13,36)
        put(dest+0x1b,"H",16)
        put(dest+0x74+rd,"h",1024)
        put(0x438e98 if rd else 0x43408c,"ii",512,384)
        flags=dest+0x400
        for mode in (0,-1,-2):
            cases=[(1,w) for w in range(8)] if not mode else [(1,0),(19,0),(43,0)]
            for launch,walk in cases:
                reset()
                u.mem_write(moving,b" "*4096)
                put(moving+4*64+4,"B",34)
                if walk>=4: put(player+pos+8,"i",2555)
                put(player+0x44+rd,"i",150)
                put(player+0x7a+rd,"h",1)
                put(player+0x7c+rd,"h",20)
                put(player+0xa0+rd,"h",1)
                put(floor_map+12*64+12,"B",36)
                put(plate+0x8f+rd,"Bi",36,mode)
                if walk<6: call(register,player,handle,0,0,41)
                put(player+0xc4+rd,"I",actor+0x2300)
                for tick in range(1,58 if mode else 11):
                    if tick==(1 if launch>1 else 7):
                        put(floor_map+4*64+4,"B",35)
                    if tick==launch:
                        shot=projectile(0)
                        if walk>=4:
                            put(shot+pos,"iii",2304,-100,2304 if walk%2==0 else 2800)
                            put(shot+0x89+rd,"I",actor)
                            put(shot+0x7c+rd,"hh",7,3)
                        else:
                            put(shot+pos,"iii",10496,1,10496)
                        put(world+0x30e+64*4,"I",shot)
                        put(world+0x752,"H",1)
                        call(register,shot,fly,0,0,41)
                        if walk>=6:
                            # Match one preceding, unobstructed flight step.
                            put(shot+0x72+rd,"h",41)
                            put(shot+0x7c+rd,"h",7 if rd else 5)
                            call(register,player,handle,0,0,41)
                    if walk:
                        command=16 if (tick>=7 if walk==1 else 4<=tick<7) else 0
                        if walk>=4: command=16 if tick==1 else 0
                        if walk==3 and tick==7: command=32
                        put(player+0x22+rd,"I",command)
                    order.clear()
                    call(schedule)
                    state=[mode,launch,walk,tick,read(world+0x752,"H"),
                           int(read(moving+20*64+20,"B")==33),read(player+0x133+rd,"i"),
                           read(player+pos,"i"),read(player+pos+8,"i"),read(player+0x1f,"h")]
                    state.extend([read(player+0x7e+rd,"h"),read(shot+0x78+rd,"h") if state[4] else -1])
                    if walk>=4 and tick==1:
                        assert order==(["P","F"] if walk>=6 else ["F","P"])
                    if walk<4: assert ("P" in order)==(tick!=launch+6),order
                    # Probe damage without advancing the scheduled objects.
                    saved=bytes(u.mem_read(player,0x200))
                    put(player+0x7e+rd,"h",100)
                    put(flags,"I",0x40010)
                    put(actor+0x1800+0x18,"H",8)
                    put(actor+0x1800+0x7c+rd,"h",7)
                    call(0x412308 if rd else 0x4206b0,player,flags,actor+0x1800)
                    state.append(read(player+0x7e+rd,"h"))
                    u.mem_write(player,saved)
                    expected.append(state)
        assert len(rows)==len(expected)
        bad=[(e,a) for e,a in zip(expected,rows) if e!=a]
        print("RD" if rd else "Smuta",len(expected),"retirement ticks",len(bad),"differences",bad[:3])
        assert not bad
        return
    for first in (0,1):
        for distance in (1,64,100,150,214,278):
            for height in (100,599,600):
                for zero_hp in (0,1):
                    reset()
                    shot=projectile(0)
                    put(shot+pos,"iii",10496,-height,10240-distance-150)
                    put(shot+pos+24,"i",-150)
                    put(shot+0x7c+rd,"hh",10,10 if rd else 5)
                    put(world+0x30e+64*4,"I",shot)
                    put(world+0x752,"H",1)
                    callbacks=[(player,handle),(shot,fly)]
                    if first:callbacks.reverse()
                    for obj,fn in callbacks:call(register,obj,fn,0,0,41)
                    for tick in range(3):
                        if tick==1:put(floor_map+4*64+4,"B",35)
                        if zero_hp and tick==2:
                            assert read(moving+20*64+20,"B")==33
                            put(actor+0x12e+rd,"h",0)
                        order.clear()
                        call(schedule)
                        state=[zero_hp,first,distance,height,tick,read(actor+0x12e+rd,"h"),
                               read(shot+0x78+rd,"h"),read(shot+pos+8,"i"),
                               (read(shot+0x64+rd)-images)//16,read(shot+0x72+rd,"h")]
                        expected.append(state)
                        assert "".join(order)==(("PAF" if first else "FPA") if tick==1 else ("PF" if first else "FP")),order
    assert len(rows)==len(expected)
    bad=[(e,a) for e,a in zip(expected,rows) if e!=a]
    # No new impact against the occupied zero-health cell. Existing
    # effects stay active. Compare each pair with only the HP changed.
    for i in range(0,len(expected),6):
        alive,before,after=expected[i+2],expected[i+4],expected[i+5]
        assert after[6]==before[6]
        if before[6]: assert alive[6:]==after[6:]
    assert sum(expected[i+2][6]-expected[i+5][6] for i in range(0,len(expected),6))==(14 if rd else 16)
    print("RD" if rd else "Smuta",len(expected),"plate ticks",len(bad),"differences",bad[:3])
    assert not bad
