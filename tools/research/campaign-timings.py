"""Report real wall-clock intervals from check-campaign --profile (milliseconds)."""
import argparse
import csv
from math import ceil
from pathlib import Path


def percentiles(values):
    ordered = sorted(values)
    return "/".join(f"{ordered[ceil(q * len(ordered)) - 1]:.3f}" for q in (.5, .95, .99))


def report_stages(folder, scale):
    stages = ("clear", "geometry", "planes", "walls", "triangles", "submit",
              "sprites", "overlay", "present", "sync")
    pixels = ("planePixels", "wallPixels")
    samples = {field: [] for field in stages + pixels}
    with (folder / "stages.csv").open(newline="") as stream, (folder / "timings.csv").open(newline="") as times:
        rows = csv.DictReader(stream)
        counters = ("planeRejected", "wallRejected", "writes", "overwrites")
        if "writes" in rows.fieldnames:
            samples.update({field: [] for field in counters})
        for phase, level, cursor, _, draw in csv.reader(times):
            if phase in ("frequency", "load"):
                continue
            row = next(rows, None)
            if not row or (row["phase"], row["level"], row["cursor"]) != (phase, level, cursor):
                raise ValueError(f"Unmatched stage sample at {level}/{cursor}")
            if sum(int(row[key]) for key in stages) != int(draw):
                raise ValueError(f"Stage durations do not cover draw at {level}/{cursor}")
            if phase == "play":
                for field in samples:
                    samples[field].append(int(row[field]))
        if next(rows, None) is not None:
            raise ValueError("Unexpected extra stage sample")
    if "writes" in samples:
        print("Instrumented pixel counts, exclude this run from timing comparisons")
        for surface in ("plane", "wall"):
            tested = sum(samples[surface + "Pixels"])
            if tested:
                rejected = sum(samples[surface + "Rejected"])
                if not 0 <= rejected <= tested:
                    raise ValueError("Invalid depth test counts")
                print(surface, tested, "tests,", rejected, f"rejected ({100 * rejected / tested:.1f}%)")
        writes, overwrites = sum(samples["writes"]), sum(samples["overwrites"])
        if writes:
            print(writes, "writes,", overwrites, f"overwrites ({100 * overwrites / writes:.1f}%)")
    draws = [sum(row) for row in zip(*(samples[key] for key in stages))]
    total = sum(draws)
    slow = sorted(range(len(draws)), key=draws.__getitem__, reverse=True)[:ceil(len(draws) * .05)]
    slow_total = sum(draws[i] for i in slow)
    for field in stages:
        ticks = samples[field]
        if any(ticks):
            share = 100 * sum(ticks[i] for i in slow) / slow_total
            print(field, percentiles(t * scale for t in ticks),
                  f"ms, {100 * sum(ticks) / total:.1f}% of draw time, {share:.1f}% in slowest 5%")
    for field in pixels:
        if any(samples[field]):
            print(field, percentiles(samples[field]), "candidate pixels")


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
    if (folder / "stages.csv").exists():
        report_stages(folder, scale)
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
