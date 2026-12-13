"""Dispatch strafe at a seam, then run the native timer ring."""
def compare(rd,u,put,read,call,register,schedule,handle,fly,actor,player,world,
            moving,pos,projectile,reset,order,rows):
    terrain=0x4f5f9c if rd else 0x48f61c
    action=0x412308 if rd else 0x4206b0
    flags=player+0x1000
    panels=[player+0x3000,player+0x4000]
    for addr in ((0x404940,0x404d88,0x406c38) if rd else (0x40886c,0x409f40,0x40a830,0x40a7dc)):
        u.mem_write(addr,bytes.fromhex("31c0c3"))
    put(0x438e98 if rd else 0x43408c,"ii",512,384)
    from unicorn import UC_HOOK_CODE
    from unicorn.x86_const import UC_X86_REG_ESP
    events=[]
    voice=actor+0x2300
    def record(cpu,addr,size,data):
        if scenario<15 and not closing: return
        arg=read(cpu.reg_read(UC_X86_REG_ESP)+4)
        if arg==voice and not closing:
            events.append(1 if addr in (voice+128,0x40a7a4) else 2)
        elif arg in [p+0x300 for p in panels]:
            events.append(3 if addr in (0x40a830,panels[0]+0x500,panels[1]+0x500) else 4)
    for addr in ([voice+128,voice+144]+[p+off for p in panels for off in (0x500,0x510)]
                 if rd else [0x40a830,0x40a7a4,0x40a7fc]):
        u.hook_add(UC_HOOK_CODE,record,begin=addr,end=addr)
    expected=[]
    for direction in (-1,1):
        # Empty walk, retiring effect, or a shot on either side of the
        # seam. Repeat with a missing key and with an automatic closer.
        for scenario in range(18):
            case=1 if scenario>=15 else scenario%4 if scenario<12 else 2
            locked=4<=scenario<8
            closing=8<=scenario<12
            reset()
            u.mem_write(moving,b" "*4096)
            x=2560-5*direction
            put(moving+4*64+x//512,"B",34)
            put(player+pos,"iii",x,-501,2304)
            put(player+0x44+rd,"i",150)
            put(player+0x7a+rd,"h",1)
            put(player+0x7c+rd,"h",20)
            put(player+0xa0+rd,"h",1)
            put(player+0xc4+rd,"I",actor+0x2300)
            for i,panel in enumerate(panels):
                u.mem_write(panel,bytes(0x900))
                put(world+0x30e+(37+i)*4,"I",panel)
                put(terrain+5*64+4+i,"B",37+i)
                put(panel,"III",0,8,panel+0x800)
                put(panel+0x14,"IHB",0x439cb0 if rd else 0x4368a0,7,37+i)
                put(panel+0x1b,"H",74 if scenario==14 else 66)
                put(panel+0x74+rd,"B",2)
                put(panel+0x7f+rd,"HH",int(locked),int(closing))
                put(panel+0x89+rd,"iH",2000,64)
                if not rd and (scenario>=15 or closing): put(panel+0x6c,"I",panel+0x300)
                if rd:
                    put(panel+0x6d,"I",panel+0x300)
                    put(panel+0x300,"I",panel+0x400)
                    put(panel+0x410,"II",panel+0x500,panel+0x510)
                    u.mem_write(panel+0x510,b"\xc3")
                    u.mem_write(panel+0x500,b"\xc3")
            call(register,player,handle,0,0,41)
            if case:
                shot=projectile(0)
                if case==1:
                    put(shot+pos,"iii",10496,1,10496)
                else:
                    put(shot+pos,"iii",2560+(256 if case==3 else -256)*direction,-100,2304)
                    put(shot+0x89+rd,"I",actor)
                    put(shot+0x7c+rd,"hh",7,3)
                put(world+0x30e+64*4,"I",shot)
                put(world+0x752,"H",1)
                if scenario!=17: call(register,shot,fly,0,0,41)
            for tick in range(1,121 if closing else 19):
                order.clear()
                events.clear()
                if scenario==17 and tick==2: call(register,shot,fly,0,0,41)
                if (scenario==12 or scenario>=15) and tick==1:
                    # Explicit Use opens the facing door before the hit.
                    put(flags,"I",0x800)
                    call(action,player,flags,0)
                elif scenario<12 and tick==(7 if case==1 else 1):
                    put(flags,"I",0x100000 if direction>0 else 0x80000)
                    call(action,player,flags,0)
                else:
                    put(player+0x22+rd,"I",0)
                call(schedule)
                if scenario==16: call(schedule)
                if scenario<15 and case==1 and tick==7:
                    assert ("P" in order)!=locked,order
                state=[direction,scenario,tick,read(player+pos,"i"),read(player+0x7e+rd,"h"),
                       *[read(p+0x70+rd,"h") for p in panels],int("".join(map(str,events)) or 0)]
                if closing:
                    # Flag 16 controls passage, 8 permits hits through the
                    # panel and 2 marks a boundary in the visibility grid.
                    state.extend(read(p+0x1b,"H") & 26 for p in panels)
                if scenario==15 and tick==1: assert state[-1]==31
                if scenario==16 and tick==1: assert state[-1]==313
                if scenario==17 and tick==2: assert state[-1]==13
                expected.append(state)
    assert len(rows)==len(expected)
    bad=[(e,a) for e,a in zip(expected,rows) if e!=a]
    print("RD" if rd else "Smuta",len(expected),"door steps",len(bad),"differences",bad[:3])
    assert not bad
