# No limit on skills and items

Astonia 3.5 stops raised skills at 100, which everything that matters reaches around level 76, and items at +20. After that nobody gets better. Astonia 3 raised the limit for a price. The user (2027-01-01) wants neither: no limit, no gold for it, the game balanced without.

**Off by default.** `no_skill_limit=1` in a config file or `AS35_NO_SKILL_LIMIT=1` switches it on, the same for every area server. A god can switch one area server until it stops: `/nolimit on`, `/nolimit off`. Skills and items beyond the limits stay as they are when it is switched off again, they only can't go further.

## What changes

| | With the limits (3.5) | Without |
|---|---|---|
| Raised skills, arch | 100 | as far as the exp goes |
| Before arch, professions | 50; 25, arch 50 | the same |
| Price of a point | (raised - start + 6)^3 x factor / 10 | the same |
| + on an item | 20 | as far as its level goes (at most level 200) |
| Level an item asks for | +20 at level 63 | the table goes on by 10 levels for each 3: +24 at 76, +30 at 96, +36 at 116 |
| Difference between two skills | counts as it is | counts in proportion once their average is above 250, offense and defense above 750 |
| Force weld above +20 | none there | n x (n + 1) / 26 essences for +n |
| Stones, orbs, items | strength and complexity | a strength only, and an item has a condition |
| `MISSION_EXP_WORTH` | 16 | @WORTH@ (docs/missions.md) |

Every number is in `src/nolimit.h`, except the two that stand beside the numbers they go with (`WELD_PARTS` in `src/gearrule.h`, `MISSION_EXP_WORTH_NOLIMIT` in `src/mission.h`).

### Why differences count in proportion

Exp for a level grows with its fourth power and the price of a point with the third, so raised skills grow evenly with the level, and so does gear. Everybody is twice as strong at 100 as at 50, and so is every difference: what one item, one level or one better choice is worth in points. But 3.5's table for hits and resists ends 62 points from even. So without a correction the same advantage decides more and more, until all fights between builds are 90% or 10%.

`skill_difference()` is the one rule for it: up to an average of 250 (750 for offense and defense, which are made of three skills) a difference counts as it is, above it is scaled down to what it would be there. 250 is what the best builds have at level 50. So nothing changes below about level 50, and above it a fight at 100 is a fight at 50 with larger numbers. It is used for hits, spells against Immunity, Freeze, Warcry and Pulse.

What one item (of eleven) more is worth between two attack/parry warriors, from `tools/builds`:

| Level | Chance to hit, even | One item more | The other needs so much longer to kill: one item | typical against the best gear | only dropped gear against the best |
|---|---|---|---|---|---|
| 50 | 49% | 60% | 1.6 | 1.6 | 2.4 |
| 100, as they are | 49% | 63% | 1.8 | 2.0 | 5.5 |
| 100, in proportion | 49% | 61% | 1.7 | 1.7 | 3.1 |
| 118, as they are | 49% | 64% | 1.9 | 2.1 | 9.9 |
| 118, in proportion | 49% | 61% | 1.7 | 1.7 | 3.3 |

Speed, Magic Shield, Bless, Tactics, Duration, regeneration and hp grow with the level like the damage they answer, and the strength of Freeze and Warcry follows the difference, so none of them got a correction of its own.

## Builds

The most a build reaches just before the next level, in the best gear, from `SKILL_LIMIT=none python tools/builds/builds.py best`. With the limit nothing moves from 84 on.

