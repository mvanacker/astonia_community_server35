"""Is every pair of class skills worth taking? (docs/classes.md)

    python tools/meta/picks.py --level 50 --minutes 10        warriors and mages, then the Seyan'Du, one core
    python tools/meta/picks.py --show tools/meta/out/picks_*.json
    python tools/meta/picks.py --groups tools/meta/out/picks_*.json    the same builds, four against four

Every pair gets a build of its own, bred for some rounds against all six
warriors and six mages at once, everybody as common as everybody else.
Then each fights each: the numbers are wins in percent of fights in which
both sides play as well as the search can. The Seyan'Du (36 pairs) are bred
against the same twelve. Rules: class_skills=1, nobody has a potion.
"""

import argparse
import glob
import itertools
import json
import os
import random
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build as bld  # noqa: E402
import engine as e  # noqa: E402
import meta  # noqa: E402

V = bld.V
SHORT = dict(warcry='Warcry', whirlwind='Whirlwind', charge='Charge', banner='Standard', lightning='Lightning', fire='Fire', freeze='Freeze', heal='Heal')
STYLES = {'warrior': ('attack parry', 'attack immunity', 'parry immunity'), 'mage': ('magicshield immunity', 'magicshield', 'immunity'),
          'seyan': ('attack parry', 'attack immunity', 'immunity')}


def pairs(cls):
    war, mag = (list(itertools.combinations(bld.POOL[x], 2)) for x in ('warrior', 'mage'))
    return war if cls == 'warrior' else mag if cls == 'mage' else [a + b for a in war for b in mag]


def name(b): return f'{b.cls} ' + '+'.join(SHORT[s] for s in b.picks)


def first(cls, picks, level, rng, field, rule):
    """The best of several rough builds around the picks against the field."""
    out = []
    for style in STYLES[cls]:
        for main in (picks, picks[:1], picks[1:]) if cls != 'seyan' else (picks[:2], picks[2:]):
            b = bld.sketch(cls, level, list(main) + style.split(), rng, picks=picks)
            p = bld.usual(b)
            out.append((sum(meta.judge(b, p, o, bld.usual(o), 60, 7, rule) for o in field) if field else rng.random(), len(out), b))
    return max(out, key=lambda x: x[:2])[2]


def repick(b, cls, picks, rng):
    """The same build with other class skills, for a Seyan'Du also from a warrior: their exp and items go to the new ones."""
    start = bld.start_of(cls, b.arch, picks)
    old, new = [V[s] for s in b.picks if s not in picks], [V[s] for s in picks if s not in b.picks]
    swap = {}
    for pool in bld.POOL.values():  # like for like: a warrior's skill for a warrior's
        ids = [V[s] for s in pool]
        swap.update(zip([s for s in old if s in ids], [s for s in new if s in ids]))
    r = {s: max(x, b.r.get({v: k for k, v in swap.items()}.get(s, s), 0)) for s, x in start.items()}
    stats = bld.useful(cls, b.weapon, b.arch, picks)
    types = bld.combos_for(stats, b.arch, b.level)
    items = [tuple(sorted(swap.get(s, s) for s in i)) for i in b.items]
    items = [i if i in types else max(types, key=lambda t: (len(set(t) & set(i)), rng.random())) for i in items]
    while (left := b.exp - sum(bld.raised_cost(s, x) for s, x in r.items())) < 0:
        s = max((s for s in r if r[s] > start[s]), key=lambda s: bld.raised_cost(s, r[s]) * rng.uniform(0.5, 1))
        r[s] -= 1
    bld.spend(r, left, stats, b.arch)
    n = bld.Build(cls, b.level, r, items, b.weapon, b.armor, b.exp, b.arch, 'repick', picks)
    if cls == b.cls: n.policies = list(b.policies)
    return n


def quick(b, field, rule): return sum(meta.judge(b, (b.policies or [bld.usual(b)])[-1], o, (o.policies or [bld.usual(o)])[-1], 60, 7, rule) for o in field)


def some(field, rng):
    """Two warriors and two mages of the field, others every time: all twelve take too long."""
    return [(0.25, b) for cls in ('warrior', 'mage') for b in rng.sample([o for o in field if o.cls == cls], 2)]


def value(a, b, rule, n=300):
    return meta.Match(a, b, rule, 80, 2).again(a, b, n, rule)


