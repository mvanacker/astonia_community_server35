"""Group fights against known answers: stage 1's duels on open ground, the
spawner rooms, the jewel rules, spells on several targets, and the class
picks (src/classskill.c). Line of sight and Warcry's reach are compared with the C
code in tests/unit/group_map_test.c.
Usage: python tools/meta/group_test.py   (under 20 s, needs a C compiler)"""

import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build as bld  # noqa: E402
import combat as k  # noqa: E402
import engine as e  # noqa: E402
import group as g  # noqa: E402

BAD = []


def check(name, got, want, tol=0.0):
    ok = abs(got - want) <= tol
    print(f'{"ok  " if ok else "FAIL"} {name}: {got:.4g}, expected {want:.4g}' + (f' +- {tol:.2g}' if tol else ''))
    if not ok: BAD.append(name)


def flat(**f):
    base = dict(hp=50, endurance=25, mana=0, stealth=10, perception=10)
    return e.ints([{**base, **f}.get(s, 0) for s in e.STATS] * e.ROWS)


def orders(**p): return g.play(e.policy(), **p)


STILL = orders(dist=-1)

# one against one on open ground: the same as stage 1, for every pair of eight builds
rng, field = random.Random(4), g.Field()
some = [bld.sketch(c, 46, m.split(), rng) for c, m in (('warrior', 'attack parry'), ('warrior', 'attack immunity'), ('warrior', 'warcry attack'), ('seyan', 'attack immunity'),
                                                      ('mage', 'lightning immunity'), ('mage', 'fire'), ('mage', 'lightning freeze'), ('seyan', 'attack freeze'))]
# (fireballs that would vanish next to the caster are thrown in stage 1 and saved here, so fire mages who keep away do better)
one, two, worst, total, even = e.rules(hold=0), g.rules(glimit=90 * 24), [0, 0], 0, 0
for i, a in enumerate(some):
    for b in some[i + 1:]:
        pa, pb = bld.usual(a), bld.usual(b)
        x, y = e.fight(a.tab, pa, b.tab, pb, 1500, 1, one), g.battle(field, [(a, g.play(pa))], [(b, g.play(pb))], 1500, 2, two)
        if abs(x - y) > 0.04: print('    ', a.name(), 'against', b.name(), round(x, 3), round(y, 3))
        burns = a.f['fire'] > 100 or b.f['fire'] > 100
        worst[burns] = max(worst[burns], abs(x - y))
        total, even = total + abs(x - y), even + (0.02 < x < 0.98)
check('stage 1 duels: largest difference in win rate', worst[0], 0, 0.07)
check('stage 1 duels: the same with a fire mage', worst[1], 0, 0.25)
check('stage 1 duels: average difference', total / 28, 0, 0.02)
check('stage 1 duels: fights that could go either way', even >= 5, 1)

# all rooms of the zone load, with doors and ways to the pedestal
rooms = {lv: g.room(lv) for lv in g.spawners()}
check('spawner rooms', len(rooms), 29)
check('rooms without a door', sum(not r.doors for r in rooms.values()), 0)

# mirror teams win half in a real room
t = [(some[1], orders(carry=2)), (some[5], g.play(bld.usual(some[5]), role='sniper', rest=20)), (some[6], g.play(bld.usual(some[6]), role='diver'))]
check('mirror teams', g.battle(rooms[46], t, t, 3000, 3), 0.5, 0.03)

# the jewel: a lone holder waits 120 s from the first look (every 2 s) and takes it; two friends beside it never get it while it is locked
quiet = g.rules(scene=2)
x = g.battle(rooms[46], [(flat(), orders(carry=1, early=1))], [(flat(), STILL)], 100, 1, quiet, True)
check('alone at the pedestal: ends by the jewel', x['jewel'], 1)
check('alone at the pedestal: seconds', x['seconds'], 121.5, 2)
x = g.battle(rooms[46], [(flat(), STILL), (flat(), STILL)], [(flat(), STILL)], 40, 1, quiet, True)
check('two standing on it: nobody gets it', x['jewel'], 0)
x = g.battle(rooms[46], [(flat(), orders(carry=1, early=1))], [(flat(), STILL)], 40, 1, g.rules(scene=2, unlock=60 * 24), True)
check('unlocked: seconds', x['seconds'], 60.4, 1)

# a sniper clears the pedestal: aims at the stone, hits those beside it, 3x3
x = g.battle(rooms[46], [(flat(fire=100, mana=6), orders(role='sniper', fire=1, swing=0))], [(flat(hp=500, immunity=100), STILL)] * 3, 200, 1, g.rules(scene=3, glimit=20 * 24), True)
check('one fireball at three men around the pedestal: damage', x['a']['hp'] / x['a']['fireballs'], 3 * k.fireball_hit(100, 100, 0), k.fireball_hit(100, 100, 0) / 2)

# the veteran's fire mage lets them come: he takes no step away, the other sniper does
steps = [g.battle(rooms[46], [(flat(fire=100, hp=500, mana=100), orders(role='sniper', version=v, target=2, fire=1, ring=1, dist=8))], [(flat(hp=500, immunity=100, offense=100, weapon=100), orders())] * 2, 100, 1, g.rules(scene=3, glimit=40 * 24), True)['a']['steps'] for v in (0, 2)]
check('a sniper who stays walks less', steps[1] < 0.5 * steps[0], 1)

