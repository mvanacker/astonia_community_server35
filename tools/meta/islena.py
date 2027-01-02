"""At which level does a player beat Islena alone? See ISLENA.md.

    python islena.py her                       # what the server makes of her
    python islena.py run [--level 75] [--class warrior] [--seconds 120]   # everything: an hour
"""

import argparse
import ctypes
import hashlib
import json
import os
import random
import re
import subprocess
import tempfile
import time

import build as bld
import engine as e
import character as c

V = c.V
ROOT = os.path.join(e.HERE, '..', '..')
OUT = ('win', 'draw', 'seconds', 'potions', 'left', 'power')
POTIONS = dict(pot_hp=64, pot_mana=64, pot_end=64)  # combo_potion3, zones/generic/potions.itm


def _load():
    names = [os.path.join(e.HERE, x) for x in ('islena.c', 'fight.c', '../../src/classskill.c', '../../src/classskill.h', '../../src/balance.h')]
    out = os.path.join(tempfile.gettempdir(), 'astonia_islena_' + hashlib.sha256(b''.join(open(x, 'rb').read() for x in names)).hexdigest()[:16] + ('.dll' if os.name == 'nt' else '.so'))
    if not os.path.exists(out):
        cc = e._compiler()
        env = dict(os.environ, PATH=os.path.dirname(cc) + os.pathsep + os.environ['PATH'])
        cmd = [cc, '-O2', '-Wall', '-Werror', '-Wno-unused-function', '-shared', '-o', out + str(os.getpid()), names[0]]
        subprocess.run(cmd + ([] if os.name == 'nt' else ['-fPIC']), check=True, env=env)
        try: os.replace(out + str(os.getpid()), out)
        except OSError: pass
    lib = ctypes.CDLL(out)
    lib.islena.restype = None
    return lib


LIB = _load()


def her():
    """(level, table) as create.c create_char_nr and update_char make her from zones/11/palace.chr"""
    alias = dict(c.ALIAS, percept='perception')
    block = re.search(r'^islena:\n(.*?)^;', open(f'{ROOT}/zones/11/palace.chr').read(), re.M | re.S)[1]
    r = {V[alias.get(n.lower(), n.lower())]: int(v) for n, v in re.findall(r'^V_(\w+)=(\d+)', block, re.M) if int(v)}
    level = c.level_of(sum(c.total_cost(s, x) for s, x in r.items())) + 2
    for n in ('hp', 'mana'): r[V[n]] += int(re.search(rf'^{n}boost=(\d+)', block, re.M)[1])
    spells = open(f'{ROOT}/zones/generic/spells.itm').read()
    fixed, gear = {}, {}
    for s in re.findall(r'^spell=(\w+)', block, re.M):
        for n, v in re.findall(r'^mod_index=V_(\w+)\nmod_value=(-?\d+)', re.search(rf'^{s}:\n(.*?)^;', spells, re.M | re.S)[1], re.M): fixed[V[n.lower()]] = int(v)
    for s in ('base', 'warrior', 'mage', 'misc'):
        for n in re.findall(r'^mod_index=V_(\w+)', re.search(rf'^{s}_balance:\n(.*?)^;', spells, re.M | re.S)[1], re.M): gear[V[alias.get(n.lower(), n.lower())]] = int(level / 3.333333333)
    items = open(f'{ROOT}/zones/11/palace.itm').read()
    for s in re.findall(r'^WN_\wRING=(\w+)', block, re.M):
        for n, v in re.findall(r'^mod_index=V_(\w+)\nmod_value=(\d+)', re.search(rf'^{s}:\n(.*?)^;', items, re.M | re.S)[1], re.M):
            n = V[alias.get(n.lower(), n.lower())]
            gear[n] = gear.get(n, 0) + int(v)
    return level, e.table('monster', r, gear, level, 'hand', fixed)


LEVEL, HER = her()


def rules(potions=10, **change): return e.rules(pierce=1, size=7, limit=20 * 60 * 24, hold=0, regen_wait=96, potions=potions, **dict(POTIONS, **change))


