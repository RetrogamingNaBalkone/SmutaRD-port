"""Loaded by trace-enemy-pitch.py --pursuit with the verified PE and bearing table."""
import struct
import subprocess


def compare(rd,u,put,call,actor,player,moving,terrain,blank,wall,world,pos,exe):
    enter,animate,walk,door,damage,idle,change = (
        (0x414890,0x40fa70,0x4148d0,0x415cc4,0x415c40,0x414854,0x41020c) if rd else
        (0x422684,0x41dc50,0x4226c4,0x423d7c,0x423cf8,0x422648,0x41e5f0))
    state=actor+0x800
    marker=state+0x100
    clip=actor+0x500
    source=actor+0x600
    # Hold the first image, omit door activation in this open floor fixture.
    u.mem_write(animate,b'\xc3')
    u.mem_write(door,b'\xc3')
    u.mem_write(change,b'\xc6\x05'+struct.pack('<I',marker)+b'\x01\xc3')
    put(world+0x30e+36*4,'I',blank+0x400)
    for y in range(14,27):
        for x in range(14,27):
            if max(abs(x-20),abs(y-20))==6:
                put(terrain+y*64+x,'B',36)
    cases,expected,labels=[],[],[]
    floor_map=0x4f70a0 if rd else 0x490720
    put(blank+0x74+rd,'h',2048)
    put(wall+0x74+rd,'h',2048)
    put(wall+0x1b,'H',16)
    put(wall+0x1f,'h',128)
    def probe(heading,dy,patrol,hit,burst,last=0,corner=0,arrival=0):
        start_x=10496+corner
        put(floor_map+21*64+21,'B',35 if corner>0 else 32)
        put(floor_map+19*64+19,'B',35 if corner<0 else 32)
        u.mem_write(moving,b' '*4096)
        u.mem_write(actor,bytes(0x1000))
        put(player+pos,'iii',start_x-2048,-501,start_x+dy)
        put(moving+20*64+20,'B',33)
        put(moving+(start_x+dy)//512*64+16,'B',34)
        put(actor+pos,'iiihh',start_x,-470,start_x,heading,23)
        put(actor+pos+20,'i',40)
        put(actor+pos+32,'i',64)
        put(actor+0x1f,'h',470)
        put(actor+0xb8+rd,'B',33)
        put(actor+0x118+rd,'I',state)
        put(actor+0x110+rd,'hh',abs(patrol),abs(patrol))
        put(actor+0x12e+rd,'h',10)
        put(actor+0x132+rd,'h',burst)
        put(actor+0x13c+rd,'i',512 if hit==1 else 3072)
        put(state+0x34,'IIiih',actor,1,int(patrol<0),1,heading)
        put(state+0x1c,'I',clip)
        put(clip+2,'h',1 if last else 3)
        def strike():
            put(source+0x7c+rd,'h',3)
            put(marker+4,'I',0x40000)
            call(damage,actor,marker+4,source)
            assert not any(u.mem_read(marker+4,4))
        if hit==1:
            strike()
        call(idle,state)
        assert u.mem_read(marker,1)[0]
        call(enter,state)
        row=f"{int(rd)} {heading} {dy} {patrol} {hit} {burst} {last} {corner} {arrival}"
        put(marker,'B',0)
        start=len(expected)
        for tick in range(10):
            if arrival and tick==5:
                # The two verified transfers have the same postcondition.
                put(moving+(start_x+dy)//512*64+16,'B',32)
                px=x//512*512+256
                py=y//512*512+256
                put(player+pos,'iii',px,-501,py)
                put(player+0x1f,'h',501)
                put(player+pos+32,'i',238)
                put(player+0xb8+rd,'B',34)
                put(player+0xb0+rd,'I',0)
                put(moving+py//512*64+px//512,'B',34)
            if tick==hit and hit>1:
                strike()
            if tick:
                # The actor precedes the first animation callback. For a held
                # image and a single-image loop all later updates see zero.
                put(state+0x30,"h",-1 if tick==1 else 0)
                if arrival>2 and tick>=6:
                    # Player precedes the enemy. Use zero stride to
                    # isolate the layer writes on the key edge and release.
                    put(player+0x22+rd,'I',16 if tick==7 else 0)
                    call(0x410808 if rd else 0x41ebec,player)
                call(walk,state)
                if arrival and tick>=5 and not u.mem_read(marker,1)[0]:
                    # The display visits the 3x3 neighbourhood in row order.
                    for cy in range(py//512-1,py//512+2):
                        for cx in range(px//512-1,px//512+2):
                            if u.mem_read(moving+cy*64+cx,1)[0]==33 and not u.mem_read(marker,1)[0]:
                                call(walk,state)
            x,z,y,yaw=struct.unpack('<iiih',u.mem_read(actor+pos,14))
            hp=struct.unpack('<h',u.mem_read(actor+0x12e+rd,2))[0]
            attack=u.mem_read(marker,1)[0]
            labels.append((row,tick))
            expected.append((hp,yaw,x,y,-z,int(u.mem_read(moving+y//512*64+x//512,1)[0]==33),attack))
            if attack:
                break
        cases.append(f"{row} {len(expected)-start}")
    for heading in range(0,360,5):
        for dy in (0,768,-768):
            probe(heading,dy,3,0,0)
            probe(heading,dy,3,0,0,1)
    for heading in range(0,360,5):
        probe(heading,0,3,0,2)
    for patrol in (-3,3):
        for burst in (0,2):
            for heading in (0,45,75,90,120,180,270):
                probe(heading,768,patrol,1,burst)
                probe(heading,768,patrol,4,burst)
    for corner in (150,156,160,210,-150,-156,-160,-210):
        for heading in range(0,360,15):
            probe(heading,0,30,0,0,corner=corner)
    assert any(v[4]==598 for v in expected)
    for arrival in (1,2,3,4,5,6):
        for heading in range(0,360,15):
            for patrol in (-30,30):
                for dy in (0,-768,768):
                    probe(heading,dy,patrol,0,0,arrival=arrival)
    out=subprocess.check_output([exe,'--pursuit'],input='\n'.join(cases)+'\n',text=True)
    actual=[tuple(map(int,row.split())) for row in out.splitlines()]
    assert len(actual)==len(expected)
    bad=[(labels[i],a,b) for i,(a,b) in enumerate(zip(expected,actual)) if a!=b]
    print('RD' if rd else 'Smuta',len(expected),'pursuit samples,',sum(v[-1] for v in expected),'attack starts,',len(bad),'mismatches',bad[:4])
    return len(bad)
