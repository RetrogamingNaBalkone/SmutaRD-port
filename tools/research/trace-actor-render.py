"""Compare real SDL actor frames to the original PE column routines."""
from pathlib import Path
from PIL import ImageChops
import struct
import hashlib
from PIL import Image
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP


from display_colors import resource, rgb565


def motion_frames(rd, u, put, stack, stop, quad, sprite, source, dest, z, lookup, shade):
    import numpy as np
    from collections import Counter
    game = "rd" if rd else "smuta"
    path = Path("research/evidence/effects/motion") / (game+("-shade.bin" if shade else ".bin"))
    # Keep the PE scanlines 640 pixels wide. Use the viewport from the 320x240
    # port capture and compare every pixel, including outside the sprite.
    mx, my = (15, 22) if rd else (0, 0)
    put(0x438ea4 if rd else 0x434098, "4h", mx, 319-mx, my, 239-my)
    if rd:
        colors = np.array([rgb565(i) for i in range(65536)], dtype=np.uint8)
    else:
        colors = np.frombuffer(resource(b"GAMEP1"),dtype=np.uint8).reshape(256,3)*4
        lut = resource(b"LIGHT1")
        # Indexed mode reads a pointer at +4, then uses a 256-byte shade row.
        put(lookup+4,"I",lookup+256)
        u.mem_write(lookup+256, lut[:0x2000])
    counts, bad, bands = Counter(), Counter(), set()
    clear = bytes(640*240*(1+rd))
    with path.open("rb") as stream:
        while header := stream.read(68):
            level, diff, category, kind, phase, w, h, x, y, dx, dy, depth, edge, step, blend, top, end = struct.unpack("<17i",header)
            key = (level,diff,category,kind,phase)
            bands.add((depth-edge)//step)
            assert 0 < w*h*(1+rd) <= dest-source
            put(0x438e98 if rd else 0x43408c,"ii",edge,step)
            for k,(a,b) in enumerate(((0,0),(dx,0),(dx,dy),(0,dy))):
                put(quad+k*12,"iii",x+a,y+b,depth)
            put(sprite,"hhh",w,h,8+blend)
            put(sprite+14,"I",source)
            u.mem_write(source,stream.read(w*h*(1+rd)))
            actual = np.zeros((240,320,3),dtype=np.uint8)
            actual[top:end] = np.frombuffer(stream.read(960*(end-top)),dtype=np.uint8).reshape(end-top,320,3)
            u.mem_write(dest,clear)
            u.mem_write(z,b"\xff\x7f"*(320*120*(1+rd)))
            u.reg_write(UC_X86_REG_ESP,stack)
            u.emu_start(0x40869c if rd else 0x4026e4,stop,count=10000000)
            assert u.reg_read(UC_X86_REG_EIP)==stop
            indices = np.frombuffer(u.mem_read(dest,len(clear)),dtype="<u2" if rd else "u1").reshape(240,640)[:,:320]
            expected = colors[indices]
            counts[category] += 1
            if not np.array_equal(expected,actual):
                if sum(bad.values()) < 4:
                    yy,xx=np.nonzero(np.any(expected!=actual,axis=2))
                    at=(yy[0],xx[0])
                    print(game,key,"rect",x,y,dx,dy,"affected",len(xx),int(xx.min()),int(xx.max()),int(yy.min()),int(yy.max()),
                          expected[at].tolist(),actual[at].tolist(),flush=True)
                bad[category]+=1
    print(game,counts,"different",bad,flush=True)
    if shade:
        assert bands==set(range(31 if rd else 32)),bands
    expected=(135,144,144,333,156,51) if shade else (135,151,148,333,156,51)
    assert tuple(counts[i] for i in range(6)) == (expected if rd else (134,40,38,776,121,128))
    return sum(bad.values())


def fight_frames(rd,u,put,stack,stop,quad,sprite,source,dest,z,lookup,edges=False,level7=False,base=None):
    import numpy as np
    game = "rd" if rd else "smuta"
    path = (base or Path("research/evidence/first-fight")/game)/"impact-0"
    ticks = range(52,70) if rd else (*range(66,83),*range(144,163))
    if level7:
        ticks = range(19)
    if edges:
        path = Path("research/evidence/effects/projection")
        ticks = [(order,offset,mask) for order in range(2) for offset in range(2)
                 for mask in range(-1,1+rd)]
    mx,my = (30,45) if rd else (0,0)
    put(0x438ea4 if rd else 0x434098,"4h",mx,639-mx,my,479-my)
    if rd:
        colors = np.array([rgb565(i) for i in range(65536)],dtype=np.uint8)
    else:
        colors = np.frombuffer(resource(b"GAMEP1"),dtype=np.uint8).reshape(256,3)*4
        put(lookup+4,"I",lookup+256)
        u.mem_write(lookup+256,resource(b"LIGHT1")[:0x2000])
    draws=bad=0
    for tick in ticks:
        u.mem_write(dest,bytes(640*480*(1+rd)))
        u.mem_write(z,b"\xff\x7f"*(320*240*(1+rd)))
        inputs = image_name = f"{tick}-sprites"
        if edges:
            order,offset,mask = tick
            inputs = f"{game}-edge-0-{order}-{offset}--1"
            image_name = f"{game}-edge-0-{order}-{offset}-{mask}"
            if mask >= 0:
                # Cover only whole depth cells, never half a pair of columns.
                columns = np.arange(640 if rd else 320) * (1 if rd else 2)
                line = np.where((columns-mask)%4<2,512,32767).astype("<u2")
                u.mem_write(z,line.tobytes()*240)
        with (path/f"{inputs}.bin").open("rb") as stream:
            count,edge,step=struct.unpack("<3i",stream.read(12))
            put(0x438e98 if rd else 0x43408c,"ii",edge,step)
            draws+=count
            for _ in range(count):
                w,h,x,y,dx,dy,depth,blend=struct.unpack("<8i",stream.read(32))
                assert 0<w*h*(1+rd)<=dest-source
                for k,(a,b) in enumerate(((0,0),(dx,0),(dx,dy),(0,dy))):
                    put(quad+k*12,"iii",x+a,y+b,depth)
                put(sprite,"hhh",w,h,8+blend)
                put(sprite+14,"I",source)
                u.mem_write(source,stream.read(w*h*(1+rd)))
                u.reg_write(UC_X86_REG_ESP,stack)
                u.emu_start(0x40869c if rd else 0x4026e4,stop,count=10000000)
                assert u.reg_read(UC_X86_REG_EIP)==stop
            assert not stream.read(1)
        result=u.mem_read(dest,640*480*(1+rd))
        expected=colors[np.frombuffer(result,dtype="<u2" if rd else "u1").reshape(480,640)]
        with Image.open(path/f"{image_name}.png") as image:
            actual=np.array(image.convert("RGB"))
        yy,xx=np.nonzero(np.any(actual!=expected,axis=2))
        if len(xx):
            if bad<5:
                at=(yy[0],xx[0])
                print(game,tick,count,len(xx),tuple(map(int,at)),expected[at].tolist(),actual[at].tolist())
            bad+=1
    print(game,len(ticks),"edge frames" if edges else "fight frames",draws,"draws",bad,"mismatches")
    assert draws>len(ticks)
    return bad


def compare(rd, motion=False, shade=False, fight=False, edges=False, level7=False, base=None):
    game = "rd" if rd else "smuta"
    exe=next(Path("originals").rglob("Rd.EXE" if rd else "SMUTA.EXE"))
    digest=("caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else
            "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb")
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    u=Uc(UC_ARCH_X86,UC_MODE_32)
    image=pefile.PE(str(exe)).get_memory_mapped_image()
    u.mem_map(0x400000,(len(image)+4095)&~4095)
    u.mem_write(0x400000,image)
    root=Path("research/evidence/effects/actors")
    stack,stop,quad,sprite,lookup=0x1001000,0x1002000,0x1003000,0x1004000,0x1005000
    table,source,dest,z=0x1010000,0x1050000,0x1100000,0x1200000
    u.mem_map(0x1000000,0x300000)
    def put(at,fmt,*args):
        u.mem_write(at,struct.pack("<"+fmt,*args))
    put(stack,"6I",stop,0,quad,sprite,0,4)
    put(0x438ea4 if rd else 0x434098,"4h",0,639,0,479)
    put(0x439f58 if rd else 0x435924,"I",2 if rd else 0)
    if rd:
        put(0x438f14,"II",640,640)
        put(0x438f20,"I",1280)
    else:
        lut=resource(b"LIGHT1")
        palette=resource(b"GAMEP1")
        put(0x434094,"I",lookup)
        put(0x450aa0,"I",table)
        u.mem_write(table+0xa008,lut[0x6000:])
        put(0x443fa0,"I",640)
        put(0x443fac,"I",640)
    for y in range(480):
        put((0x4c2690 if rd else 0x4390f0)+4*y,"I",dest+y*640*(rd+1))
        put((0x4cde78 if rd else 0x4449b8)+4*(y//2),"I",z+(y//2)*640*(1+rd))
    if fight or edges or level7:
        errors=fight_frames(rd,u,put,stack,stop,quad,sprite,source,dest,z,lookup,edges,level7,base)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return errors
    if motion or shade:
        errors=motion_frames(rd,u,put,stack,stop,quad,sprite,source,dest,z,lookup,shade)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
        return errors
    def capture(api,i):
        return Image.open(root/f"{game}-{api}-{i}.png").convert("RGB")
    if rd:
        for api in range(3):
            for i in range(-4,5):
                a=capture(api,f"seam-{i}-a")
                b=capture(api,f"seam-{i}-b")
                box=ImageChops.difference(a,b).getbbox()
                assert box is None, ("RD 3 uncovered pixels",api,i,box)
        print("RD 3 chamber covered in all 27 views")
    colors=[bytes(rgb565(i)) for i in range(65536)] if rd else [
        bytes(4*c for c in palette[3*i:3*i+3]) for i in range(256)]
    # A blended texel may equal its background. Compare the PE result on each
    # actual backdrop instead of inferring sprite geometry from changed pixels.
    indices={tuple(rgb):i for i,rgb in reversed(list(enumerate(colors)))}
    def backdrop(api):
        img=capture(api,"base")
        pixels=img.get_flattened_data() if hasattr(img,"get_flattened_data") else img.getdata()
        if rd:
            return b"".join(struct.pack("<H",(r>>3)<<11|(g>>2)<<5|(b>>3))
                            for r,g,b in pixels)
        return bytes(indices.get(c,0) for c in pixels)
    backgrounds=[backdrop(api) for api in range(3)]
    def render(background):
        u.mem_write(dest,background)
        u.mem_write(z,b"\xFF\x7F"*(320*240*(1+rd)))
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(0x40869c if rd else 0x4026e4,stop,count=10000000)
        assert u.reg_read(UC_X86_REG_EIP)==stop
        result=u.mem_read(dest,640*480*(1+rd))
        pixels=memoryview(result).cast("H") if rd else result
        return Image.frombytes("RGB",(640,480),b"".join(colors[p] for p in pixels))
    for i in range(10):
        buf=(root/f"{game}-{i}.bin").read_bytes()
        w,h,x,y,dx,dy,depth,edge,step,tick,frame=struct.unpack_from("<11i",buf)
        put(0x438e98 if rd else 0x43408c,"ii",edge,step)
        for k,(a,b) in enumerate([(0,0),(dx,0),(dx,dy),(0,dy)]):
            put(quad+k*12,"iii",x+a,y+b,depth)
        put(sprite,"hhh",w,h,9)
        put(sprite+14,"I",source)
        u.mem_write(source,buf[44:])
        native=render(bytes(640*480*(1+rd)))
        assert tick==[0,1,2,4,6,8,10,12,14,16][i]
        assert bool(native.getbbox()) == (i < 9 or rd)
        for api in range(3):
            diff=ImageChops.difference(native,capture(api,f"{i}-solo"))
            assert not diff.getbbox(),(game,i,frame,api,diff.getbbox())
            actual=capture(api,i)
            expected=render(backgrounds[api])
            box=ImageChops.difference(actual,capture(api,"base")).getbbox()
            ref=ImageChops.difference(expected,capture(api,"base")).getbbox()
            assert bool(box)==bool(native.getbbox()) and box==ref,(game,api,i,box,ref)
            diff=ImageChops.difference(actual,expected)
            assert not diff.getbbox(),(game,api,i,diff.getbbox())
    print(game,"10 PE rasters match all three backends, isolated and over each map backdrop")

    # Smuta route frame 60. The two sprites share a depth of 1787 units.
    # Fill the original half-resolution depth buffer just ahead, at, and
    # behind this plane. Use nonzero opaque source texels for the whole rect.
    depth = 1787
    if not rd:
        u.mem_write(lookup, struct.pack("<I", source) * 5000)
    put(0x438e98 if rd else 0x43408c, "ii", 4096, 128)
    for k, (a, b) in enumerate([(0, 0), (54, 0), (54, 120), (0, 120)]):
        put(quad+k*12, "iii", 156+a, 289+b, depth)
    put(sprite+14, "I", source)
    u.mem_write(source, b"\x75" * 65536)
    for flags in (8, 9):
        put(sprite, "hhh", 64, 128, flags)
        for delta in (-1, 0, 1):
            u.mem_write(dest, bytes(640*480*(1+rd)))
            u.mem_write(z, struct.pack("<H", depth+delta) * (320*240*(1+rd)))
            u.reg_write(UC_X86_REG_ESP, stack)
            u.emu_start(0x40869c if rd else 0x4026e4, stop, count=10000000)
            assert u.reg_read(UC_X86_REG_EIP) == stop
            pixels = u.mem_read(dest, 640*480*(1+rd))
            written = sum(bool(b) for b in pixels)
            assert written == (55*(123-rd)*(1+rd) if delta >= 0 else 0), (game, flags, delta, written)
            depths = set(memoryview(u.mem_read(z, 320*240*2*(1+rd))).cast("H"))
            assert depths == {depth+delta, min(depth, depth+delta)}, (game, flags, delta, depths)
    print(game, "opaque and blended PE columns accept depth ties")


if __name__=="__main__":
    import argparse
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_mutually_exclusive_group()
    modes.add_argument("--motion",action="store_true")
    modes.add_argument("--shade",action="store_true")
    modes.add_argument("--fight",action="store_true")
    modes.add_argument("--edges",action="store_true")
    modes.add_argument("--level7", action="store_true")
    modes.add_argument("--fresh", action="store_true", help="capture opening fights and level 7, then discard images")
    args=parser.parse_args()
    if args.level7 or args.fresh:
        import runpy, shutil, subprocess, uuid
        verify = runpy.run_path(str(Path(__file__).with_name("compare-first-impact.py")))["compare"]
        exe = Path("build/windows/check-fight-input.exe")
        if args.fresh:
            directory = exe.parent / ("first-fight-" + uuid.uuid4().hex)
            directory.mkdir()
            try:
                for api in range(3):
                    subprocess.run([exe,exe.parent/"smuta",exe.parent/"rd","--capture",str(api),directory],
                                   check=True, stdout=subprocess.DEVNULL)
                for game,ticks in (("smuta",[*range(66,83),*range(144,163)]),("rd",range(52,70))):
                    base = directory / game
                    verify(game,ticks,base)
                    if compare(game=="rd",fight=True,base=base):
                        raise SystemExit(1)
            finally:
                shutil.rmtree(directory)
        for symbol in (198,211):
            directory = Path("build/windows") / ("level7-" + uuid.uuid4().hex)
            directory.mkdir()
            try:
                subprocess.run(["build/windows/check-fight-input.exe","build/windows/smuta",
                                "--level7",str(symbol),directory],check=True)
                verify("smuta",range(19),directory,level7=True)
                if compare(False,level7=True,base=directory):
                    raise SystemExit(1)
            finally:
                shutil.rmtree(directory)
        raise SystemExit(0)
    errors=[compare(rd,args.motion,args.shade,args.fight,args.edges) for rd in (False,True)]
    raise SystemExit(int(any(errors)))
