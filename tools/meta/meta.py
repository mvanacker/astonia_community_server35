"""The metagame at a level: builds that fight each other until no change of a
build helps against the mix (double oracle, an approximate Nash equilibrium).

    python tools/meta/meta.py run --level 46 --seed 1        about 5 to 15 minutes, one core
    python tools/meta/meta.py show out/46_1.json             the mix, the builds, who beats whom
    python tools/meta/meta.py cross out/46_1.json out/46_2.json   do two runs agree?
    python tools/meta/meta.py classes --level 46 --pair warrior,seyan   class against class, best builds on both sides
    python tools/meta/meta.py claims out/46_1.json           the best of each archetype against the mix
See README.md.
"""

import argparse
import json
import os
import random
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build as bld  # noqa: E402
import engine as e  # noqa: E402

V, NAME = bld.V, bld.NAME
SEED = [1]

ARCHETYPES = [
    ('warrior', 'attack parry'), ('warrior', 'attack immunity'), ('warrior', 'warcry immunity'), ('warrior', 'warcry attack'),
    ('mage', 'lightning freeze'), ('mage', 'fire'), ('mage', 'lightning'), ('mage', 'freeze magicshield'), ('mage', 'lightning immunity'), ('mage', 'fire heal'),
    ('seyan', 'attack parry'), ('seyan', 'attack immunity'), ('seyan', 'lightning freeze'), ('seyan', 'fire'), ('seyan', 'attack freeze'),
]


def seed():
    SEED[0] += 100003
    return SEED[0]


# ----- playing one matchup well -----
def judge(a, pa, b, pb, n, s, rule):
    """Win rate plus a little for hurting more: gives the search a slope where everybody loses."""
    x = e.fight(a.tab, pa, b.tab, pb, n, s, rule, True)
    did = (x['a']['hp'] + 0.3 * x['a']['shield']) / b.f['hp'] - (x['b']['hp'] + 0.3 * x['b']['shield']) / a.f['hp']
    return x['win'] + 0.1 * (1 - x['win']) * max(-1.0, min(1.0, did))


FINER = [40]  # so many changes of the finer orders are tried


def best_play(a, b, plays, start, rule, n=40):
    """The best way for a to play against b, who mixes plays [(share, policy)]."""
    s = seed()

    def score(p): return sum(w * judge(a, p, b, q, max(12, int(n * w)), s, rule) for w, q in plays)
    best, top = None, -9
    for p in start:
        x = score(p)
        if x > top: best, top = p, x
    options, better = bld.choices(a), True
    for _ in range(3):
        if not better: break
        better = False
        for name, values in options:
            i = e.POLICY.index(name)
            for v in values:
                if v == best[i]: continue
                p = best[:i] + (v,) + best[i + 1:]
                x = score(p)
                if x > top + 0.004: best, top, better = p, x, True
    if a.cls != 'warrior' and FINER[0]:  # the order of the spells, the distance while he is frozen, when to rest: too many to go through
        rng = random.Random(s)
        for _ in range(FINER[0]):
            p = bld.finer(a, best, rng)
            x = score(p)
            if x > top + 0.01: best, top = p, x
    return best


def solve(m, rounds=3000):
    """Mixed equilibrium of a zero-sum matrix (chance to win of the row), regret matching+."""
    m = np.asarray(m, float)
    a, b = np.zeros(m.shape[0]), np.zeros(m.shape[1])
    pa, pb = np.full(len(a), 1 / len(a)), np.full(len(b), 1 / len(b))
    sa, sb = np.zeros(len(a)), np.zeros(len(b))
    for t in range(1, rounds + 1):
        u = m @ pb
        a = np.maximum(0, a + u - pa @ u)
        pa = a / a.sum() if a.sum() > 0 else np.full(len(a), 1 / len(a))
        w = -(pa @ m)
        b = np.maximum(0, b + w - pb @ w)
        pb = b / b.sum() if b.sum() > 0 else np.full(len(b), 1 / len(b))
        sa += t * pa
        sb += t * pb
    return sa / sa.sum(), sb / sb.sum()


