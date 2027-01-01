"""The ways of the world for the quest guide: which parts of the areas can be walked
without a key or a teleport, and everything that leads from one to another.

python tools/quests/ways.py          writes src/questway_data.c
python tools/quests/ways.py --check  says whether it still fits the zone files and the steps

An area server has only its own map, so the ways through the other areas have to
be known beforehand. In the player's own area the server looks at the real map.
"""

import sys
from collections import deque, namedtuple

import zones

START = (1, 126, 179)  # where new characters come out of James' castle
OUT = zones.ROOT / "src/questway_data.c"
SKIP = {30}  # the clans' spawners: one way in, for some levels only

WALK, DOOR, TRANSPORT, NPC = "WAY_TELEPORT", "WAY_DOOR", "WAY_TRANSPORT", "WAY_NPC"

# x, y: the thing to use or step on; stand: a tile next to it; to: where he arrives, None for transports
Link = namedtuple("Link", "kind area x y node stand to tonode minlevel maxlevel arch bran key")

GWENDYLON = (1, 100, 119, 36, 240, 10)  # sends whoever has the letter, see gwendylon_driver()


def item_id(name):
    import re

    text = (zones.ROOT / "src/item_id.h").read_text(encoding="latin-1")
    dev = {k: int(v, 0) for k, v in re.findall(r"#define (DEV_ID_\w+)\s+(\w+)", text)}
    m = re.search(rf"#define {name} MAKE_ITEMID\((\w+), (\w+)\)", text)
    return dev[m[1]] << 24 | int(m[2], 0)


class World:
    def __init__(self):
        numbers = sorted(int(p.name) for p in (zones.ROOT / "zones").iterdir() if p.name.isdigit())
        self.areas = {nr: zones.Area(nr) for nr in numbers}
        self.links = []
        self.lost = []  # teleports that lead nowhere
        for a in self.areas.values():
            if a.nr not in SKIP:
                self.teleports(a)
                self.doors(a)
        x, y = GWENDYLON[1:3]
        self.add(NPC, self.areas[1], x, y, GWENDYLON[3:6], key=item_id("IID_CALIGARLETTER"))
        self.out = {}
        for l in self.links:
            self.out.setdefault(l.node, []).append(l)
        self.arrivals = []  # (number, area, x, y, node)
        for nr, a, x, y, _ in zones.transports():
            if a in self.areas:
                spot = self.areas[a].land(x, y)
                self.arrivals.append((nr, a, spot[0], spot[1], self.node(a, spot)))
        self.close()

    def node(self, a, p):
        return a, self.areas[a].at(*p)

    def sides(self, a, x, y):
        """A tile to stand on beside x,y in each part of the area that touches it."""
        out = {}
        for dx, dy in ((0, 0), (0, 1), (1, 0), (0, -1), (-1, 0)):
            p = (x + dx, y + dy)
            if 0 < p[0] < zones.SIZE and 0 < p[1] < zones.SIZE and a.at(*p):
                out.setdefault(a.at(*p), p)
                if (dx, dy) == (0, 0):
                    break
        return out

    def add(self, kind, a, x, y, to, minlevel=0, maxlevel=0, arch=0, bran=0, key=0):
        if to and to[0] in SKIP or to and to[0] not in self.areas:
            return
        spot = to and self.areas[to[0]].land(to[1], to[2])
        if to and not spot:
            self.lost.append((kind, a.nr, x, y, to))
            return
        for region, stand in self.sides(a, x, y).items():
            dest = to and (to[0],) + spot
            self.links.append(Link(kind, a.nr, x, y, (a.nr, region), stand, dest, to and self.node(to[0], spot), minlevel, maxlevel, arch, bran, key))

    def teleports(self, a):
        for (x, y), name in a.item_at.items():
            it = a.items.get(name)
            if not it:
                continue
            driver, d = int(it.get("driver", 0)), zones.data(it)
            if driver == zones.TELEPORT:
                tx, ty, ta = (int.from_bytes(d[i : i + 2], "little") for i in (0, 2, 4))
                self.add(WALK, a, x, y, (ta or a.nr, tx, ty), int(it.get("min_level", 0)), int(it.get("max_level", 0)), int(bool(d[10])), int(bool(d[11])))
            elif driver == zones.TRANSPORT and d[0] != 255:
                self.add(TRANSPORT, a, x, y, None)

    def doors(self, a):
        for (x, y), key in a.doors.items():
            sides = self.sides(a, x, y)
            for r, stand in sides.items():
                for s, other in sides.items():
                    if r != s:
                        self.links.append(Link(DOOR, a.nr, x, y, (a.nr, r), stand, (a.nr,) + other, (a.nr, s), 0, 0, 0, 0, key))

    def close(self):
        """What somebody with every key, level and transport can get to."""
        first = self.node(START[0], START[1:])
        self.open = {first}
        queue = deque([first])
        while queue:
            for l in self.out.get(queue.popleft(), []):
                for n in [l.tonode] if l.to else [t[4] for t in self.arrivals]:
                    if n not in self.open:
                        self.open.add(n)
                        queue.append(n)

    def rooms(self, node):
        """The parts behind the doors of this one, locked ones too, without any teleport."""
        seen, queue = {node}, deque([node])
        while queue:
            for l in self.out.get(queue.popleft(), []):
                if l.kind == DOOR and l.tonode not in seen:
                    seen.add(l.tonode)
                    queue.append(l.tonode)
        return seen

    def stand(self, a, x, y, r, marks=()):
        """{node: tile nearest to x,y} within r tiles (1 if r is 0) that can be reached,
        only on the same floor as the marks if there are any."""
        area, floor = self.areas[a], set()
        for m in marks:
            for region in area.near(*m):
                floor |= self.rooms((a, region))
        out = {}
        reach = max(r, 1)
        for ty in range(max(y - reach, 1), min(y + reach + 1, zones.SIZE - 1)):
            for tx in range(max(x - reach, 1), min(x + reach + 1, zones.SIZE - 1)):
                d = (tx - x) ** 2 + (ty - y) ** 2
                n = self.node(a, (tx, ty))
                if r and d > r * r or not n[1] or n not in self.open or floor and n not in floor:
                    continue
                if n not in out or d < out[n][0]:
                    out[n] = (d, (tx, ty))
        return {n: p for n, (d, p) in out.items()}


