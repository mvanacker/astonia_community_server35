#!/usr/bin/env python3
"""Astonia 3.5 build calculator. See README.md; `builds.py best -h`, `builds.py rank -h`."""

import argparse
import json
import math
import os
import re
import subprocess
import sys
from functools import lru_cache

import character as c
import combat
from solver import Build, Gear, Problem, Term

V = c.V
GEAR = {  # name: (slots, share of the highest mod the level may wear, effectivity)
    'max': (11, 1.0, 1.2),        # every slot, the highest mods the level allows, full gold
    'typical': (11, 0.7, 1.1),    # guess: every slot, 70% of that, quality as found
    'drops': (6, 0.7, 1.1),       # guess: only what drops carry mods on, nothing welded
    'none': (0, 0.0, 1.0),
}
COSTS = {'lightning': combat.COST['flash'], 'fire': combat.COST['fireball'], 'freeze': combat.COST['freeze'],
         'bless': combat.COST['bless'], 'warcry': combat.COST['warcry']}
ARCH_FROM = 25  # guess: taken to be arch from here unless told otherwise; the last labyrinth before the gatekeeper opens at 25 (lab.c)
SPAWNER_LEVELS = [5, 12, 15, 18, 20, 24, 28, 30, 34, 36, 38, 40, 42, 43, 44, 45, 46, 48, 50, 52, 60, 64, 68, 76, 84, 92,
                  100, 108, 160, 200]  # clan spawner level limits, zones/generic/clan.itm clan_spawner_*


class Setup:
    """Everything about the character that isn't the goal."""

    def __init__(self, cls, level, arch=None, gear='max', weapon=None, armor=None, exp='start', **g):
        self.cls, self.level = cls, level
        self.arch = level >= ARCH_FROM if arch is None else arch
        slots, share, eff = GEAR[gear]
        self.gear_name = gear
        pick = lambda k, d: d if g.get(k) is None else g[k]
        self.gear = Gear(level, self.arch, pick('slots', slots), pick('strength', share), pick('eff', eff),
                         vmax=pick('item_max', None), any_combo=bool(g.get('any_combo')))
        self.weapon = weapon or ('dagger' if cls == 'mage' else 'sword')
        if cls not in c.WEAPON_CLASS.get(self.weapon, (cls,)): raise ValueError(f'a {cls} cannot use a {self.weapon}')
        self.armor = armor or ('cloth' if cls == 'mage' else 'plate')
        if cls == 'mage' and self.armor != 'cloth': raise ValueError('mages cannot wear metal armor')
        av, slow = c.ARMOR[self.armor]
        self.fixed = {V['armor']: av, V['speed']: slow, V['weapon']: c.BEST}
        self.exp = {'start': c.exp_for(level), 'end': c.exp_for(level + 1) - 1}.get(exp) or int(exp)

    def terms(self, text, at_least=None):
        """'fire', '2*attack+sword', 'offense': one Term"""
        w, const = {}, 0
        for sign, part in re.findall(r'([+-]?)([^+-]+)', text.replace(' ', '')):
            f = -1 if sign == '-' else 1
            if re.fullmatch(r'\d+', part):
                const += f * int(part)
                continue
            num, _, name = part.rpartition('*')
            f *= int(num) if num else 1
            name = c.ALIAS.get(name.lower(), name.lower())
            if name in ('offense', 'defense'):
                w[V[self.weapon]] = w.get(V[self.weapon], 0) + f
                const += f * self.fixed.get(V[name], 0)
                name, f = {'offense': 'attack', 'defense': 'parry'}[name], 2 * f
                if self.cls == 'mage':
                    if name == 'attack': raise ValueError('mages have no Attack; their offense is not worth raising')
                    name, const = 'magicshield', const - f // 2 * min(10, self.level // 2)
            if name not in V: raise ValueError(f'unknown stat {name}')
            if V[name] not in c.class_start(self.cls, self.arch): raise ValueError(f'a {self.cls} has no {name}')
            w[V[name]] = w.get(V[name], 0) + f
        if any(x < 0 for x in w.values()): raise ValueError('weights must be positive')
        return Term(w, const, at_least, text)

    def goals(self, text): return [self.terms(t) for t in text.split(',')]


