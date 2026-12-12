"""Audit map text against the built frontend. Outputs stay in local research/evidence."""
import argparse
import csv
import os
import re
from pathlib import Path
import runpy
import subprocess

root = Path(__file__).resolve().parents[2]
maps = runpy.run_path(str(Path(__file__).with_name("check-campaign-paths.py")))


def definitions(smuta, rd):
    for game, level, difficulty, source in maps["scripts"](smuta, rd):
        objects, _, _ = maps["decode"](source, game == "smuta")
        for symbol, fields in sorted(objects.items()):
            if fields[1] not in (b"3", b"10"):
                continue
            start = 8 if fields[1] == b"3" else 10
            raw = b" ".join(fields[start:]).partition(b"$")[0].strip()
            if raw:
                key = f"{game}.level.{level}.{difficulty}.object.{symbol:02x}"
                yield key, raw


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    args = parser.parse_args()
    out = root / "research/evidence/localization"
    out.mkdir(exist_ok=True, parents=True)
    smuta, rd = args.build / "smuta", args.build / "rd"
    with (out / "source.tsv").open("wb") as stream:
        for key, raw in definitions(smuta, rd):
            stream.write(key.encode() + b"\t" + raw + b"\n")
    exe = args.build / ("check-localization.exe" if os.name == "nt" else "check-localization")
    subprocess.run([exe, smuta, rd, out], check=True)
    with (out / "catalog.tsv").open(encoding="utf8") as stream:
        catalog = list(csv.DictReader(stream, delimiter="\t", quoting=csv.QUOTE_NONE))
    index = {r["id"]: r for r in catalog}
    if len(index) != len(catalog):
        raise ValueError("Duplicate string ID")
    errors = []
    events = set()
    for source in ("doors.cpp", "gameplay.cpp"):
        text = (root / "src" / source).read_text(encoding="utf8")
        events.update(re.findall(r'\bnotice_?\s*=\s*"([^"]+)"', text))
    for game, expected in (("smuta", 20), ("rd", 23)):
        messages = set()
        equivalents = {}
        maps_seen = set()
        event_rows = [r for key, r in index.items() if key.startswith(game + ".event.")]
        if {r["en"] for r in event_rows} != events or any(r["ru"].isascii() for r in event_rows):
            errors.append(f"{game} event coverage changed")
        for key, raw in definitions(smuta, rd):
            if not key.startswith(game + "."):
                continue
            maps_seen.add(key.split(".object.")[0])
            messages.add(raw)
            row = index[key]
            if not any("А" <= c <= "я" for c in row["ru"]) or not row["en"].isascii():
                errors.append(f"{key} missing translation")
            if game == "smuta" and row["ru"] != raw.decode("cp1251"):
                errors.append(f"{key} changed original")
            if game == "rd":
                if raw.isascii() and row["en"] != raw.decode("ascii"):
                    errors.append(f"{key} changed original")
                equivalents.setdefault(row["en"], set()).add(row["ru"])
        if len(messages) != expected or len(maps_seen) != (30 if game == "smuta" else 11):
            errors.append(f"{game} map coverage changed")
        for en, variants in equivalents.items():
            if len(variants) > 1:
                errors.append(f"{game} inconsistent translations for {en!r}")
        print(game, len(maps_seen), "maps,", len(messages), "distinct map strings")
    print(len(index), "catalog entries in", out)
    if errors:
        raise SystemExit("\n".join(errors))


if __name__ == "__main__":
    main()
