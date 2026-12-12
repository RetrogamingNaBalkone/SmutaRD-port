"""Compare every pixel crossing the first ledge, from approach to run-out."""
from pathlib import Path
import sys
from PIL import Image, ImageChops


def frame(api, tick):
    with Image.open(root / f"drop-{api}-{tick}.bmp") as image:
        if image.size != (640, 480):
            raise ValueError(image.size)
        return image.convert("RGB")


root = Path(sys.argv[1])
previous = None
for tick in range(31, 44):
    expected = frame(0, tick)
    if previous is not None and not ImageChops.difference(previous, expected).getbbox():
        raise ValueError(f"Frozen display at {tick}")
    for api in (1, 2):
        box = ImageChops.difference(expected, frame(api, tick)).getbbox()
        if box:
            raise ValueError(f"Renderer {api}, tick {tick}, differing bounds {box}")
    previous = expected
print("13 consecutive descent frames match on all three backends")
