"""The fight engine against known answers: tools/builds/combat.py (itself
checked against the server's C code), hand-computed fights, and mirror fights.
Usage: python tools/meta/meta_test.py   (under 20 s, needs a C compiler)"""

import ctypes
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine as e  # noqa: E402
import combat as k  # noqa: E402

BAD = []


def check(name, got, want, tol=0.0):
    ok = abs(got - want) <= tol
    print(f'{"ok  " if ok else "FAIL"} {name}: {got:.4g}, expected {want:.4g}' + (f' +- {tol:.2g}' if tol else ''))
    if not ok: BAD.append(name)


def flat(**f):
    """A fighter with the same finals under any Warcry."""
    base = dict(hp=50, endurance=25, mana=0, stealth=10, perception=10)
    return e.ints([{**base, **f}.get(s, 0) for s in e.STATS] * e.ROWS)


DUMMY = e.policy(dist=-1)
rng = random.Random(1)

# the small functions, exactly
ctypes.c_int.in_dll(e.LIB, 'scale').value = k.SKILL_SCALE
wrong = 0
for _ in range(20000):
    a, b, armor = rng.randint(1, 600), rng.randint(1, 600), rng.randint(0, 1600)
    wrong += e.LIB.percent(a - b) != k.skill_percent(a - b)
    sp, fast, base = rng.randint(-200, 400), rng.randint(0, 1), rng.choice((6, 8, 12))
    wrong += e.LIB.ticks_of(sp, fast, base) != k.action_ticks(sp, 'fast' if fast else 'normal', base)
    raw = e.LIB.spell_raw(a, b, 8)
    wrong += abs(raw - k.fireball_raw(a, b)) > 1
    wrong += abs(e.LIB.spell_raw(a, b, 5) - k.strike_raw(a, b)) > 1
    for kind in ('melee', 'fireball', 'firering', 'strike'):
        div, per, _ = k.HURT[kind]
        wrong += e.LIB.after_armor(raw, armor, div, per) != k.after_armor_raw(raw, armor, div, per)
check('formulas that differ from combat.py', wrong, 0)

# damage per second of melee, against a dummy that can't die
long = dict(near=2, far=2, extra_hp=900000, react=0, limit=120 * 24)
for off, dfn, wea, arm, sp in ((100, 100, 700, 400, 0), (200, 110, 900, 900, 120), (90, 160, 600, 200, 40)):
    a, b = flat(offense=off, weapon=wea, speed=sp, endurance=0), flat(defense=dfn, armor=arm)
    x = e.fight(a, e.policy(), b, DUMMY, 200, 1, e.rules(**long), True)
    want = k.melee_dps(dict(offense=off, weapon=wea, speed=sp), dict(defense=dfn, armor=arm))
    check(f'melee dps {off} against {dfn}', x['a']['hp'] / x['seconds'], want, want * 0.02 + 0.005)

# lightning: one flash lands as much as flash_damage says; fireballs one by one
a = flat(lightning=100, mana=6)
x = e.fight(a, e.policy(flash=1, dist=3, swing=0, hold=0), flat(immunity=90, armor=600), DUMMY, 50, 1, e.rules(**dict(long, limit=200)), True)
check('one flash', x['a']['hp'], k.flash_damage(100, 90, 600), 0.25)
a = flat(fire=100, mana=60)
x = e.fight(a, e.policy(fire=1, dist=5, swing=0, hold=0), flat(immunity=90, armor=600), DUMMY, 50, 1, e.rules(**dict(long, near=5, far=5, limit=320)), True)
check('ten fireballs', x['a']['hp'], 10 * k.fireball_hit(100, 90, 600), 0.02)

# by hand: 10 hp, no armor, Fire 100 against Immunity 100: 5.0 a ball, so 2 balls; at 5 tiles they
# hit about 1.25 s apart; the first after 8 ticks of casting (Speed 0) and 5 of flight
x = e.fight(flat(fire=100, mana=60), e.policy(fire=1, dist=5), flat(hp=10, immunity=100), DUMMY, 200, 1, e.rules(near=5, far=5, react=0), True)
check('balls to kill', x['a']['fireballs'], k.fireballs_to_kill(dict(fire=100), dict(hp=10, immunity=100)), 0)
check('seconds to kill', x['seconds'], (8 + 32 + 5) / 24, 0.15)

# nobody is held by blows: who walks at the same speed as his enemy gets away from him, with 3.5's rule he doesn't
runs, chases = flat(speed=100, endurance=0), flat(offense=150, weapon=500, speed=100, endurance=0)
away = [e.fight(runs, e.policy(dist=9, swing=0, hold=0), chases, e.policy(hold=0), 100, 1, e.rules(**dict(long, limit=20 * 24, size=21, escape=x)), True)['b']['swings'] for x in (0, 1)]
check('blows at one who walks away: fewer when nobody is held', away[0] < 0.5 * away[1], 1)

