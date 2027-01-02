"""Every combat rule of the Astonia 3.5 server as a plain Python function.

One function per rule; each names its source (file: function). Checked against
the real C code by tests/unit/combat_py_test.sh, so a rule change in src/
breaks CI until this file follows.

UNITS
  points    what the player sees: skill totals (value[0]), hp, mana, armor as
            the stat value (V_ARMOR and V_WEAPON are 20 per displayed point)
  raw       POWERSCALE units, 1000 raw = 1 point of hp, mana or endurance
  ticks     24 per second
  percent   0..100
  "total"   the finished value (value[0]); "raised" the points put in (value[1])
  rage      raw (0 .. 1000 * Rage total)
Functions ending in _raw return raw units; the others return points, seconds
or percent as their docstring says. No function changes its arguments.

A FIGHTER is a plain dict of finished totals. Missing keys count as 0:
  level hp endurance mana armor weapon offense defense speed (the finished
  V_ARMOR, V_WEAPON, V_OFFENSE, V_DEFENSE, V_SPEED), surround (the attack value
  from surround_skill), rage immunity magicshield flash fire freeze warcry
  heal duration meditate regenerate stealth perception (skill totals),
  and optionally shield (points of Magic Shield up now, default full).

MELEE VALUES
  spell_average(bless, heal, freeze, magicshield, flash, fire) -> float
  attack_skill(fight, attack, spell_avg, level) -> int      attack=0: not raised
  parry_skill(fight, parry, magicshield, spell_avg, level) -> int   0: not raised
  surround_skill(fight, surround) -> int                    0: not raised
  weapon_value(weapon_mods, strength) -> int
  tactics_bonus(tactics) -> int       added to every raised skill, not Bless/MS
  speed_from_skill(speedskill) -> int added to V_SPEED
MELEE HIT
  skill_percent(diff) -> int 10..90   the one table behind hits and spells
  hit_chance(diff) -> int             table value for offense - defense
  hit_percent(diff) -> int            the real chance, 1 less
  combat_value(skill, rage_raw) -> int
  position_bonus(defender_faces_attacker, attacker_behind) -> int
  terrain_fight_penalty(terrain) / terrain_walk_cost(terrain) -> int
  melee_diff(offense, defense, rage_att=0, rage_def=0, position=0,
             dark_att=False, dark_def=False, terrain_att='none',
             terrain_def='none') -> int
  weapon_elsewhere(held, fists=False) -> int       what a weapon counts outside the dense pents
  weapon_against(att, dfn) -> int                  V_WEAPON for a hit; att['held']: the part in the hand, dfn['kind']: a demon of dense pents
  hit_damage_raw(weapon, roll3d6) -> int           before armor, before / 10
  after_armor_raw(dam, armor, armordiv, armorper) -> int
  shield_absorb_raw(dam, shield_raw, shieldper) -> int
  hurt_raw(dam, armor, shield_raw, kind) -> (hp_lost, shield_lost)   kind: HURT key
  melee_hit_raw(weapon, roll3d6, armor) -> int     one hit after armor
  melee_hit_avg(weapon, armor) -> float points     averaged over 3d6
  melee_dps(att, dfn, position=0, attack=None, mode='normal') -> float points/s
RAGE
  rage_after_swing(rage_raw, rage_total) -> int
  rage_after_other(rage_raw) -> int                step, idle, use, take, drop, give
  rage_after(swings, rage_total, start=0) -> int
SPELLS
  effective_immunity(immunity, rage_raw=0) -> int
  resist_raw(strength, immunity) -> int            100..900
  fireball_raw(fire, immunity, pent=0) / strike_raw(flash, immunity) -> int  before armor
  fireball_hit(fire, immunity, armor, ring=False, pent=0) -> float points (pent: level of a dense pentagram demon)
  strike_multi(targets) -> int percent
  strike_pulse_raw(flash, immunity, targets=1, walking=False) -> int one of 6/s
  lightning_dps(flash, immunity, armor, targets=1, walking=False) -> float
  flash_seconds(duration=0) / flash_damage(flash, immunity, armor, duration=0, targets=1)
  ball_seconds_in_range(distance, stops) -> float
  freeze_slow(freeze, immunity) -> int speed points (0 or negative)
  warcry_slow(warcry, immunity) -> (speed, attributes) both 0 or negative
  warcry_damage(warcry, immunity) -> float points
  bless_bonus(bless) -> int per attribute; bless_seconds(duration=0) -> float
  heal_cast(heal, mana_raw) -> (mana_cost_raw, heal_strength_raw)
  heal_total_raw(strength_raw) -> int              what the 8 s really give
  heal_replaces(new_raw, old_raw) -> bool          potions and heals share a slot
  shield_max_raw(magicshield) -> int
  shield_cast_raw(magicshield, mana_raw, shield_raw) -> int   cost = gain
SPEED
  action_ticks(speed, mode, base) -> int           base: BASE_TICKS key or number
  actions_per_second(speed, mode, base) -> float
  step_ticks(speed, mode, terrain='none', diagonal=False) -> int
  endurance_cost_raw(action, mode) -> int
  speed_breakpoints(mode, base, lo, hi) -> [(speed, ticks)]
  slowed_speed(speed, slow) -> int
  fireball_period(speed, mode='normal', ring=False) -> int ticks from one to the next
  slow_seconds_lost(speed, slow, seconds, mode='normal', base='attack') -> float
REGENERATION
  regen_per_second(skill) -> float points          Regenerate or Meditate total
  endurance_per_second() -> float
  rest_seconds(missing, per_second, wait=True) -> float
STEALTH
  sees(perception, stealth, dx, dy, light=255, infravision=False) -> bool
  perception_needed(stealth, distance, light=255) -> int
  stealth_needed(perception, distance, light=255) -> int
  spot_distance(perception, stealth, light=255) -> int tiles
  escape_percent(stealth, perceptions, slowed=False) -> int per try, 1 try/s
DEATH
  death_loss(level, exp, exp_used=None) -> int
  level_of(exp) -> int; exp_for(level) -> int
DERIVED
  hits_to_kill(hp, shield, hit_points, shieldper) -> int
  melee_time_to_kill(att, dfn, position=0) -> float seconds
  fireballs_to_kill(att, dfn, ring=False) -> int
  fireball_time_to_kill(att, dfn, ring=False) -> float seconds (cooldown counted)
  lightning_time_to_kill(att, dfn) -> float seconds
  duel(a, b) -> dict of times to kill both ways, melee
  casts_from_full(mana, cost=6) -> int; wasted_mana(mana, cost=6) -> int
  mana_for_casts(casts, cost=6) -> int
  casts_in_time(mana, meditate, seconds, cost=6) -> int   rests counted
  hp_to_survive(hits, hit_points) -> int
"""

