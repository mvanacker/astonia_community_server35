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
- Potions: the big combo potion, 64 points over 8 seconds, drunk when the last one is finished. They don't stack and the empty bottles stay, so 35 is a full pack.
- Weapons count as in 3.5 here: the Astonia 3 values are for pents only.
- Good player: the best gear the level allows, the best brew (+18 on three skills) and a build and orders bred against her. Ordinary player: gear at 70% of the best mods, the middle one of nine to twelve usual builds, no brew.

## Results, class picks off

400 fights each. The fights are so long that luck evens out: nearly every row is 0% or 100%, so what counts is how many potions it takes. "No" means a full pack isn't enough.

| Level | Warrior, good | Seyan'Du, good | Mage, good | Ordinary player, any class |
|---|---|---|---|---|
| 65 | no | no | no | no |
| 70 | no (would take 63) | no (66) | no (109) | no |
| 75 | wins, 33 potions, 8.5 minutes | no (41) | no (103) | no (123 or more) |
| 80 | wins, 35 | no (41) | no (87) | no (89 or more) |
| 85 | wins, 35 | wins, 34 | no (76) | no (77 or more) |
| 90 | wins, 31 | wins, 35 | no (82) | no (77 or more) |
| 100 | wins, 30, 7.5 minutes | wins, 35 | no (88) | no (74 or more) |

- Without potions, or with 10, nobody wins at any level: without them the fight lasts less than a minute.
- A second seed at 70, 75, 80 and 90 gave the same for the warrior and the mage; the Seyan'Du won 14% at 80 and all at 90.
- Class picks on (one seed): good warriors and Seyan'Du win from 70 on, mages never; ordinary players still don't win by 100 (47 potions for a warrior).
- From 85 on a level adds little: the raise cap is 100 and the best gear hardly grows, so she never becomes easy.

What moves it most, with a full pack:

- The gear and build: the good warrior at 75 wins, the ordinary one at 100 has her at 55% when the pack is empty.
- Her skills. 20 points off each (attack, parry, weapon skill, Immunity, spells) take the good warrior at 75 from 34 potions to 13.
- Her hitpoints: 600 instead of 1000 take about 8 potions off, but don't help the ordinary player.
- The brew decides the closer cases. Her Heal is worth about 3 potions.
- Potions that work at once would be worse for the player here, because a pack of 35 would be gone sooner: 64 points at once gives no win for anybody, 32 points even less.

## Astonia 3

`islena3.py` is an average, kind to the player: Bless at its cap, she only strikes, no potion comes late. Potions needed (32 points, at once) by how much of the 50% mod cap (72.5% for a Seyan'Du) the items fill:

| Level | Warrior, all of it | Warrior, 80% | Mage, all | Mage, 80% | Seyan'Du, all | Seyan'Du, 80% |
|---|---|---|---|---|---|---|
| 65 | 1529 | 1593 | 2521 | 2509 | 182 | 1523 |
| 70 | 926 | 1512 | 34 | 52 | 0 | 51 |
| 75 | 328 | 1096 | 0 | 47 | 0 | 16 |
| 80 | 16 | 722 | 0 | 18 | 0 | 42 |
| 85 | 0 | 294 | 0 | 7 | 0 | 0 |
| 90 | 0 | 290 | 0 | 5 | 0 | 0 |

So a mage or Seyan'Du with near perfect gear could do it at 70 to 75, and at 90 it was over in under half a minute. That fits the memory of the first titles at 75 and an easy fight at 90. She had 120 hitpoints behind a shield of 286 then, with attack and parry around 936: whoever reached those totals won quickly, whoever didn't had no chance. Ours has 1000 hitpoints and lower totals, which turns it into a long fight that potions decide.

Not in the Astonia 3 sum: her spells, a limit on the number of good items, temporary boni. She was also once open to several people: `drvlib.h` notes the door that lets in one at a time as an addition, and "Power of Two" exists against helpers. Early titles may come from before that; the source doesn't say when it changed.

## If she should be easier

Tried on builds bred against her as she is, 300 fights each, full pack:

| Change | Good warrior 65 | Good warrior 75 | Ordinary warrior 75 | Ordinary warrior 90 | Ordinary Seyan'Du 90 | Good mage 90 |
|---|---|---|---|---|---|---|
| none | no | 34 potions | no | no | no | no |
| 20 off each skill | no | 13 | no | no | no | no |
| 20 off, 600 hitpoints | wins, 34 | 10 | no | 95%, 35 | 2% | no |
| 30 off, 600 hitpoints | wins, 25 | 9 | no | wins, 29 | wins, 32 | wins, 32 |

Anything that lets an ordinary player win at 90 lets the best warriors win at 65. The gap between ordinary and best gear is larger than that between level 75 and 90.

## Unknown

Real players' gear and reactions, whether ours ever gave a potion up for a better moment, and mages: the search found no good mage build against her, which doesn't prove there is none. No fight was compared with one on the server.