def damage(b, rule):
    """Points a second on somebody of the same level who stands there: armor of light mail, Immunity as high as a warrior's usually is."""
    f = dict.fromkeys(e.STATS, 0)
    f.update(hp=100, endurance=25, armor=700, defense=b.level * 4, immunity=int(b.level * 1.2))
    dummy = e.ints([f[s] for s in e.STATS] * e.ROWS)
    r = list(rule)
    r[list(e.RULES).index('extra_hp')], r[list(e.RULES).index('limit')], r[list(e.RULES).index('hold')] = 900000, 30 * 24, 0
    best = 0
    for p in b.policies[-3:] + [bld.usual(b)]:
        x = e.fight(b.tab, p, dummy, e.policy(dist=-1), 60, 3, e.ints(r), True)
        best = max(best, x['a']['hp'] / x['seconds'])
    return best


def run(level, minutes, sd, rule, log=print):
    rng, begin = random.Random(sd), time.time()
    meta.SEED[0] = sd * 7919
    field = [first(c, p, level, rng, None, rule) for c in ('warrior', 'mage') for p in pairs(c)]
    field = [first(b.cls, b.picks, level, rng, field, rule) for b in field]
    turn = 0
    while time.time() - begin < minutes * 30 or turn % len(field):  # half of the time
        i = turn % len(field)
        mates = [repick(o, o.cls, field[i].picks, rng) for o in field if o.cls == field[i].cls and o is not field[i]] if turn >= len(field) else []
        field[i] = max([field[i]] + mates, key=lambda b: quick(b, field, rule))  # what works for a neighbour may work here
        field[i], x = meta.climb(field[i], some([o for o in field if o is not field[i]], rng), rng, rule, 4, 40)
        turn += 1
        if turn % len(field) == 0: log(f'{level}: {time.time() - begin:.0f} s, {turn // len(field)} rounds')
    seyan = []
    for p in pairs('seyan'): seyan.append(max([first('seyan', p, level, rng, field, rule)] + [repick(b, 'seyan', p, rng) for b in field if b.picks == p[:2]] + [repick(b, 'seyan', p, rng) for b in seyan[-6:]], key=lambda b: quick(b, field, rule)))
    left = minutes * 60 - (time.time() - begin)
    began, turn = time.time(), 0
    while time.time() - began < left or turn % len(seyan):
        i = turn % len(seyan)
        mates = [repick(o, 'seyan', seyan[i].picks, rng) for o in seyan if len(set(o.picks) & set(seyan[i].picks)) == 3] if turn >= len(seyan) else []
        seyan[i] = max([seyan[i]] + mates, key=lambda b: quick(b, field, rule))
        seyan[i], x = meta.climb(seyan[i], some(field, rng), rng, rule, 3, 30)
        turn += 1
    log(f'{level}: {time.time() - begin:.0f} s, Seyan\'Du {turn // len(seyan)} rounds')
    all_ = field + seyan
    wins = [[0.5] * len(field) for _ in all_]
    for i, a in enumerate(all_):
        for j, b in enumerate(field):
            if j < min(i, len(field)): wins[i][j] = value(a, b, rule)
            if j < i < len(field): wins[j][i] = 1 - wins[i][j]
    return dict(level=level, seed=sd, rules=list(rule), builds=[b.data() for b in all_], wins=[[round(x, 3) for x in w] for w in wins],
                damage=[round(damage(b, rule), 2) for b in all_])


def show(d):
    all_ = [bld.load(x) for x in d['builds']]
    field = [b for b in all_ if b.cls != 'seyan']
    print(f'\nlevel {d["level"]}: wins in percent against the warriors, the mages, all twelve; best and worst fight; damage a second on a dummy')
    rows = []
    for b, w, dam in zip(all_, d['wins'], d['damage']):
        k = [100 * x for x, o in zip(w, field) if o.picks != b.picks]
        war = [100 * x for x, o in zip(w, field) if o.cls == 'warrior' and o.picks != b.picks]
        mag = [100 * x for x, o in zip(w, field) if o.cls == 'mage' and o.picks != b.picks]
        rows.append((b, sum(war) / len(war), sum(mag) / len(mag), sum(k) / len(k), max(k), min(k), dam))
    for cls in ('warrior', 'mage', 'seyan'):
        for b, war, mag, k, hi, lo, dam in sorted((r for r in rows if r[0].cls == cls), key=lambda r: -r[3])[:12 if cls != 'seyan' else 40]:
            print(f'  {name(b):48s}{war:5.0f}{mag:5.0f}{k:6.0f}   {hi:4.0f}{lo:4.0f}  {dam:5.1f}   ' + ' '.join(f'{n}={x}' for n, x in b.f.items() if n in ('hp', 'mana', 'immunity', 'magicshield', *b.picks)))
        mine = [r for r in rows if r[0].cls == cls]
        for s in bld.POOL['warrior'] + bld.POOL['mage']:
            t = [r[3] for r in mine if s in r[0].picks]
            if t and cls == 'seyan': print(f'    with {SHORT[s]:10s} {sum(t) / len(t):4.0f} on average, {max(t):4.0f} at best')


