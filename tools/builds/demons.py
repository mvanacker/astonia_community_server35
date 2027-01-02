"""The demons of the pentagram areas as the server makes them, read from zones/4, 7, 9 and 27."""

import re
from functools import lru_cache

import character as c
import combat
from pentmap import AREAS, ROOT, blocks

V = c.V
_ALIAS = dict(c.ALIAS, percept='perception')
# what "balanced" adds, zones/generic/spells.itm *_balance
_BALANCE = [V[s] for s in 'wis int agi str hand dagger staff sword twohand attack parry lightning fire magicshield immunity perception tactics bless'.split()]
CASTER, ICE = 3, 4
_FIXED = {V['armor']: 440, V['weapon']: 446, V['defense']: -9}  # armor_spell_med, weapon_spell_med


@lru_cache(None)
def strength():
    """What the demons of Hell have beyond their raised skills, zones/27/hell_strength.itm: {name: {value: mod}}"""
    return {who: {V[_ALIAS.get(n.lower(), n.lower())]: int(v) for n, v in re.findall(r'^mod_index=V_(\w+)\s+mod_value=(-?\d+)', b, re.M)}
            for who, b in blocks(f'{ROOT}/zones/27/hell_strength.itm')}


def monsters(file, pattern, kind=0):
    """{name: finals} of the characters in a zone file whose name matches; kind: made into one of kinds()."""
    out = {}
    for who, b in blocks(file):
        if not re.fullmatch(pattern, who): continue
        r = {V[_ALIAS.get(n.lower(), n.lower())]: int(v) for n, v in re.findall(r'^V_(\w+)=(\d+)', b, re.M) if int(v)}
        level = c.level_of(sum(c.total_cost(v, x) for v, x in r.items())) + 2  # create.c create_char_nr
        is_kind = ICE if kind == CASTER and not r.get(V['fire']) else kind  # demonkind_hook.c demonkind_make
        r, armor, weapon, speed = _changed(r, is_kind)
        fixed = dict(_FIXED)
        fixed[V['weapon']] += weapon
        fixed[V['armor']] += armor
        if speed: fixed[V['speed']] = fixed.get(V['speed'], 0) + speed
        f = c.finals('monster', r, dict.fromkeys(_BALANCE, int(level / 3.333333333)), level=level, weapon='hand', fixed=fixed)
        for name in re.findall(r'^spell=(hell_strength_\d+)', b, re.M):
            for n, v in strength()[name].items(): f[n] += v
        out[who] = dict({'mana': 0, 'offense': 0, 'weapon': 0, 'armor': 0, 'speed': 0}, **{c.NAME[n]: x for n, x in f.items() if x}, kind=is_kind, level=level, comment=int(re.search(r'# *lvl (\d+)', b)[1]))
    return out


@lru_cache(None)
def kinds():
    """The tables of src/demonkind.c: rules [(sprite, hp, mana, armor, weapon, speed, attack, worth)], 0 is 3.5's demon, 1 small,
    2 big, 3 caster, 4 caster of the ice; groups [(weight, [kinds])]; the header's #defines."""
    text, head = (open(f'{ROOT}/src/demonkind.{x}').read() for x in 'ch')
    text = text.replace('DEMON_SPRITE', '27')
    rules = [tuple(map(int, m.split(','))) for m in re.findall(r'^    \{(-?\d+(?:, -?\d+){7})\}', text, re.M)]
    names = {'NONE': 0, 'SMALL': 1, 'BIG': 2, 'CASTER': 3, 'ICE': 4}
    groups = [(int(w), [names[x] for x in re.findall(r'DEMONKIND_(\w+)', k) if x != 'NONE']) for w, k in re.findall(r'^    \{(\d+), \{(DEMONKIND[^}]*)\}\}', text, re.M)]
    return rules, groups, {n: int(v) for n, v in re.findall(r'^#define (\w+) (\d+)\b', head, re.M)}


def smash_raw(weapon, level):
    """demonkind.c demonkind_smash, in hp before armor, average roll"""
    return combat.melee_hit_raw(weapon, 10, 0) / 1000 * (250 + level * 2) / 100


def kill_exp(kind, level, killer):
    """demonkind.c demonkind_exp: Astonia 3's kill exp times what the kind is worth"""
    diff = killer - level
    if diff > 5: return 0
    per = 100 if diff < -4 else (95, 90, 85, 80, 75, 70, 65, 60, 40, 20)[diff + 4]
    return max(1, ((level * per + 99) // 100 * kinds()[0][kind][7] + 50) // 100)


def _changed(r, kind):
    """demonkind.c demonkind_values on the raised values; what is no skill (armor, weapon, speed) comes back apart"""
    if not kind: return r, 0, 0, 0
    _, hp, mana, armor, weapon, speed, attack, _ = kinds()[0][kind]
    r = dict(r)
    per = lambda n, p: (r.get(n, 0) * p + 50) // 100
    r[V['hp']], r[V['mana']], r[V['attack']], r[V['speedskill']] = max(3, per(V['hp'], hp)), per(V['mana'], mana), per(V['attack'], attack), r.get(V['speedskill'], 0) if kind == ICE else 0
    if not mana: r[V['fire']] = 0
    return {n: v for n, v in r.items() if v}, armor, weapon, speed


@lru_cache(None)
def demons(kind=0):
    """{number: finals}; penterN stands at pentagram level N / 2 (pents.c pent_driver)."""
    return {int(who[6:]): d for nr, name in AREAS.items() for who, d in monsters(f'{ROOT}/zones/{nr}/{name}.chr', r'penter\d+', kind).items()}


def of_level(level, kind=0): return next(d for d in demons(kind).values() if d['level'] == level)


def need_immunity(level):
    """Immunity from which this demon's spells no longer matter ("immune"). Fire demons: a fireball takes less than
    1 hp through plate or not cast at all (drvlib.c: only from 1 point of damage before armor); ice demons: Freeze
    and Warcry fail (51 under), what is left of Lightning is about 2 hp a flash."""
    d = of_level(level)
    if d.get('freeze'): return max(d['freeze'], d.get('warcry', 0)) + 51
    n = 0
    while combat.fireball_raw(d['fire'], n) >= 1000 and combat.fireball_hit(d['fire'], n, 649) >= 1: n += 1
    return n
