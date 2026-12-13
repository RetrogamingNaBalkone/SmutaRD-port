"""Run moving level-one skulls through the PE actor scheduler and display getter."""
import subprocess
import sys
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP


def compare(rd, u, put, read, call, submit, camera, traversal, actor, player, moving, terrain,
            pos, idle, walk, melee, ranged, schedule, head, count):
    lines = subprocess.check_output([sys.argv[1], *sys.argv[3:], "--chase"], text=True).splitlines()
    start = next(k for k, s in enumerate(lines) if s.startswith(f"skull {int(rd)} "))
    height, speed, radius, heading, patrol, scale = map(int, lines[start].split()[2:])
    clips = actor + 0x6000
    for i in range(2):
        angle, length, total, *frames = map(int, lines[start+1+i].split()[1:])
        assert len(frames) == total*3 and total <= 100
        clip = clips + 0x800*i
        put(clip, 'HHHHI', angle, length, total, 0, clip+12)
        for j in range(total):
            ms, w, h = frames[j*3:j*3+3]
            sprite = clips + 0x1000 + (100*i+j)*32
            put(clip+12+j*10, 'HhhI', ms, 0, 0, sprite)
            put(sprite, 'hhh', w, h, 0)

    sound = 0x40fb88 if rd else 0x41dd68
    strike = 0x415664 if rd else 0x423718
    launches, calls = [], []
    def on_sound(cpu, address, size, data):
        if read(cpu.reg_read(UC_X86_REG_ESP)+4,'I') == actor+0x600:
            calls.append(tick)
    u.hook_add(UC_HOOK_CODE, on_sound, begin=sound, end=sound)
    u.hook_add(UC_HOOK_CODE, lambda *_: launches.append(tick), begin=strike, end=strike)
    put(terrain+20*64+19,'B',32)
    put(player+0x1f,'h',501)
    put(player+pos+32,'i',238)
    put(player+0xb8+rd,'B',34)
    empty = bytes(u.mem_read(moving,4096))
    mismatches = []
    ticks = attacks = shots = hits = 0
    for line in lines[start+3:]:
        if line.startswith("skull "):
            break
        if line.startswith("case "):
            dy, retreat = map(int, line.split()[1:])
            u.mem_write(moving, empty)
            u.mem_write(actor, bytes(0x1000))
            put(head-8,'III',0,0,0)
            # Both constructors pass 4, registration accepts at most three timers.
            put(actor,'III',0,4,actor+0x180)
            for k, table in enumerate((idle,walk,melee,ranged)):
                state = actor+0x200+k*0x200
                put(state,'III',0,4,state+0x100)
                put(state+0x14,'I',table)
                put(state+0x1c,'I',clips+0x800*(k>=2))
                put(state+0x34,'I',actor)
            put(actor+0x14,'IH',0x439c88 if rd else 0x43686c,9)
            put(actor+0x1b,'hhhh',8,scale,height,0)
            put(actor+0x2c+rd,'I',actor+0x200)
            put(actor+pos,'iiih',10496,-height,10496,heading)
            put(actor+pos+20,'i',speed)
            put(actor+pos+32,'i',238)
            put(actor+0xb8+rd,'B',33)
            put(actor+0x110+rd,'hh',patrol,patrol)
            put(actor+0x118+rd,'III',actor+0x400,actor+0x600,actor+0x800)
            put(actor+0x12e+rd,'h',10)
            put(actor+0x13c+rd,'i',radius)
            put(actor+0x440,'ih',1,heading)
            tick = 0
            cell = None
            launches.clear()
            calls.clear()
            continue
        d, x, y, yaw, attack, launch, damage, visits = map(int, line.split())
        if cell is not None:
            put(moving+cell,'B',32)
        cell = (10496+dy)//512*64 + (10496-d)//512
        put(moving+cell,'B',34)
        put(player+pos,'iii',10496-d,-501,10496+dy)
        camera(d,dy)
        order = traversal(d,dy)
        if tick:
            call(schedule)
        put(count,'I',0)
        passes = 0
        previous = -1
        while True:
            index = read(actor+pos+8,'i')//512*64 + read(actor+pos,'i')//512
            rank = order.get(index,-1)
            if rank <= previous:
                break
            previous = rank
            passes += 1
            submit()
        native = (read(actor+pos,'i'),read(actor+pos+8,'i'),read(actor+pos+12,'h'),
                  calls.count(tick),launches.count(tick),passes)
        port = (x,y,yaw,attack,launch,visits)
        if native != port:
            mismatches.append((dy,retreat,tick,native,port))
        attacks += attack
        shots += launch
        hits += damage > 0
        ticks += 1
        tick += 1
    assert ticks == 2400 and attacks and shots and hits
    print("RD" if rd else "Smuta",ticks,"ticks",attacks,"attacks",shots,"launches",hits,
          "port hits",len(mismatches),"mismatches",mismatches[:3])
    return len(mismatches)
