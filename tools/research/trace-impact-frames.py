"""Trace the supplied 32-bit games' FL frame pointers on the projectile impact path."""
import hashlib
import argparse
from pathlib import Path
import re
import struct
from display_colors import rgb565
import subprocess

import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ESP, UC_X86_REG_EIP


def archive_entry(path, name, rd):
    data = path.read_bytes()
    header, width = (4, 256) if rd else (2, 16)
    for index in range(int.from_bytes(data[:header], "little")):
        row = header + index * (width + 14)
        if data[row:row+width].split(b"\0")[0] == name.encode():
            size, start = struct.unpack_from("<II", data, row + width)
            return data[start:start+size]
    raise ValueError(name)


def trace(rd, short, contact_tick, flight, impact):
    originals = Path("originals")
    exe = next(originals.rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    pe = pefile.PE(str(exe))
    cpu = Uc(UC_ARCH_X86, UC_MODE_32)
    image = pe.get_memory_mapped_image()
    cpu.mem_map(0x400000, (len(image)+4095) & ~4095)
    cpu.mem_write(0x400000, image)
    obj, stack = 0x1000000, 0x15ff000
    cpu.mem_map(obj, 0x600000)
    def write(addr, fmt, value):
        cpu.mem_write(addr, struct.pack(fmt, value))
    def read(addr, fmt):
        return struct.unpack(fmt, cpu.mem_read(addr, struct.calcsize(fmt)))[0]

    names = {}
    dat = next(originals.rglob("Rd-1.dat" if rd else "SMUTA.DAT"))
    if not rd:
        level = archive_entry(dat,"LEVEL1-1",False)
        name = re.search(rb"(?im)^\s*Palette\s*=\s*([^\r\n]+)",level)[1].strip().decode("cp1251")
        palette = archive_entry(dat,name,False)
    for index, name in enumerate((flight,impact)):
        base = obj + 0x10000 + index * 0x300000
        blob = bytearray(archive_entry(dat, name, rd))
        assert len(blob) < 0x2e0000
        count = struct.unpack_from("<H",blob,4)[0]
        struct.pack_into("<I",blob,8,base+12)
        sprite = 12 + count*10
        for i in range(count):
            struct.pack_into("<I",blob,18+i*10,base+sprite)
            width, height = struct.unpack_from("<HH",blob,sprite)
            size = struct.unpack_from("<I",blob,sprite+10)[0]
            raster = blob[sprite+18:sprite+18+size]
            pixels = struct.iter_unpack("<H" if rd else "<B",raster)
            fingerprint = 2166136261
            for value in (width,height):
                fingerprint = ((fingerprint ^ value)*16777619) & 0xffffffff
            for (value,) in pixels:
                color = 0
                if value:
                    if rd:
                        r,g,b = rgb565(value)
                    else:
                        r,g,b = (v*4 for v in palette[value*3:value*3+3])
                    color = 0xff000000 | r<<16 | g<<8 | b
                fingerprint = ((fingerprint ^ color)*16777619) & 0xffffffff
            names[base+sprite] = f"{'I' if index else 'F'}{i}.{fingerprint:08x}"
            sprite += 18 + size
        assert sprite == len(blob)
        cpu.mem_write(base,bytes(blob))
        write(obj+(0x95 if index else 0x68)+rd,"<I",base)
    current = obj+0x64+rd
    phase, delay = obj+0x70+rd, obj+0x72+rd
    write(current,"<I",next(iter(names)))
    write(delay,"<H",read(obj+0x10000+12,"<H"))
    write(obj+0x1b,"<H",64 if short else 0)
    # The game stores each decoded SPR pointer. Fix the camera angle at zero and
    # stop before audio/cleanup when the original iterator returns its null sentinel.
    angle, exhausted = (0x4100cc,0x413299) if rd else (0x41e4b4,0x421730)
    removed = False
    def hook(uc, address, size, data):
        nonlocal removed
        if address == angle:
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_EAX,0)
            uc.reg_write(UC_X86_REG_EIP,read(sp,"<I"))
            uc.reg_write(UC_X86_REG_ESP,sp+4)
        elif address == exhausted and not read(current,"<I"):
            removed = True
            uc.emu_stop()
    cpu.hook_add(UC_HOOK_CODE,hook,begin=angle,end=angle)
    cpu.hook_add(UC_HOOK_CODE,hook,begin=exhausted,end=exhausted)
    end = 0x413d51 if rd else 0x421b6f
    cpu.reg_write(UC_X86_REG_EBX,obj)
    cpu.reg_write(UC_X86_REG_ESP,stack)
    cpu.emu_start(0x4131d0 if rd else 0x4215f0,0x4131fe if rd else 0x42161e,count=10000)
    frames = [names[read(current,"<I")]]
    for tick in range(100):
        if tick == contact_tick:
            write(phase,"<h",-1)
        if tick <= contact_tick:
            start = 0x413cc6 if rd else 0x421ad7
        else:
            start = 0x413262 if rd else 0x4216f9
        cpu.reg_write(UC_X86_REG_ESP,stack)
        cpu.reg_write(UC_X86_REG_EBX,obj)
        cpu.emu_start(start,end,count=10000)
        if removed: break
        assert cpu.reg_read(UC_X86_REG_EIP) == end
        frames.append(names[read(current,"<I")])
    assert removed
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    # Slot 6 in Smuta uses the same blank resource on both sides.
    return [s.replace("I","F") if flight==impact else s for s in frames]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check",nargs=3,metavar=("STAND","SMUTA","RD"))
    args = parser.parse_args()
    expected = []
    for rd in (False,True):
        for slot in range(1,10):
            if not rd and slot==7:
                continue
            short = slot in (1,6)
            if rd:
                flight = "TOPOR.FL" if slot in (3,8) else "BOMAG.FL" if slot in (5,9) else "PUSTO.FL"
                wall = "BMAGDESTROY" if slot in (5,9) else "DESTROY"
                body = "KROV" if slot>=6 else "KROVZ"
            else:
                flight = "TOPOR" if slot in (3,9) else "MAGICA" if slot in (5,8) else "PUSTO.FL" if short else "PULKA2"
                wall = "MAGIC" if slot in (5,8) else "PUSTO.FL" if slot==6 else "DESTROY"
                body = "POPAL"
            for tick in ([0] if short else [0,4]):
                for actor,impact in enumerate((wall,body)):
                    expected.append(" ".join(["rd" if rd else "smuta",str(slot),str(tick),str(actor),
                                              *trace(rd,short,tick,flight,impact)]))
    if args.check:
        actual = subprocess.check_output(args.check,text=True).splitlines()
        if actual != expected:
            for a,b in zip(actual,expected):
                if a!=b: print(a[:140],b[:140])
            raise SystemExit("Port output differs from native FL trace")
        samples = sum(len(row.split())-4 for row in expected)
        print(f"Matched {samples} sampled sprites, dimensions and pixels in {len(expected)} native impact traces.")
    else:
        print("\n".join(expected))
