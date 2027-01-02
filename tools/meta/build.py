"""A build for the simulator: raised values, items, weapon and armor, and the
small changes ("nudges") the search tries on it. Rules from tools/builds."""

import engine as e
import character as c

V, NAME = c.V, c.NAME
ARCH_FROM = 25  # as in builds.py: the last labyrinth opens at 25, then the Gatekeeper
ATT = [V[s] for s in ('wis', 'int', 'agi', 'str')]
WEAPONS = {'warrior': ('sword', 'twohand'), 'seyan': ('sword', 'twohand'), 'mage': ('dagger', 'staff')}
ARMORS = {'warrior': ('plate', 'light'), 'seyan': ('plate', 'light'), 'mage': ('cloth',)}
USEFUL = {
    'warrior': 'hp endurance wis int agi str WEAPON attack parry tactics immunity warcry whirlwind charge banner speedskill regenerate stealth perception rage',
    'mage': 'hp endurance mana wis int agi str bless heal freeze magicshield lightning fire immunity meditate duration stealth perception WEAPON',
    'seyan': 'hp endurance mana wis int agi str WEAPON attack parry tactics immunity warcry whirlwind charge banner speedskill heal freeze lightning fire '
             'meditate stealth perception',
}
_GEAR = {}
POOL = {'warrior': ('warcry', 'whirlwind', 'charge', 'banner'), 'mage': ('lightning', 'fire', 'freeze', 'heal')}  # src/classpick.c


def start_of(cls, arch, picks=None):
    """Raised values at the start; picks: the class skills chosen (docs/classes.md), None: as in 3.5."""
    r = c.class_start(cls, arch)
    if picks is None: return r
    for pool in ('warrior', 'mage') if cls == 'seyan' else (cls,):
        for s in POOL[pool]:
            r.pop(V[s], None)
            if s in picks: r[V[s]] = 1
    return r


class Gear:
    """Maxed gear for the level (the user's rule for alts): 11 items with mods, as high as the
    level may wear, all improved to 1.2. gives[k] = what each stat gets from an item with k mods."""

    def __init__(self, level, arch, slots=11, eff=1.2, vmax=None):
        self.slots, self.gives = slots, {}
        for k in (1, 2, 3):
            v = c.best_mod(level, k, arch, vmax)
            if v: self.gives[k] = c.effective(v, eff)


_COST = {}


def raised_cost(s, x):
    """Exp in a raised value."""
    if (s, x) not in _COST: _COST[s, x] = c.total_cost(s, x)
    return _COST[s, x]


def park_exp(level):
    """An alt stays below the spawner's limit: all the exp there is before the next level."""
    return c.exp_for(level + 1) - 1


def gear_of(level, arch):
    if (level, arch) not in _GEAR: _GEAR[level, arch] = Gear(level, arch)
    return _GEAR[level, arch]


