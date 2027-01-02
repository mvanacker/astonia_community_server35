"""The character side of Astonia 3.5: what raised values, gear and spells add up to.

Mirrors src/create.c update_char(), src/skill.c, src/balance.c and the item
rules of src/tool.c. tests/unit/builds_test.sh runs the same characters through
the real C code, so a rule change there breaks CI until this file follows.

Names: r = raised value (value[1]), f = final value (value[0]), g = item mods.
"""

import os

V = dict(hp=0, endurance=1, mana=2, wis=3, int=4, agi=5, str=6, armor=7,
         weapon=8, offense=9, defense=10, light=11, speed=12, dagger=13, hand=14,
         staff=15, sword=16, twohand=17, attack=18, parry=19, warcry=20,
         tactics=21, surround=22, speedskill=23, barter=24, perception=25,
         stealth=26, bless=27, heal=28, freeze=29, magicshield=30, lightning=31,
         fire=32, regenerate=33, meditate=34, immunity=35, demon=36, duration=37,
         rage=38, cold=39, profession=40,
         whirlwind=41, charge=42, banner=43, pulse=44)  # the class picks (docs/classes.md)
V_MAX = 50
NAME = {n: s for s, n in V.items()}
ALIAS = {'percept': 'perception', 'flash': 'lightning', 'fireball': 'fire', 'ms': 'magicshield',
         'shield': 'magicshield', 'imm': 'immunity', 'intuition': 'int', 'wisdom': 'wis',
         'agility': 'agi', 'strength': 'str', 'hitpoints': 'hp', 'surroundhit': 'surround',
         'handtohand': 'hand', 'twohanded': 'twohand'}

_W, _I, _A, _S = 3, 4, 5, 6
# name: (bases, cost factor, start), skill.c skill[]
SKILL = {}
for _n in ('hp', 'endurance', 'mana'): SKILL[V[_n]] = (None, 3, 25)
for _n in ('wis', 'int', 'agi', 'str'): SKILL[V[_n]] = (None, 2, 10)
for _n in ('armor', 'weapon', 'offense', 'defense', 'light'): SKILL[V[_n]] = (None, 0, 0)
SKILL[V['speed']] = ((_A, _A, _S), 0, 0)
for _n in ('dagger', 'staff', 'sword', 'attack', 'parry', 'warcry', 'tactics', 'surround', 'speedskill', 'whirlwind', 'charge', 'banner'):
    SKILL[V[_n]] = ((_I, _A, _S), 1, 1)
for _n in ('hand', 'twohand'): SKILL[V[_n]] = ((_A, _S, _S), 1, 1)
for _n in ('barter', 'perception', 'bless', 'heal', 'freeze', 'magicshield', 'lightning', 'fire', 'pulse'):
    SKILL[V[_n]] = ((_I, _I, _W), 1, 1)
SKILL[V['stealth']] = ((_I, _A, _A), 1, 1)
SKILL[V['regenerate']] = ((_S, _S, _S), 1, 1)
SKILL[V['meditate']] = ((_W, _W, _W), 1, 1)
SKILL[V['immunity']] = ((_I, _W, _S), 1, 1)
SKILL[V['demon']] = ((_I, _W, _S), 0, 1)
SKILL[V['duration']] = ((_I, _W, _S), 1, 1)
SKILL[V['rage']] = ((_I, _S, _S), 1, 1)
SKILL[V['cold']] = (None, 0, 1)
SKILL[V['profession']] = (None, 3, 1)

FIRST_SKILL = V['dagger']
WEAPON_SKILLS = ('dagger', 'staff', 'sword', 'twohand')

# ----- classes (zones/generic/player.chr; arch: gatekeeper.c gate_fight_dead) -----
_WARRIOR = ('dagger sword twohand attack parry warcry tactics surround speedskill '
            'barter perception stealth regenerate immunity').split()
_MAGE = ('dagger staff barter perception stealth bless heal freeze magicshield '
         'lightning fire meditate immunity pulse').split()
