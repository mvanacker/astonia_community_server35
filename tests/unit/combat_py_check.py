#!/usr/bin/env python3
"""Compare tools/builds/combat.py with what the C code did (stdin: the output of combat_py_test.c)."""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'builds'))
import combat as c  # noqa: E402

KINDS = ['melee', 'fireball', 'firering', 'strike', 'warcry']
TERRAINS = list(c.TERRAIN)


def direct(fn):
    return lambda a: [fn(*a)]


def melee_values(a):
    fight, attack, parry, surround, level, *spells = a
    avg = c.spell_average(*spells)
    return [c.attack_skill(fight, attack, avg, level), c.parry_skill(fight, parry, spells[3], avg, level),
            c.surround_skill(fight, surround)]


def weapon_against(a):
    weapon, held, fists, dense = a
    return [c.weapon_against({'weapon': weapon, 'held': held, 'fists': fists}, {'kind': dense})]


def melee_diff(a):
    off, dfn, rage_a, rage_d, facing, behind, light_a, light_d, infra, terr_a, terr_d, _ = a
    diff = c.melee_diff(off, dfn, rage_a, rage_d, c.position_bonus(facing, behind),
                        dark_att=light_d < 2 and not infra, dark_def=light_a < 2,
                        terrain_att=TERRAINS[terr_a], terrain_def=TERRAINS[terr_d])
    return [diff, c.hit_chance(diff)]


def swing(a, got):
    possible = {0} | {c._div(c.hit_damage_raw(weapon_against(a)[0], roll), c.ATTACK_DIV) for roll in range(3, 19)}
    return got[0] in possible and tuple(got[1:]) == c.HURT['melee']


def dps(a):
    off, dfn, weapon, armor, speed = a
    return [c.melee_dps({'offense': off, 'weapon': weapon, 'speed': speed}, {'defense': dfn, 'armor': armor}) * 1000]


def death(a):
    level, exp, used, hp = a
    dead = hp < 500
    return [int(dead), c.death_loss(level, exp, used) if dead else 0]


def warcry(a):
    speed, attr = c.warcry_slow(*a)
    return [speed, attr, round(c.warcry_damage(*a) * 1000), c.WARCRY_TICKS if speed else 0]


def freeze(a):
    slow = c.freeze_slow(*a)
    return [slow, c.FREEZE_TICKS if slow else 0]


def reach(a):
    way, dist = a
    return [int(dist <= c.RANGE['warcry']), int(dist <= c.RANGE['freeze']), int(dist <= c.RANGE['firering']), int(dist <= c.RANGE['lightning'])]


def fireball(a, got):
    fire, imm, dist, pent = a
    if dist < c.FIREBALL_MIN_DISTANCE:
        return got[0] == 0
    # one tile a tick, from the middle of one tile to the edge of the other
    return got[:2] == [1, c.fireball_raw(fire, imm, pent)] and tuple(got[2:5]) == c.HURT['fireball'] and abs(got[5] - dist) <= 1


def firering(a):
    return [1, c.fireball_raw(*a), *c.HURT['firering']]


def flash(a, got):
    power, imm, targets, walking, duration = a
    ticks = round(c.flash_seconds(duration) * c.TICKS)
    pulse = c.strike_pulse_raw(power, imm, targets, bool(walking))
    return got[0] == ticks and abs(got[1] - ticks / 4) <= 1 and got[2] == pulse and tuple(got[3:]) == c.HURT['strike']


def pulse(a):
    skill, imm, mana, life, has, far, dense = a
    cast = c.pulse_strength(skill, mana / 1000)
    cost, power = int(c.pulse_cost(cast) * 1000), round(c.pulse_power(skill, cast, imm) * 1000)
    dead = dense and far <= 2 and has * 100 // (life * 1000 + 1) <= 75 and power >= has
    return [cost, int(dead), power if dead else 0, 1, 0, 100, min(100000, mana - cost + has) if dead else mana - cost]


def ball(a, got):
    return abs(got[0] / 6 - c.ball_seconds_in_range(a[0], bool(a[1]))) <= 0.34


def heal(a):
    cost, strength = c.heal_cast(*a)
    return [cost, c.heal_total_raw(strength)]


def magicshield(a):
    return [c.shield_cast_raw(*a)] * 2


def action(a):
    name, speed, mode = a
    mana = 0 if name in ('attack', 'warcry') else int(c.pulse_cost(50) * 1000) if name == 'pulse' else c.COST[name] * 1000
    return [c.action_ticks(speed, mode, name), mana, c.endurance_cost_raw(name, mode)]


def step(a):
    speed, mode, diagonal, terrain = a[0], a[1], a[2], ' '.join(a[3:])
    return [c.step_ticks(speed, mode, terrain, bool(diagonal)), c.endurance_cost_raw('step', mode)]


