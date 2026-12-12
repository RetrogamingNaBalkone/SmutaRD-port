"""Sample the muted preserves created by research/experiments/original-scenes/capture.py."""
import configparser
import ctypes
from ctypes import wintypes as W
from pathlib import Path
import hashlib
import subprocess
import sys
import time
from PIL import ImageGrab

root=Path(__file__).resolve().parents[2]
win=ctypes.windll.user32
win.SetProcessDPIAware()
win.GetWindowThreadProcessId.argtypes=(W.HWND,ctypes.POINTER(W.DWORD))

def capture(game, side, walk):
    rd=game=="rd"
    assert game in ("smuta","rd")
    folder=root/"research/experiments/original-scenes"/game
    exe=folder/("Rd.EXE" if rd else "SMUTA.EXE")
    digest="caca5b11ae8abedf526412fdf6e4a790aa33ea91bc3b3c0f649fe64989a00f91" if rd else "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb"
    assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    cfg=configparser.ConfigParser()
    cfg.read(folder/("data/Rd.ini" if rd else "smuta.ini"))
    section=cfg[cfg.sections()[0]]
    assert all(section.getint("Mute"+k)==1 and section.getint("Volume"+k)==0
               for k in ("All","Music","SoundEffects"))
    out=root/"research/evidence/first-fight"/game/f"native-{side}-{walk}-{time.time_ns()}"
    out.mkdir(parents=True)
    print(out,flush=True)
    proc=subprocess.Popen([str(exe)],cwd=folder)
    held=set()
    def foreground():
        hwnd=win.GetForegroundWindow()
        pid=W.DWORD()
        win.GetWindowThreadProcessId(hwnd,ctypes.byref(pid))
        name=ctypes.create_unicode_buffer(256)
        win.GetClassNameW(hwnd,name,256)
        if pid.value!=proc.pid or name.value!="TWindow_3D_GAME":
            raise RuntimeError("Game not in foreground")
        return hwnd
    def send(key,down):
        if down:
            foreground()
            held.add(key)
        win.keybd_event(key,win.MapVirtualKeyW(key,0),0 if down else 2,0)
        if not down: held.remove(key)
    # Read just the level pointer, player and selected actor records in our
    # own child. Both PE images have a fixed 0x400000 base.
    import struct
    rpm=ctypes.windll.kernel32.ReadProcessMemory
    rpm.argtypes=[W.HANDLE,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_size_t,ctypes.c_void_p]
    def read(address,size):
        buf=ctypes.create_string_buffer(size)
        if not rpm(int(proc._handle),address,buf,size,None): raise OSError("Level unavailable")
        return buf.raw
    def ptr(address):
        return struct.unpack("<I",read(address,4))[0]
    def state():
        world=ptr(0x4f1434 if rd else 0x48aab4)
        result=[]
        for symbol in ([77,62,63] if rd else [77,218]):
            obj=ptr(world+0x30e+symbol*4)
            buf=read(obj,0x88)
            assert struct.unpack_from("<H",buf,0x18)[0]==(1 if symbol==77 else 9)
            x,z,y,yaw=struct.unpack_from("<iiih",buf,0x30+rd)
            result.extend([x,y,-z,yaw,struct.unpack_from("<h",buf,0x7e+rd)[0]])
        return result
    frames=[]
    try:
        time.sleep(1.2)
        for key in [27]+[13]*(3 if rd else 4):
            send(key,True)
            time.sleep(.16)
            send(key,False)
            time.sleep(.85)
        time.sleep(1.5)
        start=time.perf_counter()
        with (out/"time.txt").open("w") as log:
            for key,seconds in [(0,.15),(68 if side>0 else 65,.055*abs(side)),(87,.055*walk),(0,3.8)]:
                if not seconds: continue
                if key: send(key,True)
                now=time.perf_counter()
                print("key",key,now-start,file=log)
                while time.perf_counter()-now<seconds:
                    t=time.perf_counter()
                    im=ImageGrab.grab(window=foreground())
                    frames.append(im)
                    print(len(frames)-1,t-start,time.perf_counter()-start,*state(),file=log)
                    time.sleep(max(0,min(.047-(time.perf_counter()-t),seconds-(time.perf_counter()-now))))
                if key: send(key,False)
    finally:
        for key in list(held): send(key,False)
        if proc.poll() is None: proc.terminate()
        proc.wait(timeout=5)
        assert hashlib.sha256(exe.read_bytes()).hexdigest()==digest
    for i,im in enumerate(frames): im.save(out/f"{i:03}.png",compress_level=1)
    print(game,len(frames),frames[-1].size)

if __name__=="__main__":
    capture(sys.argv[1],int(sys.argv[2]),int(sys.argv[3]))