@lru_cache(None)
def best_of(stat, level, arch, gear, exp='start'):
    """The highest value of one stat anybody of that level can have, all in. Returns (value, class)."""
    best = (0, '')
    for cls in ('warrior', 'mage', 'seyan'):
        try:
            s = Setup(cls, level, arch, gear, exp=exp)
            b = Problem(cls, level, s.arch, s.goals(stat), exp=s.exp, gear=s.gear, weapon=s.weapon, fixed=s.fixed).solve(10)
        except ValueError: continue
        if b and b.goal > best[0]: best = (b.goal, cls)
    return best


def enemy(text, stat, gear):
    """'=120' a value, '@50' the best a level 50 can have, '' None"""
    if text.startswith('='): return int(text[1:]), f'{stat} {text[1:]}'
    v, cls = best_of(stat, int(text.lstrip('@')), None, gear)
    return v, f'{stat} {v} (all-in level {text.lstrip("@")} {cls})'


def hits_rule(spec, s, notes):
    """'3:fire@50' or '5:melee=600' -> least hp for (immunity, magic shield)"""
    m = re.fullmatch(r'(\d+):(fire|firering|lightning|melee|warcry)([@=]\d+)', spec)
    if not m: raise ValueError(f'--survive wants e.g. 3:fire@50 or 3:melee=600, not {spec}')
    n, kind = int(m[1]), m[2]
    av = s.fixed[V['armor']]
    if kind == 'melee':
        if m[3][0] == '=': wv, label = int(m[3][1:]), f'weapon value {int(m[3][1:]) / 20:.1f}'
        else:
            st, _ = best_of('str', int(m[3][1:]), None, s.gear_name if s.gear_name in GEAR else 'max')
            wv = combat.weapon_elsewhere(c.held_weapon('twohand', min(c.raise_cap(V['twohand'], int(m[3][1:]) >= ARCH_FROM), 2 * int(m[3][1:])))) + st * 20 // 8
            label = f'two-handed hits, weapon value {wv / 20:.1f} (all-in Strength of level {m[3][1:]}, skill twice the level)'
        hit, per, kindname = (lambda imm: combat.melee_hit_avg(wv, av)), combat.HURT['melee'][2], 'average melee hits'
    else:
        x, label = enemy(m[3], {'firering': 'fire'}.get(kind, kind), s.gear_name)
        if kind == 'lightning':
            hit = lambda imm: combat.hurt_raw(combat.strike_pulse_raw(x, imm), av, 0, 'strike')[0] * 6 / 1000
            per, kindname = combat.HURT['strike'][2], 'seconds of lightning'
        elif kind == 'warcry': hit, per, kindname = (lambda imm: combat.warcry_damage(x, imm)), 0, 'warcries'
        else:
            hit = lambda imm: combat.fireball_hit(x, imm, av, kind == 'firering')
            per, kindname = combat.HURT['firering' if kind == 'firering' else 'fireball'][2], kind + ' hits'
    notes.append(f'survives {n} {kindname} from {label}')

    @lru_cache(None)
    def least(imm, ms):
        h = hit(imm)
        lo, hi = 1, combat.hp_to_survive(n, h) + 1
        while lo < hi:
            mid = (lo + hi) // 2
            k = combat.hits_to_kill(mid, ms / 2, h, per)
            if k is None or k > n: hi = mid
            else: lo = mid + 1
        return lo
    return least


def fighter(b, s):
    """The dict combat.py works with."""
    f = b.f
    d = {n: f.get(V[n], 0) for n in ('hp', 'endurance', 'mana', 'armor', 'weapon', 'offense', 'defense', 'speed', 'rage',
                                     'immunity', 'magicshield', 'fire', 'freeze', 'warcry', 'heal', 'duration',
                                     'meditate', 'regenerate', 'stealth', 'perception')}
    d.update(level=s.level, held=c.held_weapon(s.weapon, b.r.get(V[s.weapon], 0), f.get(V[s.weapon], 0)), fists=s.weapon == 'hand', flash=f.get(V['lightning'], 0))
    if not b.r.get(V['rage']): d['rage'] = 0
    return d


