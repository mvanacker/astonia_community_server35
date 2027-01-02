#!/usr/bin/env python3
"""What a run through a random dungeon takes and pays, next to the same time in the pentagrams.

    python tools/builds/dungeonrate.py            the table for the crypt, about two minutes
    python tools/builds/dungeonrate.py mine       and for another type, mine or den
    python tools/builds/dungeonrate.py hours      hours from level 10 to 100 with and without the dungeons
    python tools/builds/dungeonrate.py pents      what an hour of dungeons pays against an hour of pentagrams with missions, alone and in parties

The fights are those of exprate.py (a model, not a measurement), with the monsters of src/dungeonrule.c and the groups of
src/dungeongen.c: a player fights group after group, walks from one to the next, rests when he needs to, then the boss.
"""

import os
import random
import re
import sys

import character as c
import combat as k
import demons as dm
import exprate as e
import partymore

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
V = c.V
WALK = 14  # tiles from one group to the next, corners and looking around included
BOSS_WALK = 20
SHRINE = 2.0 + 35 * 0.35  # seconds to use the one shrine, and the way to it
EXTRA_PULL = 0.35  # how often a second group of the room or the next one joins


NAMES = ['NONE', 'SWARM', 'PLAIN', 'BRUTE', 'CASTER', 'BOSS', 'FAST', 'KNIGHT', 'WARDED', 'FIRE', 'STORM', 'FROST', 'SHIELD', 'ARCHER']
ELITES = range(6, 12)


def source():
    rule, gen, head = (open(os.path.join(ROOT, 'src', n), encoding='utf-8').read() for n in ('dungeonrule.c', 'dungeongen.c', 'dungeon.h'))
    row = lambda text, name: re.search(name + r'[^=]*= \{\n(.*?)\n\};', text, re.S)[1]
    nums = lambda text: [tuple(map(int, re.findall(r'-?\d+', line.split('//')[0]))) for line in text.splitlines() if line.strip().startswith('{')]
    kinds = nums(row(rule, r'dun_kind\[DUNK_KINDS\]'))
    values = nums(re.search(r'\} dun_value\[\] = \{\n(.*?)\n\};', rule, re.S)[1])
    line = re.search(r'\} pace\[\] = \{(.*?)\};', rule, re.S)[1].replace('DUN_TOP', re.search(r'#define DUN_TOP (\d+)', head)[1])
    pace = [tuple(map(int, x)) for x in re.findall(r'\{(\d+), (\d+), (\d+)\}', line)]
    party = [int(x) for x in re.search(r'party_pace\[[^]]*\] = \{(.*?)\}', rule)[1].split(',')]
    names = NAMES
    groups = {t: [(int(w), [names.index(x) for x in re.findall(r'DUNK_(\w+)', g)]) for w, g in re.findall(r'^    \{(\d+), \{(DUNK[^}]*)\}\}', rows, re.M)]
              for t, rows in re.findall(r'struct dun_group (\w+)_group\[\] = \{\n(.*?)\n\};', gen, re.S)}
    return kinds, values, pace, party, groups, {n: int(v) for n, v in re.findall(r'^#define (\w+) (-?\d+)\b', head, re.M)}


KINDS, VALUES, PACE, PARTY, GROUPS, DEF = source()
# how a type differs besides its groups: seconds from the boss's marks to the blow (lordattack.h), longer ways
BOSS_WINDUP = {'mine': 1.5, 'den': 1.5}
WAYS = {'mine': 1.25, 'den': 1.1}
# the chief of the den: two guards, and at half his life he throws sand and runs, so long nobody hits him
GUARDS = {'den': (12, 13)}
RUN = {'den': 5.5}
PULL = {'den': 0.5}  # instead of EXTRA_PULL: several groups in one hall
BOLT_PAUSE, BOLT_POWER = 6.5, 0.5  # dungeonmob.c ARCHER_PAUSE and the windup, ARCHER_POWER
# our kinds as those fight() knows: 1 small, 2 big with a heavy blow, 3 caster
FIGHTS_AS = {1: 1, 2: 1, 3: 2, 4: 3, 5: 1, 6: 1, 7: 1, 8: 1, 9: 3, 10: 1, 11: 1, 12: 1, 13: 1}


def between(x, a, b, i): return b[i] + (b[i] - a[i]) * (x - b[0]) // (b[0] - a[0]) if x >= b[0] and b[0] >= 150 else b[i] if x >= b[0] else a[i] if x <= a[0] else a[i] + ((b[i] - a[i]) * (x - a[0]) * 2 + b[0] - a[0]) // ((b[0] - a[0]) * 2)


def table(rows, x, i):
    n = next((n for n in range(len(rows) - 2) if x <= rows[n + 1][0]), len(rows) - 2)
    return between(x, rows[n], rows[n + 1], i)


