#!/usr/bin/env python3
"""Modelled silver per hour in the Mine next to the governor's demon missions, solo. See README.md.

    python minerate.py                      # the table for the MISSION_SILVER of src/mission.h
    python minerate.py --set step=2 loot=3   # with other guesses, those of ASSUME and exprate.ASSUME

The rules are the server's (mine.c minewall), how a player digs is a guess. The fights, the builds and the demon side
come from exprate.py and exprate.json."""

import argparse
import json
import random
import re

import demons as dm
import exprate as e

SILVER_ONE_IN, MINER_ONE_IN, DIGS = 15, 10, 8  # mine.c minewall
DEPTHS = range(10, 81, 10)
ASSUME = {  # what a player does, guesses
    'step': 1.5,  # steps from one wall to the next: a tunnel needs 1, detours around open shafts more
    'stash': 1.5,  # seconds to put away what came out of the wall
    'length': 400,  # silver worth so many demons per mission, one trip to the governor for each
}


def mission_silver():
    text = open(f'{dm.ROOT}/src/mission.h').read()
    return dict(zip(DEPTHS, map(int, re.search(r'#define MISSION_SILVER \{(.*)\}', text)[1].split(','))))


def dig(cls, stats, depth, hours=40.0, seed=1, assume=None):
    """Units of silver per hour, before the bonus of the Miner profession."""
    a = {n: v[0] for n, v in e.ASSUME.items()}
    a.update(ASSUME)
    a.update(assume or {})
    golems = dm.monsters(f'{dm.ROOT}/zones/12/mine.chr', r'miner[1-8]')
    golem, base = {'mana': 0, **golems[f'miner{depth // 10}']}, depth // 10 * 3  # mine.itm: the wall's drdata[0]
    rng = random.Random(seed * 1000 + depth)
    p = e.Player(cls, {'speed': 0, 'offense': 0, **stats}, rng)
    p.potion, speed = a['potion'], stats.get('speed', 0)
    t, r, left = 0.0, dict(walls=0, silver=0, golems=0, deaths=0), 0
    while t < hours * 3600:
        if left <= 0: t, left = t + a['trip'], a['length'] * mission_silver()[depth]
        sec = p.rest(e.STYLES['normal']['rest'])
        for _ in range(DIGS):
            sec += e.ticks(speed, p.end > 3 and p.fast(), 8) / e.TICKS  # do.c do_use
            p.end -= 0.25
        sec += a['step'] * e.ticks(speed, False, 8) / e.TICKS
        r['walls'] += 1
        if not rng.randrange(SILVER_ONE_IN):
            n = rng.randrange(base * 2 + 1) + base
            r['silver'] += n
            left -= n
            sec += a['stash']
        if not rng.randrange(MINER_ONE_IN):
            sec += e.fight(p, [e.Demon(golem, 0, golem['level'])], rng) + a['loot']
            r['golems'] += 1
            if p.hp < 0.5:
                r['deaths'] += 1
                sec += 300
                p.hp = 0
        t += sec / a['active']
    return {n: x / (t / 3600) for n, x in r.items()}


def rows(assume=None):
    """(level, walls, golems, deaths and silver per hour, points and exp per hour of demon missions), warrior and mage averaged."""
    data = json.load(open(f'{e.HERE}/exprate.json'))
    for depth in DEPTHS:
        got = [dig(d['cls'], d['r']['build'], depth, assume=assume) for d in data
               if d['level'] == depth and d['style'] == 'normal' and d['gear'] == 'typical' and d['r'] and (depth < 80 or d['cls'] == 'warrior')]
        m = {n: sum(x[n] for x in got) / len(got) for n in got[0]}
        mean = lambda what: e.mean(data, depth, 'normal', 'typical', lambda r: r['linear'][what])
        yield depth, m['walls'], m['golems'], m['deaths'], m['silver'], mean('points'), mean('exp_mission')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--set', nargs='*', default=[], metavar='NAME=N')
    a = ap.parse_args()
    per, out = mission_silver(), []
    for depth, walls, golems, deaths, silver, points, exp in rows({x.split('=')[0]: float(x.split('=')[1]) for x in a.set}):
        worth = silver / per[depth]  # demons
        out.append([depth, f'{walls:.0f}', f'{golems:.0f}', f'{deaths:.1f}', f'{silver:,.0f}', f'{worth * e.MISSION_POINTS:.1f}', f'{points:.1f}',
                    f'{worth * depth:,.0f}', f'{exp:,.0f}', per[depth], f'{silver / (points / e.MISSION_POINTS):.1f}'])
    e.table(['level', 'walls/h', 'golems/h', 'deaths/h', 'silver/h', 'points/h', 'demons', 'exp/h', 'demons', 'units per demon', 'equal at'], out)


if __name__ == '__main__': main()
