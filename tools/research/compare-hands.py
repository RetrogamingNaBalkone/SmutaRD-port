"""Compare the second slot, including active poses against previously captured native windows."""
from pathlib import Path
import subprocess
import itertools

import numpy as np
from PIL import Image

root = Path("build/windows")
subprocess.run([root/"check-hands.exe", root/"smuta", root/"rd", root/"action"], check=True)
for rd, game in enumerate(("smuta", "rd")):
    path = Path("research/evidence/effects/window")/game/"armed.png"
    reference = np.asarray(Image.open(path).convert("RGB")).astype(int)
    data = np.fromfile(root/f"action{rd*100}.bin", dtype="<i4")
    x, y, w, h = data[:4]
    pixels = data[4:].view("uint8").reshape(h, w, 4)
    mask = pixels[:, :, 3] > 0
    assert mask.sum() == (8525 if rd else 29816)
    actual = pixels[mask][:, 2::-1].astype(int)
    expected = reference[y:y+h, x:x+w][mask]
    shift = [3, 2, 3] if rd else [0, 0, 0]
    assert np.array_equal(expected >> shift, actual >> shift)
    assert np.max(abs(expected-actual)) <= rd
    print(game, mask.sum(), "opaque pixels match at", x, y)

    poses = []
    for i in range(7 if rd else 4):
        data = np.fromfile(root/f"action{rd*100+i}.bin", dtype="<i4")
        x, y, w, h = data[:4]
        pixels = data[4:].view("uint8").reshape(h, w, 4)
        mask = pixels[:, :, 3] > 0
        if not rd:
            yy,xx=np.indices(mask.shape)
            # The counter is drawn over the lower right of the Smuta hand.
            mask &= ~((xx+x>=928)&(yy+y>=721)&(yy+y<=749))
        poses.append((x, y, w, h, mask, pixels[mask][:, 2::-1] >> shift))
    sequence = []
    for frame in sorted(path.parent.glob("shot-*.png")):
        image = np.asarray(Image.open(frame).convert("RGB"))
        errors = [np.any((image[y:y+h, x:x+w][mask] >> shift) != rgb, axis=1).sum()
                  for x,y,w,h,mask,rgb in poses]
        sequence.append(int(np.argmin(errors)) if min(errors) == 0 else -1)
    observed = [i for i, group in itertools.groupby(sequence)]
    assert len(sequence) == (108 if rd else 104)
    assert observed == [i % len(poses) for i in range(22 if rd else 10)], observed
    print(game, len(sequence), "captures matched", len(poses), "poses")