def monster(kind, level):
    """dungeonrule.c dun_monster_values, and what dungeonmob.c adds: the spells of armor and weapons, and +level/3.33 on everything"""
    hp, mana, armor, weapon, speed, attack, parry, immunity, fire, flash, freeze = KINDS[kind]
    get = lambda i: table(VALUES, level, i)
    per = lambda v, p: (v * p + 50) // 100
    r = {'hp': max(3, per(get(1), hp)), 'endurance': 10, 'mana': per(get(2), mana), 'wis': get(3), 'int': get(4), 'agi': get(4), 'str': get(4), 'hand': get(5), 'parry': per(get(5), parry), 'immunity': per(get(5), immunity),
         'attack': per(get(5), attack), 'fire': per(get(5), fire), 'lightning': per(get(5), flash), 'freeze': per(get(5), freeze), 'tactics': get(6), 'surround': get(7), 'perception': get(7), 'regenerate': 1, 'meditate': 1}
    fixed = dict(dm._FIXED)
    fixed[V['armor']] += armor
    fixed[V['weapon']] += weapon
    if speed: fixed[V['speed']] = speed
    f = c.finals('monster', {V[n]: v for n, v in r.items() if v}, dict.fromkeys(dm._BALANCE, int(level / 3.333333333)), level=level, weapon='hand', fixed=fixed)
    return dict({'mana': 0, 'endurance': 0, 'offense': 0, 'weapon': 0, 'armor': 0, 'speed': 0}, **{c.NAME[n]: x for n, x in f.items() if x}, kind=FIGHTS_AS[kind], level=level)


def run(cls, stats, level, depth, seed, style='normal', count=None, cache={}, log=None, kind='crypt'):
    """One dungeon: seconds, lowest share of hp, died. count: units of the bar until the boss's door opens, with those that come along"""
    rng = random.Random(seed * 100 + depth)
    weight, table, walk = DEF['DUN_ELITE_WEIGHT'], GROUPS[kind], int(WALK * WAYS.get(kind, 1))
    if not count: count = (78 + DEF['DUNG_ELITES'] * (weight - 1)) * DEF['DUN_USUAL'] // 100
    elites = rng.sample([6, 7, 8, 9, 10, 11], 3)
    due = sorted(rng.sample(range(1, 11), 3))  # the groups they lead
    groups = 0
    p = e.Player(cls, {'speed': 0, 'offense': 0, **stats}, rng)
    a = {n: v[0] for n, v in e.ASSUME.items()}
    p.potion = a['potion'] if e.STYLES[style]['potions'] else 0
    for x in range(1, 12): cache.setdefault((x, depth), monster(x, depth))
    t, low, slain = 0.0, 1.0, 0

    def go(steps):
        nonlocal t
        sec = steps * e.ticks(stats.get('speed', 0), p.end > 5, 8) / e.TICKS
        p.moved(sec)
        p.end = max(0, p.end - steps / 4)
        sec += p.rest(e.STYLES[style]['rest'], 'short')
        t += sec

    while slain < count:
        foes = []
        for _ in range(1 + (rng.random() < PULL.get(kind, EXTRA_PULL))):
            group = rng.choices([g for _, g in table], [w for w, _ in table])[0]
            groups += 1
            if groups in due: group = [elites[due.index(groups)]] + group[1:]
            foes += [dict(cache[x, depth], elite=x in ELITES, what=x) for x in group]
        before = p.calm
        go(walk)
        rest = p.rest(e.STYLES[style]['rest'], 'short')
        p.moved(rest)
        t += rest
        foes = [e.Demon(x, e.approach(x, 5), depth) for x in foes]
        foes.sort(key=lambda d: d.near)
        sec = e.fight(p, foes, rng, a['dodge'], a['clear'], stand=True) + a['loot'] * (1 + 0.3 * (len(foes) - 1))
        p.calm = a['loot']
        t += sec
        slain += sum(weight if d.s['elite'] else 1 for d in foes)
        if log is not None: log.append(([d.s['what'] for d in foes], sec, max(0, p.hp) / p.maxhp))
        low = min(low, max(0, p.hp) / p.maxhp)
        if p.hp < 0.5: return t, 0, True
    go(BOSS_WALK)
    rest = p.rest(0.95, 'short')
    p.moved(rest)
    t += rest
    sec, won = boss(p, depth, rng, BOSS_WINDUP.get(kind, e.LORD_WINDUP), GUARDS.get(kind, ()), RUN.get(kind, 0))
    if log is not None: log.append((['boss'], sec, max(0, p.hp) / p.maxhp))
    t += sec
    low = min(low, max(0, p.hp) / p.maxhp)
    return t + SHRINE, low, not won