| Goal | 24 | 50 | 76 | 84 | 92 | 100 | 108 | 118 |
|---|---|---|---|---|---|---|---|---|
| Warrior and Seyan'Du: offense and defense | 294 | 612 | 929 | 1,023 | 1,116 | 1,208 | 1,297 | 1,411 |
| Warrior: offense and 3 x Immunity | 291 | 600 | 913 | 1,008 | 1,095 | 1,178 | 1,263 | 1,380 |
| Warrior: one skill (Warcry, Parry) | 118 | 246 | 373 | 412 | 451 | 490 | 528 | 573 |
| Warrior: Rage | - | 234 | 356 | 393 | 430 | 468 | 505 | 552 |
| Mage: one spell | 121 | 252 | 383 | 423 | 463 | 503 | 543 | 593 |
| Mage: Lightning and Freeze, or Fire and Magic Shield | 109 | 225 | 341 | 377 | 412 | 448 | 483 | 527 |
| Mage: Lightning, Immunity and Magic Shield | 99 | 206 | 311 | 344 | 377 | 409 | 442 | 479 |
| Mage: Stealth, Perception | 120 | 251 | 380 | 420 | 460 | 497 | 535 | 583 |
| Seyan'Du: Lightning and Freeze | 107 | 222 | 337 | 371 | 405 | 439 | 472 | 513 |
| Seyan'Du: Lightning and offense | 120 | 250 | 378 | 418 | 455 | 492 | 529 | 574 |
| hp, warrior | 75 | 174 | 249 | 271 | 295 | 318 | 340 | 369 |

Attack/parry warriors end at 826 with the limit, a spell at 270 to 275.

**Who wins: open.** The duel searches wait for the new rules of lightning balls and frostbolts. What the calculator says about a mage of one spell, and doesn't depend on them:

| Fireballs to kill (the same level, hp of the level + 11) | 50 | 76 | 100 | 118 |
|---|---|---|---|---|
| Attack/parry warrior, with the limit | 8 | 10 | 13 | 15 |
| the same without | 8 | 8 | 9 | 9 |
| Attack/Immunity warrior, with the limit | 9 | 40 | 55 | 64 |
| the same without | 8 | 9 | 9 | 9 |

So the limit is what makes Immunity as a second skill stop fire today: fire ends at 270, and Immunity catches up. Without it, half of a build's points in Immunity is again not enough against all points in one spell, as at level 50 today. Only somebody with as much Immunity as the mage has Fire resists him. Whether that is good depends on how such a mage does otherwise: he has next to no hp, mana or defense.

## Gear

How much of the strongest goal comes from gear, in the best gear, in typical gear (70%) and in gear as it drops in the model:

| Level | The best | Typical | Dropped | The best with +20 as the end | Typical with +20 as the end |
|---|---|---|---|---|---|
| 50 | 33% | 31% | 24% | 33% | 31% |
| 76 | 33% | 30% | 24% | 33% | 30% |
| 100 | 33% | 30% | 24% | 32% | 29% |
| 118 | 33% | 31% | 23% | 32% | 29% |
| 150 | 33% | 30% | 23% | 31% | 26% |

Warrior, offense and defense. The others are within a few points (Lightning and Freeze 33 / 32 / 23%, one skill 33 / 33 / 27 to 30%, offense and Immunity 33 / 29 / 20%), and for none does the share fall before level 150, which is as far as was looked. It can't be more than a third: gear adds at most half of what is raised. With +20 as the end it falls slowly, as three stats on an item pass +20 from level 103 on. That is why the end is lifted.

"Dropped" in the model is as good as the level can wear. **Real drops are +1** whatever the monster (`enchant_new()` in `src/tool.c`, where the strength of a drop was never finished), so everything above +1 is made with orbs. See "Open".

## Stones, orbs and condition

The user (2027-01-01): complexity goes, stones start at 100, with large jumps between the kinds and a small rise within them.

- **Stones**: earth 100, fire 250, ice 500, Hell 1,000, and 1% of it more for each level of the demon above the first of the kind (7, 39, 71, 103). No chance in it: earth 100 to 131, fire 250 to 327, ice 500 to 655, Hell 1,000 to 1,150. A lord's stones have his level. Stones no demon had (chests, staff) are like those of the first. As ingredients of potions they are what they were.
- **An orb used with an empty hand** asks, and used again takes every stone of the backpack. So it doesn't matter that stones of different demons differ.
- **Orbs** show their strength. **Items** show their condition, up to 120%.
- **Inside** nothing of the effect, wear or metal changes for an average item: 100% is what its bonuses cost. Only a welded item has a lower number in it, because a weld makes three bonuses from the strength of three single ones. That number (the old field) stays, out of sight, or a welded item would show 25%.

What was there before the switch keeps its worth, and the better reading counts:

