"""Report real wall-clock intervals from check-campaign --profile (milliseconds)."""
import argparse
import csv
from math import ceil
from pathlib import Path


def percentiles(values):
    ordered = sorted(values)
    return "/".join(f"{ordered[ceil(q * len(values)) - 1]:.3f}" for q in (.5, .95, .99))


def report(folder):
    with (folder / "timings.csv").open(newline="") as stream:
        rows = csv.reader(stream)
        label, frequency, *_ = next(rows)
        if label != "frequency":
            raise ValueError("Missing timer frequency")
        scale = 1000 / int(frequency)
        frames, prepares, draws, loads = [], [], [], []
        levels = {}
        commands = results = 0
        for kind, level, cursor, before, draw in rows:
            if kind == "load":
                loads.append(int(before) * scale)
            elif kind in ("play", "result"):
                commands += 1
                if commands != int(cursor):
                    raise ValueError(f"Missing command before {cursor}")
                if kind == "result":
                    results += 1
                    continue
                total = (int(before) + int(draw)) * scale
                frames.append(total)
                prepares.append(int(before) * scale)
                draws.append(int(draw) * scale)
                levels.setdefault(level, []).append(total)
            elif kind not in ("flash", "menu"):
                raise ValueError(kind)
    if not results or len(loads) != results + 1:
        raise ValueError("Incomplete level transitions")
    print(folder, commands, "commands,", results, "results")
    print("play", percentiles(frames), "prepare", percentiles(prepares), "draw", percentiles(draws),
          f"initial {loads[0]:.1f} max transition {max(loads[1:]):.1f} ms")
    memory = folder / "memory.csv"
    if memory.exists():
        with memory.open(newline="") as stream:
            samples = list(csv.DictReader(stream))
        if samples:
            for field in ("private", "peakWorking"):
                print(field, f"{max(int(r[field]) for r in samples) / 2**20:.1f} MiB")
    graphics = folder / "graphics.csv"
    if graphics.exists():
        with graphics.open(newline="") as stream:
            samples = [r for r in csv.DictReader(stream) if r["phase"] == "play"]
        if len(samples) != len(frames) or any(int(r["calls"]) <= 0 for r in samples):
            raise ValueError("Missing GL telemetry")
        for field in ("calls", "textures", "buffers", "copiedPixels"):
            values = [int(r[field]) for r in samples]
            print(field, percentiles(values), f"mean {sum(values) / len(values):.1f}")
    return levels


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", type=Path, nargs="+")
    parser.add_argument("--levels", action="store_true")
    args = parser.parse_args()
    for folder in args.folders:
        levels = report(folder)
        if args.levels:
            for level, values in levels.items():
                print("level", level, len(values), percentiles(values))
