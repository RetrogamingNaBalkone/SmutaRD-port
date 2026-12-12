"""Decode original display samples for the Windows capture comparisons."""
from pathlib import Path
import struct


def rgb565(v):
    r,g,b = v >> 11, (v >> 5) & 63, v & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def resource(name):
    data = Path("build/windows/smuta/SMUTA.DAT").read_bytes()
    for i in range(int.from_bytes(data[:2], "little")):
        pos = 2 + i*30
        if data[pos:pos+16].split(b"\0")[0].upper() == name:
            size, start = struct.unpack_from("<II", data, pos+16)
            assert size == (0x16000 if name == b"LIGHT1" else 768)
            return data[start:start+size]
    raise ValueError(name)
