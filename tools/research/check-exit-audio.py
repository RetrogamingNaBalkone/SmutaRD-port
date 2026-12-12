"""Check disk driver recordings against source samples, allowing callback jitter."""
from pathlib import Path
import numpy as np
root=Path("build/windows/exit-audio")
def read(name):return np.fromfile(root/name,dtype='<i2').reshape(-1,2)
ref=read('rd.pcm.ref')
rd=read("rd.pcm")
ending=read("ending.pcm")
silent=read("silent.pcm")

def raw(name):
    data=(root/name).read_bytes()
    start=data.index(b'data')+8
    length=int.from_bytes(data[start-4:start],'little')
    pcm=(np.frombuffer(data[start:start+length],dtype='u1').astype(int)-128)*64
    return np.repeat(pcm,4)[:,None]

attack=raw('s2_005.wav')
door=raw('DOOR.WAV')
speech=raw('endtxt.wav')
# Two already submitted Smuta blocks precede the door request.
delay=1378*4*2
attack[delay:delay+len(door)]+=door

def check(name,actual,base,targets,sample,finish):
    n=len(actual)
    assert n%1024==0
    start=np.flatnonzero(actual.any(axis=1))[0]//1024
    assert start<=2
    # The disk driver reports progress in 1024-frame blocks. Search for
    # command boundaries only, never adjust a sample or its rate.
    def match(a,b,data):
        segment=data[:(b-a)*1024]
        return len(segment)==(b-a)*1024 and np.all(actual[a*1024:b*1024]==segment)
    base=base.astype(int)
    from itertools import product
    for boundaries in product(*(range(t-1,t+3) for t in [*targets,finish])):
        previous=start
        for j,i in enumerate(boundaries):
            if previous>=i or i*1024>n: break
            if name=='rd':
                data=base[(previous-start)*1024:]
                if j:
                    data=(data+sample[:len(data)]).clip(-32768,32767)
            else:
                data=sample if j else base
            if not match(previous,i,data): break
            previous=i
        else:
            if actual[previous*1024:].any() or n<1024*(previous+2): continue
            if name!='silent': assert actual[boundaries[-2]*1024:previous*1024].any()
            assert not actual[:start*1024].any()
            print(name,n,"frames checked including reload")
            return
    raise AssertionError(name)

check("rd",rd,(ref.astype(int)*2).clip(-32768,32767),[14,17],ref,38)
check("silent",silent,attack,[14,17,20],np.zeros_like(attack),41)
check("ending",ending,attack,[14,17,20],speech,41)

# Allow whole silent blocks added by the paused SDL disk driver. Active
# samples of the surviving voice must continue at the original position.
crowd=read("crowd.pcm")
voices=read("crowd.ref")
oldest=read("oldest.ref")
def survived():
    for lead in range(3):
        if crowd[:lead*1024].any(): continue
        for split in range(8,12):
            cut=(split-lead)*1024
            if not np.array_equal(crowd[lead*1024:split*1024],voices[:cut]): continue
            for gap in range(3):
                tail=(split+gap)*1024
                if crowd[split*1024:tail].any(): continue
                if np.array_equal(crowd[tail:],oldest[cut:cut+len(crowd)-tail]): return True
    return False
assert survived(), "oldest voice interrupted"
print(len(crowd),"crowd frames matched, oldest voice uninterrupted")
