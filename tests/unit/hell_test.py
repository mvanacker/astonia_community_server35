#!/usr/bin/env python3
"""The map of Hell (zones/27, docs/hell.md) and the places that have to know the area:
every pentagram can be reached from the way in, one boss behind each of the eight doors,
both ways in and out lead to free floor, and every list of areas has number 27."""

import re
import sys
from collections import deque
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/quests"))
import zones  # noqa: E402

bad = checks = 0


def check(ok, what):
    global bad, checks
    checks += 1
    if not ok:
        bad += 1
        print("FAIL %s" % what)


def read(path):
    return (ROOT / path).read_text(encoding="latin-1")


def blocks(path):
    return {m[1]: b for b in re.split(r"^;", read(path), flags=re.M) if (m := re.search(r"^(\w+):", b, re.M))}


def tiles(path):
    out = {}
    for part in read(path).split('field="')[1:]:
        lines = part.split("\n")
        x, y = map(int, lines[0].rstrip('"').split(","))
        out[x, y] = [line.strip() for line in lines[1:] if line.strip()]
    return out


def target(block):
    """x, y, area of a teleport's arg."""
    a = bytes.fromhex(re.search(r'^arg="(\w+)"', block, re.M)[1])
    return a[0] | a[1] << 8, a[2] | a[3] << 8, a[4] | a[5] << 8


field = tiles("zones/27/hell_pents.map")
items = {**blocks("zones/generic/clan.itm"), **blocks("zones/27/hell_pents.itm")}
at = {}
for spot, lines in field.items():
    for line in lines:
        if line.startswith(("it=", "ch=")):
            at.setdefault(line[3:], []).append(spot)
check(all(n in items for n in at if not n.startswith("penter")), "every item on the map is defined")

solid = {n for n, b in items.items() if "IF_MOVEBLOCK" in b}
free = lambda p: p in field and "flag=MF_MOVEBLOCK" not in field[p] and not any(line[:3] == "it=" and line[3:] in solid for line in field[p])


def walk(start):
    seen, todo = {start}, deque([start])
    while todo:
        x, y = todo.popleft()
        for p in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if p not in seen and free(p):
                seen.add(p)
                todo.append(p)
    return seen


beside = lambda p: [(p[0] + dx, p[1] + dy) for dx, dy in ((1, 0), (0, 1), (-1, 0), (0, -1))]
way_in = target(blocks("zones/29/teleports.itm")["link_hpents_below"])
check(way_in == (53, 3, 27), "the door in Brannington leads to Hell: %r" % (way_in,))
check(target(blocks("zones/3/aston.itm")["link_hpents_below"]) == way_in, "and Aston's spare one")
check("it=link_hpents_below" in read("zones/29/wrforesttown.map"), "the door stands in Brannington")
check(free(way_in[:2]), "one arrives on free floor")
inside = walk(way_in[:2])
check(all("flag=MF_PEACE" in field[p] for p in beside(way_in[:2]) if free(p)), "where nobody fights")
check(all(0 < x < 107 and 1 < y < 254 for x, y in inside), "the map is closed on all sides")
check(any(p in inside for p in beside(at["pent_exit_bran"][0])), "the way out is beside it")
back = target(items["pent_exit_bran"])
bran = zones.Area(29)
check(back[2] == 29 and bran.at(*back[:2]), "and leads to free floor in Brannington: %r" % (back,))

# pentagrams
pents = {}
for name, spots in at.items():
    if name in items and re.search(r"^driver=30\b", items[name], re.M):
        pents.setdefault(int(re.search(r'^arg="(..)', items[name], re.M)[1], 16), []).extend(spots)
check(sorted(pents) == list(range(49, 57)) and all(24 <= len(s) <= 27 for s in pents.values()), "eight levels of pentagrams: %r" % {n: len(s) for n, s in sorted(pents.items())})
check(sum(map(len, pents.values())) == 202, "202 in all")
for level, spots in pents.items():
    for p in spots:
        check(p in inside or any(q in inside for q in beside(p)), "the pentagram of level %d at %d,%d can be reached" % (level, *p))

def nearest(start):
    """Level of the pentagram one comes to first on foot."""
    level = {p: n for n, s in pents.items() for p in s}
    seen, todo = {start}, deque([start])
    while todo:
        x, y = todo.popleft()
        for p in beside((x, y)):
            if p in level:
                return level[p]
            if p not in seen and free(p):
                seen.add(p)
                todo.append(p)