import os
from fractions import Fraction
from functools import lru_cache

# ----- constants -----

TICKS = 24  # per second, server.h
POWERSCALE = 1000  # server.h
ATTACK_DIV = 10  # balance.h
FIREBALL_DAMAGE = 85 // ATTACK_DIV  # balance.h: 8, the .5 is lost to integer division
STAFF_BONUS, STAFF_BEHIND, STAFF_PVP = 10, 2, 0  # balance.h
PENTFIRE_PERCENT, PENTFIRE_FROM, PENTFIRE_FULL = 50, 75, 95  # pentfire.h: extra fire damage against the demons of dense pents
STRIKE_DAMAGE = 56 // ATTACK_DIV  # balance.h: 5, the .6 is lost
RAGEMOD = 4  # balance.h
# nolimit.h: above it differences between skills count in proportion (docs/skill-limit.md); 0: never, as in 3.5. Above SKILL_LIMIT 100 it is on.
SKILL_SCALE = int(os.environ.get('SKILL_SCALE', 250 if os.environ.get('SKILL_LIMIT', '100') in ('none', '0') or int(os.environ.get('SKILL_LIMIT', 100)) > 100 else 0))
RAGELESS = 25  # act.c
MAGICSHIELDMOD = 2  # spell.h
WEAPON_ELSEWHERE = 0  # weaponrule.h
DARK_PENALTY = 8  # combat.h
END_COST = POWERSCALE // 4  # tool.h
REGEN_WAIT = 4 * TICKS  # server.h REGEN_TIME
REST_UNRAISED = 7  # regen.c regen_per_tick: Regenerate or Meditate at 0

# mana (endurance for warcry) per cast in points, spell.h. Heal costs its
# strength, Magic Shield what it adds.
COST = {'bless': 5, 'freeze': 6, 'flash': 6, 'ball': 6, 'fireball': 6, 'firering': 6, 'warcry': 12}

# ticks at factor 1.0, do.c DUR_* (fireball, ball: 6 to the launch, 6 after)
BASE_TICKS = {
    'attack': 12, 'spell': 12, 'bless': 12, 'freeze': 12, 'heal': 12, 'magicshield': 12,
    'flash': 12, 'firering': 12, 'warcry': 12, 'pulse': 12, 'fireball': 6, 'ball': 6,
    'take': 12, 'drop': 12, 'give': 12, 'use': 8, 'step': 8,
}