class Build:
    def __init__(self, cls, level, r, items, weapon, armor, exp=None, arch=None, tag='', picks=None):
        self.cls, self.level, self.r, self.items = cls, level, r, tuple(sorted(items))
        self.weapon, self.armor, self.tag = weapon, armor, tag
        self.picks = picks
        self.exp = park_exp(level) if exp is None else exp
        self.arch = level >= ARCH_FROM if arch is None else arch
        self.without = ()  # policies this build may not use, to test a school of magic on its own
        self.policies = []  # ways to play that were worth something, best last
        g = {}
        gives = gear_of(level, self.arch).gives
        for combo in self.items:
            for s in combo: g[s] = g.get(s, 0) + gives[len(combo)]
        av, sp = c.ARMOR[armor]
        self.fixed = {V['armor']: av, V['speed']: sp, V['weapon']: c.BEST}
        self.g = g
        self.tab = e.table(cls, r, g, level, weapon, self.fixed)
        self.f = dict(zip(e.STATS, self.tab))
        self.key = (cls, self.arch, exp, weapon, armor, tuple(sorted(r.items())), self.items)

    def used(self): return sum(raised_cost(s, x) for s, x in self.r.items())

    def copy(self, r=None, items=None, weapon=None, armor=None):
        b = Build(self.cls, self.level, r or self.r, self.items if items is None else items, weapon or self.weapon, armor or self.armor,
                  self.exp, self.arch, self.tag, self.picks)
        b.policies, b.without = list(self.policies), self.without
        return b

    def shares(self):
        """[(share of the exp, stat)] over 3 percent"""
        u = max(1, self.used())
        return sorted(((raised_cost(s, x) / u, NAME[s]) for s, x in self.r.items() if raised_cost(s, x) > 0.03 * u), reverse=True)

    def name(self):
        """What it is: its three highest skills that decide fights."""
        s = sorted((-self.f[n], n) for n in ('lightning', 'fire', 'freeze', 'warcry', 'immunity', 'magicshield') if self.f[n])
        s += [(-self.g_final(n), n) for n in ('attack', 'parry') if self.cls != 'mage']
        return f'{self.cls} ' + '/'.join(n for _, n in sorted(s)[:3])

    def g_final(self, n):
        return c.finals(self.cls, self.r, self.g, c.bless_of(self.cls, self.r, self.g), self.level, self.weapon, self.fixed)[V[n]]

    def show(self):
        full = c.finals(self.cls, self.r, self.g, c.bless_of(self.cls, self.r, self.g), self.level, self.weapon, self.fixed)
        r = ' '.join(f'{NAME[s]}={x}({full[s]})' for s, x in sorted(self.r.items()) if raised_cost(s, x) > 0)
        items = {}
        for i in self.items: items['+'.join(NAME[s] for s in i)] = items.get('+'.join(NAME[s] for s in i), 0) + 1
        return f'{self.name()} [{self.weapon}, {self.armor}] raised(final): {r}; items: ' + ', '.join(f'{n}x {i}' for i, n in items.items())

    def data(self):
        return dict(cls=self.cls, level=self.level, exp=self.exp, arch=self.arch, picks=self.picks, weapon=self.weapon, armor=self.armor,
                    raised={NAME[s]: x for s, x in self.r.items()}, items=[[NAME[s] for s in i] for i in self.items],
                    finals=self.f, policies=[list(p) for p in self.policies])


def load(d):
    b = Build(d['cls'], d['level'], {V[s]: x for s, x in d['raised'].items()}, [tuple(sorted(V[s] for s in i)) for i in d['items']],
              d['weapon'], d['armor'], d['exp'], d['arch'], picks=d.get('picks'))
    b.policies = [tuple(p) + (0,) * (len(e.POLICY) - len(p)) for p in d.get('policies', [])]  # shorter in files from before the class picks
    return b


def useful(cls, weapon, arch, picks=None):
    out = [V[weapon if s == 'WEAPON' else s] for s in USEFUL[cls].split()]
    start = start_of(cls, arch, picks)
    return [s for s in out if s in start]


def spend(r, left, stats, arch, weight=None):
    """Raise stats, always the one that is cheapest for its weight, until the exp is gone."""
    while True:
        best = None
        for s in stats:
            if r[s] >= c.raise_cap(s, arch): continue
            cost = c.raise_cost(s, r[s])
            if cost <= left and (best is None or cost / (weight or {}).get(s, 1) < best[0]): best = (cost / (weight or {}).get(s, 1), s, cost)
        if not best: return left
        r[best[1]] += 1
        left -= best[2]


def combos_for(stats, arch, level):
    gives = gear_of(level, arch).gives
    return [x for x in c.COMBOS if len(x) in gives and all(s in stats for s in x)]


def sketch(cls, level, main, rng, exp=None, arch=None, picks=None):
    """A rough build around some skills: a start for the search, not an answer."""
    arch = level >= ARCH_FROM if arch is None else arch
    weapon = rng.choice(WEAPONS[cls])
    r = start_of(cls, arch, picks)
    left = park_exp(level) if exp is None else exp
    stats = useful(cls, weapon, arch, picks)
    main = [V[s] for s in main]
    w = {s: 0.02 for s in stats}
    for s in main: w[s] = 1.0
    for s in ATT: w[s] = 0.3 * rng.uniform(0.7, 1.4)
    w[V['hp']] = rng.uniform(0.1, 0.6)
    w[V['immunity']] = max(w[V['immunity']], rng.uniform(0.1, 0.5))
    if cls == 'mage': w[V['magicshield']] = w[V['bless']] = 0.5
    if cls != 'warrior': w[V['mana']] = 0.3 if any(NAME[s] in ('fire', 'lightning', 'freeze') for s in main) else 0.02
    if cls != 'mage': w[V[weapon]] = 0.5
    spend(r, left, stats, arch, w)
    good = [s for s in stats if w[s] >= 0.2]
    pick = [x for x in combos_for(good, arch, level) if any(s in main for s in x)] or combos_for(stats, arch, level)
    return Build(cls, level, r, [rng.choice(pick) for _ in range(gear_of(level, arch).slots)] if pick else [], weapon, rng.choice(ARMORS[cls]),
                 exp, arch, 'sketch', picks)