# bosses, each in a closed room behind a door
bosses = blocks("zones/27/hell_boss.chr")
demons = blocks("zones/27/hell_pents.chr")
check(sorted(demons, key=lambda n: int(n[6:])) == ["penter%d" % n for n in range(98, 114)], "demons penter98 to penter113")

# the one table of their strength: every level has an entry, none is weaker than the one before, and each demon uses his own
strength = {n: dict(re.findall(r"^mod_index=V_(\w+)\nmod_value=(\d+)", b, re.M)) for n, b in blocks("zones/27/hell_strength.itm").items()}
check(list(strength) == ["hell_strength_%d" % n for n in range(103, 119)], "a strength for every level")
check(all("driver=%s" % re.search(r"#define IDR_STRENGTH (\d+)", read("src/drvlib.h"))[1] in b for b in blocks("zones/27/hell_strength.itm").values()), "which counts in full")
for a, b in zip(strength, list(strength)[1:]):
    check(set(strength[a]) == {"OFFENSE", "DEFENSE", "IMMUNITY", "FIRE", "FLASH"} and all(int(strength[a][v]) <= int(strength[b][v]) for v in strength[a]), "%s is no weaker than %s" % (b, a))
for name, b in {**bosses, **demons}.items():
    check(re.findall(r"^spell=(hell_\w+)", b, re.M) == ["hell_strength_%s" % re.search(r"lvl (\d+)", b)[1]], "%s has the strength of his level" % name)

doors = list(at["pentboss_door2"])
check(len(doors) == len(bosses) == 8, "eight doors, eight bosses")
for name in bosses:
    spot = at.get(name, [None])[0]
    check(spot and free(spot), "%s stands on the map" % name)
    if not spot:
        continue
    room = walk(spot)
    mine = [d for d in doors if any(p in room for p in beside(d)) and any(p in inside for p in beside(d))]
    check(not room & inside and len(mine) == 1, "%s is behind one door (%r)" % (name, mine))
    # the door opens from the south or the east only after a solve, to the other side always (pents.c)
    for x, y in mine:
        check(any(q in inside for q in ((x + 1, y), (x, y + 1))) and any(q in room for q in ((x - 1, y), (x, y - 1))), "the door of %s lets people out at any time" % name)
    level = int(re.search(r"lvl (\d+)", bosses[name])[1])
    near = nearest([p for p in beside(mine[0]) if p in inside][0]) if mine else 0
    check(near == (level - 6) // 2, "%s of level %d is in the section of his level (%d)" % (name, level, near * 2 + 6))

# what was left out or belongs to others
check(not [n for n in at if n.startswith("to_section")], "no way to the six extra sections, which 3.5 doesn't have")
for name in ("clan_teleport_in_160", "clan_teleport_in_200"):
    x, y, area = target(items[name])
    check(area == 30 and zones.Area(30).at(x, y) and all(any(q in inside for q in beside(p)) for p in at[name]), "%s can be reached and leads somewhere" % name)
rodney = zones.Area(25)
check(not re.search(r"hell|pent", " ".join(re.findall(r"^it=(\w+)", read("zones/25/warped.map"), re.M))), "Rodney's world is as it was")

# lists of areas
for path, line in (("start", r"^\./server35 -a 27 "), ("docker/docker-entrypoint.sh", r"AS35_AREAS:-[^}]*\b27\b"), ("docker/Dockerfile", r"for i in [^;]*\b27\b"),
                   ("install/merc.sql", r"INSERT INTO area VALUES \(27,1,'Hell Pents'"), ("src/demonkind.h", r"#define HELL_AREA 27\b"), ("src/area.c", r"sector27\[\] = \{\s*\{1, 1, 254, 254, 143\}"),
                   ("src/server.c", r"case 27:\s*maxchars = 1024;")):
    check(re.search(line, read(path), re.M), "%s knows area 27" % path)
count = len(re.search(r"AS35_AREAS:-([^}]*)", read("docker/docker-entrypoint.sh"))[1].split())
for path in ("docker/play.yml", "tests/smoke/docker-compose.yml"):
    check("-ge %d ]" % count in read(path), "%s waits for all %d areas" % (path, count))

print("%d checks, %d failures" % (checks, bad))
sys.exit(bad > 0)