FREEZE_TICKS = 6 * TICKS  # spell.h, not lengthened by Duration
WARCRY_TICKS = 10 * TICKS  # spell.h, not lengthened by Duration
FLASH_TICKS = 5 * TICKS
BLESS_TICKS = 300 * TICKS
HEAL_TICKS = 8 * TICKS
HEAL_TICK = TICKS // 4
DURATION_DIV = 120  # act.c DURATION
FIRE_BLOCK_TICKS = TICKS  # act.c act_fireball, act_firering: no second one for 1 s after the launch
BALL_BLOCK_TICKS = TICKS  # act.c act_ball
FIREBALL_MIN_DISTANCE = 2  # effect.c ef_fireball: vanishes when it meets something next to the caster, use the ring

# area in tiles around the centre. Lightning: effect.h STRIKE_RANGE. It always was 3: the loop went
# further, but los_can_see() with 5 says yes up to 3.
RANGE = {'warcry': 10, 'freeze': 3, 'firering': 1, 'fireball_splash': 1, 'lightning': 3, 'fireball_flight': 24}

# (armordiv, armorper, shieldper) of each hurt() call: armor takes off
# armor/20/armordiv points, at most armorper percent; Magic Shield takes at
# most shieldper percent of the rest. act.c, effect.c
HURT = {
    'melee': (10, 75, 90),
    'fireball': (10, 60, 85),
    'firering': (10, 50, 80),
    'strike': (8, 60, 85),
    'warcry': (1, 0, 0),
}

# name: (ticks per step, offense and defense lost), terrain.c. Players only.
TERRAIN = {
    'none': (8, 0),
    'shallow swamp': (12, 6),
    'swamp': (16, 12),
    'deep swamp': (24, 18),
    'mud': (36, 0),
    'deep mud': (48, 0),
}

MODES = ('normal', 'fast', 'stealth')


# ----- C arithmetic -----

def _div(a, b):
    """C integer division: towards zero."""
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def _x87(value):
    """Round an exact value to the 64-bit mantissa of the server's 32-bit (x87) build."""
    if value == 0:
        return Fraction(0)
    v = abs(value)
    exp = v.numerator.bit_length() - v.denominator.bit_length()
    if Fraction(2) ** exp > v:
        exp -= 1
    unit = Fraction(2) ** (exp - 63)
    r = round(v / unit) * unit
    return r if value > 0 else -r


def _round_half_away(value):
    """C round()."""
    v = int(abs(value) + Fraction(1, 2))
    return v if value >= 0 else -v


# ----- melee values -----

def spell_average(bless, heal, freeze, magicshield, flash, fire):
    """balance.c get_spell_average: totals, unraised ones count 0."""
    return (bless + heal + freeze + magicshield + flash + fire) / 6.0


def attack_skill(fight, attack, spell_avg, level):
    """balance.c get_attack_skill. attack: total, 0 if not raised. Item Offense comes on top."""
    if attack:
        return fight + attack * 2
    return max(0, int(fight + spell_avg * 2 - level * 3 - 20))


