"""Exercise the actual type 9 sprite getter, including state changes before frame selection."""
import struct
import subprocess


VOLLEY_TICKS={"--attack-cycle":384, "--door-hostile":9072, "--volley":7920, "--pressure":15840, "--interrupt":7040, "--fatal":13440,
              "--door-attack":7920, "--door-retire":9216, "--door-group":12960, "--door-flight":17280, "--door-death":11250, "--door-after":12960}


def compare(rd,u,put,call,actor,player,moving,terrain,blank,wall,world,pos,stand,mode):
    cycle=mode=="--attack-cycle"
    descent=mode=="--descent"
    volley=mode in VOLLEY_TICKS
    hostile=mode=="--door-hostile"
    pressure=mode=="--pressure"
    after=mode=="--door-after"
    door_death=after or mode=="--door-death"
    fatal=door_death or mode=="--fatal"
    interrupt=fatal or mode in ("--interrupt","--door-group","--door-flight")
    door_attack=mode.startswith("--door-")
    retire=door_death or mode in ("--door-retire","--door-flight")
    door_flight=door_death or mode=="--door-flight"
    idle,walk,melee,ranged,schedule,head=(
        (0x439c78,0x439c58,0x439c48,0x439c38,0x40e3dc,0x4399a8) if rd else
        (0x436850,0x436818,0x4367fc,0x4367e0,0x427da7,0x437634))
    def read(base,fmt):
        return struct.unpack("<"+fmt,u.mem_read(base,struct.calcsize("<"+fmt)))[0]
    # Keep state transitions. Omit attack effects and interaction with doors on this empty map.
    if not volley:
        u.mem_write(0x415664 if rd else 0x423718,b"\xc3")
        u.mem_write(0x4155e8 if rd else 0x42369c,b'\xc3')
    if not door_attack:
        u.mem_write(0x415cc4 if rd else 0x423d7c,b'\xc3')
    else:
        for addr in ((0x404940,0x404d88,0x406c38) if rd else (0x40886c,0x409f40,0x40a830,0x40a7dc,0x40a7fc)):
            u.mem_write(addr,bytes.fromhex("31c0c3"))
    put(blank+0x74+rd,"h",4096)
    clips=actor+0x2000
    sprites=0x1000
    for i in range(3 if fatal else 2):
        clip=clips+512*i
        put(clip,'HHHHI',45,3,24,0,clip+12)
        # Front-facing attack durations from map 1, symbols 218 and 63.
        timings = ([40]*10 if rd else [70,70,150,70,70,200]) if cycle and i==1 else [55]*24
        if cycle and i==1:
            put(clip,'HHH',0,len(timings),len(timings))
        for j,ms in enumerate(timings):
            sprite=actor+sprites+(i*24+j)*32
            put(clip+12+j*10,'HhhI',ms,0,0,sprite)
            put(sprite,'hhh',50+i*24+j,100,0)
    put(moving+20*64+20,'B',33)
    put(terrain+20*64+19,'B',35)
    put(world+0x30e+36*4,'I',blank+0x400)
    for y in range(14,27):
        for x in range(14,27):
            if max(abs(x-20),abs(y-20))==6:
                put(moving+y*64+x,'B',36)
    empty_layer=bytes(u.mem_read(moving,4096))
    # Obtain the actual ordered cell list once per fixed camera. The getter
    # can move an actor into another cell later in this same traversal.
    init,scene,done,exception,depth,cells,size=(
        (0x422e80,0x4209b8,0x420c3d,0x42c8f0,0x4f142c,0x4fd670,0x501670) if rd else
        (0x4103f4,0x41b890,0x41bb93,0x42b4b4,0x48aaac,0x495d50,0x499d50))
    u.mem_write(exception,b'\xc3')
    call(init,512)
    put(world+0x750,'H',256)
    put(depth,'I',12)
    from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP
    import math
    orders={}
    def traversal(distance,dy):
        if (distance,dy) not in orders:
            stack,stop,cam=0x1050000,0x1060000,actor+0x4000
            put(cam,'iiih',10496-distance,-501,10496+dy,(round(math.degrees(math.atan2(-dy,distance)))+270)%360)
            put(stack,'IIII',stop,world,cam,cam+256)
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(scene,done,count=4000000)
            assert u.reg_read(UC_X86_REG_EIP)==done
            length=read(size,'I')
            assert 0<length<=4096
            orders[distance,dy]={c:i for i,c in enumerate(struct.unpack('<'+'I'*length,u.mem_read(cells,length*4)))}
        return orders[distance,dy]
    # Execute the type 9 scene path including allocation, getter and queue insertion.
    # Use the same heading as the cell traversal.
    from unicorn.x86_const import UC_X86_REG_EBP, UC_X86_REG_EBX
    count=0x4fa72c if rd else 0x493dac
    obj=actor+0x5000
    stack,stop=0x1050000,0x1060000
    u.mem_write(0x435394 if rd else 0x431b68,b"\xc3")
    if not rd: put(0x49aa2c,"I",obj+0x800)
    put(0x43a030 if rd else 0x4356e4,"h",8192)
    put(0x43a18c if rd else 0x435498,"h",0)
    def camera(distance,dy):
        put(stack,'IIIhh',stop,0,128,640,480)
        put(stack+32,'hhiiih',26 if rd else 8,0,10496-distance,-501,10496+dy,(round(math.degrees(math.atan2(-dy,distance)))+270)%360)
        for fn in ((0x429850,0x4243a4) if rd else (0x40a940,0x40d8b0)):
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(fn,stop,count=200000)
            assert u.reg_read(UC_X86_REG_EIP)==stop
    u.mem_write(0x435120 if rd else 0x431988,b"\xa1"+struct.pack("<I",obj+0x804)+b"\xc3")
    def submit():
        first=read(count,"I")
        target=obj+128*first
        put(obj+0x804,'I',target)
        u.reg_write(UC_X86_REG_EBX,actor)
        u.reg_write(UC_X86_REG_EBP,stack+0x500)
        u.reg_write(UC_X86_REG_ESP,stack)
        start,end=(0x422042,0x4222bb) if rd else (0x41d008,0x41d2e9)
        if mode == "--skull-chase":
            # The getter has committed its movement, attack and clip. Stop before
            # allocating a billboard, which can be off screen during an overtake.
            end = 0x4220ea if rd else 0x41d0b0
            u.emu_start(start,end,count=200000)
            assert u.reg_read(UC_X86_REG_EIP)==end
            return
        u.emu_start(start,end,count=200000)
        assert u.reg_read(UC_X86_REG_EIP)==end
        assert read(count,"I")==first+1 and read(count+4+4*first,"I")==target
        # Queue Z is negated at the top edge of these 100-unit sprites.
        return ((read(target+0x49,"I")-actor-sprites)//32,read(target+6,"i"),
                read(target+14,"i"),-read(target+10,"i")-100)
    if mode == "--skull-chase":
        from trace_skull import compare as chase
        return chase(rd,u,put,read,call,submit,camera,traversal,actor,player,moving,terrain,
                     pos,idle,walk,melee,ranged,schedule,head,count)
    if mode == "--route-crossing":
        from trace_route_crossing import compare as crossing
        return crossing(stand, rd, u, put, read, call, submit, world, player, actor, moving, terrain,
                        blank, wall, pos, walk, scene, done, depth, cells, size, count, schedule, head, stack, stop)
    cases,expected,labels=[],[],[]
    floor_map=0x4f70a0 if rd else 0x490720
    ledge=blank+0x800
    put(world+0x30e+37*4,"I",ledge)
    put(ledge+0x74+rd,"h",4096)
    put(ledge+0x1b,"H",16)
    landings=[]
    shots,sounds,wakes=[],[],[]
    death_audio=[]
    voice_order=[]
    rejected=0
    if volley:
        from unicorn import UC_HOOK_CODE
        # Keep the native shot debit and reload. Supply a persistent flight
        # to the constructor tail, preserving its insertion into the ring.
        event=read((0x439c88 if rd else 0x43686c)+0x24,'I')
        tail,fly,sound=(0x4131fe,0x41322c,0x40fb88) if rd else (0x42161e,0x42164c,0x41dd68)
        def launch(cpu,address,size,data):
            node=blank+0x1000+len(shots)*256
            assert node<blank+0xf000
            if pressure or hostile: u.mem_write(node,bytes(256))
            put(node,'III',0,4,node+(192 if hostile else 128))
            put(blank+0x900,'I',node)
            shots.append(tick_index[0])
        def sample(cpu,address,size,data):
            owner=read(cpu.reg_read(UC_X86_REG_ESP)+4,'I')
            if door_death and owner-actor in (0x200,0x600,0x800,0xa00):
                voice_order.append((tick_index[0],{0x200:1,0x600:2,0x800:2,0xa00:3}[owner-actor]))
            if fatal and owner==actor+0xa00:
                death_audio.append((tick_index[0],"death"))
            if owner==actor+0x200:
                wakes.append(tick_index[0])
            if owner in (actor+0x600,actor+0x800):
                sounds.append(tick_index[0])
        if pressure or hostile:
            from unicorn.x86_const import UC_X86_REG_EAX
            # Exercise the native allocation failure before aim and spread.
            # The hostile run retains flight callbacks and supplies clone storage.
            allocate,clone,indices=((0x416524,0x412f78,0x439b84) if rd else
                                    (0x41133c,0x421314,0x436378))
            attempts=[]
            angles=[]
            def make(cpu,address,size,data):
                launch(cpu,address,size,data)
                node=read(blank+0x900,"I")
                if hostile:
                    put(node+0x18,"H",8)
                    put(node+pos+24,"i",-150)
                    put(node+0x7c+rd,"hh",3,1)
                    put(node+0x68+rd,"II",clip,voice)
                    put(node+0x8d+rd,"II",clip,clip)
                else: put(node+0x68+rd,"I",clips)
                cpu.reg_write(UC_X86_REG_EAX,node)
            def capture(cpu,address,size,data):
                node=read(blank+0x900,"I")
                angles.append((tick_index[0],read(node+pos+12,"h"),read(node+pos+18,"h")))
            u.mem_write(clone,b'\xc3')
            u.hook_add(UC_HOOK_CODE,make,begin=clone,end=clone)
            u.hook_add(UC_HOOK_CODE,capture,begin=tail,end=tail)
            u.hook_add(UC_HOOK_CODE,lambda *_:attempts.append(tick_index[0]),begin=allocate,end=allocate)
        else:
            u.hook_add(UC_HOOK_CODE,launch,begin=event,end=event)
            u.mem_write(event,b'\x55\x51\x53\x56\x8b\x1d'+struct.pack('<I',blank+0x900)+
                    b'\xb8'+struct.pack('<I',tail)+b'\xff\xe0')
        if not retire and not hostile: u.mem_write(fly,b'\xc3')
        u.hook_add(UC_HOOK_CODE,sample,begin=sound,end=sound)
        if fatal:
            def cancel(cpu,address,size,data):
                state=read(cpu.reg_read(UC_X86_REG_ESP)+4,'I')
                death_audio.append((tick_index[0],state-actor))
                if door_death and state==actor+0x600:
                    voice_order.append((tick_index[0],4))
            stop_voice=0x40fbc8 if rd else 0x41dda8
            u.hook_add(UC_HOOK_CODE,cancel,begin=stop_voice,end=stop_voice)
    tick_index=[0]
    if door_attack:
        put(blank+0x14,"I",blank+0x600)
        noop=blank+0x800
        u.mem_write(noop,b"\xc3")
        put(blank+0x620,"I",noop)
        if retire or hostile:
            # Shared clip and sound doubles for both injected and enemy flights.
            effect_node=actor+0x8000
            clip,images,voice=effect_node+512,effect_node+640,effect_node+768
            put(clip,"hhhhI",0,3,3,0,clip+32)
            for i,ms in enumerate((41,82,41)):
                put(clip+32+i*10,"hhhI",ms,0,0,images+i*16)
                put(images+i*16,"hh",100,300)
            put(voice,"I",voice+64)
            put(voice+76,"I",noop)
            put(voice+84,"I",noop)
            if not rd: u.mem_write(0x40a7a4,b"\xc3")
            def inject(offset=0,height=100):
                node=effect_node
                u.mem_write(node,bytes(512))
                put(node,"III",0,4,node+256)
                put(node+0x18,"H",8)
                put(node+0x1b,"H",0x1000)
                put(node+pos,"iii",2304,1,2304)
                put(node+pos+24,"i",-12)
                if door_flight:
                    put(node+pos,"iii",9984,-height,10090-offset)
                    put(node+pos+24,"i",-150)
                    put(node+0x7c+rd,"hh",*((20,10) if door_death else (3,1)))
                put(node+0x64+rd,"IIIhh",images+16,clip,voice,1,82)
                put(node+0x89+rd,"III",player,clip,clip)
                put(world+0x30e+64*4,"I",node)
                put(world+0x752,"H",1)
                call(registration,node,fly,0,0,41)
        visits=[0]
        wrapper=0x415cc4 if rd else 0x423d7c
        def visit(*_):
            visits[0]+=1
        u.hook_add(UC_HOOK_CODE,visit,begin=wrapper,end=wrapper)
        registrations=[]
        def registered(cpu,address,size,data):
            owner=read(cpu.reg_read(UC_X86_REG_ESP)+4,'I')
            if retire and owner!=effect_node and read(cpu.reg_read(UC_X86_REG_ESP)+8,"I")==fly:
                put(cpu.reg_read(UC_X86_REG_ESP)+8,"I",noop)
            if owner in (wall,actor+0x800,actor+0x600):
                registrations.append(((tick_index[0],visits[0]),owner==wall))
        registration=0x40e2bc if rd else 0x427c8d
        u.hook_add(UC_HOOK_CODE,registered,begin=registration,end=registration)
        overlaps=[]
    if interrupt:
        register,remove,damage,activate,kills=(
            (0x40e2bc,0x40e374,0x415c40,0x410668,0x439c02) if rd else
            (0x427c8d,0x427d42,0x423cf8,0x41ea3c,0x43649e))
        source,plate_obj=player+0x1000,player+0x2000
        if door_attack:
            if door_flight:
                contacts=[]
                followups=[]
                def on_damage(cpu,address,size,data):
                    # X=9984 is at the centre of column 19 even for RD's
                    # four extra probes. Record the actor column before damage.
                    if after and tick_index[0]>=32:
                        return
                    assert read(moving+20*64+19,'B')==33
                    contacts.append((read(actor+pos,'i')//512, -read(effect_node+pos+4,'i')))
                u.hook_add(UC_HOOK_CODE,on_damage,begin=damage,end=damage)
            # Keep the player callback and floor dispatch in the native ring.
            player_step=0x412cc4 if rd else 0x421048
            put(0x4d09fc if rd else 0x499d54,"I",player)
            u.mem_write(0x404a24 if rd else 0x408944,bytes.fromhex("31c0c3"))
            if after:
                def collect(key,x):
                    put(key+0x14,"I",0x439e5c if rd else 0x436ac4)
                    put(key+0x6c+rd,"I",voice)
                    put(player+0xd0+rd,"I",key)
                    put(player+0x118+rd,"H",2)
                    put(key+0xab+rd,"H",2)
                    put(0x4d0c0c if rd else 0x499e04,"I",key)
                    for addr in ((0x404ac8,0x404ae4,0x404a48) if rd else (0x4089dc,0x4089f8,0x40895c)):
                        u.mem_write(addr,b"\xc3")
                    playing=voice+128 if rd else 0x40a830
                    prior=bytes(u.mem_read(playing,6))
                    u.mem_write(playing,bytes.fromhex("b8 01 00 00 00 c3"))
                    put(voice+64+0x1c,"I",playing)
                    saved=bytes(u.mem_read(player+pos,12))
                    put(player+pos,"iii",x*512+256,-501,10496)
                    put(stack,"II",stop,player)
                    u.reg_write(UC_X86_REG_ESP,stack)
                    end=0x412de3 if rd else 0x421152
                    hook=u.hook_add(UC_HOOK_CODE,lambda cpu,*_:cpu.emu_stop(),begin=end,end=end)
                    u.ctl_remove_cache(player_step,end+32)
                    u.emu_start(player_step,end,count=200000)
                    u.hook_del(hook)
                    assert u.reg_read(UC_X86_REG_EIP)==end
                    assert read(player+0x92+rd,"H")==6 and read(terrain+20*64+x,"B")==32
                    u.mem_write(player+pos,saved)
                    u.mem_write(playing,prior)
            for code in (65,67):
                tile=plate_obj+(code-65)*0x200
                put(world+0x30e+code*4,"I",tile)
                put(tile+0x14,"IHB",tile+0x200,13,code)
                put(tile+0x1b,"H",16)
                put(tile+0x74+rd,"h",1024)
                put(tile+0x23c,"I",activate)
        put(source+0x7c+rd,'h',10 if fatal else 3)
        # A player shot arrives at the head of the same queue. Execute the
        # original type 9 hit method, then retire the flight in this visit.
        u.mem_write(source+512,struct.pack('<BIBIBIBI',0x68,source,0x68,source+256,
                     0x68,actor,0xb8,damage)+b'\xff\xd0\x83\xc4\x0c\xb8'+struct.pack('<I',remove)+b'\xff\xe0')
    def probe(distance,dy,heading,radius,blocked,ticks,mobile=0,hidden=0,drop=0,platform=False,series=None):
        nonlocal rejected
        if pressure or hostile:
            attempts.clear()
            angles.clear()
            put(indices,'II',0,0)
            put(world+0x752,"H",0)
            for i in range(256):
                if i not in range(32,38): put(world+0x30e+4*i,"I",0 if hostile else blank)
        put(floor_map+20*64+20,"B",37 if platform else 32)
        put(ledge+0x1f,"h",drop)
        u.mem_write(moving,empty_layer)
        if door_death: u.mem_write(terrain,b" "*4096)
        u.mem_write(actor,bytes(0x1000))
        put(head-8,'III',0,0,0)
        put(actor,'III',0,8,actor+0x100)
        put(actor+8,'I',actor+0x180)
        for k,table in enumerate((idle,walk,melee,ranged)):
            state=actor+0x200+k*0x200
            put(state,'III',0,8,state+0x100)
            put(state+0x14,'I',table)
            put(state+0x1c,'I',clips+512*(k>=2))
            put(state+0x34,'I',actor)
        put(actor+0x2c+rd,'I',actor+0x200)
        put(actor+0x118+rd,'III',actor+0x400,actor+0x600,actor+0x800)
        put(actor+0x1b,'hh',8,2)
        put(actor+pos,'iiih',10496,-470-drop,10496,heading)
        put(actor+0x13c+rd,'i',radius)
        put(actor+0xfc+rd,'h',int(not mobile))
        put(actor+pos+20,'i',40 if mobile else 0)
        put(actor+pos+32,'i',238)
        put(actor+0x1f,'h',470)
        put(actor+0xb8+rd,'B',33)
        put(actor+0x110+rd,'hh',3,3)
        put(actor+0x12e+rd,'h',10)
        put(actor+0x132+rd,'h',2 if mobile and not platform else 0)
        if volley:
            burst,reload,trigger,cover,visible=series[:5]
            put(actor+0x132+rd,'hhhi',burst,reload,0,24*reload)
            put(actor+0xf8+rd,'h',trigger)
            put(actor+pos+20,'i',20 if mobile else 0)
            if interrupt:
                strike,plate=series[5:7]
                put(actor+0x114+rd,'I',actor+0x200)
                put(actor+0x130+rd,'h',10)
                u.mem_write(actor+0xc0+rd,bytes(u.mem_read(actor+pos,52)))
                put(kills,'H',0)
                if fatal:
                    death=actor+0xa00
                    # Installed death clips lack directional variants. Keep
                    # the ranged control directional to exercise the getter.
                    if burst!=1:
                        put(clips+1024,"HHH",0,3,3)
                    put(death,'III',0,4,death+0x100)
                    put(death+0x14,'I',0x439c18 if rd else 0x4367a8)
                    put(death+0x1c,'I',clips+1024)
                    put(death+0x34,'I',actor)
                    put(actor+0x128+rd,'I',death)
                    put(actor+0x10f+rd,'B',66)
                    key=blank+0xa00
                    put(world+0x30e+66*4,"I",key)
                    if after:
                        put(key+0x14,"I",0x439e5c if rd else 0x436ac4)
                        put(key+0x64+rd,"I",actor+sprites)
                        put(key+0x1d,"h",2)
                    put(key+0x18,"H",3)
                    put(key+0x1b,"H",16)
                    put(key+0x74+rd,"HH",10,2)
                    put(terrain+20*64+20,"B",32)
                for node in (actor,actor+0x400,actor+0x600,actor+0x800):
                    put(node+4,'I',4)
            if pressure or hostile:
                put(actor+0xb4+rd,'I',90)
                put(actor+0xbe+rd,'h',598)
                put(actor+0x169+rd,'B',38)
                put(player+0x1f,'h',501)
            shots.clear()
            sounds.clear()
            wakes.clear()
            death_audio.clear()
            voice_order.clear()
        put(actor+0x440,'ih',1,heading)
        put(player+pos,'iii',10496-distance,-501,10496+dy)
        cell=((10496+dy)//512)*64+(10496-distance)//512
        put(moving+cell,'B',34)
        put(terrain+20*64+19,'B',32 if mobile and not volley else 35)
        put(wall+0x1b,'H',0 if blocked else 16)
        put(actor+0x14,"IH",0x439c88 if rd else 0x43686c,9)
        if door_attack:
            # One persistent player node. Keep the actual monster door
            # wrapper and both timers, stubbing only audio and player motion.
            registrations.clear()
            put(player,"III",0,4,player+0x200)
            if hostile:
                put(player+pos+12,"h",270)
                put(player+pos+32,"i",238)
                put(player+0xb8+rd,"B",34)
                put(player+0x7e+rd,"hhh",100,0,100)
                put(player+0xc4+rd,"I",voice)
                u.mem_write(0x404a24 if rd else 0x408944,bytes.fromhex("31c0c3"))
            if interrupt:
                put(player+0x1f,"h",501)
                put(player+pos+32,"i",238)
                put(player+0xb8+rd,"B",34)
                put(player+0x7e+rd,"hhh",100,0,100)
                for tile in (plate_obj,plate_obj+0x400): put(tile+0x94+rd,"BB",33,0)
            call(registration,player,player_step if interrupt else noop,0,0,41)
            if retire: put(world+0x752,"H",0)
            u.mem_write(wall,bytes(0x900))
            put(wall,"III",0,8,wall+0x800)
            put(wall+0x14,"IHB",0x439cb0 if rd else 0x4368a0,7,35)
            if hostile:
                side=blank+0xa00
                put(world+0x30e+38*4,"I",side)
                put(side+0x14,"IHB",0x439e38 if rd else 0x436a94,4,38)
                for y in range(14,27):
                    if y!=20: put(terrain+y*64+19,"B",38 if series[6] else 32)
            put(wall+0x1b,"H",series[5] if hostile else 74)
            put(wall+0x74+rd,"B",2)
            put(wall+0x7f+rd,"HH",4,visible)
            put(wall+0x89+rd,"iH",2000,64)
            if rd:
                put(wall+0x6d,"I",wall+0x300)
                put(wall+0x300,"I",wall+0x400)
                put(wall+0x410,"II",wall+0x500,wall+0x500)
                u.mem_write(wall+0x500,b"\xc3")
        camera(distance,dy)
        order=traversal(distance,dy)
        start=len(labels)
        for tick in range(ticks):
            if volley:
                tick_index[0]=tick
                if pressure and tick>=series[5] and (tick-series[5])%series[6]==0:
                    put(world+0x30e+4*(255-tick),'I',0)
                if door_attack:
                    if after and tick==32:
                        x=bytes(u.mem_read(terrain+20*64,64)).find(b"B")
                        if x>=0:
                            assert not read(world+0x752,"H")
                            old=read(moving+20*64+19,"B")==33
                            if trigger: collect(key,x)
                            followups.append((x,old,bool(trigger),read(actor+0x12e+rd,"h"),len(expected)))
                            inject(0,100)
                    if retire and tick==series[5]: inject(*series[7:])
                    put(player+0x92+rd,"H",4 if tick>=cover else 0)
                else:
                    put(wall+0x1b,'H',0 if cover<=tick<visible else 8)
                if interrupt:
                    if door_attack:
                        put(floor_map+cell,"B",65 if tick==plate else 67 if tick==plate+5 else 32)
                    elif plate>=0 and tick in (plate,plate+5):
                        put(plate_obj+0x94+rd,'BB',33,0)
                        call(activate,plate_obj)
                        assert not read(plate_obj+0x94+rd,'B')
                    if not door_flight and tick==strike:
                        put(source,'III',0,4,source+128)
                        put(source+256,'I',0x40000)
                        call(register,source,source+512,0,0,41)
            if tick: call(schedule)
            previous=-1
            poses=[]
            put(count,'I',0)
            while not 0<tick<=hidden:
                if interrupt and door_attack:
                    # Activation can leave a second reference in the old cell.
                    # A visit can itself move the actor into a later cell.
                    layer=bytes(u.mem_read(moving,4096))
                    current=-1
                    alias=layer.find(b"!")
                    while alias>=0:
                        rank=order.get(alias,-1)
                        if rank>previous and (current<0 or rank<current): current=rank
                        alias=layer.find(b"!",alias+1)
                    if current<0: break
                    previous=current
                    poses.extend(submit())
                    continue
                cx,cy=read(actor+pos,'i')//512,read(actor+pos+8,'i')//512
                if fatal and read(moving+cy*64+cx,'B')!=33: break
                current=order[cy*64+cx]
                if previous>=current: break
                previous=current
                poses.extend(submit())
            state=read(actor+0x2c+rd,'I')
            angle=read(actor+pos+12,'h')
            if volley:
                expected.append((poses[0] if poses else -1,shots.count(tick),sounds.count(tick),
                                 read(actor+pos,'i'),read(actor+pos+8,'i'),angle))
                if door_attack:
                    expected[-1]+=(read(wall+0x70+rd,'h'),)
                    if hostile:
                        active=read(world+0x752,"H")
                        expected[-1]+=(read(player+0x7e+rd,"h"),active)
                        live=[]
                        for i in range(len(shots)):
                            node=blank+0x1000+i*256
                            if read(node+0x1b,"H") & 0x1000:
                                x,z,y=struct.unpack("<iii",u.mem_read(node+pos,12))
                                live.append((i+1,read(node+0x78+rd,"h"),(read(node+0x64+rd,"I")-images)//16,x,y,-z))
                        assert len(live)==active
                        expected[-1]+=tuple(v for row in live for v in row)
                    if retire:
                        active=read(world+0x752,"H")
                        expected[-1]+=(((read(effect_node+0x64+rd,"I")-images)//16 if active else -1),)
                        if door_flight:
                            if active:
                                x,z,y=struct.unpack("<iii",u.mem_read(effect_node+pos,12))
                                expected[-1]+=(read(effect_node+0x78+rd,"h"),x,y,-z)
                            else:
                                expected[-1]+=(-1,0,0,0)
                if interrupt:
                    expected[-1]+=(read(actor+0x12e+rd,'h'),read(kills,'H'),wakes.count(tick))
                    if door_attack: expected[-1]+=tuple(poses)
                    if door_death:
                        sequence=0
                        for t,code in voice_order:
                            if t==tick: sequence=10*sequence+code
                        aliases=bytes(u.mem_read(moving,4096))
                        image=(read(actor+0x64+rd,"I")-actor-sprites)//32
                        expected[-1]+=(sequence,aliases.count(b"!"),aliases.find(b"!"),aliases.rfind(b"!"),
                                       image,read(actor+pos+32,"i"))
                        if after:
                            layer=bytes(u.mem_read(terrain,4096))
                            expected[-1]+=(layer.count(b"B"),layer.find(b"B"),layer.rfind(b"B"))
                        row=bytes(u.mem_read(terrain+20*64,64))
                        assert row.count(b"B")<=1
                        expected[-1]+=(row.find(b"B"),)
                    elif fatal:
                        expected[-1]+=(int(read(terrain+20*64+20,'B')==66),)
                if pressure:
                    assert len(angles)==len(shots),(series,angles,shots,attempts)
                    fired=[v for t,*v in angles if t==tick]
                    expected[-1]+=(len(poses)//4,poses[-4],*tuple(x for v in fired for x in v))
                labels.append((series,distance,dy,mobile,tick,read(actor+0x136+rd,'h'),read(actor+0x138+rd,'i')))
                continue
            expected.append((angle,read(actor+pos,'i'),read(actor+pos+8,'i'),read(actor+pos+32,'i'),
                             (read(actor+0x64+rd,'I')-actor-sprites)//32,-read(actor+pos+4,"i")-470,*poses))
            labels.append((distance,dy,heading,radius,blocked,tick,drop,hex(state-actor)))

            if mobile and state==actor+0x800 and read(state+0x30,"h")>=1: break
        if pressure:
            rejected+=len(attempts)-len(shots)
            assert read(world+0x752,"H")==len(shots)
        if door_death:
            assert death_audio==[(t,event) for t,code in voice_order if code==3
                                 for event in ("death",0x600,0x800)],death_audio
        if fatal and not door_death:
            assert death_audio==[(strike,"death"),(strike,0x600),(strike,0x800)],death_audio
        if door_attack:
            doors={t for t,is_door in registrations if is_door}
            attacks={t for t,is_door in registrations if not is_door}
            overlaps.append((series,doors,attacks))
        if platform and any(row[5]==0 for row in expected[start:]):
            landings.append(drop)
        cases.append(f"{int(rd)} {distance} {dy} {heading} {radius} {blocked} {len(labels)-start} {mobile} {hidden} {drop} {int(platform)}")
        if volley:
            cases[-1]+=' '+' '.join(map(str,series))
        put(moving+cell,'B',32)
    if hostile:
        # Fake clone storage is recycled by the harness, outside the PE heap.
        u.mem_write(0x41657c if rd else 0x411394,bytes.fromhex("c3"))
        first=[]
        locked=bypass=0
        for burst,reload in ((1,0),(3,0),(3,1)):
            for trigger in range(3):
                for cover,door_mode,flags in ((0,0,64),(1,0,64),(4,1,64),(8,1,64),(4,0,72),(48,1,64),(0,1,64)):
                    for distance,dy in ((2048,0),(1900,429),(1024,0)):
                        corridor=int(door_mode and cover in (0,48))
                        probe(distance,dy,90,3072,0,48,1,series=(burst,reload,trigger,cover,door_mode,flags,corridor))
                        rows=expected[-48:]
                        if cover==48:
                            assert all(not row[6] and not row[1] and row[7]==100 for row in rows)
                            locked+=1
                        else:
                            damage=next(i for i,row in enumerate(rows) if row[7]<100)
                            if not any(row[6] for row in rows[:damage]):
                                assert not corridor
                                assert flags==72 or any(row[4]//512!=20 for row in rows[:damage]),(flags,dy,cover,damage)
                                bypass+=1
                            first.append(damage)
        assert locked==27 and len(first)==162
        print("first damage",min(first),max(first),"damaged",len(first),"locked",locked,"damage before first opening step",bypass,
              "impact frames",sum(sum(row[10::6]) for row in expected))
    elif pressure:
        for burst,reload in ((1,0),(3,0),(3,1)):
            for trigger in (0,1,2):
                for start,period in ((0,1),(10,9),(31,16),(55,7)):
                    for distance,dy,mobile in ((2048,0,1),(1900,429,1),(700,0,0),(700,-60,1)):
                        probe(distance,dy,90,3072,0,110,mobile,series=(burst,reload,trigger,0,0,start,period))
        assert rejected
        print("rejected launches",rejected)
    elif door_death:
        for cover,door_mode in ((0,0),(4,1),(8,1)):
            for trigger in (0,1,2):
                for plate in (9,12,16,19):
                    for delay in (1,2,3):
                        for offset in (0,64,65):
                            ticks=40 if after else 130 if cover==8 and plate==9 and delay==2 else 32
                            probe(2048,0,90,3072,0,ticks,1,series=(3,1,trigger,cover,door_mode,plate+delay,plate,offset,100))
    elif door_flight:
        for cover,door_mode in ((0,0),(4,1),(8,1)):
            for trigger in (0,1,2):
                for plate in (9,12,16,19):
                    for delay in (0,1,2):
                        for offset in (0,64,65):
                            for height in ((100,199,200) if trigger==1 else (100,)):
                                probe(2048,0,90,3072,0,32,1,series=(3,1,trigger,cover,door_mode,plate+delay,plate,offset,height))
    elif door_attack and interrupt:
        for burst,reload in ((1,0),(3,1)):
            for trigger in (0,1,2):
                for cover,door_mode in ((0,0),(4,1),(8,1)):
                    for strike in (3,5,7,8,13,16):
                        for delay in (-1,0,1):
                            probe(2048,0,90,3072,0,40,1,series=(burst,reload,trigger,cover,door_mode,strike,strike+delay))
    elif fatal:
        for burst,reload in ((1,0),(3,1),(0,0)):
            for trigger in ((0,1,2) if burst else (0,)):
                for strike in (3,4,5,6,7,9,13,16):
                    for delay in (-1,1,2,3,4,6):
                        plate=strike+delay if delay>0 else -1
                        probe(2048 if burst else 700,0,90,3072,0,40,1,series=(burst,reload,trigger,0,0,strike,plate))
    elif interrupt:
        for burst,reload in ((1,0),(3,0),(3,1)):
            for trigger in (0,1,2):
                for strike in (3,4,5,6,7,9,13,16):
                    for plate in (-1,strike+1):
                        probe(2048,0,90,3072,0,40,1,series=(burst,reload,trigger,0,0,strike,plate))
        for mobile in (0,1):
            for strike in (3,4,5,6,7,9,13,16):
                for plate in (-1,strike+1):
                    probe(700,0,90,3072,0,40,mobile,series=(0,0,0,0,0,strike,plate))
    if cycle:
        for distance,dy,heading in ((700,0,90),(600,0,90),(550,0,90),(500,0,90)):
            probe(distance,dy,heading,3072,0,96,1,series=(0,0,0,0,0))
    elif volley and not interrupt and not pressure and not hostile:
        for burst in (1,3):
            for reload in (0,1,2):
                for trigger in (0,1,2):
                    settings=((0,0),(1,0),(4,1),(8,1)) if door_attack else ((0,0),(4,16),(15,29),(30,70))
                    for cover,visible in settings:
                        if retire:
                            for start in (1,2,7,8):
                                probe(2048,0,90,3072,0,32,1,series=(burst,reload,trigger,cover,visible,start))
                        else:
                            probe(2048,0,90,3072,0,110,1,series=(burst,reload,trigger,cover,visible))
    if volley:
        if door_attack:
            same_visit=sum(len(d&a) for _,d,a in overlaps)
            same_tick=sum(len({x for x,_ in d}&{x for x,_ in a}) for _,d,a in overlaps)
            if not door_flight and not hostile: assert (same_visit,same_tick)==((14,133) if interrupt else (4,64) if retire else (2,16))
            assert any(e[6]==13 for e in expected)
            print("same walk callback",same_visit,"same tick",same_tick)
        rows=subprocess.check_output([stand,mode],input="\n".join(cases)+"\n",text=True)
        actual=[tuple(map(int,r.split())) for r in rows.splitlines()]
        assert len(actual)==len(labels)
        bad=[(k,e,a) for k,e,a in zip(labels,expected,actual) if e!=a]
        assert len(labels)==VOLLEY_TICKS[mode] and any(e[1] for e in expected) and any(e[2] for e in expected)
        if cycle:
            for first in range(0,len(expected),96):
                group=expected[first:first+96]
                launches=[i for i,e in enumerate(group) if e[1]]
                assert launches==list(range(11 if rd else 15,96,10 if rd else 17))
                assert [i for i,e in enumerate(group) if e[2]]==[1]
                assert {e[0] for e in group[1:]}==set(range(24,34 if rd else 30))
        if door_death:
            from collections import Counter
            drops=Counter(e[-1] for e,l in zip(expected,labels) if l[4]==31)
            print("contacts",Counter(contacts),"drops",drops)
            voice=-10 if after else -7
            assert sum(e[voice:voice+2]==(341,2) for e in expected)==54
            assert drops==({-1:210,19:72,20:42} if rd else {-1:264,19:36,20:24})
            assert Counter(contacts)==({(20,100):189,(19,100):126} if rd else {(20,100):216,(19,100):90})
            if after:
                print("followups",Counter(f[:4] for f in followups))
                assert len(followups)==(114 if rd else 60)
                assert sum(old and hp==0 for _,old,_,hp,_ in followups)==(6 if rd else 3)
                assert sum(collected for _,_,collected,_,_ in followups)==(76 if rd else 40)
                for _,old,collected,hp,index in followups:
                    if not hp:
                        assert all(row[8]==0 for row in expected[index:index+5])
                        assert expected[index+4][10]>10752
                    if collected:
                        assert expected[index][-1]==-1
            else: assert any(e[-1]==19 and e[6]==13 and l[4]==129 for e,l in zip(expected,labels))
        elif door_flight:
            from collections import Counter
            print("contacts by column and height",Counter(contacts))
            alias_hits=49 if rd else 64
            assert Counter(contacts)=={(20,100):3*alias_hits,(20,199):alias_hits,
                                       (19,100):3*(90-alias_hits),(19,199):90-alias_hits}
        elif interrupt and door_attack:
            duplicate=sum(len(e)>14 for e in expected)
            at_hit=[expected[i+labels[i][0][5]][7] for i in range(0,len(expected),40)]
            print("multiple poses",duplicate,"HP on impact",at_hit.count(7),at_hit.count(10))
            assert duplicate==(1105 if rd else 1487) and at_hit.count(7)==216 and at_hit.count(10)==108 and any(e[8] for e in expected)
        if interrupt and not door_attack:
            assert all(expected[i+labels[i][0][5]][6]==(0 if fatal else 7) for i in range(0,len(expected),40))
            assert any(e[7] for e in expected) and any(e[8] for e in expected)
        if fatal and not door_death:
            for i in range(0,len(expected),40):
                series=labels[i][0]
                strike,plate=series[-2:]
                assert not expected[i+strike][-1]
                assert bool(expected[i+39][-1])==(plate<0 or plate-strike>3)
            print("death sound and attack stops",len(expected)//40,"key drops",
                  sum(row[-1] for row in expected[39::40]))
        if bad:
            print("differences by field",[sum(e[i:i+1]!=a[i:i+1] for k,e,a in bad) for i in range(len(expected[0]))])
        print("RD" if rd else "Smuta",len(labels),"volley ticks",sum(e[1] for e in expected),"shots",
              sum(e[2] for e in expected),"attack sounds",len(bad),"differences",bad[:3])
        return len(bad)
    if descent:
        # Count actual zero-speed movement callbacks after the last forward
        # command. A turn in place before the first move is different.
        from unicorn import UC_HOOK_CODE
        stopped=[]
        def record(cpu,address,size,data):
            sp=cpu.reg_read(UC_X86_REG_ESP)
            if read(sp+8,"h")==0:
                stopped.append((read(actor+pos+4,"i"),read(actor+0xb0+rd,"I")))
        movement=0x410f70 if rd else 0x41f354
        u.hook_add(UC_HOOK_CODE,record,None,movement,movement)
        for h in range(360):
            for drop in (768,2304):
                probe(2048,0,h,3072,0,9,1,0,drop)
        for h in range(0,360,5):
            probe(768,0,h,1024,0,9,1,0,768)
        for h in range(0,360,5):
            for drop in (128,384,768):
                probe(2048,0,h,3072,0,13,1,0,drop,True)
        print("landed after walking off platform", {d:landings.count(d) for d in (128,384,768)})
        assert set(landings)=={128,384,768}
        assert any(z < -470 for z,_ in stopped)
        assert all(command & 16 for _,command in stopped)
        print("zero speed",len(stopped),"above floor",sum(z < -470 for z,_ in stopped))
    else:
        for h in range(360):
            probe(1536,0,h,2048,1,7)
            probe(768,0,h,1024,0,19)
            for dy in (-769,-373,373,769):
                probe(1536,dy,h,2048,1,7)
            for dy in (-768,0,768):
                probe(2048,dy,h,3072,0,9,1)
            probe(2048,0,h,3072,0,9,1,6)
    rows=subprocess.check_output([stand,"--actor-frames"],input="\n".join(cases)+"\n",text=True)
    actual=[tuple(map(int,r.split())) for r in rows.splitlines()]
    assert len(actual)==len(labels)
    bad=[(k,e,a) for k,e,a in zip(labels,expected,actual) if e!=a]
    from collections import Counter
    counts=Counter(k[-1] for k in labels)
    assert all(counts[k] for k in ("0x400","0x600","0x800"))
    visits=Counter((len(r)-6)//4 for r in expected)
    if not descent: assert visits[0]==2160 and visits[2]>0
    print("walk/melee/ranged",counts,"poses per tick",visits)
    print("RD" if rd else "Smuta",len(labels),"sprite ticks",len(bad),"mismatches",bad[:5])
    return len(bad)


