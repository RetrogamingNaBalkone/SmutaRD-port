"""Compare moving enemy visits on keyboard routes, then probe both cells with a single flight."""
from collections import Counter, defaultdict
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP
import struct


def load(root, rd, device):
    game = "rd" if rd else "smuta"
    path = Path(root)/f"{game}-{device}"/"campaign-qa"/"user-data"/game/"poses.txt"
    rows = [line.split() for line in path.read_text("cp1251").splitlines()]
    poses = defaultdict(list)
    voices = Counter()
    for tick, kind, *args in rows:
        if kind == "pose":
            poses[tick, args[0]].append(int(args[2]))
        if kind == "sound" and args[1] in ("1", "2", "3") and args[2] == "0":
            voices[tick, args[0], args[1]] += 1
    assert voices and max(voices.values()) == 1
    pairs = {key for key, cells in poses.items() if len(cells) > 1}
    assert all(len(poses[key]) == len(set(poses[key])) == 2 for key in pairs)
    audible = sum((tick, actor) in pairs for tick, actor, role in voices)
    expected = {("smuta", "keyboard"): (59, 109, 1), ("smuta", "twin"): (85, 139, 2),
                ("rd", "keyboard"): (35, 143, 0), ("rd", "twin"): (44, 139, 0)}
    assert (len(pairs), len(voices), audible) == expected[game, device]
    print(game, device, len(pairs), "double poses,", len(voices), "voice requests,", audible, "on pairs")
    return rows


