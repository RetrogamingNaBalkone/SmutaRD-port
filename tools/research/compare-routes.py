"""Compare first-level route captures. Pass software, desktop GL and GLES2 run roots."""
from collections import Counter
from pathlib import Path
import sys

from PIL import Image, ImageChops, ImageStat


def read(path):
    with Image.open(path) as image:
        assert image.size == (640, 480), path
        return image.convert("RGB")


def compare(name, count, drops, doors, groups):
    paths = [Path(root) / name / "campaign-qa" / "captures" for root in sys.argv[1:]]
    logs = [(p / "frames.txt").read_bytes() for p in paths]
    assert logs[0] == logs[1] == logs[2], name
    lines = logs[0].decode().splitlines()
    events = Counter(t for line in lines for t in line.replace(",", " ").split() if t.isalpha())
    assert events == Counter(drop=drops, door=doors, group=groups, exit=1), (name, events)
    errors = {}
    for line in lines:
        frame = int(line.split()[0])
        sw, gl, es = [read(p / f"{frame}.bmp") for p in paths]
        assert sw.getbbox() and gl.getbbox(), (name, frame, "blank")
        assert not ImageChops.difference(gl, es).getbbox(), (name, frame, "GL vs ES")
        errors[frame] = sum(ImageStat.Stat(ImageChops.difference(sw, gl)).mean) / 3
    assert len(errors) == len(lines) == count, name
    mean = sum(errors.values()) / count
    worst = max(errors, key=errors.get)
    print(name, count, events, f"RGB MAE {mean:.3f}, peak {errors[worst]:.3f} at {worst}")
    # Windows reference routes. Catch a return to perspective texture mapping on planes or walls.
    assert mean < 0.06 and errors[worst] < 0.3, name


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    compare("smuta-keyboard", 172, 24, 5, 3)
    compare("smuta-twin", 170, 23, 5, 3)
    compare("rd-keyboard", 99, 5, 0, 16)
    compare("rd-twin", 105, 6, 0, 16)
