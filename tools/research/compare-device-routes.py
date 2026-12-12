"""Compare three complete sets of logs produced by run-device-routes.ps1."""
import argparse
import re
from pathlib import Path


def identical(roots, name):
    data = (roots[0] / name).read_bytes()
    for root in roots[1:]:
        if (root / name).read_bytes() != data:
            raise ValueError(f"{root / name} differs from {roots[0] / name}")
    return data


def compare(roots, game, controls, through, count):
    runs = [root / f"{game}-{controls}" / "campaign-qa" for root in roots]
    log = identical(runs, "replay.log").decode("utf-8")
    identical(runs, "error.log")
    last = min(through, count)
    ending = "final menu" if last == count else "next checkpoint"
    summary = re.fullmatch(
        rf"{game} difficulty 1 replayed (\d+) inputs, {last} results, [1-9]\d* rendered frames and {ending}",
        log.splitlines()[-1],
    )
    if not summary:
        raise ValueError(f"{runs[0]} missing level {last} result")
    frames = int(summary[1])
    levels = re.findall(r"^SDL (?:route|level (\d+)) frames (\d+) ", log, re.M)
    if [int(level or 1) for level, _ in levels] != list(range(1, last + 1)):
        raise ValueError(f"{runs[0]} incomplete level sequence")
    ticks = [int(value) for _, value in levels]
    if ticks[-1] != frames or any(b <= a for a, b in zip([0] + ticks, ticks)):
        raise ValueError(f"{runs[0]} inconsistent input counts")
    if last < count:
        save = identical(runs, Path("user-data") / game / "checkpoint.txt")
        if save.split()[:2] != [b"SmutaRD-3", str(last + 1).encode()]:
            raise ValueError(f"{runs[0]} wrong checkpoint")
    print(game, controls, last, frames, ending)
    return frames * len(runs)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("through", type=int, choices=range(1, 12))
    parser.add_argument("--game", choices=("smuta", "rd"), help="compare only this game")
    parser.add_argument("--controls", choices=("keyboard", "twin"), help="compare only this input method")
    parser.add_argument("runs", type=Path, nargs=3, help="software, opengl and gles2 run directories")
    args = parser.parse_args()
    if len({root.resolve() for root in args.runs}) != 3:
        parser.error("Provide three distinct run directories")
    cases = [(game, controls, count)
             for game, count in (("smuta", 10), ("rd", 11))
             if args.game is None or game == args.game
             for controls in ("keyboard", "twin")
             if args.controls is None or controls == args.controls]
    total = sum(compare(args.runs, game, controls, args.through, count)
                for game, controls, count in cases)
    print(total, "inputs across", len(cases) * len(args.runs), "runs")