class Match:
    """a against b, both playing their best (a small game of its own: policies)."""

    def __init__(self, a, b, rule, n=150, rounds=3):
        pa = list(dict.fromkeys(a.policies[-3:] + [*bld.named(a).values(), bld.usual(a)]))
        pb = list(dict.fromkeys(b.policies[-3:] + [*bld.named(b).values(), bld.usual(b)]))
        s = seed()
        m = [[e.fight(a.tab, x, b.tab, y, n, s, rule) for y in pb] for x in pa]
        self.first = m[-1][-1]  # as each would play without knowing the other
        for k in range(rounds):
            qa, qb = solve(m, 200)
            new_a = best_play(a, b, [(w, y) for w, y in zip(qb, pb) if w > 0.05], pa[-2:] if k else pa, rule)
            new_b = best_play(b, a, [(w, x) for w, x in zip(qa, pa) if w > 0.05], pb[-2:] if k else pb, rule)
            fresh = False
            if new_a not in pa:
                pa.append(new_a)
                m.append([e.fight(a.tab, new_a, b.tab, y, n, s, rule) for y in pb])
                fresh = True
            if new_b not in pb:
                pb.append(new_b)
                for row, x in zip(m, pa): row.append(e.fight(a.tab, x, b.tab, new_b, n, s, rule))
                fresh = True
            if not fresh: break
        qa, qb = solve(m, 600)
        self.plays_a = [(w, p) for w, p in zip(qa, pa) if w > 0.05]
        self.plays_b = [(w, p) for w, p in zip(qb, pb) if w > 0.05]
        self.value = float(qa @ np.array(m) @ qb)

    def again(self, a, b, n, rule):
        """The same plays in fresh fights: free of the search's luck."""
        t = sum(w * v for w, _ in self.plays_a for v, _ in self.plays_b)
        return sum(w * v * e.fight(a.tab, p, b.tab, q, max(20, int(n * w * v / t)), seed(), rule) for w, p in self.plays_a for v, q in self.plays_b) / t


# ----- builds against a mix -----
def learn(b, plays):
    for _, p in sorted(plays):
        if p in b.policies: b.policies.remove(p)
        b.policies.append(p)


def against(b, mix, rule):
    """[(share, enemy, how b plays him, how he plays b)] and b's value"""
    out, value = [], 0.0
    for w, o in mix:
        m = Match(b, o, rule)
        learn(b, m.plays_a)
        out.append((w, o, m.plays_a, m.plays_b))
        value += w * m.value
    return out, value


def screen(b, ways, n, s, rule):
    """b against the mix with the plays known so far; n fights per enemy, shared out over the plays."""
    total = 0.0
    for w, o, pa, pb in ways:
        pairs = [(v * u, p, q) for v, p in pa for u, q in pb if v * u > 0.06] or [(1, pa[0][1], pb[0][1])]
        t = sum(x for x, _, _ in pairs)
        total += w * sum(x / t * judge(b, p, o, q, max(8, int(n * x / t)), s, rule) for x, p, q in pairs)
    return total


def climb(b, mix, rng, rule, rounds, count, log=None):
    """The best build near b against the mix: many nudges looked at briefly, the good ones longer."""
    ways, value = against(b, mix, rule)
    dry = 0
    for r in range(rounds):
        s = seed()
        here = screen(b, ways, 40, s, rule)
        tried = [(screen(x, ways, 40, s, rule), i, x) for i, x in enumerate(bld.nudges(b, rng, count))]
        tried = [x for x in sorted(tried, reverse=True, key=lambda t: t[:2])[:10] if x[0] > here]
        s = seed()
        here = screen(b, ways, 300, s, rule)
        tried = [(screen(x, ways, 300, s, rule), i, x) for _, i, x in tried]
        gain, _, x = max(tried, default=(0, 0, None), key=lambda t: t[:2])
        if x is not None and gain > here + 0.003:
            b, dry = x, 0
            if r % 3 == 2: ways, value = against(b, mix, rule)
        else:
            dry += 1
            ways, value = against(b, mix, rule)
            if dry >= 2: break
    return b, against(b, mix, rule)[1]


