# What the governor's missions pay

Missions are the way to an army rank, and the rank is what makes them pay. Everything is paid demon by demon, so it never matters how the demons are split over missions. Code: `src/mission.h` (the numbers) and `src/mission.c`. How missions are taken and what the demon lord does: docs/pentagram_quest.md. All tables are modelled (`python tools/builds/exprate.py missions`), not measured: a normal player alone, typical gear, dense pentagrams, missions of 400, lords included.

## The rules

- **Experience for 100 demons**: 16 x (r + 5)^4 / 16, but at least 100 x the demon's level.
- **r** is the army rank with its fraction (the cube root of the military points). It counts in full, however high it is and whatever the demons are. Names end at rank 46, the points and what they pay go on.
- **Military points for 100 demons**: a third of the demon's level, but at least 8.
- **Silver** worth a demon pays as that demon. A lord pays his share of the same, and in dense pentagrams at least his share of 2.5 times the demons' level.

The first 16 is `MISSION_EXP_WORTH` (`MISSION_EXP_WORTH_NOLIMIT` on a server without the limit of raised skills, docs/skill-limit.md), the third and the 8 are `MISSION_POINTS_DIV` and `MISSION_POINTS_MIN`.

| Exp per demon | no rank | rank 5 | rank 7 | rank 9 | rank 11 | rank 13 | rank 15 | rank 17 | rank 19 | rank 21 | rank 24 | rank 30 | rank 46 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| level 20 | 20 | 100 | 207 | 384 | 655 | 1,050 | 1,600 | 2,343 | 3,318 | 4,570 | 7,073 | 15,006 | 67,652 |
| level 50 | 50 | 100 | 207 | 384 | 655 | 1,050 | 1,600 | 2,343 | 3,318 | 4,570 | 7,073 | 15,006 | 67,652 |
| level 90 | 90 | 100 | 207 | 384 | 655 | 1,050 | 1,600 | 2,343 | 3,318 | 4,570 | 7,073 | 15,006 | 67,652 |
| level 118 | 118 | 118 | 207 | 384 | 655 | 1,050 | 1,600 | 2,343 | 3,318 | 4,570 | 7,073 | 15,006 | 67,652 |

## Why like this

- **Astonia 3's curve.** Its governor paid (rank + 5)^4 / 16 exp for a point's worth of work, 7 to 13 of them per mission, and sent rank n against demons of level 5n + 5. The shape is that one, unchanged. A demon is worth about twice as much of it, which is what brings level 100 to 460 to 470 hours.
- **Nothing holds a rank down.** Until 2027-01-02 a rank counted only as far as it went with the demons, (demon level - 5) / 5, and never above 24. Astonia 3 had neither: its formula took the cube root of the points as it was, only the names ended at 24. Both limits were ours and are gone.
- **All demons pay a high rank the same.** What the governor offers is the only limit: nobody gets demons more than 10 levels below him. So whoever has a high rank earns the most exp with the demons he kills fastest, not with the strongest. Stronger ones bring more military points, kill exp and a better lord.
- **A low rank loses nothing.** The demon's level is what everybody got before ranks counted.
- **Short missions don't pay more.** Points earned on the way count from the next demon on, whether that is in this mission or in the next one.

## Fair military points per hour

What an hour in the pentagrams with missions brings at each level. **Other content that is meant as an equal choice to pentagrams should pay this much per hour at its level, and not more.** Someone who spends half of his time on it, or on pentagrams, and the rest on things without points holds the normal rank. Content that only comes on top of pentagrams is better at half of it.

| Level | Points per hour | Exp per hour, all together, at the normal rank | Exp per hour before ranks counted | Exp per hour with skills to 120 (docs/skill-limit.md) |
|---|---|---|---|---|
| 10 | 13 | 18,000 | 18,000 | 18,000 |
| 20 | 12 | 31,000 | 27,000 | 30,000 |
| 30 | 14 | 48,000 | 38,000 | 45,000 |
| 40 | 19 | 71,000 | 48,000 | 67,000 |
| 50 | 24 | 116,000 | 70,000 | 108,000 |
| 60 | 26 | 151,000 | 66,000 | 139,000 |
| 70 | 30 | 211,000 | 82,000 | 207,000 |
| 80 | 32 | 274,000 | 87,000 | 288,000 |
| 90 | 31 | 294,000 | 77,000 | 347,000 |
| 100 | 31 | 355,000 | 40,000 | 410,000 |
| 110 | 31 | 455,000 | 40,000 | 527,000 |
| 120 | 31 | 562,000 | 40,000 | 652,000 |

With skills to 120 it is 37 to 41 points from 80 on. Above 100 the exp is that of 100 with the rank of who earned points half of his time. The table has the mages who run from one pentagram to the next and burn what comes, and the heavy blows of big demons, the ice's too, with what players can do about them: walk off every one unless somebody stands on each of their four sides. A run through a random dungeon still pays by the numbers from before (`rate` in `src/dungeonrule.c`), so from 100 on it falls behind: 289,000 an hour at 100, 302,000 at 109.

**What grows from 80 on is the rank.** Kills an hour stop growing, and so do the demons. By level 90 everything a character can raise is at its cap: the model's warrior has 737 offense and defense at 90, 739 at 100 and 729 at 110. In typical gear he still kills demons of level 90 to 94 safely, loses lives at 98 and dies every few minutes at 102. So at 100 he hunts the same level 90 demons as at 90. They are 10 levels below him then and give no kill exp (42,000 an hour less). Missions more than make up for it, as they pay by his rank, 19 by then, and not by theirs: nine tenths of his exp.

