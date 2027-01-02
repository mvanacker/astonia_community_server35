#!/usr/bin/env python3
"""Mage against warrior, experience per hour in dense pents, to keep an eye on the balance after every change to
pentagrams, gear or mage skills. See docs/pentagram_quest.md, "Extra fire damage".

    python tools/meta/pentwatch.py                          # levels 75, 80, 90, 95 and 100, typical gear
    python tools/meta/pentwatch.py --gear max --level 90
    python tools/meta/pentwatch.py --extra 0 50 100         # with other values of PENTFIRE_PERCENT (src/pentfire.h)

Everything else is the model of tools/builds/exprate.py: alone, missions running, each with the build and pentagram
that pay him most while he practically never dies. 'auto' casts Pulse when it brings more mana than it costs (/autopulse did until January 2027) and his best attack
spell, 'well' sets off his Flash in the group first and never makes a mistake: real players are between the two.
The builds are those of tools/builds/pent_builds.json. After a change to gear, skills or demons solve them again
first: python tools/builds/exprate_builds.py mage 90, and the same for warrior."""

import argparse
import os
import random
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
sys.path.insert(0, os.path.join(ROOT, 'tools', 'builds'))
import combat as k
import exprate as e
import exprate_builds as x

LEVELS = (75, 80, 90, 95, 100)
WARRIOR = list(e.STYLES['normal']['kinds'])
MAGE = e.PULSE_KINDS + WARRIOR
FLASH = [f'{f} {share} {s}' for f, (_, shares) in x.FLASH.items() for share in shares for s in ('safe-8', 'bold')]


def kinds(cls, level, gear, wanted):
    """The builds of his level and those of the levels up to 20 before: nobody is worse for a level more."""
    found = []
    for old in [lv for lv in x.LEVELS if level - 20 <= lv <= level and (lv == level or lv >= 60)]:
        for kind in wanted:
            b = e.BUILDS.get(f'{cls} {old} {gear} {kind}')
            if not b: continue
            name = kind if old == level else f'L{old} {kind}'
            e.BUILDS[f'{cls} {level} {gear} {name}'] = b
            found.append(name)
    return found


def measure(cls, level, gear, wanted, well=False, runs=12):
    """(exp per hour, its standard error, demon level, build, seconds against the lord after 100 demons of his level)"""
    e.PLAYS_WELL = well
    top = None
    for r in e.best(cls, level, 'normal', gear, 'linear', moving='short', kinds=True, several=kinds(cls, level, gear, wanted)):
        build = e.BUILDS[f'{cls} {level} {gear} {r["kind"]}']
        v = [e.simulate(cls, build, level, r['pent'], 'normal', missions='linear', seed=n, moving='short', kinds=True)['exp'] for n in range(1, runs + 1)]
        mean = sum(v) / runs
        error = (sum((y - mean) ** 2 for y in v) / (runs - 1) / runs) ** 0.5
        if not top or mean > top[0]: top = mean, error, r['demon'], r['kind'], build
    sec = 0
    for seed in range(40 if top else 0):
        rng = random.Random(seed)
        p = e.Player(cls, {'offense': 0, 'speed': 0, **top[4]}, rng)
        p.potion = e.ASSUME['potion'][0]
        sec += e.lord_fight(p, 100, max(e.MISSION_MIN, min(e.MISSION_MAX, level)), rng, e.LORD_DODGE['normal'], True)[0] / 40
    e.PLAYS_WELL = False
    return top and (*top[:4], sec)


def header(name):
    """A number of src/pentfire.h"""
    return int(re.search(rf'#define {name} (\d+)', open(f'{ROOT}/src/pentfire.h').read())[1])


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--gear', choices=('typical', 'max'), default='typical')
    ap.add_argument('--level', type=int, nargs='+', choices=LEVELS, default=LEVELS)
    ap.add_argument('--extra', type=int, nargs='+', help='percent of the extra fire damage, as PENTFIRE_PERCENT')
    a = ap.parse_args()
    k.PENTFIRE_FROM, k.PENTFIRE_FULL = header('PENTFIRE_FROM'), header('PENTFIRE_FULL')
    print('| Level | Gear | Extra fire | Who | Exp per hour | Of a warrior | Demon | Build | Lord |\n| ---: | --- | ---: | --- | ---: | ---: | ---: | --- | ---: |', flush=True)

    def show(level, extra, who, r, base):
        if not r or not base: print(f'| {level} | {a.gear} | {extra} | {who} | - | | | | |', flush=True)
        else: print(f'| {level} | {a.gear} | {extra} | {who} | {r[0]:,.0f} +- {r[1]:,.0f} | {100 * r[0] / base:.0f}% | {r[2]:.0f} | {r[3]} | {r[4]:.0f} s |', flush=True)

    for level in a.level:
        w = measure('warrior', level, a.gear, WARRIOR)
        show(level, '', 'warrior', w, w and w[0])
        for extra in a.extra or [header('PENTFIRE_PERCENT')]:
            k.PENTFIRE_PERCENT = extra
            show(level, f'{extra}%', 'mage, auto', measure('mage', level, a.gear, MAGE), w and w[0])
            show(level, f'{extra}%', 'mage, well', measure('mage', level, a.gear, MAGE + FLASH, True), w and w[0])


if __name__ == '__main__': main()
