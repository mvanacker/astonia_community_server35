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


def monsters(file, pattern):
    """{name: finals} of the characters in a zone file whose name matches."""
    out = {}
    for who, b in blocks(file):
        if not re.fullmatch(pattern, who): continue
        r = {V[_ALIAS.get(n.lower(), n.lower())]: int(v) for n, v in re.findall(r'^V_(\w+)=(\d+)', b, re.M) if int(v)}
        level = c.level_of(sum(c.total_cost(v, x) for v, x in r.items())) + 2  # create.c create_char_nr
        f = c.finals('monster', r, dict.fromkeys(_BALANCE, int(level / 3.333333333)), level=level, weapon='hand', fixed=_FIXED)
        out[who] = dict({c.NAME[n]: x for n, x in f.items() if x}, level=level, comment=int(re.search(r'# *lvl (\d+)', b)[1]))
    return out


@lru_cache(None)
def demons():
    """{number: finals}; penterN stands at pentagram level N / 2 (pents.c pent_driver)."""
    return {int(who[6:]): d for nr, name in AREAS.items() for who, d in monsters(f'{ROOT}/zones/{nr}/{name}.chr', r'penter\d+').items()}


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
