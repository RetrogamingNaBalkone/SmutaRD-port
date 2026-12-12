"""Compare repeat summons and a second death with the native timer ring."""
from collections import Counter
from functools import lru_cache
from pathlib import Path
import runpy
import subprocess

trace = runpy.run_path(str(Path(__file__).with_name("trace-enemy-order.py")))["trace"]

@lru_cache(None)
def expected(rd,visible,repeat,delay,gap,frames,height):
    return trace(rd,"death",visible=visible,repeat=(repeat,repeat+delay,gap),
                 scenario="recall",durations=frames,blocked=True,obstacle=height)

def check(lines):
    counts=Counter()
    bad=Counter()
    outcomes=Counter()
    examples=[]
    for line in lines:
        if line.startswith("actor "):
            rd,l,d,symbol,drop,sensors,height,*frames=map(int,line.split()[1:])
            counts[rd,"actors"]+=1
        else:
            assert line.startswith("case ")
            visible,repeat,delay,gap=map(int,line.split()[1:])
            native=expected(rd,visible,repeat,delay,gap,tuple(frames),height if (repeat,delay,gap)==(2,1,0) else None)
            if len(native)==512:
                if rd:
                    assert {row[4] for row in native[15:]}=={0,2,4,6}
                    assert not any(row[5] for row in native)
                else:
                    assert native[-1][1:6]==(1,0,0,-1,1)
            for row in native:
                port=tuple(map(int,next(lines).split()))
                counts[rd,"ticks"]+=1
                if len(row)>9:
                    counts[rd,"contact and sight"]+=3
                    assert row[9:]==(1-row[3],1)*3
                if row!=port:
                    bad[rd,visible,tuple(i for i in range(len(row)) if row[i]!=port[i])]+=1
                    if len(examples)<4: examples.append((rd,l,d,symbol,visible,repeat,delay,gap,row,port))
            outcomes[rd,bool(gap),visible,row[1],row[3],row[5]]+=1
    print(counts,expected.cache_info())
    print("no drop after repeated death",sum(n for key,n in outcomes.items() if not key[-1]))
    print("differences",bad,examples)
    assert not bad
    assert (counts[0,"actors"],counts[1,"actors"])==(22,53)
    for rd in (0,1): assert counts[rd,"ticks"]==counts[rd,"actors"]*(114*48+2*464)+(9 if rd else 1)*54*48

if __name__=="__main__":
    with subprocess.Popen(["build/windows/check-recall.exe","build/windows/smuta","build/windows/rd"],
                          stdout=subprocess.PIPE,text=True) as proc:
        check(iter(proc.stdout))
    assert proc.returncode==0
