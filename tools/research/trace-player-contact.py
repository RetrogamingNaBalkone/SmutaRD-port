"""Run the native height test after the moving-layer lookup, before the damage callback."""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys

import pefile
from unicorn import Uc, UC_HOOK_CODE, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import (UC_X86_REG_EBP, UC_X86_REG_EBX, UC_X86_REG_EDI,
                              UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP)


def check(rd, data):
    exe = next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest = ("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
              "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
    image = pefile.PE(str(exe)).get_memory_mapped_image()
    cpu = Uc(UC_ARCH_X86, UC_MODE_32)
    cpu.mem_map(0x400000, (len(image)+4095)&~4095)
    cpu.mem_write(0x400000, image)
    floor_obj, player, shot, stack = 0x1000000, 0x1010000, 0x1020000, 0x1030000
    cpu.mem_map(floor_obj, 0x40000)
    start, hit, miss = ((0x413623,0x413646,0x4136b3) if rd else (0x421a25,0x421a4b,0x421ab5))
    cpu.mem_write(player+0x14,struct.pack("<IH",0x439d1c if rd else 0x436930,1))
    cpu.mem_write(stack-0x18,struct.pack("<I",floor_obj))
    # Measured Smuta 7-1 and 8-2 contacts, followed by open-room boundary probes.
    cases = [(1024,1536,1189,661,1340),(1024,1536,1189,641,1331),
             (1024,1536,1184,621,1310),(1024,1536,1179,601,1322),
             (1892,2916,2473,561,2115),(1892,4096,2533,641,2162)]
    for eye in range(501,662,20):
        for camera in (eye//4,eye,eye+500):
            for dz in (-1,0,1):
                cases.append((768,3072,768+camera,eye,768+eye+220+dz))
    # Water on Smuta 4 and RD 3. Probe the contact cell at the water
    # surface and at both neighbouring bank heights with a submerged camera.
    water,clearance,low,high = (896,2688,1024,1536) if rd else (156,3940,256,768)
    for phase in range(16):
        eye=501+20*min(phase,16-phase)
        for floor in (water,low,high):
            for dz in (-1,0,1):
                cases.append((floor,floor+clearance,water+eye//4,eye,floor+eye+220+dz))
    cpu.hook_add(UC_HOOK_CODE,lambda cpu,*args: cpu.emu_stop(),begin=miss,end=miss)
    expected = []
    for floor, ceiling, camera, eye, z in cases:
        assert floor < z < ceiling
        cpu.mem_write(player+0x1f,struct.pack("<h",eye))
        cpu.mem_write(player+0x34+rd,struct.pack("<i",-camera))
        cpu.mem_write(floor_obj+0x18,struct.pack("<h",12 if floor==water else 0))
        cpu.mem_write(floor_obj+0x1f,struct.pack("<h",floor))
        cpu.mem_write(shot+0x34+rd,struct.pack("<i",-z))
        for reg, value in ((UC_X86_REG_ESI,player),(UC_X86_REG_EDI,floor_obj),
                           (UC_X86_REG_EBX,shot),(UC_X86_REG_EBP,stack),(UC_X86_REG_ESP,stack-256)):
            cpu.reg_write(reg,value)
        cpu.emu_start(start,hit,count=40)
        pc = cpu.reg_read(UC_X86_REG_EIP)
        assert pc in (hit,miss)
        expected.append(int(pc==hit))
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    rows = "".join(" ".join(map(str,row))+"\n" for row in cases)
    port = subprocess.check_output([sys.argv[1],data,"--contact",str(int(rd))],input=rows,text=True)
    actual = list(map(int,port.split()))
    assert len(actual)==len(expected)
    assert actual==expected, [(row,a,b) for row,a,b in zip(cases,actual,expected) if a!=b][:5]
    print(exe.name,len(actual),"player contacts matched")


if __name__=="__main__":
    check(False,sys.argv[2])
    check(True,sys.argv[3])