def starts(level, rng, way, exp=None, arch=None):
    out = []
    for cls, main in ARCHETYPES:
        if way == 'solver':
            b = from_solver(cls, main.split(), level, exp, arch) or bld.sketch(cls, level, main.split(), rng, exp, arch)
        else: b = bld.sketch(cls, level, main.split(), rng, exp, arch)
        b.tag = f'{cls} {main}'
        out.append(b)
    return out


def from_solver(cls, main, level, exp, arch):
    """The build calculator's answer: the main skills level with each other, with some life left."""
    from solver import Problem, Term
    import character as c
    arch = level >= bld.ARCH_FROM if arch is None else arch
    weapon = {'mage': 'dagger'}.get(cls, 'sword')
    hp = 25 + level // 2
    floors = [Term({V['hp']: 1}, at_least=hp)]
    if any(s in ('fire', 'lightning', 'freeze') for s in main): floors.append(Term({V['mana']: 1}, at_least=36 if level > 10 else 25))
    fixed = {V['armor']: c.ARMOR[bld.ARMORS[cls][0]][0], V['weapon']: c.BEST}
    try:
        got = Problem(cls, level, arch, [Term({V[s]: 1}) for s in main], floors, exp=exp or bld.park_exp(level), weapon=weapon, fixed=fixed).solve(4)
    except (ValueError, IndexError): return None
    if not got: return None
    items = [tuple(sorted(t[3])) for t in got.items]
    r = dict(got.r)
    left = bld.park_exp(level) if exp is None else exp
    bld.spend(r, left - sum(bld.raised_cost(s, x) for s, x in r.items()), bld.useful(cls, weapon, arch), arch)
    more = [x for x in items if x in c.COMBOS]
    return bld.Build(cls, level, r, more, weapon, bld.ARMORS[cls][0], exp, arch)


