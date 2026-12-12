"""Run original horizontal edge routines and compare with the software renderer."""
from pathlib import Path
import hashlib
import math
import struct
import subprocess

import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP


def cases(rd):
    for angle in [0, 3, 30, 45, 80, 90, 137, 180, 218, 270, 318, 359]:
        s = int(math.sin(math.radians(angle))*32768)
        c = int(math.cos(math.radians(angle))*32768)
        for side, depth in [(0, 500), (-150, 750), (970, 2150), (-1170, 3100)]:
            p = [(side+((x*c+y*s)>>15), depth+((y*c-x*s)>>15))
                 for x,y in [(-256,256),(256,256),(256,-256),(-256,-256)]]
            for down in [-501, -110, 110, 501]:
                for size in ([64, 128, 256] if rd else [64]):
                    yield [down, 208*32768 if rd else 409*32768, 194 if rd else 380, size,
                           *(v for point in p for v in point)]


def compare(rd):
    exe=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
            "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(exe)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095)
    u.mem_write(0x400000,image)
    stack,stop,quad,sprite=0x1001000,0x1002000,0x1003000,0x1004000
    u.mem_map(0x1000000,0x10000)
    def put(at,fmt,*args):
        u.mem_write(at,struct.pack("<"+fmt,*args))
    put(stack,"6I",stop,0,quad,sprite,0,4)
    start,end=(0x409030,0x4092dc) if rd else (0x4031bc,0x403464)
    left,right=(0x4c337e,0x4c517e) if rd else (0x439daa,0x43bbaa)
    count=0x4cd1bc if rd else 0x4435e8
    put(0x53d6cc if rd else 0x44ebd0,"hh",0,0)
    inputs=list(cases(rd))
    results=subprocess.check_output(["build/windows/check-plane-rows.exe"],
        input="".join(" ".join(map(str,row))+"\n" for row in inputs), text=True).splitlines()
    assert len(inputs)==len(results)
    total=0
    for case, output in zip(inputs, results):
        down,focus,extent,size,*points=case
        put(0x438ea8 if rd else 0x43409c,"hh",-extent,extent)
        put(0x53c914 if rd else 0x44f6cc,"ii",focus,focus>>15)
        put(sprite,"hh",size,size)
        for j in range(4):
            put(quad+12*j,"3i",points[j*2],down,points[j*2+1])
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(start,end,count=200000)
        actual=list(map(int,output.split()))
        if u.reg_read(UC_X86_REG_EIP)==stop:
            assert actual==[0],case
            continue
        assert u.reg_read(UC_X86_REG_EIP)==end
        n,y=struct.unpack("<hh",u.mem_read(count,4))
        expected=[n,y]
        for base in (left,right):
            for row in struct.iter_unpack("<hii",u.mem_read(base,n*10)):
                expected.extend(row)
        assert actual==expected,(case,actual[:12],expected[:12])
        total+=n
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    print(exe.name,len(inputs),"planes,",total,"pairs of endpoints matched")


for rd in [False, True]:
    compare(rd)