def compare(root, rd, u, put, read, call, submit, world, player, actor, moving, terrain, blank,
            wall, pos, walk, scene, done, depth, cells, size, count, schedule, head, stack, stop):
    load(root, rd, "twin")
    rows = load(root, rd, "keyboard")
    tick, symbol, old, new, floor = (64, 62, 3849, 3850, 192) if rd else (60, 218, 3231, 3295, 768)
    sample = [line[1:] for line in rows if int(line[0]) == tick]
    def data(kind):
        return [list(map(int, row[1:])) for row in sample if row[0] == kind]
    assert not any(row[0] == "sound" and int(row[1]) == symbol for row in sample)
    patrol, final, eye, stride, scale, period, first, step, frames = data("actor")[0]
    sizes = {i: (w, h) for i, w, h in data("size")}
    expected = [p for p in data("pose") if p[0] == symbol]
    assert [p[2] for p in expected] == [old, new]
    previous = next(row for row in rows if row[:3] == [str(tick-1), "pose", str(symbol)])
    start_x, start_y, start_z, hp, contact, radius = map(int, previous[6:])
    assert start_z == floor and start_y//512*64+start_x//512 == old
    # Player sample at the actor tick (before the final partial movement).
    # The walk callback precedes the animation tick. Both display getters execute in PE.
    px, py, pz, yaw = (7336, 29934, 629, 0) if rd else (15103, 28028, 2057, 180)
    heading, turn, counter, phase = (241, 0, 16, 9) if rd else (293, 250, 28, 0)
    events = []
    damage, sound, fly, register = ((0x415c40, 0x40fb88, 0x41322c, 0x40e2bc) if rd else
                                    (0x423cf8, 0x41dd68, 0x42164c, 0x427c8d))
    for addr in (sound, damage, 0x415664 if rd else 0x423718, 0x4155e8 if rd else 0x42369c):
        u.hook_add(UC_HOOK_CODE, lambda cpu, pc, *_: events.append(pc), begin=addr, end=addr)
    u.mem_write(moving, b" "*4096)
    put(blank+0x1f, "h", floor)
    put(world+0x30e+symbol*4, "I", actor)
    put(moving+old, "B", symbol)
    put(moving+py//512*64+px//512, "B", 34)
    put(player+pos, "iiih", px, -pz, py, yaw)
    put(actor+0x14, "IHB", 0x439c88 if rd else 0x43686c, 9, symbol)
    put(actor+0x1b, "hhh", 8, scale, eye)
    put(actor+pos, "iiihh", start_x, -floor-eye, start_y, heading, 23)
    put(actor+pos+20, "i", stride)
    put(actor+pos+32, "i", radius)
    put(actor+0xa6+rd, "II", 250, turn)
    put(actor+0xb0+rd, "I", 16)
    put(actor+0xb8+rd, "B", symbol)
    put(actor+0x110+rd, "hh", counter, abs(period))
    put(actor+0x12e+rd, "h", hp)
    put(actor+0x138+rd, "i", -38 if rd else -36)
    put(actor+0x13c+rd, "i", 32000 if rd else 8000)
    state, clips, sprites = actor+0x400, actor+0x2000, actor+0x1000
    put(actor+0x2c+rd, "I", state)
    put(actor+0x118+rd, "I", state)
    put(state+0x14, "I", walk)
    put(state+0x1c, "I", clips)
    put(state+0x30, "hh", (contact-first) % frames, 0)
    put(state+0x34, "IIiih", actor, 1, int(period < 0), int(period >= 0), patrol)
    put(clips, "HHHHI", step, frames, len(sizes), 0, clips+12)
    for i, dimensions in sizes.items():
        sprite = sprites+i*32
        put(clips+12+i*10, "HhhI", 55, 0, 0, sprite)
        put(sprite, "hhh", *dimensions, 8)
    put(actor+0x64+rd, "I", sprites+(contact-first)*32)
    # The real map boundary controls which cell is visited first.
    _, limit, flags = next(row for row in sample if row[0] == "map")
    assert len(flags) == 4096
    put(depth, "I", int(limit))
    put(wall+0x1b, "H", 2)
    u.mem_write(terrain, bytes(32+int(f)*3 for f in flags))
    cam = actor+0x4000
    put(cam, "iiih", px, -pz, py, yaw)
    put(stack, "IIII", stop, world, cam, cam+256)
    u.reg_write(UC_X86_REG_ESP, stack)
    u.emu_start(scene, done, count=4000000)
    assert u.reg_read(UC_X86_REG_EIP) == done
    length = read(size, "I")
    order = struct.unpack("<"+"I"*length, u.mem_read(cells, length*4))
    put(stack, "IIIhh", stop, 0, 128, 640, 480)
    put(stack+32, "hhiiih", 26 if rd else 8, 0, px, -pz, py, yaw)
    for fn in ((0x429850, 0x4243a4) if rd else (0x40a940, 0x40d8b0)):
        u.reg_write(UC_X86_REG_ESP, stack)
        u.emu_start(fn, stop, count=200000)
        assert u.reg_read(UC_X86_REG_EIP) == stop
    put(state, "III", 0, 8, state+0x100)
    put(head-8, "III", 0, 0, 0)
    call(register, state, read(0x439b3c if rd else 0x4360f8, "I"), 0, 0, 41)
    call(read(walk+4, "I"), state)
    call(schedule)
    assert read(state+0x30, "h") == phase
    call(0x40e374 if rd else 0x427d42, state)
    put(count, "I", 0)
    actual = []
    for c in order:
        if read(moving+c, "B") == symbol:
            if rd:
                # The RD enemy is inside the scan but outside the camera at this angle.
                # Run its display getter without constructing a clipped scene object.
                call(0x415054, actor)
                image = (read(actor+0x65, "I")-sprites)//32
                x, y = read(actor+pos, "i"), read(actor+pos+8, "i")
            else:
                image, x, y, _ = submit()
            actual.append([c, first+image, x, y, -read(actor+pos+4, "i")-eye, read(actor+0x12e+rd, "h")])
    print("route frame", tick, "ranks", order.index(old), order.index(new), "poses", actual)
    assert actual == [p[2:8] for p in expected], expected
    assert not events and read(actor+pos+12, "h") == final
    assert read(moving+old, "B") == 32 and read(moving+new, "B") == symbol
    assert [first+(read(actor+0x64+rd, "I")-sprites)//32, read(actor+pos+32, "i")] == expected[-1][-2:]
    # One flight in an otherwise empty timer ring. Sound playback is stubbed.
    node = actor+0x8000
    clip, images, voice = node+512, node+640, node+768
    put(clip, "hhhhI", 0, 3, 3, 0, clip+32)
    for i, ms in enumerate((41, 82, 41)):
        put(clip+32+i*10, "hhhI", ms, 0, 0, images+i*16)
        put(images+i*16, "hh", 100, 300)
    noop = blank+0x800
    u.mem_write(noop, b"\xc3")
    put(blank+0x14, "I", blank+0x600)
    put(blank+0x620, "I", noop)
    put(voice, "I", voice+64)
    put(voice+76, "I", noop)
    put(voice+84, "I", noop)
    if not rd:
        u.mem_write(0x40a7a4, b"\xc3")
    put(node, "III", 0, 4, node+256)
    put(node+0x18, "H", 8)
    put(node+0x1b, "H", 0x1000)
    put(node+pos+24, "i", -150)
    put(node+0x7c+rd, "hh", 3, 1)
    put(node+0x64+rd, "IIIhh", images+16, clip, voice, 1, 82)
    put(node+0x89+rd, "III", player, clip, clip)
    put(world+0x30e+64*4, "I", node)
    put(world+0x752, "H", 1)
    call(register, node, fly, 0, 0, 41)
    snapshot = bytes(u.mem_read(world, 0x70000))
    ring = bytes(u.mem_read(head-8, 20))
    contacts = data("contact")
    top = sizes[actual[-1][1]-first][1]*scale
    assert len(contacts) == 10
    assert {(c, h) for c, h, *_ in contacts} == {
        (c, h) for c in (old, new) for h in (100, top-1, top, top+34, top+35)}
    for cell, height, health, impacts, airborne in contacts:
        u.mem_write(world, snapshot)
        u.mem_write(head-8, ring)
        events.clear()
        put(node+pos, "iii", cell%64*512+256, -floor-height, cell//64*512+140)
        call(schedule)
        hit = cell == new and height < top
        assert events == ([damage] if hit else []), (cell, height, events)
        assert read(actor+0x12e+rd, "h") == health == hp-3*hit
        assert read(node+0x78+rd, "h") == int(hit) == impacts
        assert airborne == 1-int(hit)
    print("height cutoff", top, "10 flight probes matched")
    return 0
