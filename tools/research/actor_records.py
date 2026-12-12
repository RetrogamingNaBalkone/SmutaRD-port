"""Read installed type 9 rows independently of the port loader."""
from pathlib import Path
import struct

def actor_records(rd):
    if not rd:
        data=Path("build/windows/smuta/SMUTA.DAT").read_bytes()
        files={}
        for i in range(int.from_bytes(data[:2],"little")):
            pos=2+30*i
            name=data[pos:pos+16].split(b"\0")[0].upper()
            size,offset=struct.unpack_from("<II",data,pos+16)
            if name.startswith(b"LEVEL"): files[name]=data[offset:offset+size]
    result={}
    for level in range(1,11+rd):
        for difficulty in range(1,2 if rd else 4):
            name=f"Level{level}-{difficulty}"
            raw=Path("build/windows/rd/data/"+name+".lv").read_bytes() if rd else files[name.upper().encode()]
            sound=b""
            for line in raw.split(b"\n"):
                key,sep,value=line.partition(b"=")
                if sep and key.strip().lower()==b"sound" and value.split():
                    sound=value.split()[0]
                fields=line.split()
                if len(fields)>19 and len(fields[0])==1 and fields[1]==b"9":
                    result[level,difficulty,fields[0][0]]=sound,fields
    return result