def twin(b, rng):
    """A warrior's build for a Seyan'Du and the other way round, as near as it goes."""
    cls = {'warrior': 'seyan', 'seyan': 'warrior'}[b.cls]
    r = c.class_start(cls, b.arch)
    for s, x in b.r.items():
        if s in r: r[s] = max(r[s], min(x, c.raise_cap(s, b.arch)))
    stats = useful(cls, b.weapon, b.arch)
    types = combos_for(stats, b.arch, b.level)
    for s in stats:  # the class may start with more: pay for it
        while sum(raised_cost(k, x) for k, x in r.items()) > b.exp and r[s] > c.class_start(cls, b.arch)[s]: r[s] -= 1
    spend(r, b.exp - sum(raised_cost(s, x) for s, x in r.items()), stats, b.arch)
    items = [i if i in types else max(types, key=lambda t: (len(set(t) & set(i)), rng.random())) for i in b.items]
    return Build(cls, b.level, r, items, b.weapon, b.armor, b.exp, b.arch, f'{cls} twin')


def usual(b):
    """How such a build is played without knowing who comes."""
    f = b.f
    top = max(f['lightning'], f['fire'], f['freeze'], 1)
    melee = b.r.get(V['attack'], 0) > 5
    p = e.policy(shield=50 if f['magicshield'] else 0, freeze=int(f['freeze'] > 0.7 * top), warcry=int(f['warcry'] > 0.6 * max(1, f['immunity'])),
                    flash=int(f['lightning'] > 0.8 * top), ball=2 * int(f['lightning'] > 0.8 * top), fire=int(f['fire'] > 0.8 * top),
                    ring=int(f['fire'] > 0.8 * top), dist=1 if melee else 3, whirl=int(f['whirlwind'] > 0), charge=int(f['charge'] > 0), banner=int(f['banner'] > 0),
                    frost=int(b.picks is not None and f['freeze'] > 0.7 * top), heal=60 if b.picks is not None and f['heal'] > 0.5 * top else 0)
    return tuple(0 if n in b.without else x for n, x in zip(e.POLICY, p))


def named(b):
    """{school: policy}: how a veteran says such a mage is played. Lightning: Flash up whenever somebody is in range, else balls past him;
    fire: Fireballs from long range, the ring only for who sticks to him; freeze: Freeze, and Frostbolts in between. Always a potion
    running, the mana spent as it comes, a little kept for Flash and Freeze."""
    f, out = b.f, {}
    top = max(f['lightning'], f['fire'], f['freeze'], 1)
    both = dict(shield=50 if f['magicshield'] else 0, drinkhp=10, drinkmana=5, freeze=int(f['freeze'] > 0.7 * top))
    if f['lightning'] > 0.8 * top: out['lightning'] = dict(both, flash=1, ball=2, dist=3, pool=6, order=125374689)
    if f['fire'] > 0.8 * top: out['fire'] = dict(both, fire=1, ring=1, dist=8)
    if f['freeze'] > 0.8 * top and len(out) < 2: out['freeze'] = dict(both, freeze=1, frost=int(b.picks is not None), dist=3, pool=3 if b.picks is not None else 0, order=312456789)
    return {k: tuple(0 if n in b.without else x for n, x in zip(e.POLICY, e.policy(**p))) for k, p in out.items()}


