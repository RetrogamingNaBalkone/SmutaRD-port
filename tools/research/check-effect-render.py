"""Compare the 420 frames produced by check-effect-render."""
from pathlib import Path
from PIL import Image, ImageChops, ImageStat

base = Path("research/evidence/effects/projection")
for game in ("smuta", "rd"):
    worst = 0
    for angle in (0, 47, 137, 261):
        for api in range(3):
            hidden, visible, far = [
                Image.open(base / f"{game}-{api}-{angle}-{distance}.bmp").convert("RGB")
                for distance in (710, 780, 900)
            ]
            box = ImageChops.difference(hidden, visible).getbbox()
            assert box and not ImageChops.difference(far, visible).getbbox(), (game, angle, api)
            if not api:
                reference, bounds, baseline = visible, box, hidden
            else:
                assert box == bounds, (box, bounds)
                assert not ImageChops.difference(baseline, hidden).getbbox(), (game, angle, api)
                diff = ImageChops.difference(reference, visible)
                assert not diff.getbbox(), (game, angle, api, diff.getbbox())
                diff = diff.crop(box)
                worst = max(worst, sum(ImageStat.Stat(diff).mean)/3)
    print(game, "36 captures, matching bounds and occlusion, worst RGB MAE inside bounds", round(worst, 3))

for game in ("smuta", "rd"):
    worst_count = 0
    worst_mae = 0
    for frame in (1, 2, 3):
        brightness = []
        for offset in (0, 1, 31, 32, 512, 992):
            sw, gl, es = [
                Image.open(base / f"{game}-enemy-{api}-{frame}-{offset}.bmp").convert("RGB")
                for api in range(3)
            ]
            assert not ImageChops.difference(sw, gl).getbbox(), (game, frame, offset)
            box = sw.getbbox()
            assert box == es.getbbox()
            if game == "smuta" and offset == 992:
                # The last indexed LIGHT1 row still maps some texels to GAMEP1 index 127.
                assert {color for _, color in sw.getcolors()} == ({(0,0,0)} if frame == 1 else {(0,0,0), (20,16,8)})
                assert not ImageChops.difference(sw, es).getbbox()
            else:
                assert bool(box) == (offset < 992)
            brightness.append(sum(ImageStat.Stat(sw).sum))
            if box:
                diff = ImageChops.difference(sw, es).crop(box)
                counts = [diff.getchannel(i) for i in range(3)]
                maximum = ImageChops.lighter(counts[0], ImageChops.lighter(counts[1], counts[2]))
                worst_count = max(worst_count, sum(maximum.histogram()[2:]))
                worst_mae = max(worst_mae, sum(ImageStat.Stat(diff).mean)/3)
        assert brightness[1] == brightness[2] > brightness[3] > brightness[4] > brightness[5]
        assert brightness[0] > brightness[1] if game == "rd" else brightness[0] == brightness[1]
    print(game, "54 enemy captures, desktop GL matches software, worst ES pixels differing by >1",
          worst_count, "worst ES MAE inside bounds", round(worst_mae, 3))

for game in ("smuta", "rd"):
    for offset in (0, 500, -500):
        for layers in range(3):
            sw, gl, es = [
                Image.open(base / f"{game}-blend-{api}-{offset}-{layers}.bmp").convert("RGB")
                for api in range(3)
            ]
            if layers:
                assert ImageChops.difference(sw, previous).getbbox()
            previous = sw
            for other in (gl, es):
                diff = ImageChops.difference(sw, other)
                assert not diff.getbbox(), (game, offset, layers, diff.getbbox(),
                                             sw.getpixel((320,240)), other.getpixel((320,240)))
    print(game, "27 matching captures of overlapping sprites")

for game in ("smuta", "rd"):
    for api in range(3):
        away, turn, scheduled, again, reference = [
            Image.open(base / f"{game}-turn-{api}-{step}.bmp").convert("RGB")
            for step in range(5)
        ]
        assert ImageChops.difference(away, reference).getbbox(), (game, api)
        if api == 0:
            baseline = reference
        assert not ImageChops.difference(baseline, reference).getbbox(), (game, api)
        for frame in (turn, scheduled, again):
            assert not ImageChops.difference(frame, reference).getbbox(), (game, api)
    print(game, "15 captures, matching last frame on both turns and scheduled display")

for game, width, height in (("smuta", 320, 200), ("rd", 640, 480)):
    for w in (320, 640, 800, 960, 1024, 1280):
        h = w * 3 // 4
        expected = Image.new("RGB", (w, h))
        # Pillow's packed RGB integer order is BGR. Build one row at a time.
        for y in range(h):
            start = y * height // h * width
            row = b"".join((start + x * width // w).to_bytes(3, "big") for x in range(w))
            expected.paste(Image.frombytes("RGB", (w, 1), row), (0, y))
        for api in range(3):
            with Image.open(base / f"{game}-hud-{api}-{w}.bmp") as image:
                difference = ImageChops.difference(image.convert("RGB"), expected).getbbox()
                assert not difference, (game, w, api, difference)
    print(game, "18 HUD grids match integer sampling")

for game in ("smuta", "rd"):
    for order in range(2):
        for offset in range(2):
            def edge(api, mask):
                return Image.open(base / f"{game}-edge-{api}-{order}-{offset}-{mask}.bmp").convert("RGB")
            ref = edge(0, -1)
            assert ref.getbbox()
            for mask in range(-1,4):
                expected = ref.copy()
                if mask >= 0:
                    w,h = ref.size
                    for p in range(mask%2,w if mask<2 else h,4 if mask<2 else 8):
                        expected.paste((0,0,0),(p,0,p+2,h) if mask<2 else (0,p,w,p+4))
                for api in range(3):
                    diff=ImageChops.difference(edge(api,mask),expected)
                    assert not diff.getbbox(), (game,order,offset,mask,api,diff.getbbox())
    print(game,"60 paired enemy captures across wall edges passed")
