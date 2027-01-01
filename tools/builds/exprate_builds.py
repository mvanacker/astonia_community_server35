"""Reasonable pent builds for exprate.py, found once with the solver and kept in pent_builds.json.

    python exprate_builds.py            # all, about 30 minutes on one core
    python exprate_builds.py mage [50]  # one class (and level); seyan for the fighting Seyan'Du
    python exprate_builds.py missing    # only those that are not in the file

With SKILL_LIMIT=none (docs/skill-limit.md) the builds from level 60 on are those without the limit, in pent_builds_nolimit.json; below it the same.

Every build is offense and defense (warrior) or Fire and Magic Shield (mage) kept level, with these floors:
hp level + 10 (at most 100), warrior Surround 1.5 x level, mage mana 1.5 x level (at most 100) and Meditate level (at most 90), and Immunity
that stops the spells of a demon some levels below, at or above his own ('bold': no Immunity asked).
'bolt': a mage with Lightning in place of Fire and Duration 1.5 x level.
'flash-' and 'flash': the same with so much Lightning that his Flash weakens a group for Pulse, and Duration at his level, from level 75 on.
'pulse': a mage whose Pulse finishes a big demon of his level at 36% of its life, 'pulse-' a small one and 'pulse+' a big one at 72%.
'seyan': a Seyan'Du who fights as the warrior does, without Rage, typical gear only.
A warrior also tries his weapon skill at the next ten, for the next weapon, and keeps what hurts a demon of his level more."""

import json
import os
import sys

import builds
import character as c
import combat
import demons
from demons import need_immunity

FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), f'pent_builds{c.NO_LIMIT_FILE}.json')
LEVELS = (8, 10, 20, 25, 30, 40, 50, 60, 70, 75, 80, 90, 95, 100, 110, 120)
SAFE = {'bold': None, 'safe-8': -8, 'safe-4': -4, 'safe': 0, 'safe+4': 4}  # immune to a demon of level + this
RAGE = {70: 120, 75: 135, 80: 150, 90: 170, 95: 170, 100: 170, 110: 170, 120: 170}  # Rage only pays once Attack and Parry near their caps
if c.NO_LIMIT_FILE: RAGE.update({95: 180, 100: 190, 110: 205, 120: 225})
FREE = 999 if c.NO_LIMIT_FILE else 0  # without the limit the floors go on with the level
SMALL, BIG = 1, 2  # demonkind.h
PULSE = {'pulse-': (SMALL, 0.72), 'pulse': (BIG, 0.36), 'pulse+': (BIG, 0.72)}
FLASH = {'flash-': (PULSE['pulse-'], (0.75, 0.92)), 'flash': (PULSE['pulse'], (0.75, 0.92))}  # his Pulse, and Lightning as shares of the bold build's Fire
TOUGH = 0.92  # 'tough': this share of the bold build's goals, the rest into Immunity, where gear and caps don't allow immune
KEEP = 'hp endurance mana offense defense weapon armor speed surround immunity fire lightning magicshield regenerate meditate perception rage duration pulse'.split()


def need_pulse(level, kind, share):
    """The Pulse that takes this share of the life of a demon of his level (90 at most, stronger ones resist the best Pulse there is), with the
    room fight_driver_pulse_value leaves."""
    d = demons.of_level(max(7, min(102 if FREE else 90, level)), kind)
    return next(p for p in range(1, 500) if combat.pulse_power(p, p, d['immunity']) * 0.95 >= d['hp'] * share)


def find(cls, level, gear, kind, seconds, bold=None):
    s = builds.Setup(cls, level, gear=gear)
    floors = [s.terms('hp', max(25, min(max(100, FREE), level + 10)))]
    if SAFE.get(kind.split()[-1]) is not None: floors.append(s.terms('immunity', need_immunity(min(102, max(7, level + SAFE[kind.split()[-1]])))))
    bolt = kind.startswith('bolt')
    if kind.split()[0] in PULSE: floors.append(s.terms('pulse', min(need_pulse(level, *PULSE[kind.split()[0]]), int(bold['fire'] * 0.95) if bold else 999)))
    if kind.split()[0] in FLASH:
        floors += [s.terms('pulse', min(need_pulse(level, *FLASH[kind.split()[0]][0]), int(bold['fire'] * 0.95))), s.terms('lightning', int(bold['fire'] * float(kind.split()[1]))), s.terms('duration', level)]
    if cls != 'mage': floors += [s.terms('surround', level * 3 // 2)] + ([s.terms('rage', RAGE[level])] if level in RAGE and cls == 'warrior' else [])
    else: floors += [s.terms('mana', max(25, min(max(100, FREE), level * 3 // 2))), s.terms('meditate', min(max(90, FREE), level))] + ([s.terms('duration', min(max(150, FREE), level * 3 // 2))] if bolt else [])
    goal = 'offense,defense' if cls != 'mage' else 'lightning,magicshield' if bolt else 'fire,magicshield'
    if kind.endswith('tough'): goal, floors = 'immunity', floors + [s.terms(t, int(bold[t] * TOUGH)) for t in goal.split(',')]
    b = builds.solve(s, s.goals(goal), floors, seconds=seconds)
    skill = c.V[s.weapon]
    if b and cls != 'mage' and b.r[skill] < 90:
        foe = min(demons.demons().values(), key=lambda d: abs(d['level'] - level))
        pain = lambda x: combat.melee_dps({n: x.f[c.V[n]] for n in ('offense', 'weapon', 'speed')}, foe)  # in full, as in dense pents
        x = builds.solve(s, s.goals(goal), floors, seconds=seconds, raised={skill: (b.r[skill] // 10 + 1) * 10})
        if x and pain(x) > pain(b): b = x
    return b and dict({n: b.f[c.V[n]] for n in KEEP}, fight=b.f[skill], held=c.held_weapon(s.weapon, b.r[skill], b.f[skill]))


def main():
    out = json.load(open(FILE)) if os.path.exists(FILE) else {}
    if c.NO_LIMIT_FILE and not out:
        out = {k: v for k, v in json.load(open(FILE.replace(c.NO_LIMIT_FILE, ''))).items() if int(k.split()[1]) < 60}
    for level in LEVELS:
        if c.NO_LIMIT_FILE and level < 60: continue
        for cls in ('warrior', 'mage', 'seyan'):
            if sys.argv[1:] not in ([], ['missing'], [cls], [cls, str(level)]): continue
            for gear in ('typical',) if cls == 'seyan' else ('typical', 'max'):
                kinds = list(SAFE) + ['tough'] * (level >= (60 if cls == 'mage' else 90)) + ['bolt', 'bolt safe-8', 'bolt tough'] * (cls == 'mage' and level >= 50) + [f'{p} {x}' for p in PULSE for x in ('safe-8', 'safe-4', 'safe', 'bold')] * (cls == 'mage') + ['pulse- tough'] * (cls == 'mage' and level >= 70)
                if cls == 'mage' and level >= 75: kinds += [f'{f} {share} {x}' for f, (_, shares) in FLASH.items() for share in shares for x in ('safe-8', 'bold')]
                for kind in kinds:
                    if 'missing' in sys.argv and f'{cls} {level} {gear} {kind}' in out: continue
                    b = find(cls, level, gear, kind, 4, out.get(f'{cls} {level} {gear} {"bolt" if "bolt" in kind else "bold"}'))
                    out[f'{cls} {level} {gear} {kind}'] = b
                    print(cls, level, gear, kind, b, flush=True)
            json.dump(out, open(FILE, 'w'), indent=0)


if __name__ == '__main__': main()
