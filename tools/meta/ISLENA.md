# A player alone against Islena

`islena.c` and `islena.py` let one player fight her as the game does; `islena3.py` does the sum by Astonia 3's formulas. Nothing in the game was changed.

| Question | Command |
|---|---|
| What does the server make of her? | `python tools/meta/islena.py her` |
| Who beats her at which level? | `python tools/meta/islena.py run --seconds 90` (an hour; `--level 75 --class warrior` for less), written to `out/islena.json` |
| And in Astonia 3? | `python tools/meta/islena3.py` |

## How she is modelled

- Values (`zones/11/palace.chr`, `create.c`): level 101, 1000 hitpoints and mana, attack and parry totals 884 and 875, Immunity 303, Lightning 303, Freeze 273, Heal 68, armor 440, weapon 821. Her demon value of 17 does nothing, since she isn't flagged as an earth demon. Her rings add nothing to Bless and Magic Shield, which she hasn't raised: she has neither, nor Fire.
- Behaviour (`palace.c` `palace_islena`, `drvlib.c` `fight_driver_attack_enemy`): she waits until she is struck or frozen, then Freeze, Heal below half, Lightning, Warcry or a blow, by the game's own scores and dice. She is restored in full if she is struck while she has nothing to do; that hardly ever happened. Her Heals, about 15 of 34 points for her 1000 mana, count for a lot against somebody who does little damage.
- Room: 7 by 5 tiles with one corner walled off, no way to keep away from her. Potions work (only areas 13 and 33 forbid them).
- Potions: the big combo potion, 64 points over 8 seconds, drunk when the last one is finished. They don't stack. 39 and a recall fill our pack of 40; Astonia 3's pack of 80 took 79, which the tables show for comparison.
- Lightning Balls: a mage may throw them past her, towards the tile that keeps the ball near her longest within the real walls (`fight.c` `ball_past`; `ball_test.py` runs the same throws through the code of `src/effect.c`: no difference, also with five balls and a Flash at once). In her small room that is about 8 strikes a ball. Since a player's ball flies through monsters, thrown at her it does as much. 3.5 refused a ball while an enemy stood on one of the four tiles straight beside the caster; Astonia 3 had no such rule and ours has none any more.
- Weapons count as in 3.5 here: the Astonia 3 values are for pents only.
- Good player: the best gear the level allows, the best brew (+18 on three skills) and a build and orders bred against her. Ordinary player: gear at 70% of the best mods, the middle one of nine to twelve usual builds, no brew.

## Results

200 fights a row. The fights are so long that luck evens out: nearly every row is 0% or 100%, so what counts is how many potions a win takes. The search looks for the fewest. "No": not within 20 minutes either. Class picks off.

With the limit of 120 (`SKILL_LIMIT=120`, `docs/skill-limit.md`), fewest potions:

| Level | Warrior, good | Seyan'Du, good | Mage, good | Warrior, ordinary | Seyan'Du, ordinary | Mage, ordinary |
|---|---|---|---|---|---|---|
| 65 | 63 | 65 | 106* | no | no | no |
| 70 | **29** | 57* | 91* | no | no | no |
| 75 | **14** | **17** | **32** | 93 | no | 65 |
| 80 | **10** | **29*** | **30*** | 71 | 74 | |
| 85 | **7** | **17*** | **16** | 46 | 55 | 60 |
| 90 | **5** | **5** | **14** | **35** | 40 | 49 |
| 100 | **4** | **4** | **15** | **15** | **25** | **31** |

\* from before the spells' finer orders were searched, so too high.

Who doesn't save potions is faster. Good mage: 26 in 202 s at 90, 25 in 197 s at 100, 36 in 293 s at 75. Good Seyan'Du: 15 in 184 s at 90. Good warrior: 5 in 210 s at 90.

### How the best mage plays

`python tools/meta/islena.py play --class mage` changes build and orders together (`fight.c` `decide`: the order of all he can do, other orders and distance while she is frozen, when he drinks, rests and renews the shield).

- At 90 and 100 he stands beside her and is never idle: Flash, ring of fire, Lightning Ball, again. The ring ends the Flash, so a new one follows. He drinks as soon as the last potion is finished, for the mana. No shield renewed, no step away, no Freeze. Lightning and Fire at 120, then Immunity, mana and Meditate. Without the ring it takes 276 s instead of 202, with the shield renewed 489.
- At 75: Flash and balls, the dagger only while no ball is ready, the shield renewed below about 60% once there is mana for half of it, Heal below 30%. Without the shield he is dead after 32 s, without Flash it takes twice as long.
- A ball thrown at her is as good as one past her, since balls fly through monsters.
- The usual build without a brew, only played better: 65 potions at 75 instead of no win, 49 instead of 58 at 90.

