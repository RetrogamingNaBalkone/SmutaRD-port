"""Run original type 12 texture callbacks and check every texel on two scheduler cycles."""
import hashlib
from pathlib import Path
import struct
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_EIP


def trace(rd):
    exe = next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    image = pefile.PE(str(exe)).get_memory_mapped_image()
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0x400000, (len(image)+4095)&~4095)
    u.mem_write(0x400000, image)
    obj, floor, wall, stack, stop = 0x1000000, 0x1010000, 0x1020000, 0x1040000, 0x1050000
    u.mem_map(obj, 0x60000)

    def put(at, fmt, *values):
        u.mem_write(at, struct.pack("<"+fmt, *values))

    def call(fn, *args):
        put(stack, "I"*(1+len(args)), stop, *args)
        u.reg_write(UC_X86_REG_ESP, stack)
        u.emu_start(fn, stop, count=2000000)
        assert u.reg_read(UC_X86_REG_EIP) == stop
        return u.reg_read(UC_X86_REG_EAX)

    register, schedule, update, raster = ((0x40e2bc, 0x40e3dc, 0x410440, 0x406c68) if rd else
                                           (0x427c8d, 0x427da7, 0x41e838, 0x409f70))
    put(obj, "III", 0, 8, obj+0x8000)
    put(obj+0x64+rd, "I", floor)
    put(obj+0x82+rd, "I", wall)
    side, stride = (128, 2) if rd else (64, 1)
    pixels = bytes((x*13+y*23+c*7) % 251 for y in range(side) for x in range(side) for c in range(stride))
    for sprite in (floor,wall):
        put(sprite, "HHHHHII", side,side,0x400 if rd else 0x1000,30 if rd else 12,0,len(pixels),sprite+18)
        u.mem_write(sprite+18,pixels)
    call(register,obj,update,0,0,33 if rd else 83)
    for tick in range(1,61):
        call(schedule)
        frame = struct.unpack("<H",u.mem_read(obj+0x70+rd,2))[0]
        assert frame == (tick%30 if rd else (tick//2)%13)
        for flag in (0x400,0x800,0x1000,0x2000,0):
            sprite = floor if flag else wall
            if flag:
                put(sprite+4,"H",flag|8)
                if rd:put(0x438e44,"I",0)  # invalidate the last-sprite cache between probes
            flags,count,phase = struct.unpack("<HHH",u.mem_read(sprite+4,6))
            assert phase == frame and count == (30 if rd else 12)
            if not flag:assert flags == (0x400 if rd else 0x1000)
            data=bytes(u.mem_read(call(raster,sprite),len(pixels)))
            delta=side if frame==count and flags&0x1400 else (side//count)*frame
            dx = delta if flags&0x800 else -delta if flags&0x400 else 0
            dy = delta if flags&0x2000 else -delta if flags&0x1000 else 0
            row = side*stride
            shifted = pixels[dy*row:]+pixels[:dy*row]
            expected = b"".join(line[dx*stride:]+line[:dx*stride] for line in
                                (shifted[i:i+row] for i in range(0,len(pixels),row)))
            assert data==expected,(tick,flags,count,phase,frame,data[:8],expected[:8])
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    print(exe.name, "60 ticks verified")


if __name__ == "__main__":
    trace(False)
    trace(True)