**How sure it is.**

- To 80: as good as the rest of the model, whose guesses are about how somebody plays. Nothing is measured.
- 80 to 100: give or take 30%. It rests on a warrior alone, the model's mage in typical gear doesn't survive there. In the best gear it is 318,000 at 90 and 385,000 at 100. 30% less or more there makes level 100 take about 85 hours more or 45 fewer.
- Above 100: not modelled. With the limit of 100 nobody alone survives demons within 10 levels from about 105 on, and missions against weaker ones don't exist. The table goes on with the numbers of 100, which needs a party. The demons above level 102 of the Hell pentagrams are not in it.

The formula does not depend on this stretch: its shape is Astonia 3's, only the one number `MISSION_EXP_WORTH` was chosen for the hours to 100.

## Fitting it again

When something changes how fast characters kill, above all the limit of raised skills, which makes the stretch from 80 on, the hours to level 100 move. Only `MISSION_EXP_WORTH` has to follow: the curve and the points stay. In `tools/builds`:

1. Bring the rule change into the model (`character.py`, `combat.py`), make new builds with `python exprate_builds.py` and simulate with `python exprate.py run`.
2. `python exprate.py missions` prints the hours from level 10 under "now". The aim is 400 to 500 at level 100.
3. Change `MISSION_EXP_WORTH` in `exprate.py` (there are two, the one for skills to 120 goes with `SKILL_LIMIT=120` in front of every command here) and repeat step 2, which takes a second. Hours don't fall in proportion, since missions are only a fifth of the experience at 20 and about three quarters at 90.
4. Put the same number into `src/mission.h` (`tests/unit/exprate_test.py` fails while they differ) and do `run` once more, as another pay can make other demons the best ones.
5. Look at the rank against the level in the same output. Faster levelling means fewer points per level: if half the time in pentagrams no longer holds the normal rank, lower `MISSION_POINTS_DIV`. Then `python minerate.py` for the silver (`MISSION_SILVER`), and the tables here, in docs/economy.md and docs/hardcore.md, with `per_hour` in `src/combat.c`.

## Rank against level

The normal rank of Astonia 3 is (level - 5) / 5. Hours are from level 10 and count everything; the time outside of the pentagrams is taken to pay as much exp and no points.

| Level | Normal rank | Half the time in pentagrams | Always | A quarter of the time | Hours, half the time | Hours before |
|---|---|---|---|---|---|---|
| 20 | 3 | 3.4 | 4.2 | 2.7 | 6 | 6 |
| 30 | 5 | 5.3 | 6.4 | 4.3 | 22 | 26 |
| 50 | 9 | 9.3 | 11.0 | 7.8 | 92 | 130 |
| 70 | 13 | 13.2 | 15.3 | 11.3 | 206 | 378 |
| 90 | 17 | 16.8 | 19.2 | 14.6 | 363 | 878 |
| 100 | 19 | 18.6 | 21.1 | 16.2 | 471 | 1,474 |
| 110 | 21 | 20.2 | 22.9 | 17.8 | 587 | 2,627 |
| 125 | 24 | 22.4 | 25.2 | 19.8 | 771 | 5,054 |

Above 100 both are what the numbers of 100 would give with the rank growing on. Who is always in the pentagrams is faster, too: level 100 after 351 hours. With skills to 120 level 50 takes 98 hours, 70 219, 90 367 and 100 459, and the ranks are at most half a rank higher.

## What else pays military points

None of it can be repeated without end except the Ice Army Caves.

| Source | Points | Exp with it | Code |
|---|---|---|---|
| Seymour, Aston: Loisan's house, the silver skull | 2, 1 (and rank 1 by enrolling) | 1 each | `src/aston.c` |
| Kelly, Aston: shrines, Clara, the creeper | 2 for each shrine, 3, 4 | by the shrine, 1, 1 | `src/aston.c` |
| Clara, swamp | 4, 8 | the quest's, 1 | `src/swamp.c` |
| Sanwyn, Exkordon: three notes | 15 each | a fifth of a level, at most 15,000 | `src/exkordon.c` |
| Fire demon area, from rank 3: eight missions, 29 or more Defense Stations | 2, 2, 2, 4, 4, 5, 5, 5, and 2 each | at most a fifth of a level | `src/fdemon.c` |
| First kill of each of 56 kinds of monster, with a rank | a third of its level, at most 10 | 15 times the kill | `src/death.c` |
| Rodney's warped world: a level step finished with the military key | the level, at most 80% of the step | none | `src/warped.c` |
| Ice Army Caves, from rank 8 and level 30 | 10, 25 or 50 for a win, if taken as points, otherwise a fifth of it and exp: win x (rank + 5)^4 / 24, capped | | `src/strategy.c` |

Small limits that are 3.5's own and stay: the 10 points for a first kill, the 80% in the warped world, soldiers of the fire demon area up to rank 23, and that exp ends at level 200 (`add_exp()` in `src/tool.c`).

Killing players, the arena and the captain in Arkhata pay none. The Long Tunnel paid up to 145 a level and is closed (docs/long_tunnel.md).

Ranks also decide who gets the quests of the fire demon area and the Ice Army Caves, and how high the ranks of one's soldiers in the fire demon area go.

## Tests

`tests/unit/mission_test.c` (the curve at every demon level and rank up to where an int ends, every split pays the same), `tests/unit/exprate_test.py` (the model has the server's numbers), `missions()` in `tests/smoke/smoke_test.py` (one mission paid at two ranks).
