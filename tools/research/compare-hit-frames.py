"""Check the first encounter captures against the original Windows display formats."""
from pathlib import Path
from itertools import groupby

import numpy as np
from PIL import Image

from display_colors import resource

root = Path("research/evidence/first-fight")


def read(path):
    with Image.open(path) as image:
        return np.array(image.convert("RGB"))


def packed(a):
    return a.astype(np.int32) @ [65536, 256, 1]


def attack_cycle(native, port):
    """Compare pose order without assuming that screen and memory were read atomically."""
    rows = {int(r.split()[0]): r for r in (port / "ticks.txt").read_text("cp1251").splitlines()}
    samples = {}
    ticks = []
    port_poses = []
    for tick in range(68, 102):
        row = rows[tick]
        pose = int(row.split(" actor 218 ")[1].split()[0])
        flash = int(row.split()[5])
        port_poses.append(pose)
        if flash:
            ticks.append(tick)
        samples.setdefault((pose, flash), []).append(read(port / f"{tick}.png")[95:600:3, :300:3].copy())
    assert ticks == [82, 99]
    # Keep only pixels stable across repetitions of a pose, excluding the moving hand.
    # Require variation between unflashed poses, not just a change of palette.
    keys = sorted(samples)
    images = np.array([samples[k][0] for k in keys])
    stable = np.logical_and.reduce([np.all(np.array(v) == v[0], axis=(0, 3)) for v in samples.values()])
    mask = stable & np.any(images[:-1] != images[0], axis=(0, 3))
    assert mask.sum() > 9000
    expected = [(p, 0) for p in range(238, 243)] + [(243, 1), (243, 0)]
    assert set(keys) == set(expected)
    poses = []
    for frame in range(87, 129):
        capture = read(native / f"{frame:03}.png")[95:600:3, :300:3]
        hits = np.where(np.all(images[:, mask] == capture[mask], axis=(1, 2)))[0]
        assert len(hits) == 1, (frame, hits)
        poses.append(keys[hits[0]])
    assert [k for k, _ in groupby(poses)] == expected * 2
    assert [p for p, _ in groupby(port_poses)] == list(range(238, 244)) * 2
    times = {int(r[0]): (float(r[1]), float(r[2]), int(r[7]))
             for line in (native / "time.txt").read_text().splitlines()
             if (r := line.split())[0] != "key"}
    flashes = [i for i, (_, active) in enumerate(poses, 87) if active]
    losses = [i for i in range(87, 129) if times[i][2] < times[i-1][2]]
    assert flashes == [104, 124] and losses == [104, 123]
    # Bound each onset between the preceding and the current screen/HP sample.
    for (first, last), column in ((flashes, 0), (losses, 1)):
        shortest = times[last-1][column] - times[first][column]
        longest = times[last][column] - times[first-1][column]
        assert shortest <= (ticks[1] - ticks[0]) * .055 <= longest
    print("Smuta two attack cycles, 42 captures,", mask.sum(), "pose pixels, 17 ticks between hits")


def smuta():
    palette = np.frombuffer(resource(b"GAMEP1"), np.uint8).reshape(256, 3)
    flash = palette.copy()
    flash[:, 0] = np.minimum(63, flash[:, 0] + flash[:, 0] // 2)
    flash[:, 1:] -= flash[:, 1:] // 4
    normal, red = packed(palette * 4), packed(flash * 4)
    native = root / "smuta/native-11-33-1797066857747085300"
    port = root / "smuta/11-33-77"
    attack_cycle(native, port)
    for frame, tick in [(104, 82), (124, 99)]:
        for delta in (-1, 0, 1):
            a = read(native / f"{frame+delta:03}.png")
            b = read(port / f"{tick+delta}.png")
            for image in (a, b):
                colors = np.unique(packed(image))
                assert np.isin(colors, red if not delta else normal).all(), (frame, delta)
                assert not np.isin(colors, normal if not delta else red).all()
            # Compare glyph masks separately from the animated scene behind them.
            ink = [244, 244, 244] if delta else [252, 184, 184]
            for x, y, w in [(32, 38, 332), (32, 721, 102), (928, 721, 96)]:
                masks = [np.all(image[y:y+38, x:x+w] == ink, axis=2) for image in (a, b)]
                assert masks[0].any() and np.array_equal(*masks), (frame, delta, x, y)
            if delta == 0:
                diff = np.any(a != b, axis=2)
                assert not diff[140:490, :160].any()
                assert not diff[495:625, 10:133].any()
                assert not diff[99:380,404:834].any()  # wall
                assert not diff[701:760,400:650].any()  # floor
                assert not diff[90:541,155:386].any()  # closed panel beside actor 218
                assert diff.mean() < .009
                print("Smuta", frame, tick, "actor samples exact, full frame mismatch", diff.mean())


def rd():
    native = root / "rd/native-8-24-1797066876463906900"
    port = root / "rd/8-24-77"
    y, x = np.indices((480, 640))
    grid = (y % 2 == 0) & ((x + y // 2) % 2 == 1)
    pairs = [(62, 46), (72, 55), (84, 65), (96, 75), (107, 85), (119, 95)]
    for frame, tick in pairs:
        for delta in (-1, 0, 1):
            a = read(native / f"{frame+delta:03}.png")
            b = read(port / f"{tick+delta}.png")
            # Two consecutive screen grabs captured the second native flash.
            for image, active in [(a, not delta or frame+delta == 73), (b, not delta)]:
                assert bool(np.all(image[grid] == [198, 0, 0])) == active
            if delta == 0:
                diff = np.any(a != b, axis=2)
                assert not diff[435:].any()
                for left in (240, 442):
                    assert diff[286:315, left:left+20].mean() < 0.2
                assert diff[310:425,305:380].mean() < .015
                assert diff[322:426,156:225].mean() < .015
                assert not diff[48:148, 291:346].any()  # upper facade
                assert not diff[243:298, 175:231].any()  # lower step
                assert diff.mean() < .01
                print("RD", frame, tick, "grid and lower HUD exact, full frame mismatch", diff.mean())


if __name__ == "__main__":
    smuta()
    rd()
