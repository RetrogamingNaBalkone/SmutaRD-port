"""Visible enemy and incoming shot pixels during two unmodified map encounters."""
from pathlib import Path
import numpy as np
from PIL import Image

root=Path("research/evidence/doors/fight")
def check(game,side):
    opening,seen,launch,hit,remaining=(13,17,41,44,87) if game=="smuta" else (33,35,57,64,97)
    if game=="smuta" and side==1:
        seen=16
    if game=="rd" and side==-1:
        seen=36
    gl_masks=[]
    for api in range(3):
        suffix=Path(str(side)) if side else Path()
        path=root/game/str(api)/suffix
        ticks=(path/"ticks.txt").read_text().splitlines()
        assert len(ticks)==hit+1
        assert ticks==(root/game/"0"/suffix/"ticks.txt").read_text().splitlines()
        visible=[]
        effect=[]
        for i,line in enumerate(ticks):
            tick,frame,hp,opened,fired,x,y,shots,impacts,cx,cy=map(float,line.split())
            assert cx==(36.5 if game=="smuta" else 9.5)
            if i<=opening or not side:
                assert cy==(55.5 if game=="smuta" else 43.5)
            else:
                assert side*(cy-(55.5 if game=="smuta" else 43.5))<0
            assert tick==i and frame==min(13,max(0,i-opening+1))
            assert hp==(100 if i<hit else remaining)
            assert opened==(-1 if i<opening else opening)
            assert fired==(-1 if i<launch else launch)
            assert shots==int(launch<=i<hit) and impacts==int(i==hit)
            def pixels(name):
                with Image.open(path/f"{i}-{name}.bmp") as image:
                    return np.asarray(image.convert("RGB"))
            all_pixels=pixels("all")
            mask=np.any(all_pixels!=pixels("hidden"),axis=2)
            visible.append(int(mask.sum()))
            assert bool(mask.any())==(i>=seen),(game,api,i)
            fx=np.zeros_like(mask)
            if fired>=0:
                fx=np.any(all_pixels!=pixels("noeffect"),axis=2)
                effect.append(int(fx.sum()))
                assert fx.any(),(game,api,i)
            if api==1:
                gl_masks.append((mask,fx))
            elif api==2:
                assert np.array_equal(mask,gl_masks[i][0]) and np.array_equal(fx,gl_masks[i][1])
        print(game,api,side,"first visible",seen,"pixels",visible[seen],"launch",launch,
              "hit",hit,"effect pixels",effect)

for game in ("smuta","rd"):
    for side in (0,-1,1):
        check(game,side)