# P_POOL: what he throws leaves mana for Flash and Freeze
x = [e.fight(flat(fire=100, mana=60), e.policy(fire=1, dist=5, pool=p), flat(immunity=100), DUMMY, 20, 1, e.rules(**dict(long, near=5, far=5, limit=1200)), True)['a']['fireballs'] for p in (0, 12)]
check('mana kept back: two Fireballs fewer', x[0] - x[1], 2, 0.6)

# Freeze and Warcry cost what combat.py says: blows in 6 and 10 s
for spell, slow in (('freeze', k.freeze_slow(100, 100)), ('warcry', k.warcry_slow(100, 100)[0])):
    one = e.rules(**dict(long, limit=6 * 24 if spell == 'freeze' else 10 * 24))
    me = flat(**{spell: 100}, mana=6, endurance=12)
    he = flat(immunity=100, offense=50, weapon=500, speed=60, endurance=0)
    x = e.fight(me, e.policy(**{spell: 1}, dist=0, swing=0, hold=0), he, e.policy(), 100, 1, one, True)
    y = e.fight(me, e.policy(dist=0, swing=0, hold=0), he, e.policy(), 100, 1, one, True)
    lost = 1 - x['b']['swings'] / y['b']['swings']
    want = 1 - k.action_ticks(60, 'normal', 'attack') / k.action_ticks(60 + slow, 'normal', 'attack')
    check(f'{spell}: share of blows lost', lost, want, 0.09)

# the same build on both sides wins half, whatever it is
import build as bld  # noqa: E402
for cls, kind in (('warrior', 'attack parry'), ('mage', 'lightning freeze'), ('mage', 'fire'), ('seyan', 'attack immunity')):
    b = bld.sketch(cls, 40, kind.split(), rng)
    p = bld.usual(b)
    check(f'mirror {cls} {kind}', e.fight(b.tab, p, b.tab, p, 3000, 5), 0.5, 0.03)

# teams work: two against one of the same kind is far better than even
b = bld.sketch('warrior', 40, ['attack', 'parry'], rng)
p = bld.usual(b)
win = e.fight([b.tab, b.tab], p + p, b.tab, p, 300)
check('two against one', win, 1.0, 0.02)

# the class picks (src/classskill.c): Frostbolt, Whirlwind, Charge, the new Heal
new = dict(long, class_skills=1)
a = flat(freeze=100, mana=60)
x = e.fight(a, e.policy(frost=1, dist=5, swing=0, hold=0), flat(immunity=90, armor=600), DUMMY, 50, 1, e.rules(**dict(new, near=5, far=5, limit=320)), True)
parts = [45, 50, 55] + [60] * 7  # percent of a fireball: the slow of the hits before counts
check('ten frostbolts', x['a']['hp'], sum(k.after_armor_raw(k.fireball_raw(100, 90) * p // 100, 600, *k.HURT['fireball'][:2]) for p in parts) / 1000, 0.4)
# its aura: beside one dummy stands another, who loses half of what the first does, or nothing with frost_aura=0
two = [flat(immunity=90, armor=600)] * 2
some = [e.fight(a, e.policy(frost=1, dist=5, swing=0, hold=0), two, DUMMY * 2, 200, 1, e.rules(**dict(new, near=5, far=5, limit=320, frost_aura=q)), True)['a']['hp'] for q in (0, 50)]
check('the aura of a frostbolt hurts others too', some[1] / some[0], 1.5, 0.05)
a = flat(whirlwind=100, fight=100, weapon=700, endurance=12)
x = e.fight(a, e.policy(whirl=1, swing=0, hold=0), flat(defense=300, armor=0), DUMMY, 200, 1, e.rules(**dict(new, limit=120)), True)
check('spins', x['a']['spins'], 4, 0)
check('spins hurt', x['a']['hp'], 4 * 1.25 * k.hit_percent(0) / 100 * k.melee_hit_avg(700, 0), 0.4)
a = flat(charge=100, fight=100, weapon=700, endurance=10, offense=1)
x = e.fight(a, e.policy(charge=1, swing=0, hold=0), flat(defense=300, armor=0, immunity=100), DUMMY, 200, 1, e.rules(**dict(new, near=6, far=6, limit=100)), True)
check('a charge from 6 tiles', x['a']['hp'], 2 * k.melee_hit_avg(700, 0), 0.2)
x = e.fight(flat(heal=100, mana=100, hp=100), e.policy(heal=90, swing=0, dist=1, hold=0), flat(offense=300, weapon=700), e.policy(), 50, 1, e.rules(react=0, class_skills=1, limit=40 * 24), True)
check('one heal: 50 points on himself cost all 100 mana', x['a']['heals'], 1)

print('PASS' if not BAD else f'{len(BAD)} FAILED')
sys.exit(1 if BAD else 0)
