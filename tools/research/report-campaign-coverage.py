"""Merge complete check-campaign runs by game, difficulty, map and object symbol."""
import argparse
import csv
import re
import subprocess
from pathlib import Path


def verify_spawns(build, routes, rows):
    """Run the detours against the same maps and report the union separately."""
    if len({k[:3] for k in rows}) != 41:
        raise ValueError("Provide both games and all three Smuta difficulties")
    extra = set()
    for tool, difficulties in (("door", ("1", "2", "3")), ("side", ("1", "2", "3", "rd"))):
        for d in difficulties:
            game, difficulty = ("rd", 1) if d == "rd" else ("smuta", int(d))
            log = build / f"branch-{tool}-{d}.log"
            with log.open("wb") as stream:
                subprocess.run([build / f"check-{tool}-routes.exe", build / "smuta",
                                build / "rd", routes, d], stdout=stream, stderr=subprocess.STDOUT, check=True)
            for level, sensor, enemy in re.findall(rb"spawn (\d+)/(\d+) enemy (\d+)", log.read_bytes()):
                key = game, difficulty, int(level), "enemy", int(enemy)
                if key not in rows or (*key[:3], "group", int(sensor)) not in rows:
                    raise ValueError((log, key, sensor))
                if rows[key]["observed"] == "0":
                    extra.add(key)

    for game in ("smuta", "rd"):
        enemies = {k for k in rows if k[0] == game and k[3] == "enemy"}
        remaining = sorted((k[2], k[1], k[4]) for k in enemies - extra if rows[k]["observed"] == "0")
        print(game, "new on branches", len(enemies & extra), "active including branches",
              len(enemies)-len(remaining), "/", len(enemies), "missing (level, difficulty, id)", remaining)
        if remaining != ([(2, 2, 213), (2, 3, 213)] if game == "smuta" else []):
            raise ValueError("Unexpected missing enemy slots")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("roots", type=Path, nargs="+")
    parser.add_argument("--branch-routes", type=Path, help="run extra Windows detours with this routes directory")
    parser.add_argument("--build", type=Path, default=Path("build/windows"))
    args = parser.parse_args()
    rows = {}
    maps = {}
    runs = 0
    for root in args.roots:
        files = sorted(root.glob("*/campaign-qa/coverage.csv"))
        if not files:
            parser.error(f"No coverage in {root}")
        for path in files:
            game, mode = path.parents[1].name.split("-")
            difficulty = 1 if mode in ("keyboard", "twin") else int(mode)
            current = {}
            with path.open(encoding="ascii", newline="") as stream:
                for row in csv.DictReader(stream):
                    level = int(row["level"])
                    key = game, difficulty, level, row["kind"], int(row["id"])
                    if key in current:
                        parser.error(f"Duplicate {key} in {path}")
                    current[key] = row
            expected = range(1, (10 if game == "smuta" else 11) + 1)
            if {k[2] for k in current} != set(expected):
                parser.error(f"Incomplete campaign in {path}")
            for level in expected:
                ids = {k[3:] for k in current if k[2] == level and k[3] not in ("launch", "impact")}
                if maps.setdefault((game, difficulty, level), ids) != ids:
                    parser.error(f"Inconsistent level {level} in {path}")
            for key, row in current.items():
                target = rows.setdefault(key, row)
                for field in ("observed", "awake", "attack", "death", "called"):
                    target[field] = max(target[field], row[field])
            runs += 1
    print(f"{runs} runs, {len(maps)} map variants")
    for game in ("smuta", "rd"):
        subset = {k: v for k, v in rows.items() if k[0] == game}
        if not subset:
            continue
        print(game)
        for kind in ("door", "plate", "portal", "group", "enemy"):
            entries = {k: v for k, v in subset.items() if k[3] == kind}
            missed = [f"{l}-{d}/{i}" for (_, d, l, _, i), r in entries.items() if r["observed"] == "0"]
            print(kind, len(entries)-len(missed), "/", len(entries), "missed", *sorted(missed))
            if kind == "enemy":
                for field in ("hidden", "awake", "attack", "death", "called"):
                    print(field, sum(int(r[field]) for r in entries.values()))
                print("called but inactive", [(k[2], k[1], k[4]) for k, r in entries.items()
                                              if r["called"] == "1" and r["observed"] == "0"])
        for kind in ("launch", "impact"):
            print(kind, sorted({k[4] for k in subset if k[3] == kind}))


    if args.branch_routes:
        verify_spawns(args.build, args.branch_routes, rows)


if __name__ == "__main__":
    main()