def choices(b):
    """The ways of playing the search may try, by what the build can do."""
    f, has = b.f, lambda s: b.f[s] > 0
    out = [('dist', (1, 2, 3, 5, 8)), ('swing', (0, 1)), ('hold', (0, 1))]
    if has('magicshield'): out.append(('shield', (0, 30, 60, 90)))
    if has('heal'): out.append(('heal', (0, 30, 60, 90)))
    if has('freeze'): out.append(('freeze', (0, 1)))
    if has('warcry'): out.append(('warcry', (0, 1)))
    if has('whirlwind'): out.append(('whirl', (0, 1)))
    if has('charge'): out.append(('charge', (0, 1, 2)))
    if has('banner'): out.append(('banner', (0, 1)))
    if has('freeze') and b.picks is not None: out.append(('frost', (0, 1)))
    if has('lightning'): out += [('flash', (0, 1)), ('ball', (0, 1, 2))]
    if has('fire'): out += [('fire', (0, 1)), ('ring', (0, 1, 2))]
    if has('magicshield') and f['mana'] > 5: out.append(('reserve', (0, 50, 100)))
    return [x for x in out if x[0] not in b.without]


PLAIN = 123456789  # fight.c act_now: shield, heal, freeze, warcry, flash, fire, ball, move, swing


def reorder(order, rng):
    """The list with one thing moved to another place."""
    x = list(str(order or PLAIN))
    x.insert(rng.randrange(9), x.pop(rng.randrange(9)))
    return int(''.join(x))


def finer(b, p, rng):
    """One change of the finer orders of somebody with spells (fight.c decide), and now and then of two at once."""
    f, new = b.f, dict(zip(e.POLICY, p))
    ways = [('order', 0), ('dist', (0, 1, 2, 3, 4, 5, 6, 8)), ('drinkhp', (0, 5, 30, 90, 120, 200)), ('drinkmana', (0, 5, 30, 60, 100, 150)), ('reserve', (0, 10, 25, 50, 100)),
            ('refill', (0, 20, 35, 50, 70, 95)), ('restdist', (0, 1, 2, 4, 6, 9)), ('swing', (0, 1))]
    if f['magicshield']: ways += [('shield', (0, 15, 30, 45, 60, 75, 90, 100)), ('shmana', (0, 15, 30, 50, 80))] * 2
    if f['heal']: ways.append(('heal', (0, 30, 50, 70, 90)))
    if f['freeze']: ways += [('freeze', (0, 1)), ('coldorder', 0), ('colddist', (0, 1, 2, 3, 4, 6, 9))]
    if f['lightning']: ways += [('flash', (0, 1)), ('ball', (0, 1, 2))]
    if f['fire']: ways += [('fire', (0, 1)), ('ring', (0, 1, 2))]
    if f['lightning'] or f['freeze']: ways.append(('pool', (0, 3, 6, 12)))
    for _ in range(rng.choice((1, 1, 2, 3))):
        n, v = rng.choice([w for w in ways if w[0] not in b.without])
        new[n] = rng.choice(v) if v else reorder(new[n] or new['order'], rng)
    return tuple(new[n] for n in e.POLICY)


def nudges(b, rng, count):
    """Builds a small or not so small step away: exp moved, items swapped, other weapon or armor."""
    stats = useful(b.cls, b.weapon, b.arch, b.picks)
    types = combos_for(stats, b.arch, b.level)
    out = []
    while len(out) < count:
        r, items, weapon, armor = dict(b.r), list(b.items), b.weapon, b.armor
        kind = rng.random()
        if kind < 0.65 or not items:
            start = start_of(b.cls, b.arch, b.picks)
            down = [s for s in stats if r[s] > start[s]]
            for s in rng.sample(down, min(len(down), rng.choice((1, 1, 2, 3)))):
                r[s] = max(start[s], r[s] - max(1, int((r[s] - start[s]) * rng.choice((0.03, 0.08, 0.2, 0.5, 1)))))
            left = b.exp - sum(raised_cost(s, x) for s, x in r.items())
            up = rng.sample(stats, rng.choice((1, 1, 2, 3)))
            left = spend(r, left, up, b.arch)
            spend(r, left, stats, b.arch)
        if items and (kind > 0.55):
            for _ in range(rng.choice((1, 1, 2, 4))): items[rng.randrange(len(items))] = rng.choice(types)
        if rng.random() < 0.06: armor = rng.choice(ARMORS[b.cls])
        if rng.random() < 0.05:
            weapon = rng.choice(WEAPONS[b.cls])
            old, new = V[b.weapon], V[weapon]
            r[old], r[new] = r[new], r[old]
            items = [tuple(sorted(new if s == old else s for s in x)) for x in items]
            items = [x if x in types or x in c.COMBOS else rng.choice(types) for x in items]
        out.append(b.copy(r, items, weapon, armor))
    return out
