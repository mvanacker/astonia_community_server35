"""The same fight by Astonia 3's formulas (astonia_server_v3: create.c update_char, act.c sub_attack, death.c hurt,
tool.c get_attack_skill, skill.c raise_cost), as averages and kinder to the player than the game: Bless is at its
cap, she never casts Lightning, Freeze, Fire or Heal, each potion (32 hp and 32 mana) is drunk in time and costs none.

    python islena3.py
"""

import random

ATTR = ('wis', 'int', 'agi', 'str')
SPELLS = ('bless', 'heal', 'freeze', 'magicshield', 'flash', 'fire')
WARRIOR = ('tactics', 'armorskill', 'bodycontrol', 'speedskill', 'attack', 'parry', 'weapon')
BASE = dict(weapon=('int', 'agi', 'str'), hand=('agi', 'str', 'str'), armorskill=('agi', 'agi', 'str'), immunity=('int', 'wis', 'str'), speed=('agi', 'agi', 'str'))
BASE.update({s: ('int', 'int', 'wis') for s in SPELLS}, **{s: ('int', 'agi', 'str') for s in WARRIOR if s not in ('weapon', 'armorskill')})
LADDER = ((-146, 10), (-128, 11), (-112, 12), (-96, 13), (-80, 14), (-72, 15), (-64, 16), (-56, 17), (-48, 18), (-40, 19), (-36, 20), (-32, 22), (-28, 24), (-24, 26), (-20, 28), (-18, 30), (-16, 32), (-14, 34), (-12, 36), (-10, 38), (-8, 40),
          (-6, 42), (-4, 44), (-2, 46), (0, 48), (1, 50), (2, 52), (4, 54), (6, 56), (8, 58), (10, 60), (12, 62), (14, 64), (16, 66), (18, 68), (20, 70), (24, 72), (28, 74), (32, 76), (36, 78), (40, 80), (44, 81), (48, 82), (52, 83), (56, 84), (60, 85), (64, 86), (68, 87), (72, 89))
STRIKES = 9  # of a ball thrown past her in her room, each 4 ticks: fight.c ball_past, mean over all pairs of places


def chance(diff):
    """(chance to hit, percent of a hit that armor may stop)"""
    hit = next((c for d, c in LADDER if diff < d), 90)
    return hit / 100, 90 if diff < 14 else max(5, 85 - 5 * next((i for i, d in enumerate((16, 18, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64, 68, 72)) if diff < d), 16))


def cost(v, n, seyan):
    start, c = (10, 3 if v in ('hp', 'mana') else 2) if v in ATTR + ('hp', 'mana') else (1, 1)
    return sum(max(1, (k - start + 6) ** 3 * c * (4 / 30 if seyan else 0.1)) for k in range(start, n))


def finals(r, mods, attr):
    """mods(name, raised) -> what items and Bless add; attr: what a master of light or dark adds to the attributes"""
    f = {a: r[a] + mods(a, r[a]) + attr for a in ATTR}
    for s, b in BASE.items():
        base = int(sum(f[a] for a in b) / 5)
        f[s] = base if s == 'speed' else min(base, max(15, 2 * r[s])) + r[s] + mods(s, r[s]) if r.get(s) else 0
    f['speed'] += f['speedskill'] // 2
    for s in ('hp', 'mana'): f[s] = r.get(s, 0) + mods(s, r.get(s, 0))
    return f


