"""Delete disposable test runs without following links to installed games."""
import argparse
import os
from pathlib import Path
import re
import shutil
import stat

BUILD = Path(__file__).resolve().parents[2] / "build/windows"
RUNS = ("campaign-runs", "menu-runs", "restart-runs", "profile-runs")


def linked(path):
    info = path.lstat()
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, "st_file_attributes", 0) & 0x400)


def remove_run(path):
    path = path.absolute()
    parent = path.parent
    pattern = r"\d+" if parent.name == "profile-runs" else r"[a-f0-9]{32}"
    if (parent.name not in RUNS or parent.parent != BUILD or
            not re.fullmatch(pattern, path.name) or path.resolve() != path or linked(path)):
        raise ValueError(f"Outside the test run directories: {path}")
    links = []
    def fail(error):
        raise error
    for folder, dirs, files in os.walk(path, onerror=fail):
        for name in dirs[:]:
            child = Path(folder) / name
            if linked(child):
                if name not in ("smuta", "rd") or child.resolve() != (BUILD / name).resolve():
                    raise ValueError(f"Unexpected link: {child}")
                dirs.remove(name)
                links.append(child)
        for name in files:
            if linked(Path(folder) / name):
                raise ValueError(f"Unexpected file link in {folder}")
    # Unlink directory junctions themselves before deleting any regular tree.
    for link in links:
        if link.is_symlink():
            link.unlink()
        else:
            link.rmdir()
    shutil.rmtree(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="+", type=Path)
    for entry in parser.parse_args().paths:
        remove_run(entry)
