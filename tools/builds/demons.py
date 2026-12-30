"""The demons of the pentagram areas as the server makes them, read from zones/4, 7 and 9."""

import re
from functools import lru_cache

import character as c
import combat
from pentmap import AREAS, ROOT, blocks

V = c.V
_ALIAS = dict(c.ALIAS, percept='perception')
# what "balanced" adds, zones/generic/spells.itm *_balance
_BALANCE = [V[s] for s in 'wis int agi str hand dagger staff sword twohand attack parry lightning fire magicshield immunity perception tactics bless'.split()]
_FIXED = {V['armor']: 440, V['weapon']: 446, V['defense']: -9}  # armor_spell_med, weapon_spell_med


def monsters(file, pattern, kind=0):
    """{name: finals} of the characters in a zone file whose name matches; kind: earth demons made into one of kinds()."""
    out = {}
    for who, b in blocks(file):
        if not re.fullmatch(pattern, who): continue
        r = {V[_ALIAS.get(n.lower(), n.lower())]: int(v) for n, v in re.findall(r'^V_(\w+)=(\d+)', b, re.M) if int(v)}
        level = c.level_of(sum(c.total_cost(v, x) for v, x in r.items())) + 2  # create.c create_char_nr
        r, weapon, speed = _changed(r, kind)
        fixed = dict(_FIXED)
        fixed[V['weapon']] += weapon
        if speed: fixed[V['speed']] = fixed.get(V['speed'], 0) + speed
        f = c.finals('monster', r, dict.fromkeys(_BALANCE, int(level / 3.333333333)), level=level, weapon='hand', fixed=fixed)
        out[who] = dict({'mana': 0, 'offense': 0, 'weapon': 0}, **{c.NAME[n]: x for n, x in f.items() if x}, kind=kind, level=level, comment=int(re.search(r'# *lvl (\d+)', b)[1]))
    return out


@lru_cache(None)
def kinds():
    """The tables of src/demonkind.c: rules [(sprite, hp, mana, weapon, speed, attack, worth)], 0 is 3.5's demon, 1 small,
    2 big, 3 caster; groups [(weight, [kinds])]; the header's #defines."""
    text, head = (open(f'{ROOT}/src/demonkind.{x}').read() for x in 'ch')
    text = text.replace('DEMON_SPRITE', '27')
    rules = [tuple(map(int, m.split(','))) for m in re.findall(r'^    \{(-?\d+(?:, -?\d+){6})\}', text, re.M)]
    names = {'NONE': 0, 'SMALL': 1, 'BIG': 2, 'CASTER': 3}
    groups = [(int(w), [names[x] for x in re.findall(r'DEMONKIND_(\w+)', k) if x != 'NONE']) for w, k in re.findall(r'^    \{(\d+), \{(DEMONKIND[^}]*)\}\}', text, re.M)]
    return rules, groups, {n: int(v) for n, v in re.findall(r'^#define (\w+) (\d+)\b', head, re.M)}


def smash_raw(weapon, level):
    """demonkind.c demonkind_smash, in hp before armor, average roll"""
    return combat.melee_hit_raw(weapon, 10, 0) / 1000 * (250 + level * 2) / 100


def worth(kind, score):
    """demonkind.c demonkind_worth"""
    return max(1, (score * kinds()[0][kind][6] + 50) // 100) if kind and score > 0 else score


def _changed(r, kind):
    """demonkind.c demonkind_values on the raised values; what is no skill (weapon, speed) comes back apart"""
    if not kind: return r, 0, 0
    _, hp, mana, weapon, speed, attack, _ = kinds()[0][kind]
    r = dict(r)
    per = lambda n, p: (r.get(n, 0) * p + 50) // 100
    r[V['hp']], r[V['mana']], r[V['attack']], r[V['speedskill']] = max(3, per(V['hp'], hp)), per(V['mana'], mana), per(V['attack'], attack), 0
    if not mana: r[V['fire']] = 0
    return {n: v for n, v in r.items() if v}, weapon, speed


@lru_cache(None)
def demons(kind=0):
    """{number: finals}; penterN stands at pentagram level N / 2 (pents.c pent_driver)."""
    return {int(who[6:]): d for nr, name in AREAS.items() for who, d in monsters(f'{ROOT}/zones/{nr}/{name}.chr', r'penter\d+', kind).items()}


def of_level(level): return next(d for d in demons().values() if d['level'] == level)


def need_immunity(level):
    """Immunity from which this demon's spells no longer matter ("immune"). Fire demons: a fireball takes less than
    1 hp through plate or not cast at all (drvlib.c: only from 1 point of damage before armor); ice demons: Freeze
    and Warcry fail (51 under), what is left of Lightning is about 2 hp a flash."""
    d = of_level(level)
    if d.get('freeze'): return max(d['freeze'], d['warcry']) + 51
    n = 0
    while combat.fireball_raw(d['fire'], n) >= 1000 and combat.fireball_hit(d['fire'], n, 649) >= 1: n += 1
    return n
