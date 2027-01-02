"""Which teams win a clan spawner at a level? Teams (builds, roles, orders) fight in the real room; teams climb by changing
one thing at a time, and one that beats the mix joins it (double oracle, as meta.py does for duels).

    python tools/meta/teams.py run --level 46 --size 4 --seed 1 --minutes 45     goes on where it stopped
    python tools/meta/teams.py show out/team_46_4_1.json
    python tools/meta/teams.py styles out/team_46_4_1.json     how good is a team that must have a pure fire mage, ...?
    python tools/meta/teams.py cross A.json B.json             do two searches agree? other rooms, sizes, rules
    python tools/meta/teams.py roles out/team_46_4_1.json      how much does it matter how they play?
See README.md.
"""

import argparse
import itertools
import json
import os
import random
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build as bld  # noqa: E402
import engine as e  # noqa: E402
import group as g  # noqa: E402
from meta import solve  # noqa: E402
from picks import repick  # noqa: E402

V, NAME = bld.V, bld.NAME
SPELLS = dict(lightning=('flash', 'ball'), fire=('fire', 'ring'), freeze=('freeze', 'frost'), warcry=('warcry',), heal=('heal',))
SEED = [1]
DRINKS = [False]  # they have potions, --set potions=39
PICKS = [False]  # everybody has chosen 2 of the 4 class skills (docs/classes.md), with --set class_skills=1


def skills(cls): return bld.POOL['warrior'] + bld.POOL['mage'] if cls == 'seyan' else bld.POOL[cls]


def choose(cls, main, rng):
    """Two class skills, a Seyan'Du two of each side: those of main first. None: all of them, as in 3.5"""
    if not PICKS[0]: return None
    out = ()
    for pool in ('warrior', 'mage') if cls == 'seyan' else (cls,):
        got = [s for s in main if s in bld.POOL[pool]][:2]
        out += tuple(got + rng.sample([s for s in bld.POOL[pool] if s not in got], 2 - len(got)))
    return out


def rough(cls, level, main, rng): return bld.sketch(cls, level, main, rng, picks=choose(cls, main, rng))


def seed():
    SEED[0] += 100003
    return SEED[0]


def ix(name): return g.GPOLICY.index(name)


class Team:
    """Members [(build, policy)]; must[i]: the style member i has to keep, or ''."""

    def __init__(self, members, must=None, tag=''):
        self.m, self.must, self.tag = list(members), list(must or [''] * len(members)), tag

    def name(self):
        n = {}
        for b, p in self.m: n[kind(b, p)] = n.get(kind(b, p), 0) + 1
        return ' + '.join(f'{v}x {k}' for k, v in sorted(n.items(), key=lambda t: (-t[1], t[0])))

    def data(self): return dict(tag=self.tag, must=self.must, members=[dict(build=b.data(), play=list(p)) for b, p in self.m])


def load(d):
    play = lambda p: tuple(p[:13]) + (0,) * 4 + tuple(p[13:20]) if len(p) == 22 else tuple(p)  # from before the class picks
    return Team([(bld.load(x['build']), play(x['play'])) for x in d['members']], d['must'], d['tag'])


def uses(b, p):
    """The schools he really uses, best first: raised near his best and allowed by his orders."""
    f, on = b.f, lambda s: any(p[ix(x)] for x in SPELLS[s])
    s = [x for x in SPELLS if f[x] and on(x) and f[x] > (0.72 if x != 'heal' else 0.6) * max(f['lightning'], f['fire'], f['freeze'], f['warcry'], f['heal'])]
    return sorted(s, key=lambda x: -f[x])


def kind(b, p):
    """Short name: class, what he casts, whether he fights, his role."""
    if b.picks: return f'{b.cls} ' + '+'.join(sorted(b.picks, key=skills(b.cls).index)) + ' ' + g.ROLES[p[ix('role')]]
    s = uses(b, p)
    if b.cls != 'mage' and b.f['offense'] > 1.5 * b.f['immunity'] and p[ix('swing')]: s = ['fighter'] + s
    return f'{b.cls} ' + '/'.join(s or ['wall']) + ' ' + g.ROLES[p[ix('role')]]


