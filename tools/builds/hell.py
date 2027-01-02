"""Who can live in Hell (docs/hell.md): all three classes, alone and in groups, by our own rules and by Astonia 3's.

    python hell.py groups --level 110 --gear max    # the end of the ice and every section of Hell, alone and groups of 2, 3 and 5 (2 to 5 minutes)
    python hell.py v3                               # Astonia 3: caps, Super Max and demons, by its own formulas
    python hell.py solve                            # the builds again, hell_builds.json (about 20 minutes, a core for each class)

The builds are for characters without a limit on raised skills, where only the exp price holds them back. The demons are what
zones/27 makes them, with zones/27/hell_strength.itm as the one table to change.

Groups are a model of parties of one kind of player who share every fight evenly, with the demons the server sends a party on top (--apart: they
stand together without being a party, and share the usual ones). Nobody heals, blesses or stands in front for
another, and class skills are left out, so real groups do better, those with a mage most of all. The big demons of the ice
strike their heavy blow here as on the server, unlike in the tables of exprate.py."""

import argparse
import json
import os
import sys
from functools import lru_cache

import builds
import character as c
import demons as dm
import exprate as e
import exprate_builds as eb
import partymore
import pentmap as pm

FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'hell_builds.json')
NAMES = {'warrior': 'warrior', 'mage': 'mage', 'seyan': "Seyan'Du"}
LEVELS = (100, 110, 118)
GEARS = ('typical', 'max')
SIZES = (1, 2, 3, 5)
LIVES = 0.25  # deaths an hour, as for the daring in exprate.py
DEFENSES = ((100, 0), (100, 200), (100, 260), (150, 260), (150, 320), (120, 380))  # hp and Immunity asked of a build, the rest goes into fighting
V = c.V
e.ICE_SMASHES = True
whole_group = e.call


@lru_cache(None)
def own_builds(): return json.load(open(FILE))


