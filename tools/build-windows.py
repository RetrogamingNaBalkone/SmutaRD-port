"""Build the Windows x64 prototype without reading or packaging game data."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import uuid
import zipfile


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build/windows"
PACKAGE = ROOT / "artifacts/windows/SmutaRD-Windows-x64-prototype.zip"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def build(llvm, sdk, jobs, stage):
    triple = "x86_64-w64-mingw32"
    prefix = sdk / triple
    output = stage / "bin"
    subprocess.run([
        "cmake", "-S", ROOT, "-B", stage, "-G", "MinGW Makefiles",
        "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_C_COMPILER={llvm}/bin/clang.exe",
        f"-DCMAKE_CXX_COMPILER={llvm}/bin/clang++.exe",
        f"-DCMAKE_PREFIX_PATH={prefix}",
        f"-DSDL2_DIR={prefix}/lib/cmake/SDL2",
        f"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY={output}",
    ], check=True)
    subprocess.run(["cmake", "--build", stage, "--target", "smutard",
                    "--parallel", str(jobs)], check=True)
    if (output / "SDL2.dll").read_bytes() != (prefix / "bin/SDL2.dll").read_bytes():
        raise ValueError("Unexpected SDL2 runtime")
    files = {
        "smutard.exe": output / "smutard.exe",
        "SDL2.dll": output / "SDL2.dll",
        "README.md": ROOT / "docs/windows.md",
        "licenses/SmutaRD-MIT.txt": ROOT / "LICENSE",
        "licenses/SDL2.txt": sdk / "LICENSE.txt",
        "licenses/LLVM.txt": llvm / "LICENSE.TXT",
    }
    for name in ("Rubik-OFL.txt", "RuslanDisplay-OFL.txt"):
        files["licenses/" + name] = ROOT / "third_party/menu" / name
    for name in ("LICENSE.stb", "LICENSE.miniaudio"):
        files["licenses/" + name] = ROOT / "third_party/audio" / name
    for name in ("COPYING", "COPYING.MinGW-w64-runtime.txt", "COPYING.MinGW-w64.txt",
                 "COPYING.winpthreads.txt", "COPYING.winstorecompat.txt"):
        files["licenses/" + name] = llvm / triple / "share/mingw32" / name

    payload = {name: path.read_bytes() for name, path in files.items()}
    if not all(payload.values()):
        raise ValueError("Empty file in Windows payload")
    payload.update({"rd/": b"", "smuta/": b""})
    archive = stage / PACKAGE.name
    with zipfile.ZipFile(archive, "w") as out:
        for name, data in sorted(payload.items()):
            # Fixed date, flags and order, independent of source timestamps.
            info = zipfile.ZipInfo(name)
            info.create_system = 0
            info.external_attr = 0x10 if name.endswith("/") else 0x20
            out.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(archive) as check:
        if (check.namelist() != sorted(payload) or check.testzip() is not None or
                any(check.read(name) != data for name, data in payload.items())):
            raise ValueError("Windows ZIP validation failed")
    return output, archive


def publish(source, target):
    if target.is_file() and source.read_bytes() == target.read_bytes():
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as tmp:
        tmp.write(source.read_bytes())
    try:
        os.replace(tmp.name, target)
    finally:
        Path(tmp.name).unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm", type=Path, required=True, help="LLVM-MinGW root containing bin/clang.exe")
    parser.add_argument("--sdl2", type=Path, required=True, help="SDL2 MinGW development archive root")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--repeat", action="store_true", help="compare two clean builds before publishing")
    args = parser.parse_args()
    if args.jobs < 1 or not shutil.which("cmake") or not shutil.which("mingw32-make"):
        parser.error("Use positive --jobs and put cmake and mingw32-make on PATH")
    BUILD.mkdir(parents=True, exist_ok=True)
    # Inherit the build directory's ACL so CMake and the compiler can
    # access the same staging tree in a restricted Windows session.
    folder = BUILD / ("release-" + uuid.uuid4().hex)
    folder.mkdir()
    try:
        inputs = args.llvm.resolve(), args.sdl2.resolve(), args.jobs
        output, archive = build(*inputs, Path(folder) / "first")
        if args.repeat:
            _, other = build(*inputs, Path(folder) / "second")
            if archive.read_bytes() != other.read_bytes():
                raise ValueError("Clean builds did not produce identical archives")
            print("Two clean builds matched")
        for name in ("SDL2.dll", "smutard.exe"):
            publish(output / name, BUILD / name)
            print(name, sha((BUILD / name).read_bytes()))
        publish(archive, PACKAGE)
        print(PACKAGE.name, PACKAGE.stat().st_size, sha(PACKAGE.read_bytes()))
    finally:
        if folder.resolve().parent == BUILD.resolve() and not folder.is_symlink():
            shutil.rmtree(folder)


if __name__ == "__main__":
    main()
