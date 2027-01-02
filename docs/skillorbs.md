# Orbs of one skill

"Orb of Parry", "Orb of Strength" and so on, after version 3's: each puts one **new** stat on an item, at +1. It never raises a stat that is there; that is what the Orbs of Enhancement do. Meant for the one item that can hardly be found with the stat somebody needs, so they are very rare. Only the bosses and elites of random dungeons have them (docs/random-dungeons.md), once in 100 runs, half of them from the boss; what follows about demon lords holds with the old dungeons (`new_dungeons 0`). They cost nothing to use and can be traded until then.

Code: `src/skillorb.c` (the orbs, what the player sees), `orb_check()` and `orb_apply()` in `src/gearrule.c` (what an item can take), `LORD_ORB_*` in `src/mission.h` (how often), `zones/generic/skillorb.itm` (picture and item ID). Before this, 3.5 had only empty `create_orb()` functions left; they are gone, and with them the line that made torches give orbs.

## Using one

Like an Orb of Enhancement: take the item on the cursor and use it on the orb in the backpack.

1. The first use changes nothing. It says what the item would have, for which level (and whether only for arches), and that it will be bound to the account (docs/binding.md).
2. The same item on the same orb again, within 30 seconds (`SKILLORB_TIME`), does it. A click less than a second after the first doesn't count, so a double click can't use it up.

What was shown holds for exactly this orb and this item: another item, another orb of the same kind, a change to the item or a refusal in between, and it is shown anew. Everything is done in one tick for one character, so there is no half of it in a save.

| Refused, and the orb stays | |
|---|---|
| the item has the stat already | an Orb of Enhancement raises it |
| a stat above +1 | all stats first, then enhancing |
| three stats, or no room | |
| a combination that `src/special_item.c` doesn't know | also a weapon skill on another kind of weapon |
| what normal orbs refuse | things not worn, that resist magic (`IF_NOENHANCE`, also everything borrowed from a clan armory), for the left hand |
| what welds refuse | quest and labyrinth items, things with a purpose, bound to one character or to another account |

The item asks for the level and class it always would with these stats.

**Only while no stat is above +1** (the user's rule, 2027-01-01, `GEAR_TOO_STRONG`): so the orb is for blank items and for freshly found +1 ones, and the stats are complete before the enhancing starts. An Orb of Enhancement raises all stats of the item by one and asks twice the price with two stats and four times with three. Without this rule somebody could bring one stat to +20, add the next and raise that one at the price of a single one, since stats at +20 no longer count: a quarter of the price for three stats. Force welds stay the way to add a stat to strong gear (docs/forceweld.md).

The item gains the worth of a +1 alone (27.5G), nothing for the second or third stat, so nobody earns gold this way.

## Which there are

30, each as likely as the others. Every stat that can stand alone on an item (`src/special_item.c`) except three. Counted in the tools' builds: 50 from `tools/meta/mixes` (the best duel builds, levels 5 to 160, by what they have on their items), and 499 from `tools/builds/pent_builds.json` (104 warriors and 395 mages for penting), which say what a build needs, not on which item.

| Orb | Duel builds of 50 | | Orb | Duel builds of 50 |
|---|---|---|---|---|
| Hitpoints, Intuition, Immunity | 50 each | | Fire | 11 |
| Strength | 47 | | Speed Skill | 9 |
| Agility | 42 | | Dagger | 8 |
| Mana | 40 | | Warcry | 7 |
| Wisdom | 38 | | Rage | 6 |
| Lightning | 37 | | Stealth | 5 |
| Attack | 27 | | Sword | 4 |
| Parry | 26 | | Duration | 3 |
| Bless, Magic Shield | 22 each | | Staff | 2 |
| Two-Handed | 21 | | Surround Hit | 0, but all 104 penting warriors |
| Tactics | 17 | | Pulse | 0, but 247 of the 395 penting mages |
| Endurance | 13 | | Meditate | 0, but all penting mages |
| Freeze, Perception | 12 each | | Heal | 0: for parties, which neither tool counts here |

**Left out:** Bartering and Regenerate, in no build at all (`skillorb_stats` in `src/skillorb.c`). Whirlwind, Charge and Battle Standard can't be on items today, so there are no orbs of them; Warcry, Lightning, Fire and Freeze can.

Equal chances mean that a certain orb comes once in 30 finds: who needs a certain one will mostly have to trade for it.

## How often

About one in 40 hours of penting. A lord has one with a chance of (1800 + 9 x his level) in 10 million for each demon of his mission, and 2% less of that for every level he is below the player (`mission_lord_orb()`). After 400 demons that is 7.5% at level 10, 7.9% at 20, 8.6% at 40, 9.4% at 60, 10.1% at 80 and 10.8% at 100.

| Level | Warrior | Mage | Prudent / daring | Farming |
|---|---|---|---|---|
| 10 | 40 h | 36 h | - / 52 to 61 h | 35 to 42 h |
| 20 | 35 h | 40 h | 36 to 39 / 52 to 63 h | 36 to 39 h |
| 40 | 45 h | 35 h | 36 to 38 / 47 to 60 h | 36 to 38 h |
| 60 | 42 h | 34 h | 37 to 40 h / - | 44 to 49 h |
| 80 | 35 h | none found | 35 / 46 h | 41 to 68 h |
| 100 | 51 h | no missions | - / 88 h | 45 h |

From `python tools/builds/exprate.py orbs`: missions of 400 in dense pents and the time the lords take, a model, not played. The first two columns are its normal player in typical gear. Daring ones fight so far above themselves that they kill fewer demons. At 80 the model has only a daring mage, at 100 its mages hunt where the governor has no missions for them (so do daring players at 60). "Farming" is somebody in the best gear who hunts about 10 levels below himself.

- **Per demon, not per lord**, so eight short missions have the chance of one long one and only cost more walks to the governor. Silver missions and missions ended early bring no lord.
- **Weak lords** don't pay: demons far below the player die hardly faster, since the way between the pentagrams takes most of the time, and they have fewer orbs.
- **Parties**: one roll per lord, with the chance and the luck of the player he hunted, in whose share of the body it lies (docs/looting.md). Each demon counts for a party's missions as it does for the exp, 25% more a member in all (docs/groups.md), and a lord comes after each mission, so a member finds orbs as fast as he finishes missions.
- **Fair**: on a track of its own (docs/fair-randomness.md), so never more than twice the average without one. A character's first comes after half the average at the earliest and one and a half at the latest, one on average: with the start other drops have, a new character for each orb would have found them in 0.58 of the time.

Players who don't take missions find none.

## Keeping them

An orb is worth 1G (`SKILLORB_VALUE`), so selling one pays nothing. It is never trash: looting doesn't destroy it, and among the destroyed items that can be brought back it counts as 10,000G, more than nearly everything else (docs/recovery.md). The trash bin takes it, as anything, and gives it back.

Telemetry: `skillorb`, and `orb` in the `lord` line (docs/telemetry.md). Staff: `/create skillorb` makes an Orb of Parry.

Tests: `tests/unit/skillorb_test.c` (the offer, refusals, each kind on a plain ring), `tests/unit/gearrule_test.c`, `tests/unit/mission_test.c` (the chance), `tests/unit/lorddrop_test.c` (average, longest wait and first orb over many lords), `tests/unit/lootshare_test.c` (in a party for the hunted alone), and the smith's part of the smoke test.
