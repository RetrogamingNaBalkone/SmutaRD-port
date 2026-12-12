"""Compare moving sprites and effects against the actual background at route markers."""
from pathlib import Path
import sys
from PIL import Image, ImageChops


def read(path):
    with Image.open(path) as image:
        assert image.size == (640, 480), path
        return image.convert("RGB")


def changed(a, b):
    r, g, blue = ImageChops.difference(a, b).split()
    return ImageChops.lighter(ImageChops.lighter(r, g), blue).point([0]+[255]*255)


def compare(name, expected):
    paths = [Path(root)/name/"campaign-qa"/"captures" for root in sys.argv[1:]]
    logs = [(p/"frames.txt").read_bytes() for p in paths]
    assert logs[0] == logs[1] == logs[2], name
    sprites = [(p/"sprites.txt").read_bytes() for p in paths]
    assert sprites[0] == sprites[1] == sprites[2], name
    if name == "smuta-keyboard":
        poses = [line.split() for line in sprites[0].decode().splitlines() if line.startswith("60 ")]
        assert [p[1] for p in poses[:2]] == ["196", "202"] and poses[0][2] == poses[1][2]
    stats = [[], []]
    for line in logs[0].decode().splitlines():
        frame = line.split()[0]
        prev = None
        for index, suffix in enumerate(("-world", "-actors", "")):
            sw, gl, es = [read(p/(frame+suffix+".bmp")) for p in paths]
            assert not ImageChops.difference(gl, es).getbbox(), (name, frame, suffix)
            if prev:
                mask = ImageChops.lighter(changed(sw, prev[0]), changed(gl, prev[1]))
                count = mask.histogram()[255]
                if count:
                    bad = ImageChops.darker(changed(sw, gl), mask)
                    stats[index-1].append((bad.histogram()[255], count, int(frame), bad.getbbox()))
            prev = sw, gl
    for layer, samples, count in zip(("actors", "effects"), stats, expected):
        print(name, layer, len(samples), "frames", sum(s[1] for s in samples), "pixels",
              sum(s[0] for s in samples), "differ", flush=True)
        assert len(samples) == count and not any(s[0] for s in samples), (name, layer, max(samples, default=None))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    compare("smuta-keyboard", (155, 39))
    compare("smuta-twin", (142, 39))
    compare("rd-keyboard", (98, 17))
    compare("rd-twin", (98, 40))