def habit(b, rng):
    """Orders somebody would give him without knowing who comes."""
    p, f = bld.usual(b), b.f
    top = max((f[s], s) for s in SPELLS)[1]
    if b.cls == 'mage': p = bld.named(b).get(top, p)
    fighter = b.cls != 'mage' and f['offense'] > 1.5 * f['immunity']
    role = 'front' if fighter else dict(fire='sniper', freeze='diver', warcry='front', heal='back', lightning=rng.choice(('front', 'diver', 'guard')))[top]
    return g.play(p, role=role, version=rng.randrange(2) + 2 * (top == 'fire' and not fighter), target=2 if top == 'fire' and not fighter else rng.randrange(3), rest=0 if fighter else 20, carry=2 if fighter else 0,
                  early=rng.randrange(2), heal=70 if top == 'heal' else p[e.POLICY.index('heal')], warcry=int(f['warcry'] > 0.6 * f['immunity']),
                  dist=1 if fighter else 3)


ORDERS = (0,) + tuple(bld.reorder(bld.reorder(0, random.Random(x)), random.Random(x + 100)) for x in range(1, 24))  # lists of what he does first (fight.c decide)


def options(b, p):
    """[(policy, values)] worth trying for him"""
    out = [(n, v) for n, v in bld.choices(b) if n not in ('hold', 'freeze', 'warcry', 'whirl')]
    if b.f['freeze']: out += [('freeze', (0, 1, 2, 3))]
    if b.f['whirlwind']: out.append(('whirl', (0, 1, 2, 3)))
    if b.f['warcry']: out.append(('warcry', (0, 1, 2, 3)))
    out += [('role', (0, 1, 2, 3, 4) if b.f['heal'] else (0, 1, 2, 3)), ('version', (0, 1, 2, 3) if p[ix('role')] == 2 else (0, 1)), ('target', (0, 1, 2, 3)), ('retreat', (0, 25, 45)),
            ('carry', (0, 1, 2)), ('early', (0, 1))]
    if b.f['mana'] > 10: out.append(('rest', (0, 15, 35)))
    if b.f['mana'] > 10 and max(b.f[s] for s in SPELLS) > 0: out += [('order', ORDERS), ('shmana', (0, 30, 60))] + ([('coldorder', ORDERS)] if b.f['freeze'] else [])
    if b.f['mana'] > 10: out.append(('pool', (0, 3, 6, 12)))
    if DRINKS[0]: out += [('drinkhp', (0, 10, 30, 120)), ('drinkmana', (0, 5, 40, 120))]
    return [(n, v) for n, v in out if n not in b.without]


REACH = {}


def reach(cls, level, s):
    """About the highest final of a skill at the level."""
    if (cls, level, s) not in REACH: REACH[cls, level, s] = max(rough(cls, level, [s], random.Random(k)).f[s] for k in range(25))
    return REACH[cls, level, s]


def pure(b, p, style):
    """Is he still what he must be? pure fire: nothing else cast, and Fire close to the highest there is. freeze+heal: may heal as well."""
    if not style: return True
    if PICKS[0]: return set(style.split('+')) == set(b.picks)
    main = style.split('+')[0]
    return main in uses(b, p) and set(uses(b, p)) <= set(style.split('+')) and b.f[main] >= 0.85 * reach(b.cls, b.level, main)


def pure_one(cls, level, style, rng):
    own = style.split('+')
    for _ in range(2000):
        b = rough(cls, level, own + (['immunity'] if rng.random() < 0.5 else []), rng)
        if PICKS[0]: return b, habit(b, rng)
        b.without = tuple(x for s, ways in SPELLS.items() if s not in own for x in ways)
        p = list(habit(b, rng))
        for x in b.without: p[ix(x)] = 0
        for x in SPELLS[own[0]]: p[ix(x)] = 1 if x != 'heal' else 70
        if pure(b, tuple(p), style): return b, tuple(p)
    raise ValueError(f'no pure {style} {cls} at {level}')


# ----- judging -----
def judge(where, a, b, n, s, rule):
    """Win rate plus a little for hurting more: a slope where everybody loses."""
    x = g.battle(where, a.m, b.m, n, s, rule, True)
    life = [sum(m.f['hp'] for m, _ in t.m) for t in (a, b)]
    did = (x['a']['hp'] + 0.3 * x['a']['shield']) / life[1] - (x['b']['hp'] + 0.3 * x['b']['shield']) / life[0]
    return x['win'] + 0.1 * (1 - x['win']) * max(-1.0, min(1.0, did))


