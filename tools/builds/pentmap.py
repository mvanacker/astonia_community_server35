"""Where the pentagrams are: positions and walking distances, read from zones/4, 7, 9 and 27."""

import os
import re
from collections import deque
from functools import lru_cache

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
AREAS = {4: 'pents', 7: 'fire_pents', 9: 'ice_pents', 27: 'hell_pents'}
SIZE = 256
FAR = 999


def blocks(path):
    """The name: ... ; entries of a .itm or .chr file as (name, lines)."""
    with open(path) as f: text = f.read()
    for block in re.split(r'^;', text, flags=re.M):
        m = re.search(r'^(\w+):', block, re.M)
        if m: yield m[1], block


@lru_cache(None)
def area(nr):
    """(blocked tiles, {pentagram level: [tile]}); tile = x + y * 256. create.c process_map"""
    pent, solid = {}, set()
    for path in (f'generic/{f}' for f in os.listdir(f'{ROOT}/zones/generic') if f.endswith('.itm')):
        for name, b in blocks(f'{ROOT}/zones/{path}'):
            if 'IF_MOVEBLOCK' in b and 'IF_DOOR' not in b: solid.add(name)
    for name, b in blocks(f'{ROOT}/zones/{nr}/{AREAS[nr]}.itm'):
        if re.search(r'^driver=30\b', b, re.M): pent[name] = int(re.search(r'^arg="(..)', b, re.M)[1], 16)
        elif 'IF_MOVEBLOCK' in b and 'IF_DOOR' not in b: solid.add(name)
    walls, pents, at = set(), {}, 0
    with open(f'{ROOT}/zones/{nr}/{AREAS[nr]}.map') as f:
        for line in f:
            if line.startswith('field='):
                x, y = line[7:].rstrip().rstrip('"').split(',')
                at = int(x) + int(y) * SIZE
            elif line.startswith('flag=MF_MOVEBLOCK'): walls.add(at)
            elif line.startswith('it='):
                name = line[3:].strip()
                if name in pent: pents.setdefault(pent[name], []).append(at)
                elif name in solid: walls.add(at)
    return walls, pents


def area_of(level): return next(nr for nr in AREAS if level in area(nr)[1])


def levels(): return sorted(n for nr in AREAS for n in area(nr)[1])


@lru_cache(None)
def distances(level):
    """Steps between every two pentagrams of a level, straight steps 1 and diagonal 1.5 (do.c do_walk)."""
    walls, pents = area(area_of(level))
    spots = pents[level]
    out = []
    for start in spots:
        dist, ends = {start: 0}, set(spots)
        queue = [deque([start])]  # buckets of half steps
        half = 0
        while half < len(queue) and half < 2 * 150 and ends:
            for t in queue[half]:
                if dist[t] != half: continue
                ends.discard(t)
                if t in walls and t != start: continue  # a pentagram in a wall is touched from beside it
                x, y = t % SIZE, t // SIZE
                for dx, dy, c in ((1, 0, 2), (-1, 0, 2), (0, 1, 2), (0, -1, 2), (1, 1, 3), (1, -1, 3), (-1, 1, 3), (-1, -1, 3)):
                    n = x + dx + (y + dy) * SIZE
                    if not (0 <= x + dx < SIZE and 0 <= y + dy < SIZE): continue
                    if c == 3 and (x + dx + y * SIZE in walls or x + (y + dy) * SIZE in walls): continue
                    if n in walls and (n not in ends or c == 3): continue
                    if dist.get(n, 1 << 30) <= half + c: continue
                    dist[n] = half + c
                    while len(queue) <= half + c: queue.append(deque())
                    queue[half + c].append(n)
            half += 1
        out.append([max(1, dist.get(e, 2 * FAR) / 2 - 1) if e != start else 0 for e in spots])
    return out