def groups(d, rule, n=40, log=print):
    """Four against four on the open field: two of each warrior with the same two mages, then two of each mage with the same
    two warriors; everybody against everybody. Each pair plays the best of the ways known for it. Warcry, Whirlwind and
    Battle Standard are for this, not for duels. Real rooms with walls: the group simulator (tools/meta/group.c)."""
    all_ = [bld.load(x) for x in d['builds'][:12]]
    mean = [sum(w) for w in d['wins'][:12]]
    best = {c: max((i for i in range(12) if all_[i].cls == c), key=lambda i: mean[i]) for c in ('warrior', 'mage')}
    print(f'\nlevel {d["level"]}: four against four, wins in percent (average, then against each of the others in the same order)')
    for cls, other in (('warrior', 'mage'), ('mage', 'warrior')):
        mates, ways = all_[best[other]], []
        mine = [b for b in all_ if b.cls == cls]
        q = bld.usual(mates)

        def play(a, pa, b, pb, k): return e.fight([a.tab, a.tab, mates.tab, mates.tab], pa + pa + q + q, [b.tab, b.tab, mates.tab, mates.tab], pb + pb + q + q, k, meta.seed(), rule)
        for b in mine: ways.append(bld.usual(b))
        for _ in range(2):
            for i, b in enumerate(mine):
                top = sum(play(b, ways[i], o, w, n, ) for o, w in zip(mine, ways) if o is not b)
                for name_, values in bld.choices(b):
                    k = e.POLICY.index(name_)
                    for v in values:
                        t = ways[i][:k] + (v,) + ways[i][k + 1:]
                        x = sum(play(b, t, o, w, n) for o, w in zip(mine, ways) if o is not b)
                        if x > top + 0.1: top, ways[i] = x, t
        m = [[0.5 if a is b else play(a, x, b, y, 400) for b, y in zip(mine, ways)] for a, x in zip(mine, ways)]
        for a, r, w in zip(mine, m, ways):
            log(f'  2x {name(a):32s}{100 * (sum(r) - 0.5) / 5:4.0f}   ' + ' '.join(f'{100 * x:4.0f}' for x in r) + '   plays ' + ' '.join(k for k, v in zip(e.POLICY, w) if v and k in ('warcry', 'whirl', 'charge', 'banner', 'frost', 'freeze', 'heal', 'flash', 'ball', 'fire', 'ring')))


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--level', type=int, default=50)
    ap.add_argument('--minutes', type=float, default=10)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--set', nargs='*', default=[])
    ap.add_argument('--show', nargs='*')
    ap.add_argument('--groups', nargs='*', help='four against four with the builds of these files')
    a = ap.parse_args()
    if a.show:
        for f in sorted((x for p in a.show for x in glob.glob(p)), key=lambda f: json.load(open(f))['level']): show(json.load(open(f)))
        sys.exit()
    if a.groups:
        for f in sorted((x for p in a.groups for x in glob.glob(p)), key=lambda f: json.load(open(f))['level']): groups(json.load(open(f)), e.rules(class_skills=1, hold=0, limit=180 * 24))
        sys.exit()
    d = run(a.level, a.minutes, a.seed, e.rules(**{'class_skills': 1, **{k: int(v) for k, v in (x.split('=') for x in a.set)}}), lambda s: print(s, flush=True))
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'out')
    os.makedirs(out, exist_ok=True)
    json.dump(d, open(os.path.join(out, f'picks_{a.level}_{a.seed}' + ''.join('_' + x.replace('=', '') for x in a.set) + '.json'), 'w'))
    show(d)
