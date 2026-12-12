"""Test the unpacked Windows program without using developer DLLs or user profiles."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import uuid
import time
import zipfile
import wave
import struct

from PIL import Image

root = Path(__file__).resolve().parents[2]
build = root / "build/windows"
package = root / "artifacts/windows/SmutaRD-Windows-x64-prototype.zip"
members = {"smutard.exe", "SDL2.dll", "README.md", "smuta/", "rd/"}
members.update("licenses/" + name for name in (
    "SmutaRD-MIT.txt", "SDL2.txt", "LLVM.txt", "LICENSE.stb", "LICENSE.miniaudio", "COPYING",
    "COPYING.MinGW-w64-runtime.txt", "COPYING.MinGW-w64.txt", "COPYING.winpthreads.txt",
    "COPYING.winstorecompat.txt"))
# All runtime files are disposable copies. Never launch against a user's installed profile.
env = dict(os.environ, SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="windows",
           PATH=os.pathsep.join([str(Path(os.environ["SystemRoot"]) / "System32"), os.environ["SystemRoot"]]))


def unpack(dest):
    with zipfile.ZipFile(package) as archive:
        assert archive.testzip() is None
        assert set(archive.namelist()) == members and len(archive.namelist()) == len(members)
        archive.extractall(dest)
    for name in ("smutard.exe", "SDL2.dll"):
        assert (dest / name).read_bytes() == (build / name).read_bytes()
    for name in ("smuta", "rd"):
        assert not list((dest / name).iterdir())


def install(dest, game):
    files = (["smuta/SMUTA.DAT", "smuta/CD.DAT", "smuta/CD/track04.ogg"] if game == "smuta" else
             ["rd/data/Rd-1.dat", "rd/data/Rd.ini"] + [f"rd/data/Level{i}-1.lv" for i in range(1, 12)])
    for name in files:
        (dest / name).parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(build / name, dest / name)


def profile(dest, game, music=True):
    path = dest / "user-data" / game
    path.mkdir(exist_ok=True, parents=True)
    index = 0 if game == "smuta" else 1
    (path / "settings.ini").write_text(f"resolution {index}\nmusic {int(music)}\nvolume 100\n", "ascii")


def capture(dest, cwd, game, api, lang, *extra, level=1, frames=1, audio=None):
    bmp = cwd / f"Снимок {game} {api} {lang} {level} {frames}.bmp"
    assert not bmp.exists()
    local = env.copy()
    if api == "software":
        local.update(SDL_VIDEODRIVER="dummy")
    if audio:
        local.pop("SDL_DISKAUDIODELAY", None)
        local.update(SDL_AUDIODRIVER="disk", SDL_DISKAUDIOFILE=audio.name)
    args = [dest / "smutard.exe", "--game", game, "--language", lang, "--renderer", api, "--level",
            str(level), "--frames", str(frames), "--capture", bmp, *extra]
    result = subprocess.run(args, cwd=cwd, env=local, capture_output=True, timeout=30)
    assert result.returncode == 0, (args, result.stderr)
    assert result.stdout.startswith(f"{game} {api} frames={frames} ".encode()), result.stdout
    with Image.open(bmp) as image:
        assert image.size == ((320, 240) if game == "smuta" else (640, 480)), (args, image.size)
        assert len(image.convert("RGB").getcolors(1 << 20)) > 20
    if audio:
        assert audio.is_file() and audio.stat().st_size >= 4096, (result.stderr, list(cwd.glob("*.pcm")))
    return bmp


def save(dest, cwd, game, level, difficulty):
    # Direct start writes a checkpoint only outside --frames. Run without a
    # display or physical audio, stop just this test process after atomic rename.
    target = dest / "user-data" / game / "checkpoint.txt"
    old = target.read_bytes() if target.exists() else None
    with subprocess.Popen([dest / "smutard.exe", "--game", game, "--level", str(level),
                           "--difficulty", str(difficulty), "--renderer", "software"],
                          cwd=cwd, env=dict(env, SDL_VIDEODRIVER="dummy"),
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as proc:
        try:
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline:
                if proc.poll() is not None:
                    raise RuntimeError(proc.stderr.read())
                try:
                    snapshot = target.read_bytes()
                except (FileNotFoundError, PermissionError):
                    # Rename can briefly make a new checkpoint unreadable.
                    snapshot = None
                if snapshot is not None and snapshot != old:
                    data = snapshot.decode("ascii").split()
                    assert len(data) == 37 and data[:2] == ["SmutaRD-3", str(level)], data
                    assert data[-2:] == [str(difficulty), "5"], data
                    return snapshot
                time.sleep(.025)
            raise TimeoutError(target)
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=5)


def menu_input(dest, cwd, game, letter, idle_audio=None):
    import ctypes as ct
    from ctypes import wintypes as wt

    user = ct.WinDLL("user32", use_last_error=True)
    callback = ct.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    from contextlib import contextmanager
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    user.CreateDesktopW.restype = wt.HANDLE
    user.CreateDesktopW.argtypes = [wt.LPCWSTR, wt.LPCWSTR, ct.c_void_p, wt.DWORD, wt.DWORD, ct.c_void_p]
    user.EnumDesktopWindows.argtypes = [wt.HANDLE, callback, wt.LPARAM]
    user.CloseDesktop.argtypes = [wt.HANDLE]
    kernel.WaitForSingleObject.argtypes = [wt.HANDLE, wt.DWORD]
    kernel.CloseHandle.argtypes = [wt.HANDLE]
    kernel.TerminateProcess.argtypes = [wt.HANDLE, wt.UINT]

    class Startup(ct.Structure):
        _fields_ = [("cb", wt.DWORD), ("reserved", wt.LPWSTR), ("desktop", wt.LPWSTR),
                    ("title", wt.LPWSTR), ("options", wt.DWORD * 8), ("show", wt.WORD),
                    ("reserved2", wt.WORD), ("buffer", ct.c_void_p), ("streams", wt.HANDLE * 3)]

    class Process(ct.Structure):
        _fields_ = [("handle", wt.HANDLE), ("thread", wt.HANDLE), ("pid", wt.DWORD), ("tid", wt.DWORD)]

        def poll(self):
            return kernel.WaitForSingleObject(self.handle, 0) == 0

        def wait(self):
            assert kernel.WaitForSingleObject(self.handle, 5000) == 0
            status = wt.DWORD()
            assert kernel.GetExitCodeProcess(wt.HANDLE(self.handle), ct.byref(status))
            assert status.value == 0, status.value

    @contextmanager
    def isolated(args, environment):
        # Keep the game window off the interactive desktop.
        info = Startup()
        info.cb = ct.sizeof(info)
        info.desktop = "SmutaRD-" + uuid.uuid4().hex
        desktop = user.CreateDesktopW(info.desktop, None, None, 0, 0x1ff, None)
        if not desktop:
            raise ct.WinError(ct.get_last_error())
        proc = Process()
        try:
            cmd = ct.create_unicode_buffer(subprocess.list2cmdline(args))
            block = ct.create_unicode_buffer("\0".join(k + "=" + environment[k] for k in sorted(environment)) + "\0")
            if not kernel.CreateProcessW(str(args[0]), cmd, None, None, False, 0x400, block,
                                         str(cwd), ct.byref(info), ct.byref(proc)):
                raise ct.WinError(ct.get_last_error())
            kernel.CloseHandle(proc.thread)
            try:
                yield proc, desktop
            finally:
                if not proc.poll():
                    kernel.TerminateProcess(proc.handle, 1)
                    kernel.WaitForSingleObject(proc.handle, 5000)
                kernel.CloseHandle(proc.handle)
        finally:
            user.CloseDesktop(desktop)

    user.GetWindowThreadProcessId.argtypes = [wt.HWND, ct.POINTER(wt.DWORD)]
    user.GetClassNameW.argtypes = [wt.HWND, wt.LPWSTR, ct.c_int]
    user.PostMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
    keys = {"E": 13, "D": 40, "U": 38, "B": 27, letter: ord(letter)}
    folder = dest / "user-data" / game
    checkpoint = folder / "checkpoint.txt"
    original = checkpoint.read_bytes()
    settings = folder / "settings.ini"
    controls = folder / "controls.ini"

    def wait_for(test, label):
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            if proc.poll():
                raise RuntimeError(label)
            try:
                if test():
                    return
            except (PermissionError, FileNotFoundError):
                # Windows can deny a simultaneous read during settings replacement.
                pass
            time.sleep(.025)
        raise TimeoutError((game, label, settings.read_text("ascii")))

    def owned(hwnd):
        pid = wt.DWORD()
        user.GetWindowThreadProcessId(hwnd, ct.byref(pid))
        return pid.value == proc.pid

    @callback
    def find(hwnd, unused):
        name = ct.create_unicode_buffer(128)
        if owned(hwnd) and user.GetClassNameW(hwnd, name, 128) and name.value == "SDL_app":
            windows.append(hwnd)
        return True

    def send(sequence):
        for ch in sequence:
            vk = keys[ch]
            flags = 1 | (user.MapVirtualKeyW(vk, 0) << 16) | ((ch in ("U", "D")) << 24)
            for msg, bits in [(0x100, flags), (0x101, flags | 0xc0000000)]:
                assert owned(hwnd)
                if not user.PostMessageW(hwnd, msg, vk, bits):
                    raise ct.WinError(ct.get_last_error())
            time.sleep(.035)

    native, translated = ("ru", "en") if game == "smuta" else ("en", "ru")
    for restart in (False, True):
        args = [dest / "smutard.exe", "--game", game, "--renderer", "software"]
        local = env.copy()
        if idle_audio:
            local.update(SDL_AUDIODRIVER="disk", SDL_DISKAUDIOFILE=str(idle_audio))
            local.pop("SDL_DISKAUDIODELAY", None)
            args.append("--no-mouselook")
        with isolated(args, local) as (proc, desktop):
            windows = []
            wait_for(lambda: user.EnumDesktopWindows(desktop, find, 0) and windows, "SDL window")
            hwnd = windows[0]
            time.sleep(.35)
            assert owned(hwnd)
            if idle_audio:
                before = checkpoint.stat().st_mtime_ns
                send("EDE")
                wait_for(lambda: checkpoint.stat().st_mtime_ns != before, "first level")
                time.sleep(.8)
                send("E")
                time.sleep(4)
                assert owned(hwnd) and user.PostMessageW(hwnd, 0x10, 0, 0)
                proc.wait()
                return
            # One toggle on each launch proves the second launch used the saved language.
            send("EDDDEEDDE")
            lang = native if restart else translated
            wait_for(lambda: "language " + lang in settings.read_text("ascii").splitlines(), "language")
            if not restart:
                # Back to Settings, Controls, Keys, Use.
                send("BDDEE" + "D" * 11 + "E" + letter)
                wait_for(lambda: controls.exists() and "use=" + letter in
                         controls.read_text("utf8").splitlines(), "rebind")
                send("BBBB")
                proc.wait()
            else:
                before = checkpoint.stat().st_mtime_ns
                send("BBUUE")
                wait_for(lambda: checkpoint.stat().st_mtime_ns != before and
                         checkpoint.read_bytes() == original, "Continue")
                time.sleep(.6)
                # Only a bound Use key confirms the attempt here. Otherwise
                # Escape confirms it and the subsequent keys cannot restart.
                send(letter)
                before = checkpoint.stat().st_mtime_ns
                send("BDE")
                wait_for(lambda: checkpoint.stat().st_mtime_ns != before and
                         checkpoint.read_bytes() == original, "pause and restart")
                assert owned(hwnd) and user.PostMessageW(hwnd, 0x10, 0, 0)
                proc.wait()
    print(game, "language, rebind, restart, Continue, bound Use and pause restart passed", flush=True)


def verify(base):
    dest, cwd = base / "Две игры", base / "Рабочая папка"
    cwd.mkdir()
    unpack(dest)
    silent = dict(env, SDL_VIDEODRIVER="dummy")
    for language, phrase in (("ru", "Скопируйте"), ("en", "Copy")):
        result = subprocess.run([dest / "smutard.exe", "--frames", "1", "--language", language],
                                cwd=cwd, env=silent, capture_output=True, timeout=10)
        assert result.returncode == 1
        message = result.stderr.decode("utf8")
        for token in (phrase, str(dest), "smuta/SMUTA.DAT", "rd/data/Rd-1.dat", "rd/data/Level1-1.lv"):
            assert token in message, (token, message)
    install(dest, "rd")
    profile(dest, "rd")
    result = subprocess.run([dest / "smutard.exe", "--frames", "1"], cwd=cwd, env=silent,
                            capture_output=True, timeout=10, check=True)
    assert result.stdout.startswith(b"rd software ")
    first_map = dest / "rd/data/Level1-1.lv"
    first_map.rename(base / first_map.name)
    result = subprocess.run([dest / "smutard.exe", "--frames", "1"], cwd=cwd, env=silent,
                            capture_output=True, timeout=10)
    assert result.returncode == 1 and b"Level1-1.lv" in result.stderr
    capture(dest, cwd, "rd", "software", "ru", level=2)
    install(dest, "smuta")
    profile(dest, "smuta")
    result = subprocess.run([dest / "smutard.exe", "--frames", "1"], cwd=cwd, env=silent,
                            capture_output=True, timeout=10, check=True)
    assert result.stdout.startswith(b"smuta software ")
    (base / first_map.name).rename(first_map)
    print("empty, RD-only and incomplete installations checked", flush=True)
    for game in ("smuta", "rd"):
        for lang in ("ru", "en"):
            for api in ("software", "opengl", "gles2"):
                capture(dest, cwd, game, api, lang)
        print(game, "six launches using adjacent data, language flags and separate resolutions", flush=True)
    first = save(dest, cwd, "smuta", 1, 1)
    other = save(dest, cwd, "rd", 11, 1)
    assert save(dest, cwd, "smuta", 10, 2) != first
    assert (dest / "user-data/rd/checkpoint.txt").read_bytes() == other
    assert not list((dest / "user-data").rglob("*.tmp"))
    print("checkpoint creation, replacement and isolation passed", flush=True)
    for enabled in (False, True):
        profile(dest, "smuta", enabled)
        pcm = cwd / f"music-{enabled}.pcm"
        capture(dest, cwd, "smuta", "software", "ru", frames=24 + int(enabled), audio=pcm)
        assert any(pcm.read_bytes()) == enabled, (enabled, pcm.stat().st_size)
    print("Smuta OGG on and off verified through silent disk driver", flush=True)
    menu_input(dest, cwd, "smuta", "J")
    menu_input(dest, cwd, "rd", "K")
    standalone = base / "Отдельный запуск"
    unpack(standalone)
    for game in ("smuta", "rd"):
        capture(standalone, cwd, game, "software", "en", "--data-root", dest, level=2)
    assert not (standalone / "user-data").exists() and not (cwd / "user-data").exists()
    print("explicit data root and working directory isolation passed")


def idle_audio(base):
    dest, cwd = base / "game", base / "launch"
    cwd.mkdir()
    unpack(dest)
    for game in ("smuta", "rd"):
        install(dest,game)
        profile(dest,game,False)
        save(dest,cwd,game,1,1)
        pcm = build / "voice-trace" / (game+"-package.pcm")
        pcm.parent.mkdir(exist_ok=True)
        menu_input(dest,cwd,game,"J",pcm)
        data = pcm.read_bytes()
        assert len(data) >= 44100*4*4 and len(data)%4 == 0
        if game=="smuta":
            # Resource extracted by check-fight-audio with SMUTARD_ENTRY_AUDIO.
            with wave.open(str(build / "voice-trace/smuta-entry-165-0.wav")) as source:
                assert source.getparams()[:3] == (1,1,11025)
                samples = source.readframes(source.getnframes())
            voice = b"".join(struct.pack("<h",(v-128)*64)*8 for v in samples)
            assert len(samples)==17633 and voice.strip(b"\0")
            assert data.strip(b"\0")==voice.strip(b"\0"), "Missing, clipped or repeated wake voice"
        else:
            assert not any(data), "Unexpected sound at RD spawn"
        print(game,len(data)//4,"stereo frames, stationary start passed",flush=True)


if __name__ == "__main__":
    import sys
    if not __debug__:
        raise SystemExit("Run without -O")
    print(package.name, hashlib.sha256(package.read_bytes()).hexdigest(), flush=True)
    # Inherit the build directory's ACL, including in restricted Windows sessions.
    temp = build / ("package " + uuid.uuid4().hex)
    temp.mkdir()
    try:
        if sys.argv[1:] == ["--idle-audio"]:
            idle_audio(temp)
        else:
            verify(temp)
    finally:
        if temp.resolve().parent == build.resolve():
            shutil.rmtree(temp)
