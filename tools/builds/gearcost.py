#!/usr/bin/env python3
"""Hours of penting for a full set of the best gear a level can wear. See docs/skill-limit.md.

    python gearcost.py                  # today's magic stones, and those of 100 + level of the demon
    python gearcost.py --stone 100,2    # another rule: 100 + 2 x level
    python gearcost.py --share 0.7      # gear at 70% of the best +, the "typical" of builds.py
    python gearcost.py --essence 2      # demon lords with twice the essences

The cheapest way is always the same: orbs on items with one stat, two force welds (src/gearrule.c) at some +, and orbs on
the finished item, which cost four times as much there. Stones and essences come in during the same hours, so the longer of
the two counts. Groups and demons an hour are those of exprate.py (normal player, typical gear), rounded. Left out: the
gold and silver that bring gear from 100% to 120%, orbs from dungeons and chests, and what clans and friends add."""

import argparse
import os

os.environ.setdefault('SKILL_LIMIT', 'none')
import character as c  # noqa: E402
import exprate as e  # noqa: E402

KINDS = ('earth', 'fire', 'ice', 'hell')
STONES = (49.0, 75.0, 99.0, 123.0)  # create.c create_item: average strength in 3.5
CHANCE = (0.07, 0.09, 0.11, 0.13)  # zones/*/*pents.chr rprob: per group of a dense pentagram
LORD_STONES, LORD_ESSENCE = 50, 0.002  # src/mission.h: a stone per so many demons, essences per demon
ENHANCER = 1.25  # the profession at 25 (or a friend's), base.c enchant_item
WELDS = [(3, 1), (6, 2), (9, 3), (12, 5), (15, 8), (18, 12), (20, 16)]  # gearrule.c weld_price
PLACE = {20: (0, 20, 250, 700), 50: (1, 56, 215, 640), 76: (2, 78, 240, 700), 100: (2, 96, 190, 560), 118: (3, 112, 190, 560)}  # level: area, demon, groups, demons an hour


def essences(plus):
    return next((n for p, n in WELDS if plus <= p), plus * (plus + 1) // 26)


def item(plus, weld, stats=3):
    """(strength, essences) for an item with stats stats at +plus, welded at +weld from items with one"""
    return stats * 125 * weld * (weld + 1) + stats * {1: 1, 2: 2, 3: 4}[stats] * 125 * (plus * (plus + 1) - weld * (weld + 1)), (stats - 1) * essences(weld)


def income(level, rule, essence):
    """Strength and essences an hour. rule: None for 3.5's stones, or (a, b) for a + b x level of the demon."""
    kind, demon, groups, demons = PLACE[level]
    stone, lord = (STONES[kind], sum(STONES[:3]) / 3) if rule is None else (rule[0] + rule[1] * demon,) * 2
    return (groups * CHANCE[kind] * stone + demons / LORD_STONES * lord) * ENHANCER, demons * LORD_ESSENCE * essence


def cheapest(level, rule, essence=1.0, share=1.0, slots=11):
    """(hours, +, weld at, strength, essences) of a set"""
    plus = max(1, int(c.best_mod(level, 3, level >= 25) * share + 1e-9))
    a, b = income(level, rule, essence)
    return min((max(slots * s / a, slots * n / b), plus, w, slots * s, slots * n) for w in range(1, plus + 1) for s, n in [item(plus, w)])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--stone', default='100,1')
    ap.add_argument('--share', type=float, default=1.0)
    ap.add_argument('--essence', type=float, default=1.0)
    a = ap.parse_args()
    for name, rule in (("3.5's stones", None), (f'stones of {a.stone.replace(",", " + level x ")}', [float(x) for x in a.stone.split(',')])):
        rows = []
        for level in PLACE:
            s, n = income(level, rule, a.essence)
            h, plus, weld, strength, ess = cheapest(level, rule, a.essence, a.share)
            alone = item(plus, 1)[0]
            rows.append([level, f'{s:,.0f}', f'{n:.1f}', f'+{plus}', f'+{weld}', f'{strength:,.0f}', ess, f'{h:.0f}', f'{h / 11:.0f}', f'{alone:,}', f'{alone / s:.0f}'])
        print(f'\n{name}')
        e.table('level|strength/h|essences/h|best +|weld at|strength a set|essences|hours a set|an item|one item by orbs alone|hours'.split('|'), rows)


if __name__ == '__main__':
    main()