# Freeze takes everybody within 3 tiles, Heal reaches friends, both for real
x = g.battle(field, [(flat(freeze=100, mana=6), orders(freeze=4, swing=0, role='diver'))], [(flat(immunity=100), STILL)] * 4, 50, 1, g.rules(near=2, far=2, glimit=140), True)
check('freeze on a line of four: seconds of slow', x['who_a'][0]['frozen'], 24, 0.1)
hit = [(flat(hp=100, weapon=600, offense=200), orders(target=0))]
x = g.battle(field, [(flat(hp=100), STILL), (flat(heal=40, mana=200, hp=100), orders(role='back', heal=80, swing=0))], hit, 100, 1, g.rules(near=2, far=2, glimit=20 * 24), True)
check('a healer heals his friend', x['who_a'][1]['healed'] > 15, 1)

# the class picks by the server's numbers: the same duels again, then Frostbolt, resistance, Heal and the standard
new = e.rules(hold=0, class_skills=1), g.rules(glimit=90 * 24, class_skills=1)
some = [bld.sketch(c, 50, m.split(), rng, picks=m.split()[:2] if c != 'seyan' else m.split()[:4]) for c, m in
        (('warrior', 'whirlwind charge attack parry'), ('warrior', 'warcry charge attack'), ('warrior', 'charge banner attack parry'), ('mage', 'freeze heal magicshield'),
         ('mage', 'lightning freeze magicshield'), ('seyan', 'whirlwind charge freeze heal attack'))]
worst = total = 0
for i, a in enumerate(some):
    for b in some[i + 1:]:
        pa, pb = bld.usual(a), bld.usual(b)
        x, y = e.fight(a.tab, pa, b.tab, pb, 1500, 1, new[0]), g.battle(field, [(a, g.play(pa))], [(b, g.play(pb))], 1500, 2, new[1])
        if abs(x - y) > 0.05: print('    ', a.picks, 'against', b.picks, round(x, 3), round(y, 3))
        worst, total = max(worst, abs(x - y)), total + abs(x - y)
check('class picks, duels: largest difference in win rate', worst, 0, 0.1)
check('class picks, duels: average difference', total / 15, 0, 0.03)
picks = dict(class_skills=1)
off = [(flat(freeze=100, mana=600), orders(frost=1, swing=0, dist=5))]
foe = [(flat(hp=900, immunity=100), STILL)]
x = g.battle(field, off, foe, 30, 1, g.rules(near=5, far=5, glimit=20 * 24), True)
check('no Frostbolt without the class picks', x['a']['hp'], 0)
x = g.battle(field, off, foe, 30, 1, g.rules(near=5, far=5, glimit=20 * 24, **picks), True)
check('Frostbolt: share of a fireball', x['a']['hp'] / x['a']['frostbolts'] / k.fireball_hit(100, 100, 0), 0.57, 0.05)
x = [g.battle(field, off, foe * 2, 200, 1, g.rules(near=5, far=5, glimit=20 * 24, frost_aura=q, **picks), True)['a']['hp'] for q in (0, 50)]
check('the aura of a Frostbolt hurts those it passes as well', 1.15 < x[1] / x[0] < 1.55, 1)
runner = flat(hp=900, immunity=100, offense=1, weapon=0, endurance=0)
slow = [g.battle(field, [(flat(hp=900, freeze=100, mana=600), orders(frost=b, freeze=f, swing=0, dist=1))], [(runner, orders())], 60, 1, g.rules(near=2, far=2, glimit=40 * 24, class_skills=int(b or not f)), True)['b']['swings'] for b, f in ((0, 0), (1, 0), (0, 1))]
check('blows left: bolts between nothing and a Freeze that never ends', slow[0] > slow[1] > slow[2], 1)
x = [g.battle(field, [(flat(hp=900, freeze=100, mana=600), orders(freeze=1, swing=0, dist=1))], foe, 60, 1, g.rules(near=2, far=2, glimit=40 * 24, class_skills=r), True)['who_a'][0]['frozen'] for r in (0, 1)]
check('resistance: share of the time frozen', x[1] / x[0], 0.6, 0.08)
x = g.battle(field, [(flat(hp=100), STILL), (flat(heal=100, mana=50, hp=100, meditate=1), orders(role='back', heal=80, swing=0))], hit, 100, 1, g.rules(near=2, far=2, glimit=20 * 24, **picks), True)
check('the new Heal reaches a friend', x['who_a'][1]['healed'] > 25, 1)
hold = [(flat(hp=90, defense=100, offense=100, weapon=400, endurance=40, banner=100, fight=100), orders(banner=b)) for b in (0, 1)]
y = [g.battle(field, [hold[b]] * 2, [(hold[0][0], orders())] * 2, 400, 1, g.rules(**picks)) for b in (0, 1)]
check('a Battle Standard helps', y[1] > y[0] + 0.1, 1)
line = [(flat(hp=900, defense=1), STILL)] * 3
x = [g.battle(field, [(flat(hp=900, offense=200, weapon=400, whirlwind=100, endurance=12, fight=100), orders(whirl=w))], line, 100, 1, g.rules(near=1, far=1, glimit=5 * 24, **picks), True)['a']['hp'] for w in (0, 1)]
check('Whirlwind hits several', x[1] > 1.5 * x[0], 1)
x = g.battle(rooms[46], [(flat(charge=100, endurance=100, fight=100, weapon=400), orders(charge=1, dist=1))], [(flat(hp=900), STILL)], 100, 1, g.rules(scene=3, glimit=60 * 24, **picks), True)
check('Charge: one each, and it arrives', x['a']['charges'], 1)

print('PASS' if not BAD else f'{len(BAD)} FAILED')
sys.exit(1 if BAD else 0)
