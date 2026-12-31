"""The party model against known answers. Usage: python tools/meta/support_test.py   (a few seconds, needs a C compiler)"""

import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine as e  # noqa: E402
import support as s  # noqa: E402

k, T, BAD = s.k, s.T, []


def check(name, got, want, tol=0.0):
    ok = abs(got - want) <= tol
    print(f'{"ok  " if ok else "FAIL"} {name}: {got:.4g}, expected {want:.4g}' + (f' +- {tol:.2g}' if tol else ''))
    if not ok: BAD.append(name)


def flat(**f):
    """The same finals under any Warcry"""
    base = dict(hp=50, endurance=25, mana=0, stealth=10, perception=10)
    return e.ints([{**base, **f}.get(q, 0) for q in e.STATS] * e.ROWS)


class Plain:
    """A member of given finals"""

    def __init__(self, policy, orders=(0, 0), **f):
        self.policy, self.orders, self.tab = e.policy(hold=0, **policy), orders, list(flat(**f))
        self.f = dict(zip(e.STATS, self.tab))


def foe(kind=1, policy=None, **f): return bytes(flat(**f)), bytes(e.ints(e.policy(**(policy or dict(dist=-1, hold=0))))), dict(kind=kind, level=50)


def rule(sec, **more): return e.rules(**{**s.RULES, 'limit': int(sec * T), 'react': 0, **more})


def pull(team, foes, dist, sec, start=None, seed=1, **knobs):
    p = s.Party(team, random.Random(seed))
    for i, change in (start or {}).items(): p.s[i].update(change)
    out, did = p.pull(foes, dist, rule(sec), **knobs)
    return p, out, did


still = dict(dist=-1)
healer = Plain(dict(dist=2, swing=0), (60, 1), heal=100, mana=200, hp=100)
hurt, target = Plain(still, hp=200), foe(hp=9999)

# Heal: 50 points of skill 100 for 50 mana on a friend, over 8 s; another one only when the first is over
p, _, did = pull([healer, hurt], [target], [12], 9, {1: dict(hp=100)})
check('a heal gives half the skill', p.s[1]['hp'], 150, 0.1)
check('and costs a friend one mana a point', p.s[0]['mana'], 150)
check('counted as given', p.s[0]['given'], 50, 0.1)
p, _, did = pull([healer, hurt], [target], [12], 60, {1: dict(hp=31)})
check('until he has 60% of his life', p.s[1]['hp'], 131, 0.2)
p, _, did = pull([healer, healer, hurt], [target], [12], 4, {2: dict(hp=20)})
check('two healers do not heal the same friend at once', did['heals'], 1)
p, _, did = pull([healer, hurt], [target], [12], 9)
check('nobody hurt, no heal', did['heals'], 0)

# Freeze keeps blows off everybody: the share combat.py says, for 6 of every 10 s because of the resistance after it
brute = foe(policy=dict(hold=0), hp=99999, offense=300, weapon=700, speed=60, immunity=100)
lost = {}
for f in (0, 1):
    p, _, did = pull([Plain(still, hp=9999, defense=0), Plain(dict(dist=3, swing=0, freeze=f), freeze=100, mana=600)], [brute], [1], 60)
    lost[f] = 9999 - p.s[0]['hp']
a, b = (k.action_ticks(60 + v, 'normal', 'attack') for v in (0, k.freeze_slow(100, 100)))
check('blows a freezer keeps off his friend', 1 - lost[1] / lost[0], 0.6 * (1 - a / b), 0.05)

# the heavy blow of a big demon: 2.5 + 2 per 100 levels ordinary ones, one in 6 s, none for who steps out
big = foe(2, dict(hold=0), hp=99999, weapon=400)
p, _, did = pull([Plain(still, hp=9999, defense=999)], [big], [1], 60, level=50, dodge=0)
smash = k.after_armor_raw(int(s.dm.smash_raw(400, 50) * 1000), 0, 10, 75) / 1000
check('heavy blows in a minute', (9999 - p.s[0]['hp']) / smash, 11, 3)  # and one ordinary blow in ten hits him

# the lord: every attack that misses gives 15% life and 60% mana back, one that hits takes some
boss = foe(5, dict(hold=0), hp=99999)
p, out, _ = pull([Plain(still, hp=1000, mana=100)], [boss], [8], 7.5, {0: dict(hp=500, mana=10)}, dodge=100, lord_spell=100)
check('marked attacks in 7.5 s', out[3], 1)
check('breath: life', p.s[0]['hp'], 650, 4)
check('breath: mana', p.s[0]['mana'], 70)
p, out, _ = pull([Plain(still, hp=1000, immunity=100)], [boss], [8], 7.5, dodge=0, lord_spell=100)
check('one that hits', 1000 - p.s[0]['hp'], k.fireball_hit(100, 100, 0), 3)

# the whole: the same hour twice is the same, and one alone earns about what exprate.py says
rng = random.Random(3)
s.wear(50, 'typical')
m = s.sketch(('whirlwind', 'charge'), 50, rng)
plan = dict(pent=22, groups=1, pull=8, rest=0.75)
x, y = (s.hunt([m], 50, plan, 4, 9) for _ in range(2))
check('the same seed, the same hours', x['exp'], y['exp'])
stats = {n: v for n, v in m.f.items()}
z = s.x.simulate('warrior', dict(stats, held=0), 50, 22, 'normal', 4.0, 'linear', 1, moving='short', kinds=True)
check('groups an hour alone, as exprate.py', x['groups'] / z['kills'], 1, 0.3)
print(f'     exp per hour: {x["exp"]:.0f}, exprate.py {z["exp"]:.0f}')

print('PASS' if not BAD else f'{len(BAD)} FAILED')
sys.exit(1 if BAD else 0)
