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
- Lightning Balls: a mage may throw them past her, towards the tile that keeps the ball near her longest within the real walls (`fight.c` `ball_past`; `ball_test.py` runs the same throws through the code of `src/effect.c`: no difference, also with five balls and a Flash at once). In her small room that is about 9 strikes a ball instead of 4. 3.5 refused a ball while an enemy stood on one of the four tiles straight beside the caster; Astonia 3 had no such rule and ours has none any more.
- Weapons count as in 3.5 here: the Astonia 3 values are for pents only.
- Good player: the best gear the level allows, the best brew (+18 on three skills) and a build and orders bred against her. Ordinary player: gear at 70% of the best mods, the middle one of nine to twelve usual builds, no brew.

## Results

200 fights a row. The fights are so long that luck evens out: nearly every row is 0% or 100%, so what counts is how many potions a win takes. The search looks for the fewest. "No": not within 20 minutes either. Class picks off.

With the limit of 120 (`SKILL_LIMIT=120`, `docs/skill-limit.md`):

| Level | Warrior, good | Seyan'Du, good | Mage, good | Warrior, ordinary | Seyan'Du, ordinary | Mage, ordinary |
|---|---|---|---|---|---|---|
@LOW@
| 75 | **14** | **31** | 42 | 93 | no | no |
@80@
| 85 | **7** | **17** | **19** | 46 | 55 | 85 |
| 90 | **5** | **6** | **18** | **35** | 43 | 58 |
| 100 | **4** | **6** | **18** | **15** | **29** | 43 |

With 3.5's limit of 100:

| Level | Warrior, good | Seyan'Du, good | Mage, good | Warrior, ordinary | Seyan'Du, ordinary | Mage, ordinary |
|---|---|---|---|---|---|---|
| 75 | **25** | 50 | 105 | 123 | no | no |
| 85 | **19** | **32** | 83 | 77 | 93 | no |
| 90 | **18** | **30** | 88 | 77 | 86 | no |
| 100 | **14** | **31** | 69 | 74 | 83 | no |

Bold: wins with the 39 our pack holds. Up to 79 would do with Astonia 3's pack.

- Without potions nobody wins at any level. With 10 a good warrior does from 80, a good Seyan'Du from 90, with the limit of 120.
- Class picks: a few potions at most (good Seyan'Du at 75: 17 instead of 31, good mage: 53, which is the search's luck).
- The limit does most: at 90 an arch has the exp for 120 in attack, parry, weapon skill and Immunity. Hits and resists follow the difference to her 884, 875 and 303, and a little more than hers goes a long way.
- Standing still works as well as moving for a mage (18 and 18 potions at 90). Moving, she spends about 12% of her time following him and strikes 1.46 instead of 1.68 times a second, worth 2 potions of 31.
- Balls past her save a good mage 4 to 18 potions (18 instead of 22 at 90, 42 instead of 60 at 75).
- Her hitpoints: 600 instead of 1000 takes the ordinary warrior at 90 from 35 to 26 potions, without her Heal 31.
- Freeze: @FREEZE@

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
