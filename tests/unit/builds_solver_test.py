"""tools/builds/solver.py against brute force: small characters for which every
affordable spread of exp and every set of items can be tried.
Usage: builds_solver_test.py [rounds] [seed]"""

import os
import random
import sys
from itertools import combinations_with_replacement

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'builds'))
import character as c  # SKILL_LIMIT=none in the environment: without the limit of 100
from solver import Build, Gear, Problem, Term

V = c.V


def spreads(p, stats):
    """Every raise of stats within the exp, that leaves too little for one more."""
    free = p.exp - sum(c.total_cost(s, r) for s, r in p.start.items())

    def go(i, left, r):
        if i == len(stats):
            if all(r[s] >= p.cap[s] or c.raise_cost(s, r[s]) > left for s in stats): yield dict(r)
            return
        s = stats[i]
        while True:
            yield from go(i + 1, left, dict(r))
            if r[s] >= p.cap[s]: return
            left -= c.raise_cost(s, r[s])
            if left < 0: return
            r = {**r, s: r[s] + 1}
    yield from go(0, free, dict(p.start))


def brute(p, stats):
    best = None
    types = p.gear.types(stats)
    sets = [()] + [x for n in range(1, p.gear.slots + 1) for x in combinations_with_replacement(types, n)]
    gears = {}
    for items in sets:
        g = {}
        for t in items:
            for s in t[3]: g[s] = g.get(s, 0) + t[1]
        gears.setdefault(tuple(sorted((s, x) for s, x in g.items() if s in stats)), (g, items))
    for r in spreads(p, stats):
        capped = {}
        for key, (g, items) in gears.items():  # the same after the 50% cap: once is enough
            capped.setdefault(tuple(min(g.get(s, 0), r[s] // 2) for s in stats), (g, items))
        for g, items in capped.values():
            b = Build(p, r, g, list(items))
            if b.ok() and (best is None or b.goal > best.goal): best = b
    return best


def T(weights, at_least=None): return Term({V[s]: w for s, w in weights.items()}, at_least=at_least)


def case(rnd):
    kind = rnd.randrange(6)
    slots = rnd.randrange(0, 3)
    level = rnd.randrange(5, 16)
    gear = Gear(level, False, slots=slots, eff=rnd.choice((1.0, 1.1, 1.2)))
    kw = dict(gear=gear, exp=rnd.randrange(150, (1500, 800, 600, 800, 420, 350)[kind]))
    if kind == 0: return Problem('mage', level, False, [T({'fire': 1})], **kw), 'wis int bless fire'
    if kind == 1: return Problem('mage', level, False, [T({'lightning': 1}), T({'freeze': 1})], **kw), 'wis int bless lightning freeze'
    if kind == 2: return Problem('mage', level, False, [T({'fire': 1})], [T({'hp': 1}, rnd.randrange(26, 32)), T({'mana': 1}, 30)], **kw), 'hp mana wis int bless fire'
    if kind == 3: return Problem('seyan', level, False, [T({'heal': 2, 'fire': 1})], **kw), 'wis int tactics heal fire'
    if kind == 4:
        return Problem('warrior', level, False, [T({'sword': 1, 'attack': 2}), T({'sword': 1, 'parry': 2})], weapon='sword', **kw), \
            'int agi str tactics sword attack parry'
    hp = rnd.randrange(80, 110)
    return Problem('warrior', level, False, [T({'warcry': 1})], min_hp=lambda imm, ms: hp // max(1, imm // 4), **kw), \
        'hp wis int agi str tactics warcry immunity'


rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 60
rnd = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 1)
wrong = open_gap = none = 0
for i in range(rounds):
    p, stats = case(rnd)
    got, want = p.solve(20), brute(p, [V[s] for s in stats.split()])
    a, b = got and got.goal, want and want.goal
    if b is None: none += 1
    ok = a == b if (a is None or b is None or got.gap == 0) else a <= b <= a + got.gap
    if got and got.gap: open_gap += 1
    if not ok:
        wrong += 1
        print(f'FAIL {p.cls} level {p.level} exp {p.exp} slots {p.gear.slots} {stats}: solver {a} gap {got and got.gap}, brute force {b}')
for level in (30, 60, 110):  # one power without gear: what all the exp buys, up to the limit
    p = Problem('warrior', level, True, [T({'hp': 1})], gear=Gear(level, True, slots=0))
    most = p.start[0]
    while most < c.raise_cap(0, True) and c.total_cost(0, most + 1) <= p.exp: most += 1
    got = p.solve(5)
    if (got.goal, got.gap) != (most, 0):
        wrong += 1
        print(f'FAIL hp at level {level}: solver {got.goal}, the exp buys {most}')
print(f'{rounds} small problems solved by brute force too: {wrong} wrong, {open_gap} not proven optimal, {none} without a solution')
sys.exit(wrong != 0)