def run(level, sd, way, minutes, margin, rule, exp=None, arch=None, log=print, more=()):
    begin, rng = time.time(), random.Random(sd)
    SEED[0] = sd * 7919
    pool, match = starts(level, rng, way, exp, arch) + list(more), {}

    def value(i, j):
        if i == j: return 0.5
        if (j, i) in match: return 1 - match[j, i][0]
        if (i, j) not in match:
            m = Match(pool[i], pool[j], rule)
            learn(pool[i], m.plays_a)
            learn(pool[j], m.plays_b)
            match[i, j] = (m.again(pool[i], pool[j], 400, rule), m)
        return match[i, j][0]

    def matrix(): return np.array([[value(i, j) for j in range(len(pool))] for i in range(len(pool))])
    m, bench = matrix(), sorted(pool, key=lambda b: rng.random())
    log(f'{time.time() - begin:.0f}s {len(pool)} starting builds')
    tries, calm, gains = [], 0, []
    turn = 0
    while time.time() - begin < minutes * 60:
        q = solve(m)[0]
        mix = [(w, b) for w, b in zip(q, pool) if w > 0.02]
        t = sum(w for w, _ in mix)
        mix = [(w / t, b) for w, b in mix]
        # from whom to climb: the mix in turn, and now and then an outsider
        order = sorted(range(len(pool)), key=lambda i: -q[i])
        if turn % 6 == 5 and pool[order[0]].cls != 'mage': parent = bld.twin(pool[order[0]], rng)
        elif turn % 2: parent = bench[turn // 2 % len(bench)]
        else: parent = pool[order[turn // 2 % max(1, len(mix))]]
        turn += 1
        b, _ = climb(parent, mix, rng, rule, 10, 80)
        b.tag = parent.tag
        if parent in bench: bench[bench.index(parent)] = b  # an outsider goes on from here next time
        real = sum(w * Match(b, o, rule).again(b, o, 1000, rule) for w, o in mix)
        gains.append(real - 0.5)
        if real > 0.5 + margin:
            pool.append(b)
            m = matrix()
            calm = 0
        else: calm += 1
        log(f'{time.time() - begin:.0f}s {parent.name()} -> {b.name()} wins {real:.3f} of the mix ({len(mix)} builds)' + (' added' if calm == 0 else ''))
        # builds that have not mattered for long only cost time
        if len(pool) > 45:
            q = solve(m)[0]
            keep = sorted(sorted(range(len(pool)), key=lambda i: -(q[i] + (i > len(pool) - 6)) - 0.001 * m[i].mean())[:36])
            old = {i: n for n, i in enumerate(keep)}
            match = {(old[i], old[j]): x for (i, j), x in match.items() if i in old and j in old}
            pool = [pool[i] for i in keep]
            m = matrix()
        if calm >= max(12, len(mix) + 3): break
    q = solve(m)[0]
    mine = [i for i in np.argsort(-q) if q[i] > 0.02]
    spread = [abs(x[1].first - x[0]) for (i, j), x in match.items()]
    best = max(gains[-calm:], default=0) if calm else max(gains[-5:], default=0)
    return dict(level=level, seed=sd, start=way, settled=calm >= 12, seconds=round(time.time() - begin), tries=turn, last_gains=[round(x, 3) for x in gains[-12:]],
                exploitability=round(float(best), 3), policy_swing=round(float(np.mean(spread)), 3), policy_swing_max=round(float(np.max(spread)), 3),
                mix=[dict(share=round(float(q[i]), 3), name=pool[i].name(), build=pool[i].data()) for i in mine],
                wins=[[round(float(m[i][j]), 3) for j in mine] for i in mine],
                others=[dict(name=b.name(), tag=b.tag, wins=round(float(m[i] @ q), 3), build=b.data()) for i, b in enumerate(pool) if q[i] <= 0.02],
                rules=[int(x) for x in rule])


def show(d):
    print(f'level {d["level"]}, seed {d["seed"]}, start {d["start"]}: {"settled" if d["settled"] else "NOT settled"} after {d["seconds"]} s and {d["tries"]} searches; '
          f'the best counter found wins {100 * (0.5 + d["exploitability"]):.1f}% of the mix')
    print(f'playing well against playing by habit moves a matchup by {100 * d["policy_swing"]:.0f} points on average, {100 * d["policy_swing_max"]:.0f} at most')
    for x in d['mix']:
        b = bld.load(x['build'])
        print(f'{100 * x["share"]:5.1f}%  {b.show()}')
        print('        plays ' + '; '.join(' '.join(f'{k}={v}' for k, v in zip(e.POLICY, p) if v and k != 'fast') for p in b.policies[-2:]))
    kinds = {}
    for x in d['mix']:
        n = bld.load(x['build']).name()
        n = n.split()[0] + ' ' + '/'.join(sorted(n.split()[1].split('/')))
        kinds[n] = kinds.get(n, 0) + x['share']
    print('in short: ' + ', '.join(f'{100 * w:.0f}% {n}' for n, w in sorted(kinds.items(), key=lambda t: -t[1])))
    print('who beats whom (row wins):')
    for x, row in zip(d['mix'], d['wins']): print(f'  {bld.load(x["build"]).name():36s} ' + ' '.join(f'{100 * v:4.0f}' for v in row))
    a, b = mix_of(d), rules_of(d)
    late = sum(w * v * e.fight(x.tab, x.policies[-1], y.tab, y.policies[-1], 100, 5, b, True)['late'] for w, x in a for v, y in a) / sum(w for w, _ in a) ** 2
    print(f'{100 * late:.0f}% of the fights in the mix run out of time')
    print('left out:')
    for x in sorted(d['others'], key=lambda x: -x['wins'])[:12]: print(f'  wins {100 * x["wins"]:4.1f}%  {bld.load(x["build"]).name()}  (from {x["tag"]})')


def rules_of(d): return e.ints(d['rules'] + [0] * (len(e.RULES) - len(d['rules'])))  # a file from before regen_wait: 3.5


def mix_of(d): return [(x['share'], bld.load(x['build'])) for x in d['mix']]


def cross(d1, d2, rule):
    """How two mixes do against each other: 50% both ways means they found the same strength."""
    a, b = mix_of(d1), mix_of(d2)
    ta, tb = sum(w for w, _ in a), sum(w for w, _ in b)
    return sum(w * v * Match(x, y, rule).again(x, y, 500, rule) for w, x in a for v, y in b) / ta / tb


def classes(level, one, two, sd, minutes, rule, exp=None, arch=None, log=print):
    """Class against class, both sides with the best builds found: the value for class one."""
    begin, rng = time.time(), random.Random(sd)
    SEED[0] = sd * 7919
    pool = [b for b in starts(level, rng, 'sketch', exp, arch)]
    side = [[b for b in pool if b.cls == x] for x in (one, two)]
    known, bench = {}, [list(x) for x in side]

    def cell(i, j):
        if (i, j) not in known:
            m = Match(side[0][i], side[1][j], rule)
            learn(side[0][i], m.plays_a)
            learn(side[1][j], m.plays_b)
            known[i, j] = m.again(side[0][i], side[1][j], 400, rule)
        return known[i, j]
    dry, turn = [0, 0], 0
    while True:
        m = np.array([[cell(i, j) for j in range(len(side[1]))] for i in range(len(side[0]))])
        q = solve(m)
        value = float(q[0] @ m @ q[1])
        if time.time() - begin > minutes * 60 or min(dry) >= 5: break
        # the side that found something last lets the other one answer
        me = turn % 2 if dry[0] == dry[1] else int(dry[1] < dry[0])
        turn += 1
        mix = [(w, b) for w, b in zip(q[1 - me], side[1 - me]) if w > 0.05]
        t = sum(w for w, _ in mix)
        mix = [(w / t, b) for w, b in mix]
        mean = (m @ q[1], 1 - q[0] @ m)[me]
        order = np.argsort(-mean)
        if dry[me] % 3 == 1 and 'mage' not in (one, two): parent = bld.twin(mix[0][1], rng)
        elif dry[me] % 3: parent = bench[me].pop(0)
        else: parent = side[me][order[0]]
        b, _ = climb(parent, mix, rng, rule, 10, 80)
        b.tag = parent.tag
        bench[me].append(b)
        real = sum(w * Match(b, o, rule).again(b, o, 800, rule) for w, o in mix)
        if real > (value, 1 - value)[me] + 0.03:
            side[me].append(b)
            dry = [0, 0]
        else: dry[me] += 1
    top = [[(float(w), b) for w, b in sorted(zip(q[k], side[k]), key=lambda x: -x[0]) if w > 0.05] for k in (0, 1)]
    log(f'level {level}: {one} wins {100 * value:.0f}% against {two} ({"settled" if min(dry) >= 5 else "not settled"}, {time.time() - begin:.0f} s)  '
        + ' | '.join(', '.join(f'{100 * w:.0f}% {b.name()}' for w, b in x[:3]) for x in top))
    return dict(level=level, one=one, two=two, value=value, settled=min(dry) >= 5, mixes=[[(w, b.data()) for w, b in x] for x in top])


SPELLS = dict(lightning=('flash', 'ball'), fire=('fire', 'ring'), freeze=('freeze',), warcry=('warcry',), heal=('heal',))
CLAIMS = [('warrior', 'attack parry'), ('warrior', 'attack immunity'), ('warrior', 'warcry immunity'), ('mage', 'lightning freeze'), ('mage', 'lightning'),
          ('mage', 'fire'), ('mage', 'freeze'), ('mage', 'fire freeze'), ('seyan', 'attack parry'), ('seyan', 'attack immunity'),
          ('seyan', 'lightning freeze'), ('seyan', 'fire'), ('seyan', 'attack freeze')]


def claims(d, rule, rng, minutes, only=None):
    """How well does each known style do against the mix, bred against it, casting nothing but what it is about?"""
    mix = mix_of(d)
    t = sum(w for w, _ in mix)
    mix = [(w / t, b) for w, b in mix]
    lead, found = mix[0][1], []
    for cls, main in CLAIMS:
        if only and only not in f'{cls} {main}': continue
        begin, best = time.time(), (0, None)
        while time.time() - begin < minutes * 60 / len(CLAIMS):
            b = bld.sketch(cls, d['level'], main.split(), rng, lead.exp, lead.arch)
            b.without = tuple(x for s, ways in SPELLS.items() if s not in main for x in ways)
            b, _ = climb(b, mix, rng, rule, 14, 80)
            real = sum(w * Match(b, o, rule).again(b, o, 600, rule) for w, o in mix)
            best = max(best, (real, b), key=lambda x: x[0])
        print(f'{d["level"]}: {100 * best[0]:5.1f}%  {cls} {main} only ({best[1].name() if best[1] else "never won"})', flush=True)
        if best[1]: found.append(dict(share=1 / len(CLAIMS), wins=best[0], style=f'{cls} {main}', name=best[1].name(), build=best[1].data()))
    return dict(level=d['level'], seed=d['seed'], mix=found)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('run', 'show', 'cross', 'claims', 'classes'))
    ap.add_argument('files', nargs='*')
    ap.add_argument('--level', type=int)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--start', default='sketch', choices=('sketch', 'solver'))
    ap.add_argument('--minutes', type=float, default=15)
    ap.add_argument('--margin', type=float, default=0.03)
    ap.add_argument('--out', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'out'))
    ap.add_argument('--pair', default='warrior,seyan', help='for classes')
    ap.add_argument('--set', nargs='*', default=[], help='rules, such as potions=5 heal_slot=1 (engine.RULES)')
    a = ap.parse_args()
    changed = {k: int(v) for k, v in (x.split('=') for x in a.set)}
    rule = e.rules(**changed)
    data = [json.load(open(f)) for f in a.files]
    if a.what == 'run':
        os.makedirs(a.out, exist_ok=True)
        d = run(a.level, a.seed, a.start, a.minutes, a.margin, rule, more=[b for x in data for _, b in mix_of(x)], log=lambda s: print(s, flush=True))
        f = os.path.join(a.out, f'{a.level}_{a.seed}' + ''.join('_' + x.replace('=', '') for x in a.set) + '.json')
        json.dump(d, open(f, 'w'))
        show(d)
        print(f)
        data = []
    if a.what == 'classes':
        os.makedirs(a.out, exist_ok=True)
        got = [classes(a.level, x, y, a.seed, a.minutes, rule, log=lambda s: print(s, flush=True))
               for x, y in [a.pair.split(',')]]
        json.dump(got, open(os.path.join(a.out, f'classes_{a.level}_{a.pair.replace(",", "_")}_{a.seed}.json'), 'w'))
    for f, d in zip(a.files, data):
        if a.what == 'show': show(d)
        if a.what == 'claims':
            got = claims(d, rules_of(d), random.Random(a.seed), a.minutes)
            json.dump(got, open(f.replace('.json', '_claims.json'), 'w'))  # run can go on from these
    if a.what == 'cross':
        for i, x in enumerate(data):
            for y in data[i + 1:]: print(f'{x["level"]}/{x["seed"]} against {y["level"]}/{y["seed"]}: {100 * cross(x, y, rule):.1f}%')


if __name__ == '__main__':
    main()