def against(where, t, mix, n, s, rule): return sum(w * judge(where, t, o, max(12, int(n * w * min(2, len(mix)))), s, rule) for w, o in mix)
def real(where, t, mix, n, rule): return sum(w * g.battle(where, t.m, o.m, n, seed(), rule) for w, o in mix)


def changed(t, rng, stock):
    """A team one step away. Members that are alike usually change together."""
    for _ in range(50):
        m, k, r = list(t.m), rng.randrange(len(t.m)), rng.random()
        same = [i for i in range(len(m)) if m[i][0].key == m[k][0].key and t.must[i] == t.must[k]]
        who = same if rng.random() < 0.5 else [k]
        b, p = m[k]
        if r < 0.45:  # orders
            for _ in range(rng.choice((1, 1, 2, 3))):
                n, v = rng.choice(options(b, p))
                p = p[:ix(n)] + (rng.choice(v),) + p[ix(n) + 1:]
        elif r < 0.52 and PICKS[0] and not t.must[k]:  # another class skill, with the exp and items of the old one
            b = repick(b, b.cls, choose(b.cls, rng.sample(b.picks, len(b.picks) - 1), rng), rng)
            p = habit(b, rng)[:ix('role')] + p[ix('role'):]
        elif r < 0.8: b = bld.nudges(b, rng, 1)[0]
        elif t.must[k]: continue
        elif stock and r < 0.95: b, p = rng.choice(stock)  # somebody else
        else:
            b, p = rng.choice(m)
            who = [k]
        if not pure(b, p, t.must[k]) or (b, p) == m[k]: continue
        for i in who: m[i] = (b, p)
        return Team(m, t.must, t.tag)
    return t


def climb(where, t, mix, rng, rule, rounds, count, stock, until=None):
    dry = 0
    for _ in range(rounds):
        s = seed()
        here = against(where, t, mix, 30, s, rule)
        some = [changed(t, rng, stock) for _ in range(count)]
        tried = sorted(((against(where, x, mix, 30, s, rule), i, x) for i, x in enumerate(some)), reverse=True, key=lambda q: q[:2])[:6]
        s = seed()
        here = against(where, t, mix, 200, s, rule)
        gain, _, x = max((against(where, x, mix, 200, s, rule), i, x) for i, (_, _, x) in enumerate(tried))
        if gain > here + 0.005: t, dry = x, 0
        else:
            dry += 1
            if dry >= 3: break
        if until and time.time() > until: break
    return t


