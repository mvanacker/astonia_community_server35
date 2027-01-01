"""Checks every place of the quest steps (src/queststep.c) against the zone files:
it is on the map, the NPC, item or monster it is about is there, and a player who
comes from Cameron with every key can stand on it and get there.

python tools/quests/places.py   prints what is wrong, exit code 1 if anything is
"""

import re
import sys

import ways
import zones

NUMBER = r"\s*(-?\d+)\s*"


def read():
    """(people {driver: (name, area, x, y, mark)}, steps [(line, quest, text, [place])]),
    a place is (kind, piece, area, x, y, radius, mark)."""
    text = (zones.ROOT / "src/queststep.c").read_text(encoding="latin-1")
    people = {}
    for m in re.finditer(r'^    \{((?:CDR|DLG)_[^,]*), "([^"]*)",' + NUMBER + "," + NUMBER + "," + NUMBER + r', "([^"]*)"\},', text, re.M):
        people[m[1]] = (m[2], int(m[3]), int(m[4]), int(m[5]), m[6])
    steps = []
    for nr, line in enumerate(text.split("\n"), 1):
        m = re.match(r'    \{(\d+), .*?\.text = "([^"]*)"', line)
        if not m:
            continue
        places = []
        for p in re.finditer(r'(PERSON|PIECEFOR|SPOT|AROUND|ENTRY|PIECE)\(((?:[^()"]|"[^"]*")*)\)', line[m.end():]):
            args = [a.strip() for a in p[2].split(",")] if p[1] not in ("SPOT", "AROUND", "ENTRY", "PIECE") else re.findall(r'"[^"]*"|-?\d+', p[2])
            if p[1] in ("PERSON", "PIECEFOR"):
                _, a, x, y, mark = people[args[-1]]
                places.append((p[1], int(args[0]) if p[1] == "PIECEFOR" else 0, a, x, y, 0, mark))
                continue
            mark = args.pop().strip('"')
            piece = int(args.pop(0)) if p[1] == "PIECE" else 0
            a, x, y = (int(v) for v in args[:3])
            places.append((p[1], piece, a, x, y, int(args[3]) if len(args) > 3 else 0, mark))
        steps.append((nr, int(m[1]), m[2], places))
    return people, steps


def points():
    """Every place once: {(area, x, y, radius)}."""
    people, steps = read()
    out = {(a, x, y, 0) for _, a, x, y, _ in people.values()}
    for _, _, _, places in steps:
        out |= {(a, x, y, r) for kind, _, a, x, y, r, _ in places if kind != "ENTRY"}
    out.add((16, 176, 120, 0))  # William's bed
    return sorted(out)


def check():
    world = ways.World()
    people, steps = read()
    wrong = []
    for name, a, x, y, mark in people.values():
        if (x, y) not in world.areas[a].places(mark):
            wrong.append(f"{name}: {mark} is not at {x},{y} in area {a}: {world.areas[a].places(mark)[:4]}")
    for line, quest, text, places in steps:
        for kind, _, a, x, y, r, mark in places:
            where = f"line {line}, quest {quest}, {kind} {a}: {x},{y} ({r})"
            area = world.areas[a]
            if not 0 < x < zones.SIZE - 1 or not 0 < y < zones.SIZE - 1:
                wrong.append(f"{where}: off the map")
            near = [p for p in area.places(mark) if max(abs(p[0] - x), abs(p[1] - y)) <= max(r, 0 if kind != "ENTRY" else 1)]
            if not near:
                names = sorted({n for p, n in list(area.item_at.items()) + list(area.char_at.items()) if max(abs(p[0] - x), abs(p[1] - y)) <= 1})
                wrong.append(f"{where}: no {mark} there, it is at {area.places(mark)[:4]}; there: {names}")
            if not world.stand(a, x, y, r):
                wrong.append(f"{where}: no way there from Cameron")
            if kind not in ("ENTRY",) and near and not any(world.stand(a, px, py, 1) for px, py in near):
                wrong.append(f"{where}: no way from Cameron to {mark}")
    return wrong


if __name__ == "__main__":
    bad = check()
    print("\n".join(bad) or "all places are there")
    sys.exit(bool(bad))