def rest(a):
    regen, med, waited = a
    if waited <= c.REGEN_WAIT:
        return [0, 0, 0]
    return [round(r * 1000) for r in (c.regen_per_second(regen), c.regen_per_second(med), c.endurance_per_second())]


def sees(a):
    per, ste, dx, dy, light, infra = a
    seen = c.sees(per, ste, dx, dy, light, bool(infra))
    dist = max(abs(dx), abs(dy))
    if light and not infra and ste:  # the two inverse questions must agree
        assert seen == (dist < 2 or per >= c.perception_needed(ste, dist, light)), a
        assert dist < 2 or seen == (ste < c.stealth_needed(per, dist, light)), a
        assert dist < 1 or seen == (dist <= c.spot_distance(per, ste, light)), a
    return [int(seen)]


def escape(a, got):
    stealth, slow, *foes = a
    want = c.escape_percent(stealth, [p for p in foes if p], bool(slow)) / 100
    return abs(got[0] / 4000 - want) <= 5 * math.sqrt(want * (1 - want) / 4000) + 0.002


SPELL = {'resist_raw': c.resist_raw, 'fireball_raw': c.fireball_raw, 'strike_raw': c.strike_raw}
WANT = {
    'staff': lambda a: [x + int(x * c.staff_percent(*a[:3]) // 100) for x in (c.fireball_raw(a[3], a[4]), c.strike_raw(a[3], a[4]))],
    'pentfire_raw': lambda a: [c.fireball_raw(*a)],
    'weapon_against': weapon_against, 'melee_values': melee_values, 'melee_diff': melee_diff, 'melee_dps': dps, 'death': death, 'warcry': warcry,
    'freeze': freeze, 'pulse': pulse, 'reach': reach, 'firering': firering, 'heal': heal, 'magicshield': magicshield, 'action': action,
    'step': step, 'rest': rest, 'sees': sees,
    'terrain': lambda a: list(c.TERRAIN[' '.join(a)]),
    'melee_hit_avg': lambda a: [c.melee_hit_avg(*a) * 1000],
    'speed_total': lambda a: [c._div(a[0] * 2 + a[1], 5) + c.speed_from_skill(a[2])],
    'hurt_raw': lambda a: list(c.hurt_raw(a[0], a[1], a[2], KINDS[a[3]])),
    'bless': lambda a: [c.bless_bonus(a[0]), round(c.bless_seconds(a[1]) * c.TICKS)],
    'fireball_period': lambda a: [c.fireball_period(a[0], ring=bool(a[1]))],
    'surround_targets': lambda a: [4],
    # equal warcry: refused, 120 of 240 ticks left; equal freeze: a fresh 144
    'recast_left': lambda a: [120, 144],
}
for name, fn in SPELL.items():
    WANT[name] = lambda a, fn=fn: [fn(a[0], c.effective_immunity(a[1], a[2]))]
for name in ('skill_percent', 'hit_chance', 'hit_percent', 'position_bonus', 'tactics_bonus', 'action_ticks', 'weapon_value',
             'rage_after_swing', 'rage_after_other', 'level_of', 'exp_for', 'heal_replaces'):
    WANT[name] = direct(getattr(c, name))
CHECK = {'swing': swing, 'fireball': fireball, 'flash': flash, 'ball': ball, 'escape': escape}


def number(s):
    try:
        return int(s)
    except ValueError:
        try:
            return float(s)
        except ValueError:
            return s


def main():
    count, bad, ended = {}, {}, False
    for line in sys.stdin:
        left, eq, right = line.partition('=')
        name, *args = [number(s) for s in left.split()]
        got = [number(s) for s in right.split()]
        if name == 'end':
            ended = True
            continue
        count[name] = count.get(name, 0) + 1
        if name in CHECK:
            ok, want = CHECK[name](args, got), 'see combat_py_check.py'
        elif eq and name in WANT:
            want = WANT[name](args)
            ok = len(want) == len(got) and all(abs(w - g) < 1e-6 for w, g in zip(want, got))
        else:
            ok, want = False, 'a known test'
        if not ok:
            bad[name] = bad.get(name, 0) + 1
            if bad[name] <= 5:
                print('MISMATCH %s: tools/builds/combat.py says %s' % (line.strip(), want))
    missing = sorted((set(WANT) | set(CHECK)) - set(count))
    if missing or not ended:
        print('the C side stopped early or skipped: %s' % ', '.join(missing))
    print('%d results of %d rules compared, %d differ%s' % (
        sum(count.values()), len(count), sum(bad.values()), ' (%s)' % ', '.join('%s %d' % b for b in bad.items()) if bad else ''))
    return 1 if bad or missing or not ended else 0


if __name__ == '__main__':
    sys.exit(main())
