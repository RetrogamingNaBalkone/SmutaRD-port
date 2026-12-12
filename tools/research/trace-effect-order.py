"""Compare effect slot reuse and pre-sort render order with the two PE scene loops."""
import hashlib
from pathlib import Path
import struct
import runpy
import subprocess
import sys

import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_EBP,
                               UC_X86_REG_ESP, UC_X86_REG_ESI, UC_X86_REG_EIP)


def run(rd):
    exe = next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    image = pefile.PE(str(exe)).get_memory_mapped_image()
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0x400000, (len(image)+4095) & ~4095)
    u.mem_write(0x400000, image)
    world, pool, stack, stop = 0x1000000, 0x1010000, 0x1020000, 0x1030000
    u.mem_map(world, 0x40000)
    allocate, scan, visit, advance, done = (
        (0x416524, 0x4222de, 0x422329, 0x4224c1, 0x4224df) if rd else
        (0x41133c, 0x41d30c, 0x41d357, 0x41d523, 0x41d541))
    # Skip disposal of a retired clone, retaining the native free-slot search.
    u.mem_write(allocate+0x58, b"\xc3")
    def put(addr, fmt, *values):
        u.mem_write(addr, struct.pack("<"+fmt, *values))
    def call(start, end):
        put(stack, "II", stop, world)
        u.reg_write(UC_X86_REG_ESP, stack)
        u.reg_write(UC_X86_REG_EBP, stack+0x800)
        u.reg_write(UC_X86_REG_ESI, world)
        u.emu_start(start, end, count=10000)
        assert u.reg_read(UC_X86_REG_EIP) == end
    # Reserve intervening symbols to separate absolute indices from rank.
    for slot in (0, 2, 3, 5):
        put(world+0x30e+4*slot, "I", pool)
    def spawn(n):
        call(allocate, stop)
        slot = u.reg_read(UC_X86_REG_EAX)
        assert slot == [0,1,4,6,4][n]
        put(world+0x30e+4*slot, "I", pool+256*n)
        put(pool+256*n+0x1b, "H", 0x1000)
    for n in (1,2,3):
        spawn(n)
    # First shot changes FL in place, second retires, third keeps flying.
    put(pool+512+0x1b, "H", 0x400)
    put(world+0x752, "H", 2)
    order = []
    def record(cpu, address, size, data):
        order.append((cpu.reg_read(UC_X86_REG_EBX)-pool)//256)
        cpu.reg_write(UC_X86_REG_EIP, advance)
    u.hook_add(UC_HOOK_CODE, record, begin=visit, end=visit)
    for tick in (0,1):
        if tick:
            spawn(4)
        order.clear()
        call(scan, done)
        # One type 6 object in the earlier cell pass, then native dynamic slots.
        yield [int(rd), tick, 0, *order]
    if len(sys.argv) == 4:
        maps = runpy.run_path(str(Path(__file__).with_name("check-campaign-paths.py")))
        for game,level,difficulty,data in maps["scripts"](Path(sys.argv[2]),Path(sys.argv[3])):
            if (game=="rd") != rd:
                continue
            defs,_,_ = maps["decode"](data, not rd)
            # RD EOF default, and five-field type 4 declarations omitted
            # by the route decoder (no color field).
            reserved = set(defs) | {32}
            if not rd and level in (5,9):
                assert b"l 4 8 8 14" in data
                reserved.add(ord("l"))
            assert all(not int(row[2]) & 0x400 for row in defs.values())
            put(world+0x752, "H", 0)
            for i in range(256):
                put(world+0x30e+4*i, "I", pool if i in reserved else 0)
            assigned = []
            for i in range(257):
                call(allocate,stop)
                slot = u.reg_read(UC_X86_REG_EAX)
                if slot == 0xffffffff:
                    break
                assert slot not in reserved and slot not in assigned
                assigned.append(slot)
                addr = pool+256*len(assigned)
                put(world+0x30e+4*slot,"I",addr)
                put(addr+0x1b,"H",0x1000)
            assert len(assigned)==256-len(reserved)
            put(0x4f1434 if rd else 0x48aab4,"I",world)
            # Aimed shot exits before reading its shooter or updating spread.
            call(0x411848 if rd else 0x41fc2c,stop)
            assert u.reg_read(UC_X86_REG_EAX)&65535 == 0
            assert struct.unpack("<H",u.mem_read(world+0x752,2))[0]==len(assigned)
            order.clear()
            call(scan,done)
            assert order == list(range(1,1+sum(slot<255 for slot in assigned)))
            yield [int(rd),level,difficulty,sum(1<<i for i in reserved),len(assigned),len(order)]
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest


expected = [row for rd in (False, True) for row in run(rd)]
actual = [list(map(int, row.split())) for row in subprocess.check_output(
    [sys.argv[1], "--layers"], text=True).splitlines()]
if len(sys.argv) == 4:
    rows = subprocess.check_output([sys.argv[1],"--capacity",*sys.argv[2:]], text=True)
    for line in rows.splitlines():
        rd,level,difficulty,mask,total,shown = line.split()
        actual.append([int(rd),int(level),int(difficulty),int(mask,2),int(total),int(shown)])
assert len(expected)==len(actual)
for a,b in zip(sorted(expected),sorted(actual)):
    assert a==b,(a,b)
print("Matched",len(actual),"effect scan and capacity cases")
for rd in (0,1):
    rows = [r for r in actual if len(r)==6 and r[0]==rd and r[3]>255]
    if rows:
        counts = [r[-2] for r in rows]
        print("RD" if rd else "Smuta",len(rows),"maps",min(counts),max(counts),
              "allocations",sum(counts),"visible",sum(r[-1] for r in rows))
