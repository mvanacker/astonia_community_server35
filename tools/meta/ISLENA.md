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
- Lightning Balls: a mage may throw them past her, towards the tile that keeps the ball near her longest within the real walls (`fight.c` `ball_past`; `ball_test.py` runs the same throws through the code of `src/effect.c`: no difference, also with five balls and a Flash at once). In her small room that is about 9 strikes a ball instead of 4. Since 3.5 `do.c` `do_ball` refuses a ball while an enemy stands on one of the four tiles straight beside the caster; Astonia 3 had no such rule.
- Weapons count as in 3.5 here: the Astonia 3 values are for pents only.
- Good player: the best gear the level allows, the best brew (+18 on three skills) and a build and orders bred against her. Ordinary player: gear at 70% of the best mods, the middle one of nine to twelve usual builds, no brew.

## Results, class picks off

200 fights each. The fights are so long that luck evens out: nearly every row is 0% or 100%, so what counts is how many potions it takes. The number is what a win takes when nothing limits it, from builds bred for 39 and for 79 potions, the better one.

| Level | Warrior, good | Seyan'Du, good | Mage, good | Warrior, ordinary | Seyan'Du, ordinary | Mage, ordinary |
|---|---|---|---|---|---|---|
| 65 | 68 | no | no | no | no | no |
| 70 | 42 | 49 | no | no | no | no |
| 75 | **37** | 42 | 85 | 123 | no | no |
| 80 | **39** | **38** | 80 | 89 | 116 | no |
| 85 | **38** | **39** | 85 | 77 | 93 | no |
| 90 | **36** | **39** | 78 | 77 | 86 | no |
| 100 | **35** | **38** | 76 | 74 | 83 | no |

Bold: wins with the 39 our pack holds. Up to 79 would do with Astonia 3's pack. "No": not within 20 minutes either.

- Class picks on, wins with 39: good warrior and, from 75, good Seyan'Du from 70; mages never (82 or more). With 79: ordinary warriors from 70 (94%) or 75, ordinary Seyan'Du from 65, good Seyan'Du from 65.
- Balls past her make a mage's fight 10 to 20% shorter but save hardly any potions: the same builds at 90 took 78 potions without balls, 82 thrown at her, 79 past her, 78 past her with a step aside, 76 if balls were allowed beside her. In ours a ball costs 6 mana, as much as a Fireball, and that mana is missing for the shield and Heal. Builds heavy on Lightning, mana and Meditate were tried and didn't do better.
- Without potions, or with 10, nobody wins at any level: without them the fight lasts less than a minute.
- From 85 on a level adds little: the raise cap is 100 and the best gear hardly grows, so she never becomes easy.

What moves it most, with a full pack:

- The gear and build: the good warrior at 75 wins with 37 potions, the ordinary one at 100 has her at 51% after 39.
- Her skills. 20 points off each (attack, parry, weapon skill, Immunity, spells) take the good warrior at 75 from 34 potions to 13.
- Her hitpoints: 600 instead of 1000 take about 8 potions off, but don't help the ordinary player.
- The brew decides the closer cases. Her Heal is worth about 3 potions.
- Potions that work at once would be worse for the player here, because the pack would be gone sooner: 64 points at once gives no win for anybody, 32 points even less.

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

So a mage with a full pack could do it from about 70 to 75 even with middling items, and at 90 in a minute. That fits the memory of the first titles at 75 and an easy fight at 90. Without balls and without the mana that spells cost and potions bring, the sum gave about the same from 70 on (47 potions at 75 with 80%), but put a mage at 65 out of reach (2500). She had 120 hitpoints behind a shield of 286 then. Ours has 1000 hitpoints, potions work slowly, balls cost double and aren't allowed beside her: our fight is a long one that potions decide, and the mage lost most.

Not in the Astonia 3 sum: her spells, a limit on the number of good items, temporary boni. She was also once open to several people: `drvlib.h` notes the door that lets in one at a time as an addition, and "Power of Two" exists against helpers. Early titles may come from before that; the source doesn't say when it changed.

## If she should be easier

Tried before balls were thrown past her and with 35 potions, on builds bred against her as she is, 300 fights each:

| Change | Good warrior 65 | Good warrior 75 | Ordinary warrior 75 | Ordinary warrior 90 | Ordinary Seyan'Du 90 | Good mage 90 |
|---|---|---|---|---|---|---|
| none | no | 34 potions | no | no | no | no |
| 20 off each skill | no | 13 | no | no | no | no |
| 20 off, 600 hitpoints | wins, 34 | 10 | no | 95%, 35 | 2% | no |
| 30 off, 600 hitpoints | wins, 25 | 9 | no | wins, 29 | wins, 32 | wins, 32 |

Anything that lets an ordinary player win at 90 lets the best warriors win at 65. The gap between ordinary and best gear is larger than that between level 75 and 90.

## Unknown

Real players' gear and reactions, whether ours ever gave a potion up for a better moment, and mages: the search found no mage build that wins with 39, which doesn't prove there is none; two runs for the same level differ by up to 10 potions. No fight was compared with one on the server.
