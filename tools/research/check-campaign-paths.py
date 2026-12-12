"""Find paths through the installed campaign maps, with monotonic inventory and switch state."""
import argparse
import math
import re
import struct
from collections import defaultdict, deque
from pathlib import Path


def scripts(smuta, rd):
    data = (smuta / "SMUTA.DAT").read_bytes()
    entries = {}
    for i in range(struct.unpack_from("<H", data)[0]):
        name, size, offset = struct.unpack_from("<16sII", data, 2 + i * 30)
        name = name.partition(b"\0")[0]
        if re.fullmatch(rb"LEVEL\d+-[123]", name):
            entries[name] = data[offset:offset+size]
    for level in range(1, 11):
        for difficulty in (1, 2, 3):
            yield "smuta", level, difficulty, entries[f"LEVEL{level}-{difficulty}".encode()]
    for level in range(1, 12):
        yield "rd", level, 1, (rd / "data" / f"Level{level}-1.lv").read_bytes()


def decode(source, smuta):
    definitions = {}
    rows = {b"TMAP": [], b"FCMAP": []}
    section = None
    for line in source.split(b"\n"):
        line = line.rstrip(b"\r")
        if line.startswith(b"[") and line.endswith(b"]"):
            section = line[1:-1].upper()
        elif section in rows and len(line) >= 64:
            rows[section].append(line[:64])
        elif section == b"GAME OBJECT":
            t = line.split()
            if len(t) >= 6 and len(t[0]) == 1 and t[1].isdigit():
                definitions[32 if t[0] == b"_" else t[0][0]] = t
    def layer(kind):
        assert len(rows[kind]) == 64
        out = b"".join(reversed(rows[kind]))
        return out.replace(b".", b" ") if smuta else out
    return definitions, layer(b"TMAP"), layer(b"FCMAP")


def running_step(dx, dy, side):
    """Split a line between cell centres where any of its three floor probes crosses a grid line."""
    cuts = {0., 1.}
    for delta in (dx, dy):
        if delta:
            for border in range(-4, 6):
                for probe in (-170 / side, 170 / side):
                    fraction = (border - .5 - probe) / delta
                    if 0 < fraction < 1:
                        cuts.add(fraction)
    points = sorted(cuts)
    result = []
    for begin, end in zip(points, points[1:]):
        x = .5 + dx*(begin+end)/2
        y = .5 + dy*(begin+end)/2
        probes = {math.floor(x+ox) + 64*math.floor(y+oy)
                  for ox,oy in ((-170/side,-170/side),(-170/side,170/side),(170/side,-170/side))}
        result.append((tuple(probes), (end-begin)*math.hypot(dx,dy)*side))
    return result


