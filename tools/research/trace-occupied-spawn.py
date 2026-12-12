"""Replay occupied spawn cells from check-campaign through the original PE callbacks."""
import csv
import hashlib
from pathlib import Path
import runpy
import struct
import sys
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_EDI,
                               UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP)

maps = runpy.run_path(str(Path(__file__).with_name("check-campaign-paths.py")))
cases = (("smuta", 1, 195, 241), ("smuta", 7, 130, 249), ("rd", 5, 152, 156))


def replay(game, level, symbol, blocker, source, rows):
    rd = game == "rd"
    exe = next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    defs, grid, floor = maps["decode"](source, not rd)
    plates = [s for s in set(floor) if defs[s][1] == b"13" and symbol in b"".join(defs[s][13:])]
    assert len(plates) == 1 and grid.count(symbol) == 1
    cell = grid.index(symbol)
    hp = -int(defs[symbol][13])
    assert hp > 0 and rows and rows[0][6] == blocker
    image = pefile.PE(str(exe)).get_memory_mapped_image()
    cpu = Uc(UC_ARCH_X86, UC_MODE_32)
    cpu.mem_map(0x400000, (len(image)+4095) & ~4095)
    cpu.mem_write(0x400000, image)
    world, plate, actor, idle, stack, stop = 0x1000000, 0x1010000, 0x1020000, 0x1030000, 0x1040000, 0x1050000
    cpu.mem_map(world, 0x70000)
    ptr, moving, activate, schedule, count, kills, lookup, getter, skip = (
        (0x4f1434, 0x4f4e98, 0x410668, 0x40e3dc, 0x4399a4, 0x439c02, 0x422033, 0x42205f, 0x4222bb)
        if rd else
        (0x48aab4, 0x48e518, 0x41ea3c, 0x427da7, 0x437630, 0x43649e, 0x41cff9, 0x41d025, 0x41d2e9))

    def put(addr, fmt, *values):
        cpu.mem_write(addr, struct.pack("<"+fmt, *values))

    def read(addr, fmt):
        return struct.unpack("<"+fmt, cpu.mem_read(addr, struct.calcsize("<"+fmt)))[0]

    def call(fn, arg=0):
        put(stack, "II", stop, arg)
        cpu.reg_write(UC_X86_REG_ESP, stack)
        cpu.emu_start(fn, stop, count=20000)
        assert cpu.reg_read(UC_X86_REG_EIP) == stop

    put(ptr, "I", world)
    put(world, "HHH", 64, 0, 64)
    put(world+0x74e, "H", 512)
    put(world+0x4b6c, "I", 64)
    put(count, "III", 0, 0, 0)
    put(kills, "H", 0)
    for code in {32, symbol, *(r[6] for r in rows)}:
        obj = actor if code == symbol else idle+0x400+code*32
        put(world+0x30e+4*code, "I", obj)
        put(obj+0x18, "H", 0 if code == 32 else 9)
        assert code == 32 or defs[code][1] == b"9"
    put(actor+0x2c+rd, "I", idle)
    put(actor+0x114+rd, "I", idle)
    put(actor+0xc0+rd, "iii", cell%64*512+256, 0, cell//64*512+256)
    put(actor+0xb8+rd, "B", symbol)
    put(actor+0x130+rd, "H", hp)
    # Isolate this member and omit the plate's unrelated door and sound.
    put(plate+0x94+rd, "BB", symbol, 0)
    put(moving+cell, "B", blocker)
    call(activate, plate)
    assert read(actor+0xf4+rd, "I") == 1 and read(plate+0x94+rd, "B") == 0
    assert read(moving+cell, "B") == blocker
    cpu.hook_add(UC_HOOK_CODE, lambda u, *_: u.emu_stop(), begin=getter, end=getter)
    visible_empty = 0
    previous = blocker
    for i, (_, frame, _, x, y, health, occupant, active, awake, timers, visible) in enumerate(rows):
        assert cell == 64*y+x and frame == rows[0][1]+i
        # Other actors' movements are input. Never overwrite the summoned actor.
        assert occupant != symbol and read(moving+cell, "B") == previous
        if occupant != previous:
            put(moving+cell, "B", occupant)
            previous = occupant
        call(schedule)
        if visible:
            cpu.reg_write(UC_X86_REG_ESI, world)
            cpu.reg_write(UC_X86_REG_EDI, cell)
            cpu.reg_write(UC_X86_REG_EBP, stack-0x1000)
            cpu.reg_write(UC_X86_REG_ESP, stack-0x2000)
            cpu.emu_start(lookup, skip, count=30)
            assert cpu.reg_read(UC_X86_REG_EIP) == (skip if occupant == 32 else getter)
            assert cpu.reg_read(UC_X86_REG_EBX) != actor
            visible_empty += occupant == 32
        assert read(actor+0x12e+rd, "H") == health == hp
        assert read(count, "I") == timers == 0 and not awake and not active
        assert read(actor+0x2c+rd, "I") == idle
    assert visible_empty and previous == 32
    # The consumed plate is inert. A distinct second plate increments the
    # kill counter for a mobile actor even though its first placement failed.
    call(activate, plate)
    assert read(kills, "H") == 0
    put(plate+0x200+0x94+rd, "BB", symbol, 0)
    call(activate, plate+0x200)
    assert read(kills, "H") == 1 and read(moving+cell, "B") == 32
    # Positive control: first placement into a free cell succeeds.
    put(actor+0xf4+rd, "I", 0)
    put(plate+0x94+rd, "BB", symbol, 0)
    call(activate, plate)
    assert read(moving+cell, "B") == symbol
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    print(game, level, symbol, "samples", len(rows), "visible after release", visible_empty)


if __name__ == "__main__":
    root = Path(sys.argv[1])
    sources = {(g, l): s for g, l, d, s in maps["scripts"](Path("build/windows/smuta"), Path("build/windows/rd")) if d == 1}
    for g, l, s, b in cases:
        with (root/(g+"-1")/"campaign-qa"/"occupied-follow.csv").open(newline="") as stream:
            reader = csv.reader(stream)
            next(reader)
            data = [tuple(map(int, row)) for row in reader if int(row[0]) == l and int(row[2]) == s]
        replay(g, l, s, b, sources[g, l], data)