Until 2027-01-02 the mage here had one fixed list, a mana reserve for a shield he never renewed, and stood with the dagger for minutes (18 potions, 412 s at 90).

With 3.5's limit of 100, all from before the finer orders, so mages too high:

| Level | Warrior, good | Seyan'Du, good | Mage, good | Warrior, ordinary | Seyan'Du, ordinary | Mage, ordinary |
|---|---|---|---|---|---|---|
| 75 | **25** | 50 | 105 | 123 | no | no |
| 85 | **19** | **32** | 83 | 77 | 93 | no |
| 90 | **18** | **30** | 88 | 77 | 86 | no |
| 100 | **14** | **31** | 69 | 74 | 83 | no |

Bold: wins with the 39 our pack holds. Up to 79 would do with Astonia 3's pack.

- Without potions nobody wins at any level. With 10 a good warrior does from 80, a good Seyan'Du from 90, with the limit of 120.
- Class picks: a few potions at most (good Seyan'Du at 75: 17 instead of 31, the mage's rows are from before the finer orders).
- The limit does most: at 90 an arch has the exp for 120 in attack, parry, weapon skill and Immunity. Hits and resists follow the difference to her 884, 875 and 303, and a little more than hers goes a long way.
- Moving doesn't help: she follows, spends about 12% of her time walking and strikes 1.46 instead of 1.68 times a second, which is worth 2 potions of 31, and he loses more by not casting.
- Her hitpoints: 600 instead of 1000 takes the ordinary warrior at 90 from 35 to 26 potions, without her Heal 31.
- Freeze: with the old orders a mage built on Lightning and Freeze took 20 potions at 90 and 37 at 75, one without Freeze 19 and 49. In the finer search it dropped out.

An earlier version of this page had 35 to 39 for good warriors and 76 to 85 for good mages: its search stopped looking once a build won every time.

## Astonia 3

`islena3.py` is an average, kind to the player: Bless at its cap, she only strikes, no potion comes late. One ball a second is thrown past her (9 strikes, 3 mana), and the mana of a combo potion goes into the shield, two points for one. Potions needed (32 hitpoints and 32 mana, at once; 79 fit the pack) by how much of the 50% mod cap (72.5% for a Seyan'Du) the items fill:

| Level | Warrior 100% | 80% | Mage 100% | 80% | 60% | Seyan'Du 100% | 80% | 60% |
|---|---|---|---|---|---|---|---|---|
| 65 | 1529 | 1593 | 44 | 71 | 948 | 67 | 552 | 593 |
| 70 | 926 | 1512 | 24 | 37 | 79 | 0 | 42 | 529 |
| 75 | 328 | 1096 | 11 | 26 | 48 | 0 | 0 | 97 |
| 80 | 16 | 722 | 0 | 20 | 45 | 0 | 31 | 92 |
| 85 | 0 | 294 | 0 | 11 | 44 | 0 | 0 | 49 |
| 90 | 0 | 290 | 0 | 9 | 44 | 0 | 0 | 42 |

So a mage with a full pack could do it from about 70 to 75 even with middling items, and at 90 in a minute. That fits the memory of the first titles at 75 and an easy fight at 90. Without balls and without the mana that spells cost and potions bring, the sum gave about the same from 70 on (47 potions at 75 with 80%), but put a mage at 65 out of reach (2500). She had 120 hitpoints behind a shield of 286 then. Ours has 1000 hitpoints, potions work slowly, balls cost double: our fight is a long one that potions decide, and the mage lost most.

Not in the Astonia 3 sum: her spells, a limit on the number of good items, temporary boni. She was also once open to several people: `drvlib.h` notes the door that lets in one at a time as an addition, and "Power of Two" exists against helpers. Early titles may come from before that; the source doesn't say when it changed.

## Unknown

Real players' gear and reactions, and whether ours ever gave a potion up for a better moment. The good players' numbers are upper bounds, a longer search may find better. One seed a row; before, two seeds for the same level differed by up to 10 potions. No fight was compared with one on the server.
