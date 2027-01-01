#!/usr/bin/env python3
"""Hours of penting for a full set of the best gear a level can wear. See docs/skill-limit.md.

    python gearcost.py                  # 3.5's magic stones, and those of src/nolimit.c
    python gearcost.py --share 0.7      # gear at 70% of the best +, the "typical" of builds.py
    python gearcost.py --essence 2      # demon lords with twice the essences
    python gearcost.py --orb            # an orb of one skill on gear above +1 (docs/skillorbs.md)
    python gearcost.py --kind hell      # every level with the stones of Hell, as if handed down

The cheapest way is always the same: orbs on items with one stat, two force welds (src/gearrule.c) at some +, and orbs on
the finished item, which cost four times as much there. Stones and essences come in during the same hours, so the longer of
the two counts. Groups and demons an hour are those of exprate.py (normal player, typical gear), rounded. "to 120%" are the
hours in the mine for the silver (to 105%) and gold that follow, without Smith or Miner: 5% and 15% of the strength that is
in the items, and "wear of an hour" those for the silver that makes good an hour of penting. Left out: orbs from dungeons and chests, and what clans and friends add."""

import argparse
import os

os.environ.setdefault('SKILL_LIMIT', 'none')
import character as c  # noqa: E402
import exprate as e  # noqa: E402

OLD = {'earth': 49, 'fire': 75, 'ice': 99, 'hell': 123}  # create.c create_item_nr(): average strength in 3.5
NEW = {'earth': (100, 7), 'fire': (250, 39), 'ice': (500, 71), 'hell': (1000, 103)}  # nolimit.c stone_strength(): strength, first demon
CHANCE = {'earth': 0.07, 'fire': 0.09, 'ice': 0.11, 'hell': 0.13}  # zones/*/*pents.chr rprob: per group of a dense pentagram
LORD_STONES, LORD_ESSENCE = 50, 0.002  # src/mission.h: a stone of the area per so many demons, essences per demon
ENHANCER = 1.25  # the profession at 25 (or a friend's), base.c enchant_item
SILVER, GOLD = 3300, 2000  # units an hour in the deepest walls: minerate.py and zones/12, half or more of it from the golems
METAL = 2.5  # src/nolimit.h METAL_PERCENT: strength a unit adds without the limits, 1 in 3.5
WEAR = 500000  # act.c hurt_equipment: each blow or spell takes this part of an item's full strength
ACTS = {20: 1100, 35: 1600, 40: 1700, 50: 1800, 68: 1950, 76: 2200, 100: 2700, 101: 2700, 118: 2450}  # an hour, exprate.py
WELDS = [(3, 1), (6, 2), (9, 3), (12, 5), (15, 8), (18, 12), (20, 16)]  # gearrule.c weld_price
# level: kind of stone, demon, groups and demons an hour
PLACE = {20: ('earth', 20, 250, 700), 35: ('earth', 35, 230, 660), 40: ('fire', 42, 220, 650), 50: ('fire', 56, 215, 640), 68: ('fire', 70, 240, 700),
         76: ('ice', 78, 240, 700), 100: ('ice', 96, 190, 560), 101: ('hell', 103, 150, 450), 118: ('hell', 112, 190, 560)}


def essences(plus):
    return next((n for p, n in WELDS if plus <= p), plus * (plus + 1) // 26)


def item(plus, weld, stats=3):
    """(strength, essences) for an item with stats stats at +plus, welded at +weld from items with one"""
    return stats * 125 * weld * (weld + 1) + stats * {1: 1, 2: 2, 3: 4}[stats] * 125 * (plus * (plus + 1) - weld * (weld + 1)), (stats - 1) * essences(weld)


def stone(kind, demon, new):
    return NEW[kind][0] * (100 + max(0, demon - NEW[kind][1])) // 100 if new else OLD[kind]


def income(level, new, essence=1.0, kind=None):
    """Stones, strength and essences an hour"""
    own, demon, groups, demons = PLACE[level]
    n = groups * CHANCE[own] + demons / LORD_STONES
    return n, n * stone(kind or own, demon, new) * ENHANCER, demons * LORD_ESSENCE * essence


def cheapest(level, new, essence=1.0, share=1.0, kind=None, slots=11):
    """(hours, +, weld at, strength, essences) of a set"""
    plus = max(1, int(c.best_mod(level, 3, level >= 25) * share + 1e-9))
    _, a, b = income(level, new, essence, kind)
    return min((max(slots * s / a, slots * n / b), plus, w, slots * s, slots * n) for w in range(1, plus + 1) for s, n in [item(plus, w)])


def orb_price(plus, stats):
    """gearrule.c orb_price(): strength for one more stat on an item with stats equal ones"""
    return c.item_complexity([plus] * (stats + 1)) - c.item_complexity([plus] * stats) if plus > 1 else 0


def orb_table():
    rows = []
    for plus in (3, 5, 10, 15, 20, 30):
        for stats in (1, 2):
            level = c.item_min_level([plus] * (stats + 1))
            place = max([p for p in PLACE if p <= level] or [min(PLACE)])  # where he hunts, or the nearest the model has
            kind, demon = PLACE[place][:2]
            price, a = orb_price(plus, stats), stone(kind, demon, True) * ENHANCER
            rows.append([f'+{plus}', stats + 1, level, f'{price:,}', f'{price / NEW[kind][0]:,.0f} {kind}', f'{price / a:,.0f}', f'{price / income(place, True)[1]:.1f}', f'{c.item_complexity([plus]) / income(place, True)[1]:.1f} and {essences(plus)}'])
    e.table('all at|stat number|item level|strength|fresh stones, no Enhancer|stones as in the model|hours|a weld instead: hours and essences'.split('|'), rows)


def mine(strength, new=True):
    """Hours for the metal: a weld adds the strength of each item (weld_apply), so all of it stays in the item"""
    return (strength * 0.05 / SILVER + strength * 0.15 / GOLD) / (METAL if new else 1)


def upkeep(level, strength, new=True):
    """Hours in the mine for silver that makes good what an hour of penting wears off"""
    return ACTS[level] * strength / WEAR / SILVER / (METAL if new else 1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--share', type=float, default=1.0)
    ap.add_argument('--essence', type=float, default=1.0)
    ap.add_argument('--kind', choices=list(NEW))
    ap.add_argument('--orb', action='store_true')
    a = ap.parse_args()
    if a.orb: return orb_table()
    for name, new in (("3.5's stones", 0), ('stones of src/nolimit.c', 1)):
        rows = []
        for level in PLACE:
            n, s, ess = income(level, new, a.essence, a.kind)
            h, plus, weld, strength, need = cheapest(level, new, a.essence, a.share, a.kind)
            alone = item(plus, 1)[0]
            rows.append([level, a.kind or PLACE[level][0], f'{n:.0f}', f'{s:,.0f}', f'{ess:.1f}', f'+{plus}', f'+{weld}', f'{strength:,.0f}', need, f'{h:.0f}', f'{h / 11:.0f}', f'{11 * alone / s:.0f}', f'{alone / s:.0f}', f'{mine(strength, new):.0f}', f'{upkeep(level, strength, new):.1f}'])
        print(f'\n{name}')
        e.table('level|stones|an hour|strength/h|essences/h|best +|weld at|strength a set|essences|hours a set|an item|a set by orbs alone|an item|to 120%|wear of an hour'.split('|'), rows)


if __name__ == '__main__':
    main()