def walks(area, start, targets):
    """Steps from start to each target tile, without keys, moving as way_flood() does."""
    block, size = area.block, zones.SIZE
    left = {x + y * size for x, y in targets}
    dist = {start[0] + start[1] * size: 0}
    found = {}
    queue = deque(dist)
    while queue and left:
        m = queue.popleft()
        d = dist[m]
        if m in left:
            left.discard(m)
            found[m % size, m // size] = d
        right, back, down, up = (not block[n] for n in (m + 1, m - 1, m + size, m - size))
        for n, free in (
            (m + 1, right), (m - 1, back), (m + size, down), (m - size, up),
            (m + 1 + size, right and down), (m + 1 - size, right and up), (m - 1 + size, back and down), (m - 1 - size, back and up),
        ):
            if free and n not in dist and not block[n]:
                dist[n] = d + 1
                queue.append(n)
    return found


def generate(world):
    import places

    people, steps = places.read()
    targets = {}
    for name, a, x, y, mark in people.values():
        targets[a, x, y, 0] = [(x, y)]
    targets[16, 176, 120, 0] = [(176, 120)]
    for _, _, _, spots in steps:
        for kind, _, a, x, y, r, mark in spots:
            if kind == "ENTRY" or kind.startswith("PERSON") or kind == "PIECEFOR":
                continue
            at = [p for p in world.areas[a].places(mark) if max(abs(p[0] - x), abs(p[1] - y)) <= r]
            targets.setdefault((a, x, y, r), []).extend(at)

    spots = []
    for (a, x, y, r), marks in sorted(targets.items()):
        found = world.stand(a, x, y, r, marks)
        biggest = sorted(found, key=lambda n: (-world.areas[a].size[n[1]], n))[:12]
        for n in biggest:
            spots.append((a, x, y, r, n, found[n]))

    # the same way between the same two parts of the world is kept once
    links = {}
    for l in world.links:
        if l.node not in world.open or l.to and l.node == l.tonode:
            continue
        links.setdefault((l.kind, l.node, l.tonode, l.minlevel, l.maxlevel, l.arch, l.bran, l.key if l.kind != TRANSPORT else (l.x, l.y)), []).append(l)
    links = sorted((sorted(v, key=lambda l: (l.y, l.x))[len(v) // 2] for v in links.values()), key=lambda l: (l.node, l.kind, l.x, l.y))

    nodes = sorted({l.node for l in links} | {l.tonode for l in links if l.to} | {s[4] for s in spots} | {t[4] for t in world.arrivals})
    nr = {n: i for i, n in enumerate(nodes)}

    # how far it is from where one comes into a part to everything in it
    enter, leave = {n: [] for n in nodes}, {n: [] for n in nodes}
    for l in links:
        leave[l.node].append(l.stand)
        if l.to:
            enter[l.tonode].append(l.to[1:])
    for t in world.arrivals:
        enter[t[4]].append((t[2], t[3]))
    for s in spots:
        leave[s[4]].append(s[5])
    enter, leave = ({n: sorted(set(v)) for n, v in d.items()} for d in (enter, leave))
    first, table = {}, []
    for n in nodes:
        first[n] = len(table)
        for p in enter[n]:
            found = walks(world.areas[n[0]], p, leave[n])
            # a corner nobody fits through can part what touches at the sides only: then it is no way
            table += [found.get(q, 0xFFFF) for q in leave[n]]

    def row(l):  # where the distances from the arrival begin
        return first[l[0]] + enter[l[0]].index(l[1]) * len(leave[l[0]])

    out = [
        "// Written by tools/quests/ways.py from the zone files and src/queststep.c. Don't change it by hand.",
        "",
        "// clang-format off",
        '#include "questway.h"',
        "",
        f"const int way_nodes = {len(nodes)};",
        "",
        "// kind, area, x, y, where to stand x, y, arrives in area, x, y, from part, to part, from level, to level, arches, seen Brannington, key, column and row in way_walks",
        "const struct way_link way_links[] = {",
    ]
    for l in links:
        to = l.to or (0, 0, 0)
        out.append(
            f"    {{{l.kind}, {l.area}, {l.x}, {l.y}, {l.stand[0]}, {l.stand[1]}, {to[0]}, {to[1]}, {to[2]}, {nr[l.node]}, {nr[l.tonode] if l.to else -1}, {l.minlevel}, {l.maxlevel}, {l.arch}, {l.bran}, {l.key:#x}, {leave[l.node].index(l.stand)}, {row((l.tonode, l.to[1:])) if l.to else -1}}},"
        )
    out += ["};", f"const int way_link_cnt = {len(links)};", "", "// number, area, x, y, part, row in way_walks", "const struct way_arrival way_arrivals[] = {"]
    out += [f"    {{{t[0]}, {t[1]}, {t[2]}, {t[3]}, {nr[t[4]]}, {row((t[4], (t[2], t[3])))}}}," for t in world.arrivals]
    out += ["};", f"const int way_arrival_cnt = {len(world.arrivals)};", "", "// the place of a step: area, x, y, radius, and one of the parts it lies in: part, nearest tile x, y, column in way_walks", "const struct way_spot way_spots[] = {"]
    out += [f"    {{{a}, {x}, {y}, {r}, {nr[n]}, {p[0]}, {p[1]}, {leave[n].index(p)}}}," for a, x, y, r, n, p in spots]
    out += ["};", f"const int way_spot_cnt = {len(spots)};", ""]
    out += ["// steps from where one comes into a part to each exit and place of it", "const unsigned short way_walks[] = {"]
    out += ["    " + " ".join(f"{d}," for d in table[i : i + 24]) for i in range(0, len(table), 24)]
    out += ["};", ""]
    return "\n".join(out)


def main():
    text = generate(World())
    if "--check" in sys.argv:
        if OUT.read_text(encoding="latin-1") != text:
            print("src/questway_data.c is old, run: python tools/quests/ways.py")
            return 1
        return 0
    OUT.write_text(text, encoding="latin-1", newline="\n")
    print(f"{OUT.name}: {text.count(chr(10))} lines")
    return 0


if __name__ == "__main__":
    sys.exit(main())