def solve(source, smuta, carried_weapon=False, route=None):
    defs, objects, floors = decode(source, smuta)
    bits, labels = {}, []
    def bit(label):
        if label not in bits:
            bits[label] = 1 << len(bits)
            labels.append(label)
        return bits[label]
    weapon = bit("weapon")
    key_bits = {mask: bit(f"key{mask}") for mask in (1, 2, 4, 8)}
    by_code = {sym: int(t[1]) for sym, t in defs.items()}
    relevant = {sym for sym, t in defs.items() if int(t[1]) == 9
                and by_code.get(t[19][0]) == 3 and defs[t[19][0]][6] == b"10"}
    last_portal = {symbol: cell for cell, symbol in enumerate(floors) if by_code[symbol] == 13}
    start = next(cell for cell, code in enumerate(objects) if by_code.get(code) == 1)
    cells = []
    for i, (sym, floor_sym) in enumerate(zip(objects, floors)):
        obj, floor = defs.get(sym), defs[floor_sym]
        kind, floor_kind = by_code.get(sym), by_code[floor_sym]
        z, gap = int(floor[4]), abs(int(floor[6]))
        solid = (kind in (2, 4, 6) and not int(obj[2]) & 16) or gap < 126
        need, gain, kill_need, kill_gain, target, plate = 0, 0, 0, 0, None, False
        if kind == 7:
            mask = int(obj[6])
            if int(obj[7]) == 10:
                need = weapon
            elif mask:
                need = sum(key_bits[k] for k in key_bits if k & mask) | bit(f"door-{sym:02X}")
        if kind == 3 and not int(obj[2]) & 16:
            need = weapon  # A breakable barrel must be cleared first.
        if kind in (3, 10):
            act, value = map(int, obj[6:8] if kind == 3 else obj[8:10])
            if act == 10:
                gain |= key_bits[value]
            if 50 <= act < 60 or (smuta and act in (61, 63, 65)):
                gain |= weapon
        if sym in relevant:
            kill_need = weapon
            if int(obj[13]) < 0:
                kill_need |= bit(f"wake-{sym:02X}")
            kill_gain = key_bits[int(defs[obj[19][0]][7])]
        if floor_kind == 13:
            dst, mode = floor[11][0], int(floor[12])
            if mode > 0:
                gain |= bit(f"door-{dst:02X}")
            for tag in b"".join(floor[13:]):
                if tag in relevant:
                    gain |= bit(f"wake-{tag:02X}")
            if mode < 0:
                target = last_portal[dst]
        if floor_kind == 12 and int(floor[11]) == 1000:
            plate = True
        cells.append((solid, z, gap, need, gain, kill_need, kill_gain, target, plate))
    eye = int(defs[objects[start]][4])
    speed = int(defs[objects[start]][6])
    side = int(re.search(rb"Cell Side\s*=\s*(\d+)", source, re.I)[1])
    runs = [(dx,dy,running_step(dx,dy,side)) for dx in range(-2,3) for dy in range(-2,3)
            if max(abs(dx),abs(dy)) == 2]
    runs.extend((dx,dy,running_step(dx,dy,side)) for d in (3,4)
                for dx,dy in ((d,0),(0,d),(-d,0),(0,-d)))
    adjacent = [[] for _ in cells]
    for i, c in enumerate(cells):
        if c[0]:
            continue
        # Starting fully immersed, the first bank must be below the
        # submerged eye, even on the highest walking phase.
        rise = (eye+160)//4 if by_code[floors[i]] == 12 else eye+160
        for dx, dy in ((1,0), (-1,0), (0,1), (0,-1), (1,1), (-1,1), (1,-1), (-1,-1)):
            x, y = i%64 + dx, i//64 + dy
            if not (0 <= x < 64 and 0 <= y < 64):
                continue
            j = y*64 + x
            overlap = [i,j]
            if dx and dy:
                overlap += [i + dx, i + 64*dy]
            top = max(cells[k][1] for k in overlap)
            roof = min(cells[k][1] + cells[k][2] for k in overlap)
            if not any(cells[k][0] for k in overlap) and top - c[1] < rise and roof - top > eye/4:
                adjacent[i].append((j,tuple(cells[k][3] for k in overlap[2:])))
        for dx,dy,segments in runs:
            x,y = i%64+dx, i//64+dy
            if not (0 <= x < 64 and 0 <= y < 64):
                continue
            end = y*64+x
            if cells[end][0]:
                continue
            head = c[1] + rise
            gates = set()
            over_gap = False
            for probes, distance in segments:
                swept = [cells[i+k] for k in probes]
                if any(t[0] or t[7] is not None for t in swept):
                    break
                floor = max(t[1] for t in swept)
                ceiling = min(t[1]+t[2] for t in swept)
                if floor >= head or ceiling - floor <= eye/4:
                    break
                over_gap |= head-floor > 2*eye
                gates.update(t[3] for t in swept if t[3])
                immersed = all(by_code[floors[i+k]] == 12 for k in probes)
                head = max(floor + (eye+160 if not immersed and ceiling-floor > eye+270 else eye/4),
                           head - distance * 150 / speed)
            else:
                if over_gap:
                    adjacent[i].append((end, tuple(gates)))
    # Inventory/activated groups can only increase. A superset can perform every future move of a subset.
    seen = defaultdict(list)
    initial = weapon if carried_weapon else 0
    seen[start] = [initial]
    queue = deque([(start, initial)])
    parent = {(start, initial): None}
    while queue:
        i, flags = queue.popleft()
        if flags not in seen[i]:
            continue
        if cells[i][8]:
            chain = []
            state = i, flags
            while parent[state] is not None:
                destination = state[0]
                state, entered = parent[state]
                chain.append((entered, destination))
            if route is not None:
                route.extend(reversed(chain))
            events = sorted({n for n in labels if bits[n] & flags})
            jumps = sum(entered != end for entered, end in chain)
            return f"reachable moves={len(chain)} portal-entries={jumps} flags={','.join(events)}"
        for entered, corners in adjacent[i]:
            _, _, _, need, gain, kill_need, kill_gain, target, _ = cells[entered]
            if any(required and not required & flags for required in (need, *corners)):
                continue
            got = flags | gain
            if kill_gain and got & kill_need == kill_need:
                got |= kill_gain
            end = target if target is not None and floors[entered] != floors[i] else entered
            if any(f & got == got for f in seen[end]):
                continue
            seen[end] = [f for f in seen[end] if f & got != f] + [got]
            parent[end, got] = ((i, flags), entered)
            queue.append((end, got))
    exits = [i for i,c in enumerate(cells) if c[8]]
    closest = min((abs(i%64-e%64)+abs(i//64-e//64), i, e) for i in seen for e in exits)
    _, i, e = closest
    return f"no-path cells={len(seen)} closest=({i%64},{i//64}) exit=({e%64},{e//64})"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("smuta", type=Path)
    parser.add_argument("rd", type=Path)
    parser.add_argument("--compare-smuta-10-2", action="store_true",
                        help="Also test an in-memory copy with the missing encounter symbol from 10-3.")
    parser.add_argument("--route-dir", type=Path, help="Write entered and destination cells for runtime replay.")
    args = parser.parse_args()
    if args.route_dir:
        args.route_dir.mkdir(parents=True, exist_ok=True)
    for game, level, difficulty, script in scripts(args.smuta, args.rd):
        route = [] if args.route_dir else None
        result = solve(script, game == "smuta", level > 1, route)
        print(f"{game} {level}-{difficulty} {result}", flush=True)
        if args.route_dir and route:
            (args.route_dir / f"{game}-{level}-{difficulty}.txt").write_text(
                "".join(f"{entry} {destination}\n" for entry, destination in route), encoding="ascii")
        if args.compare_smuta_10_2 and (game,level,difficulty) == ("smuta",10,2):
            definitions, _, _ = decode(script, True)
            assert len(definitions[ord("@")]) == 13
            repaired, count = re.subn(rb"(?m)^(@[ \t]+13[ \t][^\r\n]*)",
                                      lambda m: m[1]+b" \xe9", script)
            assert count == 1
            route = [] if args.route_dir else None
            print("smuta 10-2 comparison", solve(repaired, True, True, route), flush=True)
            if route:
                (args.route_dir / "smuta-10-2-repair.txt").write_text(
                    "".join(f"{entry} {destination}\n" for entry, destination in route), encoding="ascii")
