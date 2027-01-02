"""What a member of a party earns in dense pents compared with playing alone, and how many more demons make up for it
(src/demonkind.h PARTY_MORE, docs/groups.md).

    python partymore.py                       # with the numbers of the server (about 10 minutes)
    python partymore.py --more 0,0,0,0,0      # with others: extra groups on a touch for 2 to 6 members, 0.5 is one every other time

A model of players of one kind and build who stay together and share every fight evenly, each size at the
place that pays it most, paid by the same rules as on the server: 25% more a member, split evenly, and a group of demons counts for each mission with the same 25% more a member, in parts of a demon.
Nobody heals, blesses or stands in front for another, so real parties do better. Only a touch brings more demons: what stands at a
pentagram when they come was called while nobody was near."""

import argparse
import json
import multiprocessing
import re
import os

import exprate as e
import pentmap as pm

SIZES = (2, 3, 4, 5, 6)
LEVELS = (20, 50, 75)
AIM = (100, 105, 110, 110, 110)  # percent of alone for 2 to 6, what the user decided


def server_numbers():
    src = open(os.path.join(e.HERE, '../../src/demonkind.h')).read()
    return [int(x) / 100 for x in re.search(r'PARTY_MORE \{([\d, ]+)\}', src).group(1).split(',')]


def place(cls, level, gear, size, more, hours=6.0):
    """The build and pentagram level that pay a member of such a party most; quickly for each, then that one for longer."""
    runs = []
    for kind in e.STYLES['normal']['kinds']:
        stats, fails = e.BUILDS.get(f'{cls} {level} {gear} {kind}'), 0
        for pent in pm.levels() if stats else ():
            if fails > 1 or e.demon_levels(pent)[0] + 6 < level or not e.mission_demon(level, pent): continue
            r = e.simulate(cls, stats, level, pent, 'normal', hours / 3, 'linear', 7, moving='short', kinds=True, size=size, more=more)
            if lives(r): runs.append((r['exp'], kind, pent))
            else: fails += 1
    for _, kind, pent in sorted(runs, reverse=True):
        r = e.simulate(cls, e.BUILDS[f'{cls} {level} {gear} {kind}'], level, pent, 'normal', hours * 2, 'linear', 1, moving='short', kinds=True, size=size, more=more)
        if lives(r): return r


def lives(r): return not r['deaths'] and r['low'] >= 0.25 and r['potions'] <= e.STYLES['normal']['potions']


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--more', type=lambda s: [float(x) for x in s.split(',')])
    ap.add_argument('--levels', type=lambda s: [int(x) for x in s.split(',')], default=LEVELS)
    ap.add_argument('--jobs', type=int, default=4)
    a = ap.parse_args()
    more = a.more or server_numbers()
    with multiprocessing.Pool(a.jobs) as pool:
        players = [(lv, cls, gear) for lv in a.levels for cls in ('warrior', 'mage') for gear in ('typical', 'max')]
        runs = pool.starmap(place, [(cls, lv, gear, n, x) for lv, cls, gear in players for n, x in [(1, 0), *zip(SIZES, more)]], 1)
    step = 1 + len(SIZES)
    rows = [(*who, runs[i * step], runs[i * step + 1:(i + 1) * step]) for i, who in enumerate(players)]
    exp, drops, out = [[] for _ in SIZES], [[] for _ in SIZES], []
    for level, cls, gear, alone, party in rows:
        row = [level, cls, gear, alone['demon'], f"{alone['exp']:,.0f}"]
        for i, (n, r) in enumerate(zip(SIZES, party)):
            if not r:
                row.append('nowhere')
                continue
            x, d = r['exp'] / alone['exp'] * 100, r['kills'] * (1 + 0.25 * (n - 1)) / n / alone['kills'] * 100
            exp[i].append(x)
            drops[i].append(d)
            row.append(f"{x:.0f}% / {d:.0f}% ({r['demon']})")
        out.append(row)
    mean = lambda v: f'{sum(v) / len(v):.0f}%'
    out.append(['all', '', '', '', ''] + [f'{mean(x)} / {mean(d)}' for x, d in zip(exp, drops)])
    print('Exp / drops of each member, in percent of alone (and the demons that pay him most). Extra groups on a touch:', ', '.join(f'{n}: {x}' for n, x in zip(SIZES, more)))
    e.table(['level', 'class', 'gear', 'demons', 'alone exp/h'] + [f'of {n}' for n in SIZES], out)


if __name__ == '__main__': main()