def parry_skill(fight, parry, magicshield, spell_avg, level):
    """balance.c get_parry_skill. parry, magicshield: totals, 0 if not raised. Item Defense comes on top."""
    if parry:
        return fight + parry * 2
    if magicshield:
        return fight + magicshield * 2 - min(10, level // 2)
    return int(fight + spell_avg * 2)


def surround_skill(fight, surround):
    """balance.c get_surround_attack_skill. surround: total, 0 if not raised."""
    if not surround:
        return 0
    return fight + surround * 2 - 20


def weapon_value(weapon_mods, strength):
    """create.c update_char: V_WEAPON = item sum + Strength total * 20 / 8."""
    return weapon_mods + _div(strength * 20, 8)


def tactics_bonus(tactics):
    """balance.c tactics2skill: added to every raised skill but Tactics, Bless, Magic Shield."""
    return _div(tactics * 15, 100)


def speed_from_skill(speedskill):
    """create.c update_char: Speed skill total / 2 onto V_SPEED."""
    return _div(speedskill, 2)


# ----- melee hits -----

_NEAR = {-4: 40, -3: 42, -2: 44, -1: 47, 0: 50, 1: 53, 2: 56, 3: 59, 4: 60}


def skill_percent(diff):
    """combat.c skilldiff2percent: 3 percent per point around even, then 1 per 2 points, 10..90."""
    if diff in _NEAR:
        return _NEAR[diff]
    if diff > 0:
        return min(90, 58 + (diff + 1) // 2)
    return max(10, 42 - (-diff + 1) // 2)


def skill_difference(a, b, times=1):
    """nolimit.c skill_difference: a - b, and above SKILL_SCALE on average the same share of it as of the values. times: 3 for
    offense and defense, which are made of three skills."""
    d, both, scale = a - b, a + b, 2 * SKILL_SCALE * times
    return d if not scale or both <= scale else _div(d * scale, both)


def melee_difference(offense, defense):
    """What hit_chance() and hit_percent() want."""
    return skill_difference(offense, defense, 3)


def hit_chance(diff):
    """combat.c combat_hit_chance: the number a d100 has to stay below."""
    return skill_percent(_div(diff, 3))


def hit_percent(diff):
    """hitchance.c hitchance_percent: the real chance, one less because of 'below'."""
    return hit_chance(diff) - 1


def combat_value(skill, rage_raw=0):
    """combat.c: offense or defense with rage."""
    return skill + _div(_div(rage_raw, RAGEMOD), POWERSCALE)


def position_bonus(defender_faces_attacker, attacker_behind):
    """combat.c combat_position_bonus: 4 from the side, 8 from behind."""
    return (0 if defender_faces_attacker else 4) + (4 if attacker_behind else 0)


def terrain_fight_penalty(terrain):
    """terrain.c"""
    return TERRAIN[terrain][1]


def terrain_walk_cost(terrain):
    """terrain.c"""
    return TERRAIN[terrain][0]


def melee_diff(offense, defense, rage_att=0, rage_def=0, position=0, dark_att=False, dark_def=False,
               terrain_att='none', terrain_def='none'):
    """act.c hitchance_gather + hitchance.c hitchance_sum. dark_att: the defender
    stands in the dark (light below 2) and the attacker has no infrared; dark_def
    the other way round. Surround hits get no position bonus."""
    vcn = combat_value(offense, rage_att) - (DARK_PENALTY if dark_att else 0) - terrain_fight_penalty(terrain_att)
    vco = combat_value(defense, rage_def) - position - (DARK_PENALTY if dark_def else 0) - terrain_fight_penalty(terrain_def)
    return melee_difference(vcn, vco)


def weapon_elsewhere(held, fists=False):
    """weaponrule.c weaponrule_elsewhere"""
    if held <= 0: return held
    old = 396 + held // 20
    if fists: old = min(held, old)
    return old + _div((held - old) * WEAPON_ELSEWHERE, 100)


def weapon_against(att, dfn):
    """create.c weapon_against: in full against the demons of dense pentagrams, as in 3.5 against everybody else."""
    held = att.get('held', 0)
    if dfn.get('kind') or not held: return att.get('weapon', 0)
    return att.get('weapon', 0) - held + weapon_elsewhere(held, att.get('fists', False))


def hit_damage_raw(weapon, roll3d6):
    """combat.c combat_hit_damage, before armor and before / ATTACK_DIV."""
    return max(0, _div(weapon * POWERSCALE, 20) + roll3d6 * POWERSCALE)


def after_armor_raw(dam, armor, armordiv, armorper):
    """combat.c combat_after_armor"""
    most = _div(dam * armorper, 100)
    flat = _div(_div(armor * POWERSCALE, 20), armordiv)
    return max(0, dam - (flat if most > flat else most))


def shield_absorb_raw(dam, shield_raw, shieldper):
    """combat.c combat_shield_absorb"""
    return min(_div(dam * shieldper, 100), shield_raw)


def hurt_raw(dam, armor, shield_raw, kind):
    """death.c hurt: (hp lost, shield lost). Death comes below 500 raw hp."""
    armordiv, armorper, shieldper = HURT[kind]
    dam = after_armor_raw(dam, armor, armordiv, armorper)
    absorbed = shield_absorb_raw(dam, shield_raw, shieldper) if dam and shield_raw and shieldper else 0
    return dam - absorbed, absorbed


def melee_hit_raw(weapon, roll3d6, armor):
    """act.c sub_attack + death.c hurt: one hit after armor, before Magic Shield."""
    return hurt_raw(_div(hit_damage_raw(weapon, roll3d6), ATTACK_DIV), armor, 0, 'melee')[0]


_WAYS = {}
for _a in range(1, 7):
    for _b in range(1, 7):
        for _c in range(1, 7):
            _WAYS[_a + _b + _c] = _WAYS.get(_a + _b + _c, 0) + 1


@lru_cache(maxsize=None)
def melee_hit_avg(weapon, armor):
    """impact.c impact_hit_damage: points per hit over all 3d6 rolls."""
    return sum(n * melee_hit_raw(weapon, roll, armor) for roll, n in _WAYS.items()) / 216.0 / POWERSCALE


def melee_dps(att, dfn, position=0, attack=None, mode='normal'):
    """impact.c impact_dps: points per second after armor, before Magic Shield.
    attack: another attack value, such as att['surround'] for a neighbour."""
    offense = att.get('offense', 0) if attack is None else attack
    diff = melee_diff(offense, dfn.get('defense', 0), rage_full_raw(att), rage_full_raw(dfn), position)
    return (hit_percent(diff) / 100.0 * melee_hit_avg(weapon_against(att, dfn), dfn.get('armor', 0))
            * TICKS / action_ticks(att.get('speed', 0), mode, 'attack'))


# ----- rage -----

def rage_after_swing(rage_raw, rage_total):
    """act.c increase_rage: every finished swing, hit or miss, closes 1/20 of the gap."""
    return rage_raw + _div(rage_total * POWERSCALE - rage_raw, 20)


def rage_after_other(rage_raw):
    """act.c reduce_rage: 1/25 lost per step, idle action (at most 2 s), take, drop, use, give. Spells cost none."""
    return rage_raw - _div(rage_raw, RAGELESS)


def rage_after(swings, rage_total, start=0):
    """Rage after a number of swings in a row."""
    for _ in range(swings):
        start = rage_after_swing(start, rage_total)
    return start


def rage_full_raw(fighter):
    """Rage in a long fight. +1 offense, defense and immunity per 4 points."""
    return fighter.get('rage', 0) * POWERSCALE


# ----- spells -----

def effective_immunity(immunity, rage_raw=0):
    """balance.c immunity_reduction, freeze_value, warcry_value. rage_raw: 0 if Rage is not raised."""
    return immunity + _div(_div(rage_raw, POWERSCALE), RAGEMOD)


@lru_cache(maxsize=None)
def _resist(percent):
    return int(_x87(_x87(Fraction(percent, 100)) * POWERSCALE))


def resist_raw(strength, immunity):
    """balance.c immunity_reduction: the share that gets through, 100..900 of 1000."""
    return _resist(skill_percent(skill_difference(strength, immunity)))


@lru_cache(maxsize=None)
def _spell_damage(resist, base, strength):
    factor = _x87(1 + _x87(Fraction(strength, 400)))
    return int(_x87(resist * base * factor))


def fireball_raw(fire, immunity, pent=0):
    """balance.c fireball_damage, before armor. Fire ring uses the same. pent: the level of a demon of dense pents."""
    raw = _spell_damage(resist_raw(fire, immunity), FIREBALL_DAMAGE, fire)
    if pent:  # pentfire.c: a share of what Astonia 3 did more
        extra = max(0, max(0, 100 + skill_difference(fire, immunity) * 5 + fire) * 50 - raw)
        raw += extra * PENTFIRE_PERCENT * (min(PENTFIRE_FULL, max(PENTFIRE_FROM, pent)) - PENTFIRE_FROM) // (100 * (PENTFIRE_FULL - PENTFIRE_FROM))
    return raw


def pulse_strength(pulse, mana): return min(pulse, int(mana * 8))  # pulse.c


def pulse_cost(strength): return strength / 8  # mana


def pulse_power(pulse, strength, immunity):
    """pulse.c: life and shield a Pulse takes. It works only on somebody it kills and who has at most 75% left."""
    return strength * (max(10, 100 + skill_difference(pulse, immunity) * 4) * 10) // 10 / POWERSCALE


def strike_raw(flash, immunity):
    """balance.c strike_damage: lightning per second and target, before armor."""
    return _spell_damage(resist_raw(flash, immunity), STRIKE_DAMAGE, flash)


def fireball_hit(fire, immunity, armor, ring=False, pent=0):
    """effect.c ef_fireball_set, act.c act_firering: points after armor, before Magic
    Shield. Hits all in 3x3 tiles. Never misses."""
    return hurt_raw(fireball_raw(fire, immunity, pent), armor, 0, 'firering' if ring else 'fireball')[0] / POWERSCALE


def staff_percent(tier, level, player=False):
    """balance.c staff_damage: percent a mage's spells do more with a staff of this tier (crafts on). player: against one."""
    p = max(0, STAFF_BONUS - max(0, min(10, level // 10 + 1) - tier) * STAFF_BEHIND)
    return p * STAFF_PVP / 100 if player else p


def strike_multi(targets):
    """effect.c add_strike: percent per target, by the number in range one tick earlier."""
    targets = min(280, max(1, targets))
    return {1: 100, 2: 90, 3: 80, 4: 70}.get(targets, 280 // targets)


def strike_pulse_raw(flash, immunity, targets=1, walking=False):
    """effect.c add_strike: one of the 6 pulses a second, before armor. walking: the caster takes a step."""
    multi = strike_multi(targets)
    if walking:
        multi = multi * 75 // 100
    return _div(strike_raw(flash, immunity) * multi, 25 * TICKS)


def lightning_dps(flash, immunity, armor, targets=1, walking=False):
    """effect.c add_strike + hurt: points per second and target from one flash or
    ball. Several balls and a flash add up."""
    return hurt_raw(strike_pulse_raw(flash, immunity, targets, walking), armor, 0, 'strike')[0] * 6 / POWERSCALE


def flash_seconds(duration=0):
    """act.c act_flash: 5 s, one more tick per point of Duration. No recast while it runs."""
    return (FLASH_TICKS + _div(FLASH_TICKS * duration, DURATION_DIV)) / TICKS


def flash_damage(flash, immunity, armor, duration=0, targets=1):
    """Points one flash (6 mana) does to each target that stays in range."""
    return lightning_dps(flash, immunity, armor, targets) * flash_seconds(duration)


def ball_seconds_in_range(distance, stops=False):
    """effect.c ef_ball, thrown straight at a target: 3 tiles a second for 15
    tiles, strikes within 3. A player's goes through monsters. stops: it ends at
    the target, as at an opponent or when a monster throws it; aimed past him it
    strikes as long as at a monster. do.c do_ball allows it with enemies right
    beside the caster, as Astonia 3 did."""
    if stops:
        return max(0.0, min(distance - 0.5, 3.0)) / 3.0
    return max(0.0, min(distance + 3.5, 15.0) - max(distance - 3.5, 0.0)) / 3.0


def freeze_slow(freeze, immunity):
    """balance.c freeze_value, act.c freeze_someone: Speed points for 6 s. Nothing below 50 under."""
    diff = skill_difference(freeze, immunity)
    if diff < -50:
        return 0
    return -2 * skill_percent(diff)


def warcry_slow(warcry, immunity):
    """balance.c warcry_value, act.c warcry_someone: (Speed points, points off each
    of WIS INT AGI STR) for 10 s. Lower attributes also lower Speed and every skill."""
    diff = skill_difference(warcry, immunity)
    if diff < -50:
        return 0, 0
    percent = skill_percent(diff)
    strength = int(-percent * (1 + Fraction(percent, 400)))
    return _round_half_away(strength * Fraction(13334, 10000)), _round_half_away(Fraction(strength, 10))


def warcry_damage(warcry, immunity):
    """balance.c warcry_damage: 0.1 to 0.9 points past armor and shield. None below 50 under."""
    if skill_difference(warcry, immunity) < -50:
        return 0.0
    return resist_raw(warcry, immunity) / POWERSCALE


def bless_bonus(bless):
    """act.c bless_self: onto WIS INT AGI STR each (capped at half the raised value, create.c)."""
    return _div(bless, 4)


def bless_seconds(duration=0):
    """act.c bless_self: 300 s, 2.5 more per point of Duration. Recast in the last 30 s or over any (add_same_spell)."""
    return (BLESS_TICKS + _div(BLESS_TICKS * duration, DURATION_DIV)) / TICKS


def heal_cast(heal, mana_raw):
    """do.c do_heal, act.c act_heal: (mana cost, strength), 2 mana per point healed.
    (0, 0) below 1 mana."""
    if mana_raw < POWERSCALE or not heal:
        return 0, 0
    cost = min(heal * POWERSCALE, mana_raw)
    return cost, cost // 2


def heal_total_raw(strength_raw):
    """tool.c heal_tick: 31 ticks in 8 s, each 1/32 rounded down (the 32nd is never
    scheduled). Also potions: 64 gives 62."""
    return _div(strength_raw * HEAL_TICK, HEAL_TICKS) * (HEAL_TICKS // HEAL_TICK - 1)


def heal_replaces(new_raw, old_raw):
    """act.c heal_someone: one slot for heals and potions. The stronger (or equal) new
    one throws away what is left of the old, a weaker one is lost."""
    return new_raw >= old_raw


def shield_max_raw(magicshield):
    """act.c act_magicshield, create.c: half a point of shield per skill point."""
    return _div(magicshield * POWERSCALE, MAGICSHIELDMOD)


def shield_cast_raw(magicshield, mana_raw, shield_raw):
    """do.c do_magicshield: shield added, for the same amount of mana. 0: no cast."""
    if mana_raw < POWERSCALE or not magicshield:
        return 0
    return max(0, min(magicshield * POWERSCALE, mana_raw, shield_max_raw(magicshield) - shield_raw))


# ----- speed -----

def _half_speed(speed, mode):
    n = speed // 2 if speed > 0 else int(speed * 0.75)
    return n + {'normal': 0, 'fast': 40, 'stealth': -40}[mode]


@lru_cache(maxsize=None)
def _ticks(half, base):
    f = _x87(Fraction(3, 4) + _x87(Fraction(half, 288)))
    f = min(Fraction(2), max(_FIFTH, f))
    return min(255, max(2, int(_x87(base / f))))


_FIFTH = Fraction(0.2)


def action_ticks(speed, mode, base):
    """combat.c speed: ticks of an action. 2 Speed = 1/288 faster on 0.75; fast
    mode is worth 80 Speed, stealth costs 80; below 0 each point counts 1.5 times."""
    return _ticks(_half_speed(speed, mode), BASE_TICKS.get(base, base))


def actions_per_second(speed, mode, base):
    """Back to back. Fireballs have their own limit, see fireball_period."""
    return TICKS / action_ticks(speed, mode, base)


def step_ticks(speed, mode, terrain='none', diagonal=False):
    """do.c do_walk: a diagonal step takes half as long again."""
    cost = terrain_walk_cost(terrain)
    return action_ticks(speed, mode, cost + (cost // 2 if diagonal else 0))


def fireball_period(speed, mode='normal', ring=False):
    """Ticks from one fireball to the next: act.c act_fireball blocks for 24 ticks
    from the launch, then do.c do_fireball needs its cast time again."""
    cast = action_ticks(speed, mode, 'firering' if ring else 'fireball')
    return max(FIRE_BLOCK_TICKS, 0 if ring else cast) + cast


def endurance_cost_raw(action, mode):
    """do.c: 0.25 per action in fast mode, 0.5 per swing, warcry 12 more. Below 1 point fast mode ends."""
    cost = 0
    if mode == 'fast':
        cost = END_COST * 2 if action == 'attack' else END_COST
    if action == 'warcry':
        cost += COST['warcry'] * POWERSCALE
    return cost


def speed_breakpoints(mode, base, lo, hi):
    """[(speed, ticks)]: the least Speed for each tick count between lo and hi."""
    out, last = [], None
    for s in range(lo, hi + 1):
        t = action_ticks(s, mode, base)
        if t != last:
            out.append((s, t))
            last = t
    return out


def slowed_speed(speed, slow):
    """create.c update_char: only the stronger of freeze and warcry counts (slow = min of both)."""
    return speed + slow


def slow_seconds_lost(speed, slow, seconds, mode='normal', base='attack'):
    """How long a full stun would have to last to cost as many actions."""
    before = action_ticks(speed, mode, base)
    after = action_ticks(slowed_speed(speed, slow), mode, base)
    return seconds * (1 - before / after)


# ----- regeneration -----

def regen_per_second(skill):
    """regen.h: hp by Regenerate, mana by Meditate, standing or walking, from 4 s after
    combat (10 s against players). 3.5: only standing idle, 4 s after the last hit or
    action; monsters still do that. Unraised counts as 7."""
    return (skill or REST_UNRAISED) * 15 * TICKS / POWERSCALE


def endurance_per_second():
    """act.c act_idle: 54 points a second for everyone, still only standing idle."""
    return regen_per_second(150)


def rest_seconds(missing, per_second, wait=True):
    """Seconds out of combat to get back missing points."""
    if missing <= 0:
        return 0.0
    return missing / per_second + (REGEN_WAIT / TICKS if wait else 0)


# ----- stealth -----

def sees(perception, stealth, dx, dy, light=255, infravision=False):
    """see.c char_see_char_nolos, given a free line of sight. stealth: total of a
    target in stealth mode, 0 in the other modes. light on the target's tile 0..255."""
    dist = max(abs(dx), abs(dy)) + 1
    if infravision:
        light = max(32, light)
    if not light and dist > 2:
        return False
    if dist < 3 or not stealth:
        return True
    return perception + 65 >= max(32 - light, 0) * 2 + stealth + dist * dist


def perception_needed(stealth, distance, light=255):
    """Least Perception to see a stealther at distance tiles (light 1 or more)."""
    if distance < 2 or not stealth:
        return 0
    return max(0, stealth + (distance + 1) ** 2 + max(32 - light, 0) * 2 - 65)


def stealth_needed(perception, distance, light=255):
    """Least Stealth to stay unseen at distance tiles; next to you (below 2) nothing hides."""
    if distance < 2:
        return None
    return max(1, perception + 66 - (distance + 1) ** 2 - max(32 - light, 0) * 2)


def spot_distance(perception, stealth, light=255):
    """The farthest distance at which the stealther is seen, 1 to 40 tiles."""
    far = 1
    while far < 40 and sees(perception, stealth, far + 1, 0, light):
        far += 1
    return far


def escape_percent(stealth, perceptions, slowed=False):
    """escape.c char_can_flee: chance per second to walk away from those who swing
    at you: the sum of their Perception counts; under warcry or freeze Stealth halves."""
    total = sum(perceptions)
    if total <= 0:
        return 95
    chance = _div((stealth // 2 if slowed else stealth) * 10, total)
    return (min(18, max(0, chance)) + 1) * 5


# ----- death -----

def level_of(exp):
    """tool.c exp2level"""
    n = 1
    while (n + 1) ** 4 <= exp:
        n += 1
    return n


def exp_for(level):
    """tool.c level2exp"""
    return level ** 4


def death_loss(level, exp, exp_used=None):
    """combat.c death_loss: grows with the level like the exp per hour, up to 70. None below level 10 or against a
    player, less while still behind from earlier deaths, never more than there is. A save (one per level, at most 3)
    avoids it. The body keeps what was carried, worn items stay on."""
    if level < 10 or exp <= 0:
        return 0
    loss = 8 * min(level, 70) * min(level, 60)
    behind = (exp if exp_used is None else exp_used) - exp
    if behind > 0:
        loss = loss * 3 // (behind // loss + 4)
    return min(loss, exp)


# ----- what a build needs -----

def _shield_raw(fighter):
    if 'shield' in fighter:
        return int(fighter['shield'] * POWERSCALE)
    return shield_max_raw(fighter.get('magicshield', 0))


def _immunity(fighter):
    return effective_immunity(fighter.get('immunity', 0), rage_full_raw(fighter))


def hits_to_kill(hp, shield, hit_points, shieldper):
    """Hits of hit_points (after armor) until hp falls below 0.5. None if they do nothing."""
    dam, left, sh, n = int(hit_points * POWERSCALE), hp * POWERSCALE, int(shield * POWERSCALE), 0
    if dam <= 0:
        return None
    while left >= POWERSCALE // 2:
        absorbed = shield_absorb_raw(dam, sh, shieldper)
        sh -= absorbed
        left -= dam - absorbed
        n += 1
    return n


def melee_time_to_kill(att, dfn, position=0, mode='normal'):
    """Expected seconds: average hits needed over the hit chance, back to back swings, full rage."""
    diff = melee_diff(att.get('offense', 0), dfn.get('defense', 0), rage_full_raw(att), rage_full_raw(dfn), position)
    hits = hits_to_kill(dfn['hp'], _shield_raw(dfn) / POWERSCALE,
                        melee_hit_avg(weapon_against(att, dfn), dfn.get('armor', 0)), HURT['melee'][2])
    if hits is None:
        return None
    return hits * 100 / hit_percent(diff) * action_ticks(att.get('speed', 0), mode, 'attack') / TICKS


def fireballs_to_kill(att, dfn, ring=False):
    """Fireballs or fire rings from full hp and shield."""
    kind = 'firering' if ring else 'fireball'
    hit = fireball_hit(att.get('fire', 0), _immunity(dfn), dfn.get('armor', 0), ring)
    return hits_to_kill(dfn['hp'], _shield_raw(dfn) / POWERSCALE, hit, HURT[kind][2])


def fireball_time_to_kill(att, dfn, ring=False, mode='normal'):
    """Seconds from the first cast to the last hit, flight time not counted, mana not checked."""
    n = fireballs_to_kill(att, dfn, ring)
    if n is None:
        return None
    speed = att.get('speed', 0)
    first = action_ticks(speed, mode, 'firering' if ring else 'fireball')
    return (first + (n - 1) * fireball_period(speed, mode, ring)) / TICKS


def lightning_time_to_kill(att, dfn, sources=1):
    """Seconds with a flash kept up in range (sources: flash plus balls at once), gaps between casts not counted."""
    pulse = hurt_raw(strike_pulse_raw(att.get('flash', 0), _immunity(dfn)), dfn.get('armor', 0), 0, 'strike')[0]
    n = hits_to_kill(dfn['hp'], _shield_raw(dfn) / POWERSCALE, pulse / POWERSCALE, HURT['strike'][2])
    return None if n is None else n / 6.0 / sources


def duel(a, b):
    """Melee both ways, facing: expected seconds until each is dead."""
    return {'a_kills_b': melee_time_to_kill(a, b), 'b_kills_a': melee_time_to_kill(b, a)}


def casts_from_full(mana, cost=6):
    """mana: points of the finished maximum."""
    return mana // cost


def wasted_mana(mana, cost=6):
    """Points left over that buy no cast."""
    return mana % cost


def mana_for_casts(casts, cost=6):
    """The least mana for that many casts in a row."""
    return casts * cost


def casts_in_time(mana, meditate, seconds, cost=6, period=1.0):
    """Casts in a fight of that length: empty the mana at one cast per period
    seconds, then rest from empty to full (4 s wait and Meditate), and again."""
    full = casts_from_full(mana, cost)
    if full < 1:
        return 0
    rest = rest_seconds(full * cost, regen_per_second(meditate))
    burst = full * period
    rounds, left = divmod(seconds, burst + rest)
    return int(rounds) * full + min(full, int(left / period))


def hp_to_survive(hits, hit_points):
    """The least whole hp that is still alive after that many hits without a shield."""
    raw = hits * int(round(hit_points * POWERSCALE)) + POWERSCALE // 2
    return -(-raw // POWERSCALE)