def find(cls, level, gear, hp, immunity, pulse=0, seconds=6):
    """The finals of one build, None if there is none"""
    s = builds.Setup(cls, level, gear=gear)
    floors = [s.terms('hp', hp)] + ([s.terms('immunity', immunity)] if immunity else [])
    if cls == 'mage': floors += [s.terms('mana', 150), s.terms('meditate', 90)] + ([s.terms('pulse', pulse)] if pulse else [])
    else: floors.append(s.terms('surround', level * 3 // 2))
    goal = {'warrior': '4*offense+rage,4*defense+rage', 'seyan': 'offense,defense', 'mage': 'fire,magicshield'}[cls]  # a Seyan'Du has no Rage
    b = builds.solve(s, s.goals(goal), floors, seconds=seconds)
    skill = V[s.weapon]
    return b and dict({n: b.f[V[n]] for n in eb.KEEP if V[n] in b.f}, fight=b.f[skill], held=c.held_weapon(s.weapon, b.r[skill], b.f[skill]))


def solve(classes):
    if c.raise_cap(V['attack'], True) <= 100: sys.exit('This needs the calculator without the limit of 100 on raised skills (branch no-skill-limit): SKILL_LIMIT=none python hell.py solve.')
    out = own_builds() if os.path.exists(FILE) else {}
    for cls in classes:
        for gear in GEARS:
            for level in LEVELS:
                for hp, immunity in DEFENSES:
                    name = f'{cls} {level} {gear} {hp}/{immunity}'
                    if b := find(cls, level, gear, hp, immunity): out[name] = b
                    # a mage with a Pulse nearly as good as his Fire
                    if b and cls == 'mage' and hp == 100 and immunity and (p := find(cls, level, gear, hp, immunity, int(b['fire'] * 0.95))): out[name + ' pulse'] = p
                    print(name, bool(b), flush=True)
    json.dump(out, open(FILE, 'w', newline='\n'), indent=0)


def share(size):
    """What one of so many players has to fight of a pentagram's group."""
    def call(rng, pent, kinds):
        group = whole_group(rng, pent, kinds)
        part = len(group) / size
        if part <= 1:  # several to a demon
            d = rng.choice(group)
            return [dict(d, hp=max(1, round(d['hp'] * part)))]
        return rng.sample(group, int(part) + (rng.random() < part % 1))
    return call


def play(cls, stats, level, pent, size, hours=4.0, seed=1, party=True):
    """party: as a party they get src/demonkind.h PARTY_MORE groups on top, all at once; without one they share the usual group."""
    if size == 1 or party:
        more = partymore.server_numbers()[size - 2] if size > 1 else 0
        return e.simulate(cls, stats, level, pent, 'daring', hours, 'linear', seed, moving='short', kinds=True, size=size, more=more)
    e.call = share(size)
    try: r = e.simulate(cls, stats, level, pent, 'daring', hours, 'linear', seed, moving='short', kinds=True)
    finally: e.call = whole_group
    # a group counts once for a mission, and a demon pays once
    r['exp'] -= r['exp_mission'] * (1 - 1 / size) + r['exp_kill'] * max(0, 1 - 2.95 / size)
    return r


def best(cls, level, gear, pent, size, hours=4.0, party=True):
    """The build that earns most of those that live; if none does, the one that dies least"""
    runs = [(play(cls, b, level, pent, size, hours, party=party), name) for name, b in own_builds().items() if name.startswith(f'{cls} {level} {gear} ')]
    return min(runs, key=lambda x: (x[0]['deaths'] > LIVES, x[0]['deaths'] if x[0]['deaths'] > LIVES else 0, -x[0]['exp']))


def sections(level):
    """The last section of the ice and those of Hell, as far as they still pay him"""
    return [n for n in (48, *sorted(pm.area(27)[1])) if e.demon_levels(n)[1] + 10 >= level]


def groups(level, gear, classes, party=True):
    rows = []
    for cls in classes:
        for pent in sections(level):
            row = [NAMES[cls], ('ice ' if pent < 49 else 'Hell ') + str(e.demon_levels(pent)[1])]
            for size in SIZES:
                r, _ = best(cls, level, gear, pent, size, party=party)
                row.append(f"{r['exp']:,.0f} ({r['acts'] / max(1, r['demons']):.0f})" if r['deaths'] <= LIVES else f"dies {r['deaths']:.1f}")
            rows.append(row)
    print(f'Level {level}, {gear} gear: exp per hour (swings or casts a demon), or how often he dies in an hour')
    e.table(['class', 'demons', 'alone'] + [f'one of {n}' for n in SIZES[1:]], rows)


# ----- Astonia 3 -----
# skill.c: caps, costs, Super Max; create.c update_char(): half of the raised value from gear, a Seyan'Du 72.5%; tool.c: fight values
V3_CAP, V3_GEAR = {'warrior': 115, 'mage': 115, 'seyan': 100}, {'warrior': 0.5, 'mage': 0.5, 'seyan': 0.725}
ATTS = ('wis', 'int', 'agi', 'str')
FIGHTER = ('sword', 'attack', 'parry', 'tactics', 'surround', 'speedskill', 'immunity', 'armorskill', 'bodycontrol')
CASTER = ('staff', 'magicshield', 'fire', 'lightning', 'bless', 'immunity', 'pulse', 'meditate', 'duration')


def v3_cost(name, n, cls, cap=None):
    """Exp from n to n + 1, with a cap given past it by Super Max"""
    weight, start = (2, 10) if name in ATTS else (3, 10) if name in ('hp', 'mana') else (1, 1)
    nr = n - start + 6
    cost = nr ** 3 * weight * 4 // 30 if cls == 'seyan' else nr ** 3 * weight // 10
    return cost + (0 if cap is None or n < cap else 6000000 if name in ATTS else 3000000)


def v3_finals(cls, r):
    """Attack and defense as they fight (or Fire, and defense by Magic Shield), and Immunity"""
    k = V3_GEAR[cls]
    a = {n: r[n] + int(r[n] * k) for n in ATTS}
    if cls == 'mage':  # Bless comes on top of gear: a quarter of it, half of the attribute at most
        for _ in range(3): a = {n: r[n] + int(r[n] * k) + min(r[n] // 2, (r['bless'] + int(r['bless'] * k) + (2 * a['int'] + a['wis']) // 5) // 4) for n in ATTS}
    own = lambda n, base: r[n] + int(r[n] * k) + min(base, 2 * r[n])
    body, mind = (a['int'] + a['agi'] + a['str']) // 5, (2 * a['int'] + a['wis']) // 5
    imm = own('immunity', (a['int'] + a['wis'] + a['str']) // 5)
    if cls == 'mage': return own('fire', mind), own('staff', body) + 2 * own('magicshield', mind), imm
    t, rage = own('tactics', body), 0
    if cls == 'warrior': rage = own('rage', (a['int'] + 2 * a['str']) // 5) // 5
    fight = lambda n: own('sword', body) + 2 * own(n, body) + int(t * 0.375) + rage
    return fight('attack'), fight('parry'), imm + (t + 14) // 8


def v3_character(cls, level):
    """All his exp spent: everything he uses raised evenly to the cap, then Super Max where it brings most. -> raised, points past the cap"""
    names = ['hp'] + list(ATTS) + list(CASTER if cls == 'mage' else FIGHTER) + (['rage'] if cls == 'warrior' else []) + (['mana'] if cls == 'mage' else [])
    left, cap = level ** 4, V3_CAP[cls]
    r = {n: 10 if n in ATTS or n in ('hp', 'mana') else 1 for n in names}
    while True:
        low = min(names, key=lambda n: r[n])
        if r[low] >= cap or v3_cost(low, r[low], cls) > left: break
        left, r[low] = left - v3_cost(low, r[low], cls), r[low] + 1
    points = 0
    if all(x >= cap for x in r.values()):
        worth = lambda r: (lambda f: (f[0] * (3 if cls == 'mage' else 1) + f[1] + f[2]))(v3_finals(cls, r))
        while True:
            options = [(worth({**r, n: r[n] + 2}) - worth(r), n) for n in names if v3_cost(n, r[n], cls, cap) <= left and r[n] < 250]
            if not options: break
            n = max(options, key=lambda x: x[0] / v3_cost(x[1], r[x[1]], cls, cap))[1]
            left, r[n], points = left - v3_cost(n, r[n], cls, cap), r[n] + 1, points + 1
    return r, points


# zones/25/hell.chr of Astonia 3: raised hand, attack, parry, spells, immunity; int, agi, str; wis; tactics; and P_DEMON, which pents.c
# set_demon_prof() scales from 81% up to 106% by how long the area was left alone. The first and the last demon of his kind
V3_DEMONS = {103: (121, 111, 100, 111, 33), 110: (131, 120, 110, 121, 40), 118: (142, 131, 121, 132, 47)}


def v3_demon(level, power):
    s, a, w, t, prof = V3_DEMONS[level]
    prof, bless = int(prof * power), 0
    for _ in range(3): bless = (s + (2 * (a + min(a // 2, bless)) + w + min(w // 2, bless)) // 5) // 4
    a, w = a + min(a // 2, bless), w + min(w // 2, bless)
    one, t = s + 3 * a // 5 + prof, t + 3 * a // 5 + prof
    fight = 3 * one + int(t * 0.375)
    return fight, s + (2 * a + w) // 5 + prof + t // 8, s + (2 * a + w) // 5 + prof + (t + 14) // 8


def v3():
    print("Astonia 3's own characters, all exp spent, gear at its limit. Lead: his attack over the demon's defense, the same for his defense.")
    rows = []
    for cls in NAMES:
        for level in (100, 105, 110, 118):
            r, points = v3_character(cls, level)
            f = v3_finals(cls, r)
            row = [NAMES[cls], level, max(r.values()) if points else f'{min(r.values())} to {max(r.values())}', points, *f]
            for at in V3_DEMONS:
                fight, fire, imm = v3_demon(at, 1)
                row.append(f'{f[0] - (imm if cls == "mage" else fight):+d} / {f[1] - fight:+d}')
            rows.append(row)
    e.table(['class', 'level', 'highest raised', 'points past the cap', 'attack or fire', 'defense', 'immunity'] + [f'lead at {at}' for at in V3_DEMONS], rows)
    print('\nThe demons: v3 in a fresh area, v3 in one left alone for long, and ours with hell_strength.itm')
    rows = [[at, *v3_demon(at, 0.81), *v3_demon(at, 1.06), *(dm.of_level(at)[x] for x in ('offense', 'defense', 'fire', 'immunity'))] for at in V3_DEMONS]
    e.table(['demon', 'v3 fights', 'fire', 'immunity', 'at full power', 'fire', 'immunity', 'ours attack', 'defense', 'fire', 'immunity'], rows)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=('groups', 'v3', 'solve'))
    ap.add_argument('--level', type=int, choices=LEVELS, default=110)
    ap.add_argument('--gear', choices=GEARS, default='max')
    ap.add_argument('--apart', action='store_true', help='they stand together without being a party, so no more demons come')
    ap.add_argument('--class', dest='cls', choices=tuple(NAMES))
    a = ap.parse_args()
    classes = [a.cls] if a.cls else list(NAMES)
    if a.cmd == 'groups': groups(a.level, a.gear, classes, not a.apart)
    elif a.cmd == 'v3': v3()
    else: solve(classes)


if __name__ == '__main__': main()
