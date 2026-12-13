"""Compare first-fight captures from check-fight-input --capture 0, 1 and 2."""
from pathlib import Path

import numpy as np
from PIL import Image


def read(path):
    with Image.open(path) as image:
        assert image.size == (640, 480)
        return np.array(image.convert("RGB"))


def compare(game, ticks, base=None, level7=False):
    base = base or Path("research/evidence/first-fight") / game
    counts = []
    for tick in ticks:
        sprites = [read(base / f"impact-{api}" / f"{tick}-sprites.png") for api in range(3)]
        for api in (1, 2):
            assert np.array_equal(sprites[0],sprites[api]), (game,tick,"sprite depth",api)
        frames = np.array([
            [read(base / f"impact-{api}" / f"{tick}{suffix}.png")
             for suffix in ("", "-nohit", "-noactor")]
            for api in range(3)
        ])
        # On the Windows reference drivers the two GL contexts agree
        # on the whole frame, including the surrounding geometry.
        assert np.array_equal(frames[1], frames[2]), (game, tick, "GL vs ES")
        if game == "smuta":
            # At 640x480 the original doubles FONT8 and anchors the counters
            # to the lower 400 rows. Check both regular and damage palettes.
            for x in (20, 580):
                counters = frames[:, 0, 456:476, x:x+64]
                ink = np.all(counters == [244, 244, 244], axis=-1) | np.all(counters == [252, 184, 184], axis=-1)
                assert ink[0].any() and np.all(ink == ink[0]), (game, tick, x, "counter")
        # For each layer include pixels where either backend differs from
        # its background. A sprite can match a background colour in just one
        # renderer because walls are texture mapped differently.
        covered = (frames[:2, :-1] != frames[:2, 1:]).any(axis=(0, 4))
        for layer, mask in enumerate(covered):
            different = (frames[0, layer] != frames[1, layer]).any(axis=2)
            assert not (different & mask).any(), (game, tick, layer, (different & mask).sum())
        impact, actor = covered.sum(axis=(1, 2))
        if level7:
            expect_hit = 2 <= tick < 17
            expect_actor = tick < 17
        elif game == "rd":
            expect_hit = 53 <= tick <= 68
            expect_actor = tick <= 66
        else:
            expect_hit = 67 <= tick <= 81 or 144 <= tick <= 160
            expect_actor = tick <= 160
        assert bool(impact) == expect_hit and bool(actor) == expect_actor, (game, tick, impact, actor)
        if game == "smuta" and tick == 157:
            # Include both leaves on the right, with their shared edge and
            # the world visible at the bottom of the doorway.
            background = np.array([read(base / f"impact-{api}" / "157-nopanel.png") for api in range(3)])
            assert np.array_equal(background[1], background[2])
            panel = (frames[:, 0] != background).any(axis=(0, 3))
            mismatch = (frames[0, 0] != frames[1, 0]).any(axis=2) & panel
            assert panel.sum() > 50000 and not mismatch.any(), mismatch.sum()
            print("Angled panels", mismatch.sum(), "different pixels of", panel.sum())
        counts.append((impact, actor))
    print(game, len(counts) * 12 + (3 if game == "smuta" and not level7 else 0), "captures, matching impact and actor pixels",
          np.sum(counts, axis=0).tolist())


if __name__ == "__main__":
    compare("smuta", [*range(66, 83), *range(144, 163)])
    compare("rd", range(52, 70))