def boss(p, depth, rng, windup, guards=(), away=0):
    s = monster(5, depth)
    s.pop('lightning', 0)
    power = int(s.pop('fire') * e.LORD_POWER)  # of his marked attacks: nothing else of him casts
    lord, sec = e.Demon(s, 12, depth), 0.0
    others = [e.Demon(dict(monster(x, depth), lightning=0), 12 if x == 12 else 60, depth) for x in guards]  # the archer backs off
    archer, bolt = others[1] if others else None, 3.0
    while sec < 900:
        while archer and archer.hp >= 0.5 and bolt <= sec:
            bolt += BOLT_PAUSE
            if rng.random() >= e.LORD_DODGE['normal']: p.hurt(k.fireball_hit(int(power * BOLT_POWER), p.s.get('immunity', 0) + p.s.get('rage', 0) // 4, p.s['armor']), 85)
            else: sec += 0.3
        if away and lord.hp < s['hp'] / 2: sec, away = sec + away, 0
        sec += windup + 0.5
        if rng.random() < e.LORD_DODGE['normal']:
            p.hp = min(p.maxhp, p.hp + p.maxhp * e.LORD_BREATH_HP / 100)
            p.mana = min(p.maxmana, p.mana + p.maxmana * e.LORD_BREATH_MANA / 100)
        else: p.hurt(k.fireball_hit(power, p.s.get('immunity', 0) + p.s.get('rage', 0) // 4, p.s['armor']), 85)
        others = [x for x in others if x.hp >= 0.5]
        if p.hp >= 0.5: sec += e.fight(p, [lord] + others, rng, limit=e.LORD_PAUSE, stand=True)
        if p.hp < 0.5: return sec, False
        if lord.hp < 0.5: return sec, True  # without him nobody has to slay his guards, but they go on
        for x in [lord] + others: x.next, x.near, x.act = 0, 40 if x is archer else 6, None
    return sec, False


def best(cls, level, depth, runs=12, dungeon='crypt'):
    """The build that is through first and dies at most once in ten runs"""
    out = []
    for kind in e.STYLES['normal']['kinds']:
        stats = e.BUILDS.get(f'{cls} {level} typical {kind}')
        if not stats: continue
        r = [run(cls, stats, level, depth, n, kind=dungeon) for n in range(runs)]
        done = [x for x in r if not x[2]]
        if len(done) < runs:
            out.append((1e9 - len(done), kind, len(done) / runs, 0))
            continue
        out.append((sum(x[0] for x in done) / len(done), kind, 1.0, min(x[1] for x in done)))
    return min(out) if out else None


def level_value(n): return (n + 1) ** 4 - n ** 4


def rate(level, size=1, rank=None):
    """Exp an hour the dungeons pay a member of so many with this rank, that of his level if it isn't given: dungeonrule.c dun_rate"""
    demon = min(level + DEF['DUN_DEMON_ABOVE'], 118)
    return table(PACE, level, 1) + table(PACE, level, 2) * PARTY[size] / 100 * e.mission_exp(demon, e.normal_rank(level) if rank is None else rank)


def pents():
    """Members of a party against the same in the pentagrams, with the kept builds"""
    sizes = (1, 2, 3, 6)
    print('Exp an hour at the rank of the level: a normal player in typical gear in the pentagrams, lords included, and in dungeons of his level')
    rows = []
    for level in (30, 50, 75, 100):
        for size in sizes:
            runs = [r for cls in ('warrior', 'mage') if (r := partymore.place(cls, level, 'typical', size, 0 if size == 1 else partymore.server_numbers()[size - 2]))]
            if not runs: continue
            one = sum(r['exp'] + r['exp_mission'] * e.lord_share(400, r['demon'], level) for r in runs) / len(runs)
            one /= 1 + sum(r['missions'] for r in runs) / len(runs) * e.LORD_TIME / 3600
            rows.append([level, size, f'{one:,.0f}', f'{rate(level, size):,.0f}', f'{rate(level, size) / one:.0%}'])
    e.table(['level', 'members', 'pentagrams', 'dungeons', 'share'], rows)


def main():
    if sys.argv[1:] == ['hours']: return hours()
    if sys.argv[1:] == ['pents']: return pents()
    dungeon = sys.argv[1] if sys.argv[1:] else 'crypt'
    print('level class      dungeon  seconds  build    lowest hp')
    for level in (10, 20, 30, 40, 50, 60, 70, 80, 90):
        for cls in ('warrior', 'mage'):
            for depth in (level, level + 5):
                b = best(cls, level, depth, dungeon=dungeon)
                if not b: continue
                print(f'{level:5} {cls:10} {depth:6} {b[0]:8.0f}  {b[1]:10} {b[3]:.2f}' if b[0] < 1e8 else f'{level:5} {cls:10} {depth:6}     dies, lives in {b[2]:.0%}')


def hours():
    """Exp from 10^4 to 100^4 at the pentagrams' rate, with the first run of every dungeon on the way, and its time"""
    t = DEF['DUN_RUN_TIME'] / 3600
    for name, factor in (('pentagrams only', None), ('with every dungeon once', 1.0)):
        exp, h, d, runs = 10 ** 4, 0.0, 10, 0
        while exp < 100 ** 4:
            level = int(exp ** 0.25)
            if factor and d <= level:
                exp += max(level_value(d) / DEF['DUN_FIRST_LEVEL'], rate(d) * t * DEF['DUN_FIRST_EXP'] / 100) * factor + rate(d) * t
                h, d, runs = h + t, d + 1, runs + 1
            else: exp, h = exp + rate(level) * 0.05, h + 0.05
        print(f'{name}: {h:,.0f} hours, {runs} dungeons')


if __name__ == '__main__': main()
