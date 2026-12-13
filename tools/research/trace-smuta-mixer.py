"""Replay actual Smuta sound requests through SMUTA.EXE's waveOut mixer."""
import hashlib
import sys
from pathlib import Path
import struct
import numpy as np
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX

exe = next(Path("originals").rglob("SMUTA.EXE"))
digest = "1b7f8e5d010e225139f3a03f3721aff39d5e0b8c1c4ef42106c14002ea6405bb"
assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
image = pefile.PE(str(exe)).get_memory_mapped_image()
root = Path("build/windows/voice-trace")


def compare(test):
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0x400000, (len(image)+4095)&~4095)
    u.mem_write(0x400000, image)
    obj, buf, voices, stack, stop = range(0x1000000, 0x1005000, 4096)
    route = str(test).startswith("route-")
    u.mem_map(obj, 0x300000)
    if route:
        voices = 0x1300000
        u.mem_map(voices, 0x3010000)
    def put(addr, *values):
        u.mem_write(addr, struct.pack("<"+"I"*len(values), *values))

    def get(addr):
        return int.from_bytes(u.mem_read(addr,4),"little")

    def call(addr,*args):
        put(stack,stop,*args)
        u.reg_write(UC_X86_REG_ESP,stack)
        u.emu_start(addr,stop,count=1000000)
        assert u.reg_read(UC_X86_REG_EIP)==stop
        return u.reg_read(UC_X86_REG_EAX)&65535

    put(0x43547c,obj)
    put(obj,0x4376cc)
    put(obj+8,1)
    put(obj+10,buf)
    call(0x428cf7,buf,16)
    for i in range(4):
        put(buf+16+20*i,0,1)
    for i in range(2):
        put(buf+96+48*i,0x1010000+i*65536)
    # Substitute the device, wave headers and close. Keep the native
    # format conversion, RIFF parser, buffer lengths and sample loop.
    u.mem_write(0x433038,b"\xc2\x18\x00")
    u.mem_write(0x428c7c,b"\xc3")
    u.mem_write(0x42836a,b"\xc3")
    u.mem_write(0x432fde,b"\xc2\x0c\x00")
    actual=np.fromfile(root/f"{test}.pcm",dtype="<i2").reshape(-1,2)
    expected=np.zeros(len(actual),dtype="<i2")
    pending=[]
    now=0
    def opened(uc,addr,size,user):
        nonlocal rate
        fmt=get(u.reg_read(UC_X86_REG_ESP)+12)
        rate=get(fmt+4)
        assert rate in (11025,22050) and get(fmt+8)==rate*2

    def write(uc,addr,size,user):
        hdr=get(u.reg_read(UC_X86_REG_ESP)+8)
        block=np.frombuffer(u.mem_read(get(hdr),get(hdr+4)),dtype="<i2")
        samples=block.repeat(44100//rate)
        start=pending[-1] if pending else now
        end=start+len(samples)
        if start<len(expected):
            expected[start:end]=samples[:len(expected)-start]
        pending.append(end)
        assert len(pending)<=2

    # waveOutReset returns all pending headers. Send one WOM_DONE per
    # submitted header before returning to the PE's exit trigger.
    reset=0x432fba
    wrapper=0x1006000
    def branch(op,pc,target):
        return bytes([op])+struct.pack("<i",target-pc-5)
    u.mem_write(reset,branch(0xe9,reset,wrapper))
    code=b"\x83\x3d"+struct.pack("<I",0x49aa18)+b"\x00\x75\x03\xc2\x04\x00"
    code+=b"\x6a\x00\x6a\x00\x68"+struct.pack("<I",buf)+b"\x68\xbd\x03\x00\x00\x6a\x00"
    code+=branch(0xe8,wrapper+len(code),0x4282bd)
    code+=branch(0xe9,wrapper+len(code),wrapper)
    u.mem_write(wrapper,code)
    def cancel(uc,addr,size,user):
        assert len(pending)==get(0x49aa18)
        assert all(get(buf+20+20*i)==1 for i in range(4))
        expected[now:]=0
        pending.clear()
    u.hook_add(UC_HOOK_CODE,cancel,begin=reset,end=reset)
    rate=0
    u.hook_add(UC_HOOK_CODE,opened,begin=0x433038,end=0x433038)
    u.hook_add(UC_HOOK_CODE,write,begin=0x432fde,end=0x432fde)
    def advance(frame):
        nonlocal now
        while pending and pending[0]<=frame:
            now=pending.pop(0)
            call(0x4282bd,0,0x3bd,buf,0,0)
        now=frame

    starts=[]
    events=(root/f"{test}.txt").read_bytes().splitlines()
    for line in events:
        frame,i,kind,ok,symbol=map(int,line.split(maxsplit=5)[:5])
        advance(frame)
        ptr=voices+i*32
        if not get(ptr+20):
            data=(root/f"{test}-{i}.wav").read_bytes()
            resource=(0x1310000 if route else 0x1040000)+0x30000*i
            assert len(data)<0x30000 and resource+len(data)<=(0x4310000 if route else 0x1300000)
            u.mem_write(resource,data)
            put(ptr+20,resource)
        if kind==3:
            terrain=obj+512
            put(terrain+0x6c,ptr)
            put(terrain+0x8f,1000)
            call(0x41e914,terrain)
            assert bool(pending)==bool(ok)
            assert get(0x49aa18)==len(pending)
        elif kind==2:
            call(0x40a7fc,ptr)
        else:
            # For a door the port returns whether the loop is active. The
            # original returns one only for a new start, even for Continue.
            continuing = kind == 1 and bool(call(0x42882d, buf, ptr))
            result=call(0x40a7dc if kind else 0x40a7a4,ptr,0)
            if isinstance(test,int) or route:
                assert not (continuing and result), (test,line,result)
                assert (result or continuing)==ok,(test,line,result)
            else:
                assert ok==-2
            if result:
                starts.append((symbol,frame))
    advance(len(actual))
    bad=np.flatnonzero(np.any(actual!=expected[:,None],axis=1))
    assert not len(bad),(test,len(bad),bad[:8],actual[bad[0]],expected[bad[0]])
    assert np.any(expected)
    if route:
        assert len(events)==(527 if test=="route-keyboard" else 709)
        assert len(starts)==(201 if test=="route-keyboard" else 236)
        print(test,len(events),"commands",len(actual),"frames matched,",len(starts),"starts")
        for symbol in ([218,216] if test=="route-keyboard" else [218,212,236]):
            requests=[(int(f[6]),int(f[3])) for f in (line.split() for line in events)
                      if int(f[4])==symbol and f[5]==b"2" and f[2]==b"0"]
            print(symbol,"attack requests and starts",requests)
        return
    if isinstance(test,str):
        assert len([s for s,p in starts if s==218])==2
    elif test>=4:
        exits=[int(line.split()[0]) for line in events if line.split()[2]==b"3"]
        assert exits==[186763,189189,191614]
        if test==4:
            assert not expected[exits[0]:].any()
        else:
            assert expected[exits[-1]:exits[-1]+144369*4].any()
            assert not expected[exits[-1]+144369*4:].any()
    if test==0:
        # Starting the SDL device can prepend whole silent callbacks.
        recorded=np.fromfile(root/"sdl.pcm",dtype="<i2").reshape(-1,2)
        shift=int(np.flatnonzero(recorded[:,0])[0])-int(np.flatnonzero(expected)[0])
        assert shift>=0 and shift%1024==0
        assert np.all(recorded[:shift]==0)
        assert np.all(recorded[shift:]==expected[:len(recorded)-shift,None])
        print(len(recorded),"SDL stereo frames matched including silence")
        assert [f for s,f in starts if s==218]==[0,351697]
    print(test,len(events),"requests",len(actual),"frames matched, starts",starts)


def fight_log(test,actor):
    events=[]
    names=[]
    for row in (root/f"{test}.txt").read_bytes().splitlines():
        fields=row.split(maxsplit=7)
        pos,i,kind,_,symbol,role,ms=map(int,fields[:7])
        names.append(fields[7])
        assert pos%1024==0 and 0<=pos-ms*441//10<2048,(test,pos,ms)
        events.append((pos,i,kind,symbol,role,ms))
    assert [(kind,role) for pos,i,kind,symbol,role,ms in events if symbol==actor and role in (1,2)]==[(0,1),(0,2)]
    return events,names


def compare_rd(test,events):
    # Replay SDL-decoded voices independently at the measured callback boundaries.
    actual=np.fromfile(root/f"{test}.pcm",dtype="<i2").reshape(-1,2)
    expected=np.zeros_like(actual,dtype=np.int32)
    ends={}
    starts=[]
    for pos,i,kind,symbol,role,ms in events:
        if kind==2:
            assert ends.get(i,0)<=pos
            continue
        assert kind==0
        if ends.get(i,0)>pos: continue
        wave=np.fromfile(root/f"{test}-{i}.raw",dtype="<i2").reshape(-1,2)
        if not len(wave):
            data=(root/f"{test}-{i}.wav").read_bytes()
            assert data[36:44]==b"data"+bytes(4) and role in (1,4)
            continue
        assert np.any(wave)
        ends[i]=pos+len(wave)
        block=expected[pos:ends[i]]
        block[:]=np.clip(block+wave[:len(block)],-32768,32767)
        starts.append((symbol,pos))
    bad=np.flatnonzero(np.any(actual!=expected,axis=1))
    assert not len(bad),(test,len(bad),bad[:8])
    # Both MASO2 wake entries have an empty source data chunk.
    assert [s for s,p in starts if s in (62,63)]==[63,62]
    print(test,len(events),"requests",len(actual),"frames matched, starts",starts)


def route_rd(device):
    test="rd-route-"+device
    actual=np.fromfile(root/f"{test}.pcm",dtype="<i2").reshape(-1,2)
    expected=np.zeros_like(actual,dtype=np.int32)
    voices=[]
    buffers={}
    previous=starts=stops=duplicates=empty=0
    def advance(end):
        nonlocal previous
        assert previous<=end<=len(actual)
        for j,voice in enumerate(voices):
            if voice is None:
                continue
            i,start=voice
            wave=buffers[i]
            last=min(start+len(wave),end)
            block=expected[previous:last]
            block[:]=np.clip(block+wave[previous-start:last-start],-32768,32767)
            if last==start+len(wave):
                voices[j]=None
        previous=end

    rows=(root/f"{test}.txt").read_bytes().splitlines()
    assert len(rows)==(292 if device=="keyboard" else 311)
    for row in rows:
        pos,i,kind,_,symbol,role,ms=map(int,row.split(maxsplit=7)[:7])
        assert pos%1024==0 and 0<=pos-ms*441//10<2048,(test,pos,ms)
        advance(pos)
        slot=next((k for k,v in enumerate(voices) if v and v[0]==i),None)
        if kind==2:
            if slot is not None:
                voices[slot]=None
                stops+=1
            continue
        assert kind in (0,3)
        if slot is not None:
            if kind==3:
                voices[slot]=(i,pos)
            else:
                duplicates+=1
            continue
        if i not in buffers:
            buffers[i]=np.fromfile(root/f"{test}-{i}.raw",dtype="<i2").reshape(-1,2)
        if not len(buffers[i]):
            assert (root/f"{test}-{i}.wav").read_bytes()[36:44]==b"data"+bytes(4)
            empty+=1
            continue
        if None not in voices:
            voices.append(None)
        voices[voices.index(None)]=(i,pos)
        starts+=1
    advance(len(actual))
    bad=np.flatnonzero(np.any(actual!=expected,axis=1))
    print(test,len(rows),"commands",len(actual),"frames",starts,"starts",stops,"stops",
          duplicates,"suppressed",empty,"empty",len(voices),"slots")
    assert not len(bad),(test,len(bad),bad[:8])
    assert starts and stops and duplicates and empty


def compare_fights():
    for game,actor in [("smuta",218),("rd",63)]:
        steady,names=fight_log(game+"-steady",actor)
        variable,other=fight_log(game+"-variable",actor)
        assert names==other and len(names)==(11 if game=="smuta" else 18)
        assert [e[1:5] for e in steady]==[e[1:5] for e in variable],game
        for a,b in zip(steady,variable):
            assert abs(a[-1]-b[-1])<=150
        for suffix,events in [("-steady",steady),("-variable",variable)]:
            if game=="smuta":
                compare(game+suffix)
            else:
                compare_rd(game+suffix,events)


def compare_entry():
    for game,actor in [("smuta",218),("rd",63)]:
        previous=None
        for delay in (165,2200):
            test=f"{game}-entry-{delay}"
            events,names=fight_log(test,actor)
            # Map playback time back to the first free movement tick.
            def tick(ms):
                return (ms-275-delay)//55-1 if ms>275 else ms//55-9
            timeline=[(tick(ms),symbol,role,kind,name)
                      for (_,_,kind,symbol,role,ms),name in zip(events,names)]
            if previous is not None:
                assert timeline==previous,(test,timeline)
            previous=timeline
            attacks=[(t,s,name) for t,s,role,kind,name in timeline if role==2 and kind==0]
            assert attacks==([(44,218,b"s2_005.wav")] if game=="smuta" else
                             [(35,63,b"AMAM.WAV"),(45,62,b"AMAM.WAV")]),attacks
            if game=="smuta":
                assert [(t,s) for t,s,role,k,n in timeline if role==1]==[
                    (-8,218)]
                assert [name for t,s,role,k,name in timeline if t==23]==[b'SEKIRA.WAV']
                assert [t for t,s,role,k,name in timeline if role==0 and k==0]==[23,58,75,92]
                compare(test)
            else:
                assert [(t,s) for t,s,role,k,n in timeline if role==1]==[(24,62),(24,63)]
                assert [t for t,s,role,k,name in timeline if role==0 and k==0]==[46,55,65,75]
                compare_rd(test,events)


if sys.argv[1:]==["--entry"]:
    compare_entry()
elif sys.argv[1:]==["--rd-routes"]:
    route_rd("keyboard")
    route_rd("twin")
elif sys.argv[1:]==["--routes"]:
    compare("route-keyboard")
    compare("route-twin")
elif sys.argv[1:]==["--fight"]:
    compare_fights()
else:
    for test in range(6):
        compare(test)
assert hashlib.sha256(exe.read_bytes()).hexdigest() == digest