SPOT = [0]  # the tile he fights from, 75 for 7,5; 0: where he comes in


def fight(tab, pol, n, seed, rule, full=False, she=None, instant=0):
    k = len(e.DONE)
    out = (ctypes.c_double * (len(OUT) + 2 * k))()
    LIB.islena(tab, e.ints(pol), HER if she is None else she, rule, LEVEL // 2 + 5, instant, SPOT[0], int(n), ctypes.c_uint64(seed), out)
    v = [x / n for x in out]
    d = dict(zip(OUT, v))
    return dict(d, he=dict(zip(e.DONE, v[6:6 + k])), she=dict(zip(e.DONE, v[6 + k:]))) if full else d


EVERYDAY = {  # what many would play: the skills they put their exp into first
    'warrior': ('attack parry', 'attack parry immunity', 'attack immunity parry'),
    'mage': ('fire magicshield', 'lightning magicshield', 'lightning immunity magicshield', 'fire immunity magicshield'),
    'seyan': ('attack parry', 'attack immunity parry', 'attack parry freeze'),
}
PICKS = {'warrior': ('whirlwind', 'charge'), 'mage': None, 'seyan': ('whirlwind', 'charge', 'heal', 'freeze')}  # class picks on, everyday build


def wear(level, gear):
    """builds.py GEAR: max is every item at the highest mods the level allows; typical 70% of that, quality as found."""
    arch = level >= bld.ARCH_FROM
    x = bld.Gear(level, arch)
    if gear == 'typical': x.gives = {k: max(1, c.effective(int(c.best_mod(level, k, arch) * 0.7), 1.1)) for k in x.gives}
    bld._GEAR[level, arch] = x


FLASK = 18  # the strongest brew for three skills (alchemy.c mixer_power 72 / 4, ten minutes, one at a time; it counts under the 50% cap)


def drink(b):
    """The player's values with a brew for three skills drunk at the door."""
    sips = ('attack', 'parry', 'immunity') if b.cls != 'mage' else (max(('fire', 'lightning'), key=b.f.get), 'magicshield', 'immunity')
    g = dict(b.g)
    for s in sips: g[V[s]] = g.get(V[s], 0) + FLASK
    return e.table(b.cls, b.r, g, b.level, b.weapon, b.fixed)


def hero(b, flask):
    if not flask: return b.tab
    if not hasattr(b, 'drunk'): b.drunk = drink(b)
    return b.drunk


def worth(b, p, n, seed, rule, flask=True):
    """Win rate plus a slope for what she has left, so that a search finds its way from far below. A win counts for
    more the fewer potions it takes, or with AIM[0] 'seconds' the sooner it comes: without that a search stops at the
    first build that wins."""
    x = fight(hero(b, flask), p, n, seed, rule)
    if AIM[0] == 'seconds': return x['win'] * (1 + max(0, 1 - x['seconds'] / 900)) + 0.3 * (1 - x['left']) * (1 - x['win'])
    return x['win'] * (1 + max(0, 1 - x['potions'] / SUPPLY)) + 0.3 * (1 - x['left']) * (1 - x['win'])


BALL = e.POLICY.index('ball')


AIM = ['potions']
FIXED = {}  # orders the search may not touch


def choices(b): return [(n, (0,) + v if n == 'dist' else v) for n, v in bld.choices(b) if n != 'hold' and n not in FIXED]  # dist 0: he doesn't move


def tune(b, p, rule, rng, rounds=3, flask=True):
    """The best orders for a build, one change at a time."""
    for _ in range(rounds):
        now = worth(b, p, 60, 5, rule, flask)
        for n, vals in choices(b):
            i = e.POLICY.index(n)
            for v in vals:
                q = p[:i] + (v,) + p[i + 1:]
                w = worth(b, q, 60, 5, rule, flask)
                if w > now + 0.005: p, now = q, w
    return p


def everyday(cls, level, rule, rng, on):
    """The middle one of several everyday builds, each with sensible orders."""
    found = []
    for main in EVERYDAY[cls]:
        for k in range(3):
            picks = None
            if on: picks = PICKS[cls] or (main.split()[0], 'heal')
            b = bld.sketch(cls, level, main.split() + (['heal'] if on and cls == 'mage' else []), random.Random(k), picks=picks)
            p = tune(b, bld.usual(b), rule, rng, 1, False)
            found.append((worth(b, p, 200, 7, rule, False), len(found), b, p))
    found.sort(key=lambda x: x[:2])
    return found[len(found) // 2][2:]


def breed(cls, level, rule, rng, seconds, on, mains=None, without=(), freeze=0, seeds=()):
    """The best build found for her: many sketches, then small changes of builds and orders.
    mains: only these skills to start from; freeze: the least it must end at, and then it casts it."""
    at = e.STATS.index('freeze')
    def good(b, p, n, seed):  # far too low counts as worse than any fight, but tells the search where to go
        cold = hero(b, True)[at]
        return worth(b, p, n, seed, rule) if cold >= freeze else cold / 1000 - 1
    import itertools
    until, pool = time.time() + seconds, []
    def start(b):  # the usual orders, and with Lightning also those of a mage who throws balls past her
        p = bld.usual(b)
        p = tuple(FIXED.get(n, v) for n, v in zip(e.POLICY, p))
        ways = [p] + ([p[:BALL] + (2,) + p[BALL + 1:]] if b.f['lightning'] else [])
        if b.f['lightning'] + b.f['fire'] > 300 or cls == 'mage':  # casts all he has, drinks as soon as he can, renews his shield when it is nearly gone
            hard = dict(zip(e.POLICY, ways[-1]), flash=1, ball=2, reserve=0, drinkhp=30, drinkmana=5, shield=30, shmana=30, dist=1, ring=int(b.f['fire'] > b.f['lightning'] * 0.8))
            ways += [tuple(hard[n] for n in e.POLICY), tuple({**hard, 'dist': 3, 'heal': 50}[n] for n in e.POLICY)]
        ways += [tuple(1 if n in ('flash', 'swing') else 0 if n == 'dist' else v for n, v in zip(e.POLICY, w)) for w in ways[1:]]
        return max(((good(b, w, 40, 3), -i, w) for i, w in enumerate(ways)))
    extra = dict(warrior='immunity attack parry tactics warcry rage', mage='fire lightning lightning mana meditate freeze heal immunity magicshield', seyan='immunity attack parry tactics freeze lightning lightning mana meditate fire heal warcry')[cls].split()
    for b in seeds:  # builds to go on from
        b, known = b if isinstance(b, tuple) else (b, None)
        b.without = without
        w, _, p = start(b)
        if known and good(b, known, 40, 3) > w: p, w = known, good(b, known, 40, 3)
        pool.append((w + 1, len(pool), b, p))
    while len(pool) < 24 and time.time() < until - seconds * 0.6:
        main, picks = mains[len(pool) % len(mains)].split() if mains else rng.sample(extra, rng.choice((2, 3))), None
        if on:
            picks = ()
            for side in ('warrior', 'mage') if cls == 'seyan' else (cls,): picks += tuple(rng.sample(bld.POOL[side], 2))
        b = bld.sketch(cls, level, main + list((picks or ())[:1]), rng, picks=picks)
        b.without = without
        w, _, p = start(b)
        pool.append((w, len(pool), b, p))
    top = [[x[0], x[2], tune(x[2], x[3], rule, rng, 1)] for x in sorted(pool, key=lambda x: (-x[0], x[1]))[:3]]
    for x, k in zip(itertools.cycle(top), itertools.count()):
        if time.time() > until: break
        s = k * 17
        now = good(x[1], x[2], 80, s)
        if cls != 'warrior' and rng.random() < 0.45:
            b, p = x[1], tuple(FIXED.get(n, v) for n, v in zip(e.POLICY, bld.finer(x[1], x[2], rng)))
        elif rng.random() < 0.35:
            n, v = rng.choice(choices(x[1]))
            i, b = e.POLICY.index(n), x[1]
            p = x[2][:i] + (rng.choice(v),) + x[2][i + 1:]
        else:
            b, p = bld.nudges(x[1], rng, 1)[0], x[2]
            b.without = without
        if good(b, p, 80, s) > now: x[1], x[2] = b, p
    return max(((good(b, p, 400, 11), i, b, p) for i, (_, b, p) in enumerate(top)), key=lambda x: x[:2])[2:]


LEVELS = (100, 75, 90, 80, 85, 70, 65)
PACK = 39  # and a recall scroll in the 40 places of the pack (server.h INVENTORYSIZE less what is worn and the spells); potions don't stack
PACK3 = 79  # in Astonia 3, with 80 places
SUPPLY = 120  # potions a build is bred with: more than anybody carries, so that the search sees how many a win takes
AMOUNTS = (0, 10, PACK, PACK3, 400)  # 400: how many she takes if the pack had no end


def weigh(b, p, on, flask, n=200):
    """The result with each number of potions."""
    out = {}
    for k in AMOUNTS:
        x = fight(hero(b, flask), p, n, 99, rules(k, class_skills=int(on)), True)
        out[k] = dict({m: round(x[m], 3) for m in OUT}, dealt=round(x['he']['hp'], 1), taken=round(x['she']['hp'] + x['she']['shield'], 1))
    return out


def frail(hp, stat='hp'):
    """Islena with fewer hitpoints, or less of something else"""
    k = len(e.STATS)
    return e.ints(hp if i % k == e.STATS.index(stat) else x for i, x in enumerate(HER))


def levers(b, p, on, flask, n=200):
    """What moves the result, with a full pack: win rate and what she has left."""
    out = {}
    for name, rule, she, sip in (('potions of 64 at once', 64, None, flask), ('potions of 32 at once', 32, None, flask), ('no brew', 0, None, False), ('she has no Heal', 0, frail(0, 'heal'), flask), ('her hp 800', 0, frail(800), flask), ('her hp 600', 0, frail(600), flask), ('her hp 400', 0, frail(400), flask)):
        x = fight(hero(b, sip), p, n, 99, rules(PACK, class_skills=int(on)), she=she, instant=rule)
        out[name] = [round(x['win'], 3), round(x['left'], 3), round(x['potions'], 1)]
    return out


def run(levels, classes, seconds, seed, out):
    data = json.load(open(out)) if os.path.exists(out) else {}
    for level in levels:
        for cls in classes:
            for who, on in (('bred', False), ('everyday', False), ('bred', True)):
                rng, rule = random.Random(f'{seed} {level} {cls} {who} {on}'), rules(SUPPLY, class_skills=int(on))
                wear(level, 'max' if who == 'bred' else 'typical')
                SPOT[0] = 75 if cls == 'mage' else 0
                b, p = everyday(cls, level, rule, rng, on) if who == 'everyday' else breed(cls, level, rule, rng, seconds, on)
                x = weigh(b, p, on, who == 'bred')
                def go(**k): return fight(hero(b, who == 'bred'), tuple(k.get(n, v) for n, v in zip(e.POLICY, p)), 200, 99, rules(400, class_skills=int(on)), True)
                side = dict(standing=go(dist=0), no_balls=go(ball=0), no_freeze=go(freeze=0))
                data[f'{cls} {level} {who} {"on" if on else "off"}'] = dict(result=x, side=side, levers=levers(b, p, on, who == 'bred'), build=b.data(), show=b.show(), orders={n: v for n, v in zip(e.POLICY, p) if v}, seed=seed, limit=c.SKILL_LIMIT)
                print(cls, level, who, 'class picks' if on else '', *(f'| {k}: {100 * v["win"]:.0f}% left {100 * v["left"]:.0f}% {v["seconds"]:.0f}s {v["potions"]:.0f} drunk' for k, v in x.items()),
                      *(f'| {k} {100 * v["win"]:.0f}% {v["potions"]:.0f}' for k, v in side.items()), flush=True)
                json.dump(data, open(out, 'w'), indent=0)


def thawed(b):
    """The same mage with the exp of his Freeze spent on what else he has."""
    v = c.V['freeze']
    raised, start = dict(b.r), bld.start_of(b.cls, b.arch, b.picks)
    left = sum(c.raise_cost(v, k) for k in range(start[v], raised[v]))
    raised[v] = start[v]
    rest = [x for x in bld.useful(b.cls, b.weapon, b.arch) if x != v]
    bld.spend(raised, left, rest, b.arch, {x: max(1, b.r[x]) ** 3 for x in rest})
    return bld.Build(b.cls, b.level, raised, b.items, b.weapon, b.armor, b.exp, b.arch, b.tag, b.picks)


def freezers(levels, seconds, seed, out):
    """Mages who live off Freeze against mages who never cast it, in the corner 7,5 where she can only stand on two
    sides and a ball flies free on both, with Lightning Balls allowed beside her and not: how many potions each needs."""
    plain = ('lightning magicshield', 'lightning magicshield immunity', 'lightning immunity', 'lightning mana meditate')
    hold = 258 if c.SKILL_LIMIT <= 100 else 290  # her Immunity is 303: below 253 it never takes hold, and she is slowed more the higher it is
    ways = {'lightning+freeze': (('lightning freeze', 'lightning freeze immunity', 'lightning freeze magicshield'), (), hold), 'freeze+shield': (('freeze magicshield', 'freeze magicshield immunity'), (), hold), 'no freeze': (plain, ('freeze',), 0), 'no freeze, from the first': (plain, ('freeze',), 0)}
    data = json.load(open(out)) if os.path.exists(out) else {}
    for level in levels:
        wear(level, 'max')
        for beside in (1,):
            first = None
            for name, (mains, without, least) in ways.items():
                SPOT[0] = 75
                FIXED.clear()
                if least: FIXED['freeze'] = 1
                b, p = breed('mage', level, rules(SUPPLY, ball_beside=beside), random.Random(f'{seed} {level} {name}'), seconds, False, mains, without, least, (thawed(first),) if name.endswith('first') else ())
                first = first or b
                def go(k, p=p, full=False, n=200): return fight(hero(b, True), p, n, 99, rules(k, ball_beside=beside), full)
                x = {k: go(k, full=True) for k in (PACK, PACK3, 400)}
                never, balls = go(400, tuple(0 if n == 'freeze' else v for n, v in zip(e.POLICY, p))), go(400, tuple(0 if n == 'ball' else v for n, v in zip(e.POLICY, p)))
                SPOT[0] = 0
                door = go(400)
                cold = hero(b, True)[e.STATS.index('freeze')]
                data[f'{level} {name} beside {beside} seed {seed}'] = dict(result=x, never=never, no_balls=balls, door=door, build=b.show(), freeze=cold, orders={n: v for n, v in zip(e.POLICY, p) if v}, seed=seed, limit=c.SKILL_LIMIT)
                def say(v): return f'{100 * v["win"]:.0f}% {v["potions"]:.0f} drunk'
                print(level, name, 'balls beside her' if beside else 'no balls beside her', 'limit', c.SKILL_LIMIT, '|', *(f'{k}: {say(v)} left {100 * v["left"]:.0f}% {v["seconds"]:.0f}s |' for k, v in x.items()),
                      f'same without Freeze {say(never)}, without balls {say(balls)}, at the door {say(door)} | Freeze', cold, 'casts', round(x[400]['he']['freezes']), 'balls', round(x[400]['he']['balls']), 'orders', {n: p[e.POLICY.index(n)] for n in ('freeze', 'ball', 'dist', 'heal', 'reserve')}, flush=True)
                json.dump(data, open(out, 'w'), indent=0)
    FIXED.clear()


MAGES = ('lightning magicshield', 'lightning magicshield immunity', 'lightning mana meditate', 'lightning freeze', 'lightning fire', 'fire lightning immunity', 'fire magicshield', 'fire mana immunity',
         'freeze lightning mana', 'lightning heal immunity', 'lightning mana magicshield', 'lightning immunity')


def practised(cls, level, aim, seconds, rng):
    """The everyday build without a brew, its orders changed until nothing helps any more: an ordinary player who plays well."""
    rule = rules(SUPPLY)
    AIM[0] = 'potions'
    b, p = everyday(cls, level, rule, rng, False)
    AIM[0], until, k = aim, time.time() + seconds, 0
    while time.time() < until:
        k += 1
        q = bld.finer(b, p, rng)
        if worth(b, q, 40, k * 13, rule, False) > worth(b, p, 40, k * 13, rule, False) + 0.002 and worth(b, q, 120, k * 13 + 1, rule, False) > worth(b, p, 120, k * 13 + 1, rule, False): p = q
    return b, p


def player(cls, levels, seconds, seed, out, known=(), pack=PACK):
    """How well can it be played? Builds and the finer orders together, once for the soonest win with a pack and once for the fewest potions."""
    data = json.load(open(out)) if os.path.exists(out) else {}
    old = [x for f in known for x in json.load(open(f)).values() if x['build']['cls'] == cls]
    for level in levels:
        for gear in ('max', 'typical', 'everyday'):
            for aim in ('seconds', 'potions'):
                wear(level, 'max' if gear == 'max' else 'typical')
                AIM[0], SPOT[0] = aim, 75 if cls == 'mage' else 0
                rule = rules(pack if aim == 'seconds' else SUPPLY)
                b, p = breed(cls, level, rule, random.Random(f'{seed} {level} {cls} {gear} {aim}'), seconds, False, MAGES if cls == 'mage' else None,
                             seeds=[(bld.load(x['build']), tuple(x['orders'].get(n, 0) for n in e.POLICY)) for x in old if x['build']['level'] == level]) if gear != 'everyday' else practised(cls, level, aim, seconds / 3, random.Random(seed))
                flask = gear != 'everyday'
                x = {k: fight(hero(b, flask), p, 200, 99, rules(k), True) for k in (PACK, PACK3, 400)}
                f = hero(b, flask)
                data[f'{cls} {level} {gear} {aim} seed {seed}'] = dict(result=x, build=b.data(), show=b.show(), orders={n: v for n, v in zip(e.POLICY, p) if v}, seed=seed, limit=c.SKILL_LIMIT)
                print(cls, level, gear, f'for {aim} seed {seed}', *(f'| {k}: {100 * v["win"]:.0f}% {v["potions"]:.0f} drunk {v["seconds"]:.0f}s left {100 * v["left"]:.0f}%' for k, v in x.items()), '|', {k: round(v) for k, v in x[400]['he'].items() if v > 0.5},
                      {n: v for n, v in zip(e.POLICY, p) if v and n not in ('fast', 'hold')}, {n: f[e.STATS.index(n)] for n in ('hp', 'mana', 'offense', 'immunity', 'magicshield', 'lightning', 'fire', 'freeze', 'meditate')}, flush=True)
                json.dump(data, open(out, 'w'), indent=0)
    AIM[0] = 'potions'


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('what', choices=('her', 'run', 'freeze', 'play'))
    ap.add_argument('--level', type=int, nargs='*', default=LEVELS)
    ap.add_argument('--class', dest='classes', nargs='*', default=('warrior', 'mage', 'seyan'))
    ap.add_argument('--seconds', type=float, default=120, help='per build bred')
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--from', dest='known', nargs='*', default=(), help='for play: files with builds to go on from')
    ap.add_argument('--out', default=os.path.join(e.HERE, 'out', 'islena.json'))
    a = ap.parse_args()
    if a.what == 'her': print('level', LEVEL, ', '.join(f'{n} {v}' for n, v in zip(e.STATS, HER) if v))
    elif a.what == 'freeze': freezers(a.level, a.seconds, a.seed, a.out)
    elif a.what == 'play':
        for cls in a.classes: player(cls, a.level, a.seconds, a.seed, a.out, a.known)
    else: run(a.level, a.classes, a.seconds, a.seed, a.out)


if __name__ == '__main__': main()
