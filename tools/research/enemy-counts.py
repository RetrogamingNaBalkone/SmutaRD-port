"""Regenerate the original maps' enemy census from the repository root."""
from collections import Counter
from hashlib import sha256
from pathlib import Path
import runpy
import subprocess
import sys

parser = runpy.run_path(str(Path(__file__).with_name("check-campaign-paths.py")))
smuta = Path("originals/smuta_modern_20261013/smuta_modern")
rd = Path("originals/Raising-Dead_modern_20261013/Raising-Dead_modern")
inputs = [smuta / "SMUTA.DAT"] + [rd / "data" / f"Level{i}-1.lv" for i in range(1, 12)]
types = {
    "smuta": [b"STRELA", b"STRUA.FL", b"PIONA", b"BOJA", b"CHAA.FL", b"AFIRE.FL"],
    "rd": [b"STRELECA.FL", b"STRUA.FL", b"PIONA.FL", b"BOJA.FL", b"CHEREPA.FL", b"CHEREPGOLD.FL"],
}


def hashes():
    return [sha256(path.read_bytes()).hexdigest() for path in inputs]


def count(game, raw):
    defs, cells, floor = parser["decode"](raw, game == "smuta")
    actors = {k: t for k, t in defs.items() if t[1] == b"9" and int(t[6]) != 0}
    placed = [k for k in cells if k in actors and int(actors[k][13]) >= 0]
    for plate, t in defs.items():
        if t[1] == b"13":
            calls = [k for k in b"".join(t[13:]) if k in actors]
            assert not calls or plate in floor
            assert all(k in cells for k in calls)
            placed.extend(calls)

    def buckets(symbols):
        counts = Counter(actors[k][9] for k in symbols)
        assert counts.keys() <= set(types[game])
        return [counts[key] for key in types[game]] + [len(symbols)]

    return buckets(placed), buckets(set(placed))


def row(values):
    return "| " + " | ".join(map(str, values)) + " |"


before = hashes()
maps = {(g, l, d): count(g, raw) for g, l, d, raw in parser["scripts"](smuta, rd)}
assert hashes() == before and len(maps) == 41
assert maps["smuta", 1, 1][0][-1] == 32 and maps["rd", 1, 1][0][-1] == 69
if len(sys.argv)>1:
    if len(sys.argv)!=5 or sys.argv[1]!="--check":
        raise SystemExit("usage: enemy-counts.py [--check check-encounters.exe smuta rd]")
    results = subprocess.check_output(sys.argv[2:], text=True)
    remaining = set(maps)
    for line in results.splitlines():
        if not line.startswith("score "):
            continue
        game, level, difficulty, score, total = map(int, line.split()[1:])
        key = ("rd" if game else "smuta", level, difficulty)
        remaining.remove(key)
        expected = maps[key][0][-1] + int(key == ("smuta", 10, 2))
        if key == ("smuta", 7, 1):
            assert expected == 71 and maps[key][1][-1] == 69
            expected = maps[key][1][-1]
        assert total == expected and score == expected, (key, score, total, expected)
    assert not remaining, remaining
    print("All 41 score denominators match map data including the 7-1 and 10-2 fixes")
    sys.exit(0)
lines = ["# Враги по уровням", "", "Исходные карты Smutabor. [Методика и поправка порта](../docs/tasks/enemy-counts.md)."]
for mode, title in enumerate(["По игровому счётчику", "По уникальным противникам"]):
    lines.extend(["", "## " + title])
    for game, difficulty, name in [
        ("smuta", 3, "Смута · лёгкая"), ("smuta", 2, "Смута · средняя"),
        ("smuta", 1, "Смута · трудная"), ("rd", 1, "Raising Dead"),
    ]:
        last = "Костры" if game == "smuta" else "Золотые черепа"
        lines.extend(["", "### " + name, "",
                      row(["Уровень", "Стрельцы ближнего боя", "Стрельцы дальнего боя", "Разбойники",
                           "Бояре" if game == "smuta" else "Колдуны", "Черепа", last, "Всего"]),
                      row(["---"] + ["---:"] * 7)])
        rows = [maps[game, level, difficulty][mode] for level in range(1, 12 if game == "rd" else 11)]
        lines.extend(row([level, *values]) for level, values in enumerate(rows, 1))
        lines.append(row(["Итого", *map(sum, zip(*rows))]))
lines.extend(["", "## SHA-256 исходных данных", "", "~~~text"])
lines.extend(f"{digest}  {path.as_posix()}" for path, digest in zip(inputs, before))
lines.append("~~~")
Path("analysis/enemy-counts.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
