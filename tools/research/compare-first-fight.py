"""Match read-only original samples to ordered end-of-tick states from check-first-fight."""
from pathlib import Path
import sys

def compare(folder, run, movement=False):
    if movement:
        import numpy as np
        from PIL import Image
        differences=[]
        def rgb(path):
            with Image.open(path) as image:
                return np.array(image.convert("RGB"))
    rd=folder.parent.name=="rd"
    symbols=(62,63) if rd else (218,)
    states=[]
    for row in (folder.parent/run/"ticks.txt").read_text("cp1251").splitlines():
        fields=row.split()
        sample=[round(float(t)*512) for t in fields[1:4]]+[int(fields[4])]
        for sym in symbols:
            sample.extend(map(int,row.split("state "+str(sym)+" ")[1].split()[:3]))
        states.append((int(fields[0]),sample))
    at=matched=total=0
    misses=[]
    previous=100
    changes=[]
    for row in (folder/"time.txt").read_text().splitlines():
        fields=row.split()
        if fields[0]=="key": continue
        coords=list(map(int,fields[3:]))
        assert coords[3]==(270 if rd else 180)
        sample=coords[:3]+[coords[4]]
        for k in range(5,len(coords),5):
            sample+=coords[k:k+2]+[coords[k+3]]
        total+=1
        found=next((i for i in range(at,len(states)) if states[i][1]==sample),None)
        if found is None:
            misses.append((fields[0],sample))
            continue
        at=found
        tick=states[at][0]
        if movement and 0<=tick<32:
            # RAM and screen were read separately. Report the exact tick first,
            # then the preceding frame to diagnose display lag.
            original=rgb(folder/f"{int(fields[0]):03}.png")
            def mismatch(t):
                port=rgb(folder.parent/run/f"{t}.png")
                return float(np.any(port!=original,axis=2).mean())
            differences.append((int(fields[0]),tick,mismatch(tick),mismatch(tick-1)))
        if sample[3]!=previous:
            changes.append((int(fields[0]),states[at][0],sample[3]))
            previous=sample[3]
        matched+=1
    print(folder.name,matched,"/",total,"health (capture, tick, HP)",changes,"misses",misses[:2])
    if not total or matched!=total: raise SystemExit(1)
    if movement:
        assert {t for _,t,_,_ in differences}==set(range(32))
        print("Movement samples",len(differences),"median mismatch at RAM tick",
              np.median([d for _,_,d,_ in differences]))
        print("Mismatch >20% (capture, tick, at tick, previous tick)",
              [r for r in differences if r[2]>.2])

if __name__=="__main__":
    compare(Path(sys.argv[1]),sys.argv[2], '--movement' in sys.argv[3:])