def next_raises(b):
    """For every single stat: the fewest points that move a goal, and their cost."""
    p, out = b.p, []
    now = [t.value(b.f) for t in p.goals]
    for s in b.r:
        if not c.SKILL[s][1]: continue
        cost = 0
        for k in range(1, 9):
            if b.r[s] + k > p.cap[s]: break
            cost += c.raise_cost(s, b.r[s] + k - 1)
            n = Build(p, {**b.r, s: b.r[s] + k}, b.g, b.items)
            new = [t.value(n.f) for t in p.goals]
            if any(x > y for x, y in zip(new, now)):
                out.append({'stat': c.NAME[s], 'points': k, 'exp': cost,
                            'effect': {t.label: x - y for t, x, y in zip(p.goals, new, now) if x > y}})
                break
    return sorted(out, key=lambda x: x['exp'] / sum(x['effect'].values()))


def wasted(b):
    """Raised points that could go without hurting a goal or a demand."""
    out = {}
    for s, r in b.r.items():
        k = 0
        while r - k > b.p.start[s]:
            n = Build(b.p, {**b.r, s: r - k - 1}, b.g, b.items)
            if n.goal < b.goal or not n.ok(): break
            k += 1
        if k: out[c.NAME[s]] = k
    return out


def report(b, s, notes, costs):
    p, f = b.p, b.f
    items = []
    names = list(c.DROP_SLOTS + c.WELD_SLOTS)
    for slot, t in zip(names, sorted(b.items, key=lambda t: -t[2])):
        v = p.gear.raw[t[2]]
        items.append({'slot': slot, 'stats': [c.NAME[x] for x in t[3]], 'mod': v, 'works_as': t[1],
                      'min_level': c.item_min_level([v] * t[2]), 'orb_strength': c.item_complexity([v] * t[2])})
    rows = []
    fresh = c.class_start(p.cls, p.arch)
    for x in sorted(b.r):
        if not c.SKILL[x][1] or (b.r[x] == fresh[x] and x not in b.g and not any(x in t.w for t in p.goals + p.floors)): continue
        rows.append({'stat': c.NAME[x], 'raised': b.r[x], 'mods': b.g.get(x, 0), 'mods_used': min(b.g.get(x, 0), b.r[x] // 2),
                     'final': f[x], 'exp': c.total_cost(x, b.r[x])})
    casts = {k: {'cost': v, 'from_full': combat.casts_from_full(f[V['mana']], v), 'left_over': combat.wasted_mana(f[V['mana']], v)}
             for k, v in costs.items() if k != 'warcry' and V[k] in b.r}
    return {'class': p.cls, 'arch': p.arch, 'level': p.level, 'exp': p.exp, 'exp_used': b.used, 'exp_left': p.exp - b.used,
            'goals': {t.label: t.value(f) for t in p.goals}, 'could_be_better_by': b.gap, 'seconds': round(b.seconds, 2),
            'demands': {t.label: [t.at_least, t.value(f)] for t in p.floors}, 'notes': notes, 'bless': b.bless,
            'gear': {'name': s.gear_name, 'slots': p.gear.slots, 'effectivity': p.gear.eff, 'mod_per_item': p.gear.raw},
            'stats': rows, 'items': items,
            'derived': {'offense': f[V['offense']], 'defense': f[V['defense']], 'armor': f[V['armor']] / 20,
                        'weapon': f[V['weapon']] / 20, 'speed': f[V['speed']], 'magic_shield_points': f.get(V['magicshield'], 0) // 2},
            'casts': casts, 'next_raises': next_raises(b)[:6], 'wasted_points': wasted(b)}


def show(r):
    print(f"{'arch-' if r['arch'] else ''}{r['class']} level {r['level']}, {r['exp_used']:,} of {r['exp']:,} exp used, gear: {r['gear']['name']}"
          f" ({r['gear']['slots']} slots, +{'/'.join(str(x) for x in r['gear']['mod_per_item'].values())} on items with 1/2/3 stats, works at {r['gear']['effectivity']:.0%})")
    gap = r['could_be_better_by']
    print('goal: ' + ', '.join(f'{k} {v}' for k, v in r['goals'].items()) +
          ('' if gap is None else '  (proven best)' if not gap else f'  (at most {gap} better exists, search stopped)'))
    for k, (want, got) in r['demands'].items(): print(f'demand: {k} >= {want}: {got}')
    for n in r['notes']: print('demand: ' + n)
    print(f"\n{'stat':12}{'raised':>7}{'mods':>6}{'used':>6}{'final':>7}{'exp':>13}")
    for x in r['stats']: print(f"{x['stat']:12}{x['raised']:>7}{x['mods']:>6}{x['mods_used']:>6}{x['final']:>7}{x['exp']:>13,}")
    if r['bless']: print(f"Bless adds {r['bless']} to each attribute, on top of the item cap")
    d = r['derived']
    print(f"offense {d['offense']}, defense {d['defense']}, armor {d['armor']:.1f}, weapon {d['weapon']:.1f}, speed {d['speed']}, shield {d['magic_shield_points']}")
    if r['casts']: print('full mana casts: ' + ', '.join(f"{k} {x['from_full']} ({x['left_over']} mana over)" for k, x in r['casts'].items()))
    if r['items']: print('\nitems (any slot order; the last five slots get mods only by welding):')
    for i in r['items']: print(f"  {i['slot']:11} {'+'.join(i['stats'])} +{i['mod']} (works as {i['works_as']}), level {i['min_level']}, orb strength {i['orb_strength']:,}")
    if r['next_raises']:
        print(f"\n{r['exp_left']:,} exp left. Next useful raises:")
        for n in r['next_raises']: print(f"  {n['stat']} +{n['points']} for {n['exp']:,}: " + ', '.join(f'{k} +{v}' for k, v in n['effect'].items()))
    if r['wasted_points']: print('wasted points (go for free): ' + ', '.join(f'{k} {v}' for k, v in r['wasted_points'].items()))


def solve(s, goals, floors=(), survive=None, speed=None, raised=None, seconds=20):
    return Problem(s.cls, s.level, s.arch, goals, floors, s.exp, s.gear, s.weapon, survive, s.fixed, raised, speed).solve(seconds)


def why_not(s, floors, survive, speed, raised, seconds):
    """Which demand is out of reach, each tried alone and then together."""
    out = []
    for t in floors:
        b = solve(s, [Term(t.w, t.const, None, t.label)], seconds=min(5, seconds))
        if b and b.goal + b.gap < t.at_least: out.append(f'{t.label} >= {t.at_least} is out of reach, the most is {b.goal}' + (f' to {b.goal + b.gap}' if b.gap else ''))
    if speed is not None and not solve(s, s.goals('hp'), (), None, speed, seconds=min(5, seconds)): out.append(f'no build with speed {speed} found')
    if survive and not solve(s, s.goals('hp'), (), survive, seconds=min(5, seconds)): out.append('no build found that survives that many hits')
    return 'no build of this level meets the demands (or none was found in time)\n' + \
        ('\n'.join(out) or 'each demand can be met alone, but not all together')


def cmd_best(a):
    s = Setup(a.cls, a.level, a.arch, a.gear, a.weapon, a.armor, a.exp, slots=a.slots, strength=a.strength, eff=a.eff,
              item_max=a.item_max, any_combo=a.any_combo)
    costs = dict(COSTS)
    for x in a.cost: costs[c.ALIAS.get(x.split('=')[0], x.split('=')[0])] = int(x.split('=')[1])
    notes, floors, speed, rules = [], [], None, []
    for x in a.min:
        k, v = x.split('=')
        if k == 'speed':
            speed = int(v)
            notes.append(f'speed >= {speed}')
        else: floors.append(s.terms(k, int(v)))
    for x in a.casts:
        n, _, k = x.partition(':')
        k = c.ALIAS.get(k, k) or 'fire'
        stat = 'endurance' if k == 'warcry' else 'mana'
        floors.append(s.terms(stat, combat.mana_for_casts(int(n), costs[k])))
        notes.append(f'{n} casts of {k} at {costs[k]} {stat} from full')
    for x in a.see:
        who, _, dist = x.partition(':')
        v, label = enemy(who, 'stealth', a.gear)
        floors.append(s.terms('perception', combat.perception_needed(v, int(dist or 8))))
        notes.append(f'sees {label} at {dist or 8} tiles in full light')
    for x in a.hide:
        who, _, dist = x.partition(':')
        v, label = enemy(who, 'perception', a.gear)
        floors.append(s.terms('stealth', combat.stealth_needed(v, int(dist or 8))))
        notes.append(f'unseen by {label} at {dist or 8} tiles in full light')
    for x in a.survive: rules.append(hits_rule(x, s, notes))
    survive = (lambda imm, ms: max(r(imm, ms) for r in rules)) if rules else None
    raised = {V[c.ALIAS.get(k, k)]: int(v) for k, v in (x.split('=') for x in a.raised)}
    goals = s.goals(a.goal)
    b = solve(s, goals, floors, survive, speed, raised, a.seconds)
    if b and a.then:
        more = [Term(t.w, t.const, b.goal, t.label) for t in goals]
        b2 = solve(s, s.goals(a.then), floors + more, survive, speed, raised, a.seconds)
        if b2:
            b2.gap, notes = b2.gap, notes + [f'{a.goal} kept at {b.goal}' + (f' (at most {b.gap} better exists)' if b.gap else ' (proven best)')]
            b = b2
    if not b: sys.exit(why_not(s, floors, survive, speed, raised, a.seconds))
    r = report(b, s, notes, costs)
    print(json.dumps(r, indent=1)) if a.json else show(r)


def cmd_check(a):
    s = Setup(a.cls, a.level, a.arch, 'max', a.weapon, a.armor, a.exp)
    read = lambda xs: {V[c.ALIAS.get(k, k)]: int(v) for k, v in (x.split('=') for x in ','.join(xs).split(',') if x)}
    p = Problem(s.cls, s.level, s.arch, s.goals(a.goal), (), s.exp, s.gear, s.weapon, None, s.fixed)
    b = Build(p, {**p.start, **read(a.raised)}, read(a.mods), [])
    b.gap = None
    r = report(b, s, ['your own build, nothing searched'], dict(COSTS))
    print(json.dumps(r, indent=1)) if a.json else show(r)


# ----- builds against each other -----
# name: (class, goal, spells it needs mana for)
ARCHETYPES = {
    'W attack/parry': ('warrior', 'offense,defense', ()),
    'W attack/parry/rage': ('warrior', '4*offense+rage,4*defense+rage', ()),  # full Rage adds a quarter of it to both
    'W warcry': ('warrior', 'warcry', ()),
    'W attack/immunity': ('warrior', 'offense,3*immunity', ()),
    'M fire': ('mage', 'fire', ('fire',)),
    'M lightning/freeze': ('mage', 'lightning,freeze', ('lightning', 'freeze')),
    'M fire/shield': ('mage', 'fire,magicshield', ('fire',)),
    'S fire': ('seyan', 'fire', ('fire',)),
    'S lightning/freeze': ('seyan', 'lightning,freeze', ('lightning', 'freeze')),
    'S attack/parry': ('seyan', 'offense,defense', ()),
    'S attack/immunity': ('seyan', 'offense,3*immunity', ()),
}


def kill_time(a, d, costs):
    """Seconds for a to kill d, both standing next to each other, each slowed by
    the other's Freeze or Warcry all the time. Mana runs out; after that only melee."""
    a = dict(a)
    imm = combat.effective_immunity(a['immunity'], combat.rage_full_raw(a))
    slows = [0]
    if d['freeze'] and d['mana'] >= 2 * costs['freeze']: slows.append(combat.freeze_slow(d['freeze'], imm))
    if d['warcry'] and d['endurance'] >= costs['warcry']: slows.append(combat.warcry_slow(d['warcry'], imm)[0])
    a['speed'] = combat.slowed_speed(a['speed'], min(slows))
    times = [combat.melee_time_to_kill(a, d) or 9999]
    melee = times[0]
    n = combat.fireballs_to_kill(a, d) if a['fire'] else None
    if n:
        shots = combat.casts_from_full(a['mana'], costs['fire'])
        t = combat.fireball_time_to_kill(a, d)
        times.append(t if n <= shots else t * shots / n + melee * (n - shots) / n)
    t = combat.lightning_time_to_kill(a, d) if a['flash'] else None
    if t:
        lasts = combat.casts_from_full(a['mana'], costs['lightning']) * combat.flash_seconds(a['duration'])
        times.append(t if t <= lasts else lasts + melee * (t - lasts) / t)
    return max(0.1, min(times))


def cmd_rank(a):
    costs = dict(COSTS)
    for x in a.cost: costs[c.ALIAS.get(x.split('=')[0], x.split('=')[0])] = int(x.split('=')[1])
    levels = SPAWNER_LEVELS if a.levels == 'spawner' else [int(x) for x in a.levels.split(',')]
    table, out = {}, []
    for level in levels:
        team = {}
        for name, (cls, goal, spells) in ARCHETYPES.items():
            s = Setup(cls, level, None, a.gear, exp=a.exp)
            if 'rage' in goal and not s.arch: continue
            floors = [s.terms('hp', int(level * a.hp) + 10 if level * a.hp > 15 else 25)]
            if spells: floors.append(s.terms('mana', min(combat.mana_for_casts(a.mana_casts, costs[spells[0]]), 25 + level)))
            if a.immunity: floors.append(s.terms('immunity', int(level * a.immunity)))
            kept, b = [], None
            for g in [goal] + [x for x in ('immunity', 'hp') if x not in goal]:  # what is left goes into not dying
                n = solve(s, s.goals(g), floors + kept, seconds=a.seconds)
                if not n: break
                if b is None: first = n
                b = n
                kept += [Term(t.w, t.const, t.value(n.f), t.label) for t in s.goals(g)]
            if b: team[name] = (fighter(b, s), b, first)
        for x, (fx, last, bx) in team.items():
            edge, wins = 0.0, 0
            for y, (fy, _, _) in team.items():
                if x == y: continue
                q = math.log2(kill_time(fy, fx, costs) / kill_time(fx, fy, costs))
                edge += max(-3, min(3, q))
                wins += q > 0
            table[x, level] = (edge / (len(team) - 1), wins)
            out.append({'build': x, 'level': level, 'goal': bx.goal, 'gap': bx.gap, 'edge': round(edge / (len(team) - 1), 2), 'wins': wins,
                        'of': len(team) - 1, 'raised': {c.NAME[k]: v for k, v in last.r.items() if v > c.class_start(last.p.cls, last.p.arch)[k]},
                        'fighter': fx})
    if a.json:
        print(json.dumps(out, indent=1))
        return
    print('each build: its goal first, what is left into Immunity, then hp')
    print('wins against the other builds of the same level (edge: how many times over the average fight is won, in doublings)')
    print(f"{'':20}" + ''.join(f'{x:>10}' for x in levels))
    for x in ARCHETYPES:
        print(f'{x:20}' + ''.join(f"{table[x, n][1]} ({table[x, n][0]:+.1f})".rjust(10) if (x, n) in table else ' ' * 10 for n in levels))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('best', help='the best spread for a goal')
    p.add_argument('--class', dest='cls', choices=list(c.CLASSES), required=True)
    p.add_argument('--level', type=int, required=True)
    p.add_argument('--arch', action=argparse.BooleanOptionalAction, default=None, help=f'default: from level {ARCH_FROM}')
    p.add_argument('--exp', default='start', help='start or end of the level, or a number')
    p.add_argument('--goal', required=True, help='fire | lightning,freeze (kept level) | fire+2*immunity | offense,defense')
    p.add_argument('--then', help='second goal, with the first one kept at its best')
    p.add_argument('--min', action='append', default=[], metavar='STAT=N', help='least final value, also offense, defense, speed')
    p.add_argument('--raised', action='append', default=[], metavar='STAT=N', help='least raised value (picked skills, professions)')
    p.add_argument('--casts', action='append', default=[], metavar='N[:SPELL]', help='mana for N casts from full')
    p.add_argument('--cost', action='append', default=[], metavar='SPELL=N', help='other spell costs, e.g. fire=3 for v3')
    p.add_argument('--survive', action='append', default=[], metavar='N:KIND@LEVEL', help='3:fire@50, 5:melee=700, 4:lightning=200')
    p.add_argument('--see', action='append', default=[], metavar='@LEVEL[:TILES]', help='see an all-in stealther (or =STEALTH) at that distance')
    p.add_argument('--hide', action='append', default=[], metavar='@LEVEL[:TILES]', help='stay unseen by all-in Perception (or =PERCEPTION)')
    p.add_argument('--weapon', choices=c.WEAPON_SKILLS)
    p.add_argument('--armor', choices=list(c.ARMOR))
    p.add_argument('--slots', type=int)
    p.add_argument('--strength', type=float, help='share of the highest mod the level allows, 0..1')
    p.add_argument('--item-max', type=int, help='no mod above this')
    p.add_argument('--eff', type=float, help='effectivity: 1.0 plain, 1.1 as found, 1.2 gold')
    p.add_argument('--any-combo', action='store_true', help='allow stat combinations no item is made with')
    p.set_defaults(run=cmd_best)
    k = sub.add_parser('check', help='finals, next raises and wasted points of a build you have')
    k.add_argument('--class', dest='cls', choices=list(c.CLASSES), required=True)
    k.add_argument('--level', type=int, required=True)
    k.add_argument('--arch', action=argparse.BooleanOptionalAction, default=None)
    k.add_argument('--exp', default='start')
    k.add_argument('--goal', required=True)
    k.add_argument('--raised', action='append', default=[], metavar='STAT=N,...', help='raised values')
    k.add_argument('--mods', action='append', default=[], metavar='STAT=N,...', help='sum of item mods as they work')
    k.add_argument('--weapon', choices=c.WEAPON_SKILLS)
    k.add_argument('--armor', choices=list(c.ARMOR))
    k.add_argument('--json', action='store_true')
    k.set_defaults(run=cmd_check)
    q = sub.add_parser('rank', help='archetypes of the same level against each other')
    q.add_argument('--levels', default='20,50,90', help='list, or spawner for all clan spawner limits')
    q.add_argument('--exp', default='start')
    q.add_argument('--hp', type=float, default=1.0, help='least hp per level (plus 10)')
    q.add_argument('--immunity', type=float, default=0.0, help='least Immunity per level')
    q.add_argument('--mana-casts', type=int, default=10)
    q.add_argument('--cost', action='append', default=[], metavar='SPELL=N')
    q.set_defaults(run=cmd_rank)
    for x, sec in ((p, 20), (q, 3)):
        x.add_argument('--gear', choices=list(GEAR), default='max')
        x.add_argument('--seconds', type=float, default=sec, help='search time limit')
        x.add_argument('--json', action='store_true')
    for x in (p, k, q): x.add_argument('--limit', help=f'highest raised value of an arch character: a number or none, now {c.SKILL_LIMIT} (or SKILL_LIMIT in the environment)')
    a = ap.parse_args()
    if a.limit and c.read_limit(a.limit) != c.SKILL_LIMIT:  # the tables are made for one limit when the modules load
        sys.exit(subprocess.call([sys.executable, os.path.abspath(__file__)] + sys.argv[1:], env=dict(os.environ, SKILL_LIMIT=a.limit)))
    try: a.run(a)
    except ValueError as e: sys.exit(f'error: {e}')


if __name__ == '__main__': main()