| | Becomes |
|---|---|
| A stone | the highest of its strength, its complexity and a new one of its kind |
| An orb | the higher of strength and complexity |
| An item with more complexity than its bonuses cost | measured by what they cost, so in better condition |
| An item with unusually little complexity (good orbs, welds) | keeps it, and with it the advantage: cheaper to bring to 120% |

Stones and orbs are converted when they are loaded with their owner (`update_fix_item()`), items need nothing.

### What a set costs

Eleven items with three equal bonuses, the highest the level can wear, for one character who pents alone with the demon lords in between; made the cheapest way: orbs on single stats, two welds, orbs again. `python tools/builds/gearcost.py`:

| Level | Stones | Strength an hour | Best + | Hours for a set, 3.5's stones | Hours for a set now | One item | 120% with silver and gold |
|---|---|---|---|---|---|---|---|
| 20 | earth | 4,400 | +4 | 43 | 31 | 3 | 7 |
| 35 | earth | 4,700 | +7 | 129 | 50 | 5 | 21 |
| 40 | fire | 10,500 | +8 | 97 | 51 | 5 | 45 |
| 50 | fire | 11,700 | +10 | 151 | 60 | 5 | 63 |
| 68 | fire | 14,600 | +13 | 225 | 79 | 7 | 97 |
| 76 | ice | 27,000 | +15 | 198 | 79 | 7 | 183 |
| 100 | ice | 25,100 | +19 | 395 | 157 | 14 | 331 |
| 101 | Hell | 35,600 | +19 | 391 | 122 | 11 | 391 |
| 118 | Hell | 48,900 | +22 | 378 | 131 | 12 | 579 |

- Typical gear (70%) takes about half: 47 hours at 76, 75 at 100, 59 at 118.
- **An account with alts**: what is welded is bound to the account, so characters of one class at 84, 92 and 100 wear the same set, and all of them find stones and essences. Three who pent as much as one alone need a third of the hours each.
- **Essences** limit a set as much as stones do: 1.1 to 1.4 an hour. With three times as many a set would take 28 to 52 hours at 40 to 76 and 81 to 93 at 100 to 118. Still stronger stones would save little.
- **Strong stones handed down**: with stones of Hell a set for level 20 takes 16 hours instead of 31, for 50 34 instead of 60, because the essences stay. By orbs alone a set for level 20 is 8 hours instead of 69. Enhanced gear is bound, so others can only be sold the stones: one of Hell is worth ten of earth in an orb, and earth stones sell only to who has no better ones and to alchemists.
- **Silver and gold** are now the largest part. They go by the strength in an item, and that grew with the stones: 5% of it in silver up to 105%, another 15% in gold up to 120%. See "Open".

## Places that knew the limits

Changed: raising (`src/skill.c`), class picks, the professor in Cameron, the shrine of vitality, orbs and the level of items (`src/tool.c`, `src/base.c`, `src/gearrule.c`), welds, names of items ("Mythical" above +20, `src/special_item.c`), all tools in `tools/builds` and `tools/meta`.

Left as they are: the Gatekeeper and his trial (made for level 50), monsters (their skills are in zones/), the choice between spells of 3.5's autofight, which prefers some too much above 166, and the lowest level of an item, a byte, which is why items end at level 200.

### For the clients

- `EXT_SV_LIMITS` (docs/protocol.md) says how far skills and items go. The Unreal client has the 100 in `FAstoniaConnection::RaiseLimit()` (`AstoniaConnection.cpp`) and must take it from there, 0 being no end. The community client asks the server when raising.
- The look text of a stone or orb is now one line, `Strength: 500`, and of an item `Condition: 104%`, in place of the heading "Magical Structure:" with "Strength, Complexity, Quality, Effectivity" below it. `AstoniaInterface.cpp` has that heading in its list. Nothing else in either client reads these words.
- Item names may start with "Mythical".

## Tests

`tests/unit/nolimit_test.c` (limits, level table, differences, stones), `tests/unit/economy_test.c` (old and new stones and orbs, what an item shows, 35% for hardcore), the calculator and the duel engine against the C code with and without the limits (`tests/unit/run.sh`), `no_limit()` in `tests/smoke/smoke_test.py`.