def recipes(level, size, rng):
    """Teams people would think of first: [(name, team)]."""
    def one(cls, main):
        b = rough(cls, level, main.split(), rng)
        return b, habit(b, rng)
    P = dict(L=lambda: one('mage', 'lightning immunity'), F=lambda: pure_one('mage', level, 'fire', rng), Z=lambda: pure_one('mage', level, 'freeze', rng),
             W=lambda: one('warrior', 'attack immunity'), A=lambda: one('warrior', 'attack parry'), S=lambda: one('seyan', 'attack immunity'),
             C=lambda: pure_one('warrior', level, 'warcry', rng), H=lambda: one('mage', 'heal magicshield'), X=lambda: one('mage', 'lightning freeze'))
    out = []
    if PICKS[0]:
        war, mag = ([lambda cls=cls, x=x, y=y: one(cls, ' '.join(x) + y) for x in itertools.combinations(bld.POOL[cls], 2)] for cls, y in (('warrior', ' attack parry'), ('mage', ' magicshield')))
        for k in range(26):
            ways = [war[k % 6], mag[(k // 6 + k) % 6], rng.choice(mag + war), lambda: one('seyan', 'attack immunity')]
            m = [f() for f in (ways[:1] if k < 3 else ways[1:2] if k < 6 else ways[:2] if k < 14 else ways[:3] if k < 22 else ways[1:])]
            out.append(Team([m[i % len(m)] for i in range(size)], tag=f'P{k}'))
        return out
    for r in ('W', 'A', 'S', 'L', 'F', 'Z', 'C', 'X', 'WF', 'WL', 'SF', 'SL', 'ZW', 'ZF', 'CW', 'CF', 'CL', 'ZWF', 'CWF', 'CZF', 'CZW', 'HW', 'HWF', 'HWL', 'CWL', 'ZSL'):
        make = {k: P[k]() for k in r}
        out.append(Team([make[r[i % len(r)]] for i in range(size)], tag=r))
    return out


def run(level, size, sd, minutes, margin, rule, out, where=None, start=(), log=print):
    begin, rng = time.time(), random.Random(sd)
    SEED[0] = sd * 7919
    where = where or g.room(level)
    used = 0
    if os.path.exists(out):
        d = json.load(open(out))
        pool, bench, used, tries, calm = [load(x) for x in d['pool']], [load(x) for x in d['bench']], d['seconds'], d['tries'], d['calm']
        rng = random.Random(sd * 1000 + tries)
        SEED[0] += tries * 7
    else:
        bench = recipes(level, size, rng) + list(start)
        pool, tries, calm = [bench[0]] + list(start), 0, 0
    known = {}

    def value(i, j):
        if i == j: return 0.5
        a, b = id(pool[i]), id(pool[j])
        if (a, b) not in known: known[a, b] = g.battle(where, pool[i].m, pool[j].m, 400, seed(), rule)
        if (b, a) not in known: known[b, a] = 1 - known[a, b]
        return known[a, b]

    def matrix(): return np.array([[value(i, j) for j in range(len(pool))] for i in range(len(pool))])

    def save():
        m = matrix()
        q = solve(m)[0]
        d = dict(level=level, room=getattr(where, 'level', level), size=size, seed=sd, seconds=round(used + time.time() - begin), tries=tries, calm=calm, rules=[int(x) for x in rule],
                 mix=[dict(share=round(float(q[i]), 3), name=pool[i].name(), team=pool[i].data()) for i in np.argsort(-q) if q[i] > 0.02],
                 pool=[t.data() for t in pool], bench=[t.data() for t in bench])
        json.dump(d, open(out + '.new', 'w'))
        os.replace(out + '.new', out)
        return d
    ideas = 26
    while time.time() - begin < minutes * 60 and calm < len(bench) + 10:
        q = solve(matrix())[0]
        mix = [(w, t) for w, t in zip(q, pool) if w > 0.03]
        tot = sum(w for w, _ in mix)
        mix = [(w / tot, t) for w, t in mix]
        stock = [x for _, t in mix for x in t.m] + [x for t in rng.sample(bench, min(6, len(bench))) for x in t.m]
        # every idea gets its turn first, then in turn the mix and the benched teams that came closest
        if tries < min(ideas, len(bench)): k, parent = tries, bench[tries]
        elif tries % 2: k, parent = None, max(rng.sample(mix, min(2, len(mix))), key=lambda x: x[0])[1]
        else:
            k = max(rng.sample(range(len(bench)), 5), key=lambda i: against(where, bench[i], mix, 60, seed(), rule))
            parent = bench[k]
        t = climb(where, parent, mix, rng, rule, 5 if tries < ideas else 12, 40, stock)
        tries += 1
        if k is not None: bench[k] = t
        won = real(where, t, mix, 1000, rule)
        joins = won > 0.5 + margin
        if joins: pool.append(t)
        calm = 0 if joins else calm + 1
        log(f'{used + time.time() - begin:.0f}s {parent.tag}: {t.name()} wins {won:.3f} of the mix ({len(mix)} teams)' + (' joins' if joins else ''))
        if len(pool) > 40:
            q = solve(matrix())[0]
            keep = sorted(sorted(range(len(pool)), key=lambda i: -(q[i] + (i > len(pool) - 6)))[:30])
            pool = [pool[i] for i in keep]
        if tries % 4 == 0 or joins: save()
    return save()


def mix_of(d):
    tot = sum(x['share'] for x in d['mix'])
    return [(x['share'] / tot, load(x['team'])) for x in d['mix']]


def show(d, where=None):
    where, rule, mix = where or g.room(d.get('room', d['level'])), e.ints(d['rules']), mix_of(d)
    print(f'level {d["level"]}, {d["size"]} a side, seed {d["seed"]}: {d["tries"]} searches in {d["seconds"]} s, the last {d["calm"]} found nothing better')
    for w, t in mix:
        print(f'{100 * w:5.1f}%  {t.name()}')
        seen = set()
        for b, p in t.m:
            if (b.key, p) in seen: continue
            seen.add((b.key, p))
            print(f'        {sum(x == (b, p) or (x[0].key == b.key and x[1] == p) for x in t.m)}x {b.show()}')
            print('           orders: ' + ' '.join(f'{k}={g.ROLES[v] if k == "role" else v}' for k, v in zip(g.GPOLICY, p) if v and k not in ('fast', 'hold')))
    print('row wins, percent; then: seconds, by the jewel, time over')
    for w, t in mix:
        x = [g.battle(where, t.m, o.m, 400, 5, rule, True) for _, o in mix]
        print('  ' + ' '.join(f'{100 * y["win"]:4.0f}' for y in x) + '   ' + ' '.join(f'{y["seconds"]:4.0f}' for y in x) + '   ' + ' '.join(f'{y["jewel"]:.2f}' for y in x) + '   ' + ' '.join(f'{y["late"]:.2f}' for y in x))
    count = {}
    for w, t in mix:
        for b, p in t.m: count[kind(b, p)] = count.get(kind(b, p), 0) + w / len(t.m)
    print('members: ' + ', '.join(f'{100 * v:.0f}% {k}' for k, v in sorted(count.items(), key=lambda t: -t[1])))


STYLES = [('mage', 'fire'), ('mage', 'freeze'), ('mage', 'freeze+heal'), ('mage', 'lightning'), ('mage', 'heal'), ('warrior', 'warcry'), ('seyan', 'warcry'), ('seyan', 'fire'), ('seyan', 'freeze')]
PAIRS = [(cls, '+'.join(x)) for cls in ('warrior', 'mage') for x in itertools.combinations(bld.POOL[cls], 2)]  # the same question with class picks


def with_style(where, mix, teams, cls, style, k, rule, rng):
    """Teams to start from with k members of a style: every team, every choice of places, those who are of the style already stay. Best first."""
    fits = lambda m: m[0].cls == cls and pure(m[0], m[1], style)  # noqa: E731
    known = [m for t in teams for m in t.m if fits(m)]
    out, new = [], [pure_one(cls, mix[0][1].m[0][0].level, style, rng)] + ([rng.choice(known)] if known else [])
    for t in teams:
        for who in itertools.combinations(range(len(t.m)), k):
            for one in new:
                m = [x if i not in who or fits(x) else one for i, x in enumerate(t.m)]
                out.append(Team(m, [style if i in who else '' for i in range(len(m))], f'{k} {cls} {style}'))
    s = seed()
    out = sorted(out, key=lambda t: -against(where, t, mix, 16, s, rule))[:6]
    return sorted(out, key=lambda t: -against(where, t, mix, 120, s + 1, rule))


def styles(d, rule, rng, minutes, only=None, counts=(1, 2), log=print, prior=()):
    """The best team found that must have so many of a pure style, against the mix. Starts: the best teams known, with the style put into them,
    and what an earlier call found (prior)."""
    where, mix, out = g.room(d.get('room', d['level'])), mix_of(d), []
    size = d['size']
    plain = max((real(where, t, mix, 1000, rule) for _, t in mix))
    log(f'level {d["level"]}: the best team of the mix wins {100 * plain:.1f}%')
    for cls, style in PAIRS if PICKS[0] else STYLES:
        if only and only.replace('_', ' ') != f'{cls} {style}': continue
        for k in [x for x in counts if x < size] + [size]:
            was = [x for x in prior if (x['style'], x['count']) == (f'{cls} {style}', k)]
            old = [load(x['team']) for x in was]
            if was and was[0]['wins'] < 0.35:  # far behind: only weighed again
                out.append(dict(was[0], wins=real(where, old[0], mix, 600, rule)))
                log(f'level {d["level"]}: {k} of {size} {cls} {style}: {100 * out[-1]["wins"]:5.1f}%  {old[0].name()} (not improved any more)')
                continue
            first = with_style(where, mix, [t for _, t in mix] + [load(x) for x in d['pool'][-4:]], cls, style, k, rule, rng)[:1 if old else 2]
            best = (-1, None)
            for t in old + first:
                t = climb(where, t, mix, rng, rule, 25, 40, [x for _, o in mix for x in o.m], time.time() + minutes * 60)
                best = max(best, (real(where, t, mix, 600, rule), t), key=lambda x: x[0])
            best = (real(where, best[1], mix, 2000, rule), best[1])  # fights that did not choose it, so no luck in the number
            log(f'level {d["level"]}: {k} of {size} {cls} {style}: {100 * best[0]:5.1f}%  {best[1].name()}')
            out.append(dict(style=f'{cls} {style}', count=k, wins=best[0], team=best[1].data()))
    return out


def settle(level, size, sd, minutes, margin, rule, out, where, start, rounds, log=print):
    """run and styles in turn: teams of a style that beat the mix join it, until none does any more. The last styles are against the last mix."""
    kept, prior = out.replace('.json', '_settled.json'), []
    for k in range(rounds):
        d = run(level, size, sd, minutes, margin, rule, out, where, start, log)
        prior = styles(d, rule, random.Random(sd * 100 + k), minutes / 20, log=log, prior=prior)
        better = [x for x in prior if x['wins'] > 0.5 + margin]
        json.dump(dict(d, styles=prior, round=k + 1, better=len(better)), open(kept, 'w'))
        log(f'round {k + 1}: {len(better)} styles beat the mix, the best wins {100 * max(x["wins"] for x in prior):.1f}%')
        if not better: break
        if k < rounds - 1:
            d['pool'] += [x['team'] for x in better]
            d['calm'] = 0
            json.dump(d, open(out, 'w'))
    return json.load(open(kept))


def roles(d, rule, rng, log=print):
    """Each member's orders changed one at a time, nobody answering: how far the win rate moves."""
    where, mix = g.room(d.get('room', d['level'])), mix_of(d)
    moved = {}
    for w, t in mix[:4]:
        base = real(where, t, mix, 600, rule)
        plain = Team([(b, habit(b, rng)) for b, _ in t.m])
        moved.setdefault('all orders by habit', []).append(real(where, plain, mix, 600, rule) - base)
        for i, (b, p) in enumerate(t.m):
            if any(x[0].key == b.key and x[1] == p for x in t.m[:i]): continue
            same = [k for k, x in enumerate(t.m) if x[0].key == b.key and x[1] == p]
            for n in ('role', 'version', 'target', 'rest', 'retreat', 'carry', 'early', 'dist', 'shield'):
                for v in dict(options(b, p)).get(n, ()):
                    if v == p[ix(n)]: continue
                    m = list(t.m)
                    for k in same: m[k] = (b, p[:ix(n)] + (v,) + p[ix(n) + 1:])
                    moved.setdefault(f'{n}' + (f' to {g.ROLES[v]}' if n == 'role' else ''), []).append(real(where, Team(m), mix, 400, rule) - base)
    for n, x in sorted(moved.items(), key=lambda t: np.mean(t[1])): log(f'  {n:22s} {100 * np.mean(x):+5.1f} points on average, {100 * min(x):+.0f} to {100 * max(x):+.0f} ({len(x)} tries)')


def cross(d1, d2, rule, where):
    return sum(w * v * g.battle(where, a.m, b.m, 600, seed(), rule) for w, a in mix_of(d1) for v, b in mix_of(d2))


def cycles(d, rule, where, top=14, n=400, log=print):
    """Does the metagame go round in circles or has it one best team? The mix and the best of the rest all play each other. A pair is clear when
    it is more than two standard errors from even; a triple of clear pairs is a cycle when each beats the next. A pure ranking has none, and
    with coin flips as results a quarter of the triples would be cycles."""
    mix = mix_of(d)
    names, teams = [], []
    rest = sorted([load(x) for x in d['pool']], key=lambda t: -against(where, t, mix, 100, seed(), rule))
    for t in [t for _, t in mix] + rest:
        key = str(sorted((b.key, p) for b, p in t.m))
        if key not in names and len(teams) < top: names.append(key), teams.append(t)
    k, sure = len(teams), 2 * 0.5 / n ** 0.5
    w = np.full((k, k), 0.5)
    for i, j in itertools.combinations(range(k), 2): w[i, j] = g.battle(where, teams[i].m, teams[j].m, n, seed(), rule); w[j, i] = 1 - w[i, j]
    clear, found = 0, []
    for i, j, x in itertools.combinations(range(k), 3):
        if min(abs(w[i, j] - 0.5), abs(w[j, x] - 0.5), abs(w[i, x] - 0.5)) <= sure: continue
        clear += 1
        for a, b, c in ((i, j, x), (i, x, j)):
            if min(w[a, b], w[b, c], w[c, a]) > 0.5: found.append((min(w[a, b], w[b, c], w[c, a]), a, b, c))
    log(f'level {d["level"]}: {k} teams, {clear} clear triples, {len(found)} of them cycles')
    if found:
        low, a, b, c = max(found)
        log(f'strongest cycle: A beats B {100 * w[a, b]:.0f}%, B beats C {100 * w[b, c]:.0f}%, C beats A {100 * w[c, a]:.0f}%')
        for x, i in zip('ABC', (a, b, c)): log(f'  {x}: {teams[i].name()}')
    for i, (share, t) in enumerate(mix):
        j = int(np.argmin(w[i]))
        log(f'mix {100 * share:3.0f}% {t.name()}: worst case {100 * w[i, j]:.0f}% against {teams[j].name()}')
    q = int(np.argmax(w.min(axis=1)))
    log(f'safest single team: never below {100 * w[q].min():.0f}%: {teams[q].name()}')
    return dict(clear=clear, cycles=len(found), wins=w.round(3).tolist(), teams=[t.name() for t in teams])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('run', 'settle', 'show', 'styles', 'cross', 'roles', 'cycles'))
    ap.add_argument('files', nargs='*')
    ap.add_argument('--level', type=int)
    ap.add_argument('--size', type=int, default=4)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--minutes', type=float, default=45)
    ap.add_argument('--rounds', type=int, default=5, help='for settle')
    ap.add_argument('--margin', type=float, default=0.03)
    ap.add_argument('--room', type=int, help='fight in another level\'s room')
    ap.add_argument('--only', help='for styles, such as "mage fire"')
    ap.add_argument('--counts', default='1,2')
    ap.add_argument('--out', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'out'))
    ap.add_argument('--set', nargs='*', default=[], help='rules, such as potions=10 class_skills=1 (group.GRULES)')
    a = ap.parse_args()
    changed_rules = {k: int(v) for k, v in (x.split('=') for x in a.set)}
    PICKS[0] = bool(changed_rules.get('class_skills'))
    DRINKS[0] = bool(changed_rules.get('potions'))
    os.makedirs(a.out, exist_ok=True)
    note = ''.join('_' + x.replace('=', '') for x in a.set)
    data = [json.load(open(f)) for f in a.files]
    say = lambda s: print(s, flush=True)  # noqa: E731
    if a.what in ('run', 'settle'):
        f = os.path.join(a.out, f'team_{a.level}_{a.size}_{a.seed}{note}' + (f'_room{a.room}' if a.room else '') + '.json')
        where, start = g.room(a.room or a.level), [Team([t.m[i % len(t.m)] for i in range(a.size)], tag='old') for x in data for _, t in mix_of(x)]
        args = (a.level, a.size, a.seed, a.minutes, a.margin, g.rules(**changed_rules), f, where, start)
        d = run(*args, say) if a.what == 'run' else settle(*args, a.rounds, say)
        show(d, g.room(a.room or a.level))
        print(f)
        return
    for f, d in zip(a.files, data):
        rule = g.rules(**changed_rules) if a.set else e.ints(d['rules'])
        if a.what == 'show': show(d, g.room(a.room or d.get('room', d['level'])))
        if a.what == 'cycles': json.dump(cycles(d, rule, g.room(a.room or d.get('room', d['level'])), log=say), open(f.replace('.json', f'_cycles{note}.json'), 'w'))
        if a.what == 'roles': roles(d, rule, random.Random(a.seed), say)
        if a.what == 'styles':
            got = styles(d, rule, random.Random(a.seed), a.minutes, a.only, [int(x) for x in a.counts.split(',')], say)
            json.dump(got, open(f.replace('.json', f'_styles{note}_{(a.only or "all").replace(" ", "")}_{a.seed}.json'), 'w'))
    if a.what == 'cross':
        for i, x in enumerate(data):
            for y in data[i + 1:]:
                rule = g.rules(**changed_rules) if a.set else e.ints(x['rules'])
                print(f'{x["level"]}/{x["seed"]} against {y["level"]}/{y["seed"]}: {100 * cross(x, y, rule, g.room(a.room or x.get("room", x["level"]))):.1f}%')


if __name__ == '__main__':
    main()