_SEYAN = _WARRIOR + 'heal freeze lightning fire meditate pulse'.split()
CLASSES = {'warrior': _WARRIOR, 'mage': _MAGE, 'seyan': _SEYAN}


def class_start(cls, arch):
    """Raised values of a fresh character: {index: value}."""
    r = {V['hp']: 25, V['endurance']: 25, V['mana']: 0 if cls == 'warrior' else 25}
    for a in (_W, _I, _A, _S): r[a] = 10
    for s in CLASSES[cls]: r[V[s]] = 1
    r[V['profession']] = 1
    if arch and cls == 'warrior': r[V['rage']] = 1
    if arch and cls == 'mage': r[V['duration']] = 1
    return r


# ----- experience (skill.c, tool.c) -----
def raise_cost(v, n):
    """Exp to go from n to n + 1. skill.c: raise_cost"""
    _, cost, start = SKILL[v]
    nr = n - start + 6
    return max(1, nr * nr * nr * cost // 10)


def total_cost(v, value):
    """Exp from the free start value to value. skill.c: calc_exp"""
    _, cost, start = SKILL[v]
    if not cost: return 0
    return sum(raise_cost(v, n) for n in range(start, value))


def exp_for(level): return level ** 4


def level_of(exp): return max(1, int((exp ** 0.5) ** 0.5))


def read_limit(text):
    """The highest raised value of an arch character: 100 as in 3.5, 120 with the switch of docs/skill-limit.md on, 'none' once it is lifted."""
    return 600 if str(text) in ('none', '0') else int(text)  # 600: more than all the exp there is buys


# For every tool: SKILL_LIMIT=120 python builds.py ... (or builds.py --limit 120). Above 100 all rules of src/nolimit.h hold.
SKILL_LIMIT = read_limit(os.environ.get('SKILL_LIMIT', 100))
NO_LIMIT_FILE = '_nolimit' if SKILL_LIMIT > 100 else ''  # the kept builds and runs without it have files of their own


def raise_cap(v, arch):
    """skill.c: raise_limit"""
    if v == V['profession']: return 50 if arch else 25
    return SKILL_LIMIT if arch else 50


# ----- items (tool.c) -----
ITEM_LEVEL = [0, 2, 3, 5, 10, 15, 17, 20, 23, 26, 30, 33, 36, 40, 43, 46, 50, 53, 56, 60, 63, 66, 70, 73, 76]


PLUS_MAX = 20 if SKILL_LIMIT <= 100 else 99  # nolimit.c plus_allowed: what an orb can make; without the limit the table above goes on


def item_min_level(mods):
    """Level an item asks for; mods = its skill, attribute and power mods.
    10 or more is arch only. tool.c: set_item_requirements_sub"""
    high = max(mods, default=0)
    return (ITEM_LEVEL[high] if high < len(ITEM_LEVEL) else (high - 1) * 10 // 3 if PLUS_MAX > 20 else 76) + sum(mods) - high


def item_complexity(mods):
    """Orb strength inside an item, its worth in gold x 10. tool.c: _get_complexity_cost"""
    mods = [m for m in mods if m > 0]
    c = sum(m * (m + 1) * 125 for m in mods)
    return c * 4 if len(mods) >= 3 else c * 2 if len(mods) == 2 else c


def c_round(x): return int(x + 0.5) if x >= 0 else -int(-x + 0.5)


def effectivity(quality, complexity):
    """How well an item works: 1.1 as found, 1.05 cap with silver, 1.2 with gold
    (mine.c), less when worn out. create.c: update_char"""
    if complexity <= 0: return 1.0
    # the server multiplies by 1.2 with 80 bits: a hair less than 6/5, so 5 * 1.2 is cut to 5
    return quality / complexity if (6 * complexity - 1) // 5 > quality else 1.2


def effective(value, eff):
    """A mod after the item's effectivity (0..1.2). create.c: update_char"""
    return c_round(value * eff)


def best_mod(level, count, arch, vmax=None):
    """Highest equal value for an item with count mods that this level may wear.
    Orbs stop at 20 unless there is no limit (base.c: enchant_item)."""
    best = 0
    for v in range(1, min(vmax or PLUS_MAX, PLUS_MAX if arch else 9) + 1):
        if item_min_level([v] * count) <= level: best = v
    return best


# special_item.c: the mod combinations an item can be created with
COMBOS = """wis int agi str hp mana endurance dagger staff sword twohand
attack parry warcry tactics surround speedskill barter perception stealth bless heal freeze magicshield
lightning fire regenerate meditate immunity duration rage pulse""".split()
COMBOS += """stealth+endurance perception+int heal+regenerate mana+duration attack+parry lightning+magicshield
attack+rage attack+sword parry+sword attack+twohand parry+twohand attack+tactics parry+tactics
lightning+fire+bless magicshield+freeze+heal attack+parry+immunity lightning+magicshield+immunity
attack+parry+tactics attack+parry+rage lightning+magicshield+duration hp+endurance+mana wis+int str+agi
stealth+speedskill int+lightning str+attack agi+speedskill magicshield+hp mana+int+wis speedskill+endurance
freeze+duration attack+parry+surround agi+str+speedskill lightning+magicshield+bless fire+magicshield+bless
sword+surround+speedskill twohand+surround+speedskill freeze+lightning+duration wis+int+perception
agi+str+attack warcry+endurance+surround hp+immunity hp+immunity+magicshield mana+lightning
mana+lightning+immunity int+wis+barter int+agi+perception lightning+attack sword+freeze
sword+freeze+lightning twohand+freeze twohand+freeze+lightning regenerate+meditate freeze+warcry
tactics+barter dagger+magicshield+immunity int+fire dagger+immunity tactics+warcry attack+str+rage
freeze+bless stealth+lightning tactics+mana int+agi lightning+magicshield+int fire+lightning parry+str
sword+attack+parry fire+magicshield+immunity hp+immunity+int parry+hp hp+mana""".split()
COMBOS = list(dict.fromkeys(tuple(sorted(V[s] for s in c.split('+'))) for c in COMBOS))

# Worn slots that can carry mods. Left hand is torches only: orbs refuse it
# (base.c: enchant_item) and no shield exists in zones/.
DROP_SLOTS = ('right ring', 'left ring', 'earrings', 'belt', 'neck', 'feet')  # tool.c: create_special_item makes only these
WELD_SLOTS = ('head', 'body', 'arms', 'legs', 'right hand')  # get mods by the shrine of welding (random.c)

# Armor value, speed (V_ARMOR and V_SPEED points; 20 armor = 1 shown), zones/generic/*.itm.
# Plate q3: helmet, armor, sleeves, leggings; earrings, belt and boots are the same for all.
ARMOR = {'cloth': (386, 0), 'light': (560, -4), 'plate': (649, -93)}
# Weapons, zones/generic/weapons.itm and src/weaponrule.c: 10 points per tier, mithril (quality 3) 4 more, by kind:
WEAPON = {'dagger': -3, 'staff': -2, 'sword': 0, 'twohand': 3}
WEAPON_POINT = 20  # V_WEAPON units per point
BEST = 'best'  # fixed[V['weapon']]: the best weapon the raised skill allows, as finals() works it out
WEAPON_CLASS = {'staff': ('mage',), 'sword': ('warrior', 'seyan'), 'twohand': ('warrior', 'seyan')}


def weapon_tier(raised):
    """Tier 1 needs the weapon skill at 1, tier 2 at 10, tier 10 at 90 (raised, without mods)."""
    return min(10, raised // 10 + 1)


def held_weapon(weapon, raised, final=0):
    """V_WEAPON of the best mithril weapon for this skill; of bare hands, by their final value."""
    if weapon == 'hand': return max(0, min(90, final // 2)) * WEAPON_POINT
    return (10 * weapon_tier(raised) + 4 + WEAPON[weapon]) * WEAPON_POINT


# ----- finals (create.c update_char) -----
def tactics_bonus(f): return f * 15 // 100


def tactical(v):
    """Does Tactics add to this skill?"""
    return (FIRST_SKILL <= v < V['demon'] or v in (V['whirlwind'], V['charge'], V['banner'], V['pulse'])) and v not in (V['tactics'], V['bless'], V['magicshield'])


def finals(cls, r, gear=None, bless=0, level=1, weapon=None, fixed=None):
    """All final values. r, gear: {index: value}; gear already after effectivity;
    bless = what the Bless spell adds to each attribute; weapon = weapon skill in
    use; fixed: {index: mod} for armor, weapon, offense, defense, speed (weapon
    BEST: the best one the raised weapon skill allows)."""
    gear, fixed = gear or {}, dict(fixed or {})
    best = fixed.get(V['weapon']) == BEST
    if best: del fixed[V['weapon']]
    f = {}
    mage = cls == 'mage'
    for n in sorted(SKILL):
        if n in (V['demon'], V['cold']): continue
        bases, _, _ = SKILL[n]
        rn = r.get(n, 0)
        base = int((f[bases[0]] + f[bases[1]] + f[bases[2]]) / 5) if bases else 0
        m, b = gear.get(n, 0) + fixed.get(n, 0), 0
        if _W <= n <= _S:
            if mage: b = bless
            else: m += bless
        if n >= FIRST_SKILL and not rn:
            f[n] = 0
            continue
        if n <= _S or n >= FIRST_SKILL: m, b = min(rn // 2, m), min(rn // 2, b)
        if n >= FIRST_SKILL: base = min(base, max(15, 2 * rn))
        f[n] = base + rn + m + b
        if n == 0 and f[n] < 0: f[n] = 1
        elif n <= _S and f[n] < 0: f[n] = 0
    if r.get(V['tactics']):
        t = tactics_bonus(f[V['tactics']])
        for n in SKILL:
            if tactical(n) and r.get(n): f[n] += t
    if r.get(V['speedskill']): f[V['speed']] += int(f[V['speedskill']] / 2)
    # balance.c
    fight = f.get(V[weapon] if weapon else V['hand'], 0)
    if cls in CLASSES and weapon in (None, 'hand'):  # unarmed_skill(): players have no skill for it, only monsters
        fight = 1 + min(15, int((f[_A] + 2 * f[_S]) / 5)) + (tactics_bonus(f[V['tactics']]) if r.get(V['tactics']) else 0)
        f[V['weapon']] += held_weapon('hand', 0, fight)
        best = False
    avg = sum(f.get(V[s], 0) for s in ('bless', 'heal', 'freeze', 'magicshield', 'lightning', 'fire')) / 6.0
    if r.get(V['attack']): off = fight + 2 * f[V['attack']]
    else: off = max(0, int(fight + avg * 2 - level * 3 - 20))
    if r.get(V['parry']): dfn = fight + 2 * f[V['parry']]
    elif r.get(V['magicshield']): dfn = fight + 2 * f[V['magicshield']] - min(10, level // 2)
    else: dfn = int(fight + avg * 2)
    f[V['offense']] = off + fixed.get(V['offense'], 0)
    f[V['defense']] = dfn + fixed.get(V['defense'], 0)
    f[V['weapon']] += int(f[_S] * 20 / 8)
    if best: f[V['weapon']] += held_weapon(weapon, r.get(V[weapon], 0), fight)
    return f


def bless_of(cls, r, gear):
    """What Bless adds: cast without the old one running, so it never feeds
    itself. act.c: bless_self (other people can't bless you: do.c do_bless)"""
    if not r.get(V['bless']): return 0
    return finals(cls, r, gear)[V['bless']] // 4