def totals(f, fight, weapon, armor, player=True):
    avg = sum(f[s] for s in SPELLS) / 8
    t = int(f['tactics'] * 0.375)
    f['off'] = fight + 2 * f['attack'] + t if f['attack'] else fight + 2 * avg - f['level']
    f['def'] = fight + 2 * (f['parry'] or f['magicshield'] or avg) + (t if f['parry'] else 0)
    f['wv'] = weapon + f['bodycontrol'] // 4
    f['av'] = armor + (f['bodycontrol'] * 5 if f['bodycontrol'] else avg * 17.5)
    f['imm'] = f['immunity'] + (int((f['tactics'] + 14) * 0.125) if f['tactics'] else 0)
    f['rate'] = 24 / 12 * min(2.0, max(0.2, 0.75 + (f['speed'] // 2 + 40 * player) / 288))  # actions a second
    return f


def islena():
    r = dict({a: 120 for a in ATTR}, hp=120, mana=120, hand=120, attack=120, parry=120, tactics=110, armorskill=110, bodycontrol=90, speedskill=90, immunity=120, bless=120, heal=90, freeze=120, magicshield=120, flash=120, fire=120)
    rings = dict(attack=25, parry=25, immunity=25, tactics=25, bless=25, magicshield=25, flash=25, freeze=25)
    bless = finals(r, lambda s, n: 40 if s in ATTR else rings.get(s, 0), 15)['bless'] // 4
    f = finals(r, lambda s, n: 40 + min(60, bless) if s in ATTR else rings.get(s, 0), 15)
    return totals(dict(f, level=120), f['hand'], 113, 2260, False)


HER = islena()


def blow(a, b):
    """What a swing of a at b does on average."""
    hit, per = chance(a['off'] - b['def'] + 0)
    dam = (a['wv'] + 3.5) / 5
    return hit * max(dam * (1 - per / 100), dam - b['av'] / 100)


def bolt(skill, b):
    dam = 5 * max(0, 1 + (skill - b['imm']) / 20 + skill / 100)
    return max(dam * 0.7, dam - b['av'] / 20 / 10)


def player(cls, r, level, gear=1.0):
    """gear: how much of the cap his items fill"""
    share = 0.725 if cls == 'seyan' else 0.5
    def mods(s, n): return int(n * share * gear) + (int(n * 0.5) if cls != 'warrior' and s in ATTR else 0)
    f = finals(r, mods, 15 if level >= 50 else 0)
    weapon = r['weapon'] // 10 * 10 + 13  # a two-handed weapon of the best kind his skill allows
    armor = r.get('armorskill', 0) // 10 * 200 + 200 + r.get('armorskill', 0) % 10 * 5 if cls != 'mage' else 0
    return totals(dict(f, level=level), f['weapon'], weapon, armor)


def duel(p):
    """(seconds he needs, hp a second he loses, potions he needs). One ball a second thrown past her, the rest of his
    actions on fire or swings and on the shield, which takes two points for each mana"""
    pool = HER['hp'] + HER['magicshield'] + 2 * HER['mana']  # all her mana goes into the shield
    lose, out, mana = blow(HER, p) * HER['rate'], (1e9, 0, 1e9), p['mana']
    strike = 5 * max(0, 1 + (p['flash'] - HER['imm']) / 20 + p['flash'] / 100) / 12
    ball = max(strike * 0.7, strike - HER['av'] / 20 / 120) * STRIKES * (p['flash'] > 0)
    fire = bolt(p['fire'], HER) * (p['fire'] > 0)
    for balls in (0, 0.5, 1):
        for cast in (0, 1):
            other, spend = (fire, 3) if cast else (blow(p, HER), 0)
            free = p['rate'] - balls - (lose * 0.6 / p['magicshield'] if p['magicshield'] else 0)
            free = min(1, free) if cast else free  # fire waits a second too
            harm = ball * balls + other * free
            if free < 0 or harm <= 0: continue
            t = pool / harm
            used, hurt = t * (3 * balls + spend * free), t * lose
            if p['magicshield']: n = max(0, (hurt + 2 * used - p['hp'] - p['magicshield'] - 2 * mana) / 96, (used - mana) / 32)
            else: n = max(0, (hurt - p['hp']) / 32, (used - mana) / 32)
            out = min(out, (t, lose, n), key=lambda x: (x[2], x[0]))
    return out


def best(cls, level, rng, tries=4000, gear=1.0):
    """The cheapest win for the exp of the level: exp moved about for as long as it helps."""
    stats = ATTR + ('hp', 'immunity', 'weapon') + (WARRIOR[:-1] if cls != 'mage' else ()) + (('mana',) + SPELLS if cls != 'warrior' else ())
    seyan, top = cls == 'seyan', 100 if cls == 'seyan' else 115
    price = {(s, n): cost(s, n, seyan) for s in stats for n in range(1, top + 1)}
    start = {s: 10 if s in ATTR + ('hp', 'mana') else 1 for s in stats}
    def spent(r): return sum(price[s, n] for s, n in r.items())
    def value(r): return duel(player(cls, r, level, gear))
    def key(r):
        t, lose, pots = value(r)
        return pots, t * lose
    found = None
    for _ in range(4):
        r, exp = dict(start), level ** 4
        for k in range(tries):
            q = dict(r)
            if k > 200:
                s = rng.choice(stats)
                q[s] = max(start[s], q[s] - rng.choice((1, 3, 10, 40)))
            for s in rng.sample(stats, rng.choice((1, 2, 3))):
                while q[s] < top and spent(q) + price[s, q[s] + 1] - price[s, q[s]] <= exp: q[s] += 1
            if key(q) <= key(r): r = q
        if found is None or key(r) < key(found): found = r
    return found, value(found)


if __name__ == '__main__':
    print('Islena, v3:', {k: round(HER[k]) for k in ('hp', 'magicshield', 'off', 'def', 'wv', 'av', 'imm', 'rate')})
    print('class level gear | seconds to kill her | hp lost a second | potions of 32 | build')
    for cls in ('warrior', 'mage', 'seyan'):
        for gear in (1.0, 0.8, 0.6):
            for level in (65, 70, 75, 80, 85, 90, 100):
                r, (t, lose, pots) = best(cls, level, random.Random(level), 800, gear)
                print(cls, level, gear, '|', round(min(t, 99999)), '|', round(lose, 1), '|', round(min(pots, 99999)), '|', ' '.join(f'{s}={n}' for s, n in r.items() if n > 20), flush=True)
