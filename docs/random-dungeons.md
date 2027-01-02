# Random dungeons

Area 14. The Apprentice opens one for a player and his group: a crypt full of undead, a mine full of golems or a den of robbers, six elites in it, its lord behind a sealed door, and now and then a shrine that wakes when he is dead. Every dungeon is new. The mazes of 3.5 are still in the code, see "The switch".

Code: `src/dungeon.h` (every number there is to tune), `src/dungeongen.c` (types, rooms, what stands in them, the checker), `src/dungeoncave.c` (tunnels and caves), `src/dungeonrule.c` (monsters, pay, who may what, messages), `src/dungeonlive.c` (the dungeons on the map), `src/dungeonmob.c` (monsters and boss), `zones/14/dungeon.itm` and `dungeon.chr`. 3.5's: `src/random.c`.

## For players

Said to the Apprentice: `create 20` (or `open`; without a number the highest level he may), `enter`, `list`, `help`.

- **Who may enter:** the opener and those of his group who stand in the Apprentice's hall at that moment, as long as the dungeon exists, whatever becomes of the group. Nobody else, by no way: others are put out at once. So a shrine of welding can't be sold.
- **One at a time:** nobody opens another while he, or anybody in his group, belongs to one whose boss lives. There is no starting anew. An unfinished one is given up by staying out of it until it collapses.
- **Coming back** is allowed, after death too: `enter`.
- **It collapses** when nobody has been inside for 10 minutes, or 1 minute after the boss is dead and everybody has used the shrine, 1 minute after the boss's death if there is none. Those inside are told at 60, 30 and 10 seconds and then stand in the hall, so nobody needs a recall. It waits while a player in there is dying. What is left behind: see "Left behind". A rare shrine still unused, or a shrine of enhancement waiting for an orb, gives 4 more minutes, also while he is outside to fetch something, and a member who left or died less than 5 minutes ago is waited for while he has rewards left.
- **The type** is drawn at the opening, each as often as the others, and nobody hears which before he is inside. All pay the same.
- **Levels** from 10 on, without a last one. The dead boss opens the next one, for everybody inside (or there before it collapses, whether he slew anything or not) for whom he was at most one level above what they could open. What was reached in the old mazes counts. Behind the boss of 99 the gate opens that the shrine of 99 opened: the hall with the Wizard of Yendor. If somebody or something is on its place, it opens on a free tile beside it, and if there is none, as soon as there is. (The Warped World was never behind it, it is open from the hall.) The code ends at 250 (`DUN_TOP`), because what is saved and sent holds a byte; the exp of a character ends below level 215, so nobody gets there.

**The boss's door** is sealed until 60% of the monsters are slain (`DUN_SEAL`); an elite counts as three. The client shows a bar that fills, without a number. Until then he is not in the world at all, so nobody can hit, lure or cast at him, or reach his room. Then everybody inside hears that the seal breaks, and the map shows him. The door is where one has usually slain about that many on the way.

The bar can always be filled. Once a second every group that should be awake is looked through: a monster that got lost (removed or taken elsewhere) is made again, and one for which there is no place for 30 seconds (`DUN_LOST_TIME`) counts as slain, with a line in the error log. Besides, two fifths may be left alive.

**Left behind.** What somebody left in the dungeon goes to the grave keeper when it collapses and is in his depot at his next login: everything in the bodies of players, and of the rest what is worth something, also what lay at his feet because his backpack was full. On the ground whoever put it down counts as the owner (if that isn't known, the opener), in the body of a monster each member gets his own share back. Money, potions and what the looting rules call trash (`src/lootrule.h`) go with the dungeon, and so does what has decayed before, 5 minutes after the kill or the drop as everywhere. Only what the boss gave doesn't decay. `keep_things()` in `src/dungeonlive.c`, `exchange_grave()` in `src/exchange.c`.

## Pay

Everybody who was inside while 60% of the monsters fell is paid in full, and the door does not open before that, so a lone player always is. Only who came late or stayed away from the fights gets less: what was slain **while he was inside**, as a share of those 60%. He hears it in one sentence when the boss dies, nobody else hears about shares. It grows with every monster slain afterwards.

The first time at a level counts from half of the full pay on (`DUN_FIRST_SHARE`). Below that the boss gives neither its exp and points nor the item, and the level isn't marked as paid: it can be had in full another day. The rare shrines want half, too. Who has slain nothing gets the next level and nothing else.

**What a run pays** is what the same time in the pentagrams pays, less the kill exp of the monsters one usually slays (65%, `DUN_USUAL`), and at least 30% of it. Of that the boss pays one half, and the elites the other: a sixth each for the first three a member helps to slay, and an eighteenth for every later one. So two or three on the way are worth having, and a later one makes up for a way in vain but isn't worth a search. An elite pays at once: every member of the dungeon who did a tenth of the damage or had the last blow, and those near him while one of them did (8 tiles, or 20 in sight, as for kill exp, docs/groups.md). It doesn't matter whether the group still exists, or how far somebody is above the dungeon's level. The other rewards are split the same way.

| | Once at each level | Every time |
|---|---|---|
| Boss | exp: a tenth of that level (`DUN_FIRST_LEVEL`), at least twice a run's; 5 + level / 3 military points; an item for any slot | half of a run's exp; such an item in 1 of 12 runs; an orb of one skill (docs/skillorbs.md) in 1 of 200 |
| Each of the first three elites | | a sixth of a run's exp; the item 1 in 36, the orb 1 in 600 |
| Each later elite | | a third of that |

**The shrine.** At most one in a dungeon. It sleeps, and nobody hears of it before the boss is dead: then it wakes and the map shows where, without the way. Who finds it earlier hears that it sleeps.

| Shrine | In so many of 100 dungeons | |
|---|---|---|
| of the Army | 40 | military points for 2.5 runs |
| of Enhancement | 35 | strength for the orb in the backpack, for 2.86 runs: a run is worth 60% of the stones found in the pentagrams in the same time. Who has no orb with him has a few minutes to fetch one |
| one of 3.5's that work once | 12.5 | one that the opener hasn't used: saves, military, bribes and so on (`dun_old[]`) |
| of Welding | 0.4, from level 40 on | one weld for each member: the shrine itself remembers who had his (`GEARSMITH_HERE`) |
| none | 12.1 | |

The first two pay for the dungeons without them, so the average over many runs is exactly what the pentagrams give (`dun_shrine_military()`, tested). The boss pays no points instead, because then every shrine would be a small one. Who can't have a rare shrine (too low, or all used) gets none, and the chances of the others stay.

Points, strength, orbs of one skill and welding shrines count in full down to 5 levels below oneself and 5% less for each level below that, so nobody races through easy dungeons for them. Exp is paid as if the dungeon were at most 5 levels above oneself.

**Military points** count as part of what a run is worth, beside exp, strength for orbs and items, since the exp of missions grows with rank (docs/missions.md). The shrines pay, on average, the points of the demons one would slay in the 7 minutes of a run, so somebody who spends his time on dungeons and somebody who hunts demons keep the same rank. The first runs of all levels together give 2,055 points on top, rank 12 by themselves.

**Beside the pentagrams**, for a run of 7 minutes at one's own level (`DUN_RUN_TIME`):

| Level | Rank | Exp of a run, as the pentagrams in 7 minutes | In a party of three | First time, on top | Military points: a run on average, first time |
|---|---|---|---|---|---|
| 10 | 1 | 2,011 | 2,077 | 4,023 | 1.49, 8 |
| 20 | 3 | 3,281 | 3,431 | 6,563 | 1.44, 11 |
| 30 | 5 | 5,079 | 5,416 | 11,352 | 1.82, 15 |
| 40 | 7 | 7,398 | 8,051 | 26,576 | 2.17, 18 |
| 50 | 9 | 11,501 | 12,684 | 51,520 | 2.73, 21 |
| 60 | 11 | 15,558 | 17,639 | 88,584 | 3.28, 25 |
| 70 | 13 | 23,532 | 26,965 | 140,168 | 3.86, 28 |
| 80 | 15 | 32,597 | 37,829 | 208,672 | 4.51, 31 |
| 90 | 17 | 40,910 | 48,571 | 296,496 | 4.99, 35 |
| 100 | 19 | 50,400 | 61,251 | 406,040 | 5.47, 38 |
| 110 | 21 | 58,548 | 71,435 | 539,704 | 5.28, 41 |
| 118 | 23 | 67,506 | 82,633 | 665,614 | 5.00, 44 |
| 130 | 25 | 92,227 | 113,534 | 888,992 | 5.05, 48 |
| 150 | 29 | 150,141 | 185,926 | 1,363,560 | 5.14, 55 |
| 200 | 39 | 419,134 | 522,168 | 3,224,080 | 5.28, 71 |
| 250 | 49 | 974,223 | 1,216,028 | 6,287,600 | 5.46, 88 |

(With skills to 120, as on the play server; without that switch missions pay 16 instead of 13 and a run up to a fifth more.)

**By rank.** Above level 50 most of what the pentagrams bring is the exp of missions, and that goes by the army rank (docs/missions.md). So a run pays by the rank of each member: what 110 to 160 mission demons an hour pay him by the governor's own rule (`mission_exp_for()`), and beside that the exp of kills and pentagrams, which hardly counts at high level. `pace[]` in `src/dungeonrule.c` is the one table: both numbers by level, from the model (a normal player in typical gear, always with a mission, the lords included). Above 100 they are those of Hell for characters whose skills go to 200, which Arc 5 is to allow: 110 an hour at 115 to 125, 117 at 200. They hardly change, so the pay grows with the rank, as far as there are levels. Military points are those of the same demons. So somebody who only does dungeons has rank 12 at level 50, 22 at 100 and 27 at 125, somebody who is always in the pentagrams 11, 21 and 25.

**In a party** the pentagrams call more demons, and each member's mission gets on faster: by 20, 25, 35, 50 and 60% for two to six (`party_pace[]`, from `tools/builds/partymore.py`). A run pays a party the same shares more, exp and points, so dungeons beside pentagrams are worth the same alone and together.

**Easy dungeons** pay the part of the missions like points and orbs: in full down to 5 levels below oneself, 5% less for each level below that. Who is above the governor's strongest demons (118) is counted as 118: he sends everybody above them against those, and a dungeon of level 113 pays in full.

`python tools/builds/dungeonrate.py pents` compares an hour of both, at the normal rank: dungeons pay 95 to 117% of the pentagrams at levels 30 to 100, alone and in parties of 2, 3 and 6 (on average 106%). Against the model of Hell with skills to 200 (`hell.py`'s rules, the best of 6 builds, the best section) it is 1.0 to 1.3 times the pentagrams from 115 to 200, alone and in threes: nothing above level 118 stands in Hell yet. Somebody of 125 with skills to 200 gets through a dungeon of his level alone in 5 to 8 minutes, one of 150 only in the best gear and 5 levels lower. Above that he takes an easier one, which pays the same down to 113.

A group shares the exp of its kills as everywhere, and the shrine works for each member. What the boss and the elites pay a member takes off only his own part of the kills (`tests/unit/dungeonlive_test.c` plays it at levels 20 to 118 with 1 to 6 players).

`python tools/builds/dungeonrate.py` plays runs with the same model. Normal players in typical gear take 4 to 6 minutes of fighting and walking at their own level, warriors a little longer than mages, so about 7 with the breaks between two runs. Warriors and Seyan'Du live at every level, mages in 81% to 100% of the runs (the least at 90). Without a limit on skills it is the same up to 118; five levels above that 44% to 75% live, so from about 123 on it is for groups. With skills to 120 (docs/skill-limit.md) everybody lives at their own level up to 100, and level 108 or 109 is the deepest that characters of 110 and 120 always survive alone. Whoever dies may come back and go on. A model, not measured with players: watch `ev=dungeon` (docs/telemetry.md) and set `DUN_RUN_TIME`.

**To level 100** the model counts 472 hours with pentagrams only and 423 with every dungeon done once on the way, so the first runs fit the aim of 400 to 500. With the sixth of a level that 3.5's shrine of continuity paid it would be 373: `DUN_FIRST_LEVEL` is that number.

## Elites and the boss

Six elites in each dungeon, each at the head of a group in a room of its own, usually three of them on the way to the boss. They have a sprite of their own and are meant to be drawn bigger; they stand on one tile. None of them explodes when he dies.

| Elite of the crypt | Sprite | What is special |
|---|---|---|
| Skeleton Knight | 720 | Parry of 170%. Warriors hit him 60 to 67 times in 100 where they hit others 65 to 87 times |
| Skeleton Fire Mage | 721 | Fire of 145%: his fireballs take two to three times what those of ordinary casters do, where Immunity turns those off |
| Skeleton Storm Mage | 722 | Lightning of 145% |
| Skeleton Frost Mage | 723 | Freeze of 150%, and fights hand to hand |
| Skeleton Runner | 724 | fast |
| Warded Skeleton | 725 | Immunity of 120%: a mage takes up to three times as long as for others |

The mine's have the same strength, in the same order: Iron Golem 726, Ember Golem 727, Lodestone Golem 728, Frost Golem 729, Tunnel Stalker 730, Crystal Golem 731. So have the den's: Sword Master 733, Fire Thrower 734, Hedge Wizard 735, Poacher 736, Cutpurse 737, Spellbreaker 738.

At most one knight and one warded one in a dungeon, and each can be beaten alone by the class he is bad for. In the model an elite and his group take 10 to 30 seconds, for a mage up to 45 against the warded one.

The sprites are sent to clients that say with `EXT_CL_KINDS` that they know them: 4 for 720 to 723, 5 for all of the crypt, 6 for the mine and its boss, 7 for the den, its boss and his guards, too. Others get a sprite of 3.5, see "What each type looks like".

**Rules for bosses:** one or two special attacks; every big hit is shown beforehand and can be stepped out of, hand to hand too, whoever else strikes you (docs/pentagram_quest.md, "You can always walk off a mark"); with a wall or somebody on each of your four sides, where nobody could step out, the boss and his archer mark nothing and throw no sand, he strikes, and marks as soon as one side is free (`can_leave()` in `src/dungeonmob.c`); nobody dies from full health by one; 30 to 60 seconds at one's own level.

**Skelly Lord:** marks lanes of lightning on the ground two seconds before they strike (`src/lordattack.c`), at most 14% of a player's hitpoints each. At two thirds and one third of his life he stands still and calls servants: marks show for one and a half seconds where they will rise (`INTENT_CALL`, docs/protocol.md). 27 to 67 seconds in the model.

**Stone Golem:** raises his arms, the ground lights up under the one he hunts, and one and a half seconds later it bursts there: squares of 3 x 3, from level 30 and 60 on also the next ones behind it, the corners around it, or the sides a moment later. Stepping out to the side always helps, in melee too (`tests/unit/lordattack_test.c` walks out of every one, slower than any character). As strong as the Skelly Lord's lightning. At three quarters, half and a quarter of his life two small golems come, shown as the crypt's servants are. 24 to 59 seconds in the model (middle of 40 runs each, levels 50 to 90), and runs take about 5% longer than in the crypt, with the same share of deaths.

**Robber Chief:** throws knives in a fan along marked lines, three or five of them, from level 30 on also a second fan of two between the three, from 60 on of four between the five; one and a half seconds ahead, and there is room between the lines. To somebody right beside him he throws one, and from level 30 on one to each side a moment later: one step is enough, in a corner too. Two guards stand beside him from the beginning. The one with the shield walks between him and whoever comes for him. The one with the crossbow keeps away, comes round a crate when it is in his way, and marks a bolt every 6.5 seconds that takes half of what a knife does; one can catch him. Neither counts, and they pay the exp of a kill only once: who comes back in their place, or is called a second time, pays nothing. Once, at half his life, the Chief throws sand: a square of 5 x 5 around him is marked, as far as he can see, and who still stands in it after one and a half seconds is slowed (80 off his Speed) for three seconds, unless a Freeze holds him for longer already, while the Chief runs to the corner farthest from him. Nobody's blows hold him then, and he doesn't hurry, so a fighter who does catches him in the corner at the latest. 32 to 55 seconds in the model (middle of 60 runs each, levels 20 to 90), nobody died to him there.

**The den as a whole** takes up to 8% longer than the crypt in the model (the same runs; 256 to 362 seconds), with the same share of deaths within 3%. The model has more second groups joining in its halls (`PULL`), a guess.

**A second fight.** When nobody has fought a boss for 12 seconds he is as good as new: full of life, he calls help or throws sand again, and his guards are there again. So long after the last one fell, too, if he has not been fought at all. Guards take no place when fewer than 64 characters are free (`CHARS_LEFT`).

## Groups

Monsters for 1 to 6 players: 100, 130, 155, 175, 190, 200% as many, with 100, 135, 170, 210, 250, 290% of the hitpoints (`dun_size_count`, `dun_size_hp`). It goes by how many were there at the opening.

## Layouts

34 x 34 tiles, cut into rooms again and again, a tree of doors and a few more that don't shorten the way to the boss, six shapes of rooms, groups of monsters with one always in the way out of a room, the shrine anywhere but near the entrance. Every way is at least 3 tiles wide and every door 2, sometimes 3, so nobody is held up by one monster in a gap: who is surrounded too much takes a lower level. A shrine stands at a wall, beside the ways. `dun_check()` refuses what isn't good, and the next seed is tried:

| Crypts refused because | of 13,161 |
|---|---|
| no room fit for the boss | 29.1% |
| less than 48% or more than 80% of the monsters in the rooms on the shortest way to the boss | 17.4% |
| a dead end of 10 steps or more with nothing in it | 12.7% |
| not six elites, 2 to 4 of them on the way | 10.0% |
| fewer than 60 or more than 90 monsters (one player) | 5.8% |
| the boss less than 40 steps from the entrance | 2.2% |
| together | 77.2% |

**Mines** have no doors. A square of 3 x 3 tiles digs them, a tile at a time, so no way can be narrower: first the boss's cave at an edge with one tunnel out of it, closed by the seal, then tunnel after tunnel, each with a cave at its end as large as the rock around allows, until no more fits. Then second ways are dug out of dead ends, where that doesn't shorten the way to the boss by more than a tenth, and pillars of rock stay in the middle of wide caves. The entrance is a small cave far away at the edge. A cave and the tunnel to it count as a room (`zone`), 13.5 of them on average, 626 tiles of floor against the crypt's 834, with as many monsters. Of 25,926 made 88.4% were refused, 35.0% for dead ends of more than 22 steps, 21.9% for the way to the boss, at most 88 in a row: 4 ms on average, once in thousands of times 60.

**Dens** are made like crypts, with few and large rooms: 11.7 halls of 6 to 14 tiles, all doors 3 wide, and side entrances: nine in ten dead ends get a second door where one fits, and so do 45% of all other walls between two halls, never into the Chief's hall and never as a short cut to it. They are divided by what stands in them instead of by walls: two to five tents, fires, and eight to sixteen crates and barrels, mostly side by side. Some always stand in the Chief's hall, as cover from knives and bolts; one can see over them, but nothing flies over them. Nothing is put where a square of 3 x 3 tiles couldn't pass any more. The groups are smaller (three or four), because more of them see each other: 74 monsters for one player, on 855 tiles. 72% are refused, most of them for the elites.

For all of them the checker also wants everything reachable, no narrow ways, no empty rooms, no way to the boss but his door, and nobody within 8 steps of the entrance; the generator never failed those. At most 53 were refused in a row, which takes a few milliseconds.

## On the map

49 at once in one process of area 14 (7 x 7). Monsters are made when a player sees their group within 14 tiles or comes within 6, and go back into the layout when nobody has been near for 20 seconds (moving or resting) and they are unhurt. In mines and dens within 11 (`WAKE_WIDE`), as one sees farther there. Measured with all 49 open and a player fighting in the middle of each: 5 to 8 ms of work a tick (41.7 ms is all there is), 1,300 to 1,870 of the area's 2,048 characters, up to 11,400 items. A new one is looked for in the background, four layouts a tick (`MAKE_TRIES`) for all who wait together: by a timer every tick, since the Apprentice thinks only once a second. A crypt is there after one or two ticks, a mine after three, at worst after about one second (88 tries); when twelve ask at once the last one waited up to 39 ticks. The slowest of these ticks took 15 ms. Who has left the hall, logged in again or died meanwhile isn't pulled in: he is told that it is open, at his next login if need be, and says "enter". Beyond four fifths of the characters the Apprentice opens no more, and with fewer than 64 left (`CHARS_LEFT`) no monsters are made until there is room again, so that players can always log in; those monsters don't count as slain. For more players, run a mirror of area 14, but not before the rule of one open dungeon is kept in the database: it is checked only within one process.

In a dungeon worn items give at most what is reasonable for its level (docs/binding.md).

## What each type looks like

For the client. The type is drawn at the opening and nobody hears it before he is inside: the Apprentice says only "dungeon". The client gets the name in the first message of `EXT_SV_DUNGEON` ("Crypt", "Mine", "Robbers' Den"), before the map of it, and may choose light, air and sounds by it. Walls, floors and things are ordinary map sprites of 3.5, so every client shows something.

| | Crypt | Mine | Robbers' Den |
|---|---|---|---|
| Walls | 15246 to 15249 | 15000 to 15008, the rock of the silver mines, in squares of 3 x 3 by x and y | 20195 to 20198, planks |
| Floor | 15237 to 15245 | 15020 to 15028 | 12010 to 12018, trodden earth |
| Shape | rooms and doors | winding tunnels 3 tiles wide and caves up to 10 wide, no doors, no straight edges; single stones and blocks of up to 2 x 2 in the caves are pillars of rock | few large halls, doors 3 wide, two and more to most of them |
| Things on the floor, nothing blocks the way | skulls 15279, 15280 | rubble 15077, pickaxes 15108 and 15110, a bucket 15104 | sacks 16173 and 16174 |
| Things that block the way and shots, but not sight | | mine carts 15095 to 15098, at walls only | crates 16166, barrels 21115 |
| Things that block both | | | tents: 3 x 3 tiles of sprite 16168 (tall crates for old clients). In the den 16168 stands for nothing else, so draw one tent over the nine, its opening to any side |
| Light | candles 21086, warm and small | candles 21090: miners' lamps. Cold grey rock between them, dust in their light | fires 13232 in the middle of the halls, wide and orange, candles 21090 |
| The boss's door | item 20124 on 2 or 3 tiles, sealed, gone at 60% | the same, 3 tiles across a tunnel: a wall of heaped rock that bursts would fit | the same, 3 tiles: a barricade |

**Models.** Elites and bosses have sprite numbers of their own. They are meant to be bigger than the others and made for the part, not recoloured. Each stands on one tile. Who says 6 with `EXT_CL_KINDS` gets those of the mine, with 7 those of the den too; others get the stand-in, a sprite of 3.5.

| Mine | Sprite | Stand-in | How it fights, what one should see |
|---|---|---|---|
| Iron Golem | 726 | 250 | parries most blows: arms like shields |
| Ember Golem | 727 | 190 | throws fireballs, keeps his distance: glowing cracks |
| Lodestone Golem | 728 | 258 | strong lightning: sparks, iron sticking to him |
| Frost Golem | 729 | 226 | slows, hand to hand: ice grown over the rock |
| Tunnel Stalker | 730 | 21 | a large spider, very fast, hand to hand |
| Crystal Golem | 731 | 247 | spells break on him: grown out of crystal |
| **Stone Golem**, the boss | 732 | 412 | twice as high as a player, slow and heavy. Raises both arms, strikes the ground |

| Den | Sprite | Stand-in | |
|---|---|---|---|
| Sword Master | 733 | 212 | parries most blows |
| Fire Thrower | 734 | 311 | throws fire (fireballs), keeps his distance |
| Hedge Wizard | 735 | 324 | strong lightning |
| Poacher | 736 | 312 | slows (freeze), hand to hand: nets and cold |
| Cutpurse | 737 | 211 | very fast, two daggers |
| Spellbreaker | 738 | 320 | spells fail on him: amulets all over |
| **Robber Chief**, the boss | 739 | 321 | the best dressed of them, a curved sword, a bag of sand at his belt |
| his guard with the shield | 740 | 320 | walks between the Chief and whoever fights him |
| his guard with the crossbow | 741 | 10 | stays away and shoots |

The common ones have models already: in the mine the Cave Spider 308, Silver Golem 246, Gold Golem 256 and Fire Golem 190, and the Small Golem 243 that the boss calls; in the den robbers 146, 53 and 10 and a mage.

**Marks on the ground**, `EXT_SV_INTENT` (docs/protocol.md), new kinds. A client that doesn't know them draws its usual mark, and that is enough to step out of it. He stands still from the message on, so start the move of the attacker with it and let it land with the mark:

| Kind | | Marks |
|---|---|---|
| 12 strike | the Stone Golem's: both arms go up, the ground glows along the cracks where it will burst, and bursts | squares of 3 x 3, 36 ticks (1.5 s) ahead; some attacks have later waves, 18 ticks apart, running on behind the one he hunts or around him |
| 11 call | known: a small golem climbs out of the ground here, 36 ticks ahead. At three quarters, half and a quarter of the boss's life, two for one player | single tiles |
| 13 sand | the Chief's, once, at half his life: a cloud of sand over the tiles. Whoever stands in it is slowed for three seconds, and the Chief runs to another corner | a square of 5 x 5 around him, 36 ticks |
| 14 missile | the Chief's knives and the guard's bolt: something thin flies along the line when its time is up | lines one tile wide, 36 ticks |

## A new type

An entry in `dun_type[]` (`src/dungeongen.c`): name, boss with the kind of his marked attacks and whom he calls how often, layout (rooms, halls or caves), guards, and size of the rooms, sprites of walls, floor and things, table of groups, and the template of each kind of monster and elite in `zones/14`. `tests/unit/dungeon_test.c` checks every type in the table, `TYPE=1 tests/unit/dungeonlive_test.sh` plays one of them, `python tools/builds/dungeonrate.py mine` (or `den`) models it, and a god gets the type he names: `create 50 mine` (`create 50 robbers' den`). Sprites for the elites and the boss: `elite[]` in `src/demonkind.c`, with a stand-in for older clients.

## The switch

`new_dungeons 0` in the config, or `AS35_NEW_DUNGEONS=0`, and a restart of the servers: the mazes of 3.5 are back, with shrines of continuity and levels up to 99, and demon lords leave orbs of one skill again.

- The level reached stays, both ways: it is the same record. A level skipped with a group stays skipped.
- Shrines of 3.5 that were used stay used, in both.
- A new Seyan'Du starts from the beginning in both: the gatekeeper takes the level and what was paid.
- Levels done in the mazes don't pay the first time again in the new dungeons. What the new ones have paid is kept for when they are switched on again (`struct dungeon_ppd`).
- Dungeons open at a restart are gone.

## Messages to the client: `EXT_SV_DUNGEON` (17)

For a map of the dungeon that fills while the group explores it, marks for the shrines, and a small panel with the state. Nothing is sent from the client to the server for this (no `CL` sub-code): opening and entering a dungeon is talking to the Apprentice, as before. Clients that don't know sub-code 17 skip it and play on without the map. With the old dungeons switched on (`new_dungeons` 0) the message never comes.

The messages go only to players who are **inside** a dungeon. All numbers are little-endian, `u8`, `u16` and `u32` unsigned. The first byte is the kind. A kind that the client doesn't know must be skipped, and bytes after the end of a known message ignored, so that more can be added at the end.

| Kind | Payload after the kind byte |
|---|---|
| 1 start | number u32, flags u8, level u8, left edge x u16, top edge y u16, width u8, height u8, players u8, door opens at u8 (percent), type name length u8, type name, **version u8** |
| 2 tiles | runs u8, then per run: y u8, x u8, length u8, then the tiles of the run, 2 bits each, `(length + 3) / 4` bytes, the first tile in the lowest two bits |
| 3 marks | count u8, then per mark: id u8, x u8, y u8, what u8, flags u8, name length u8, name |
| 4 state | state u8, slain u16, monsters u16, pay u8 (percent), closes in u16 (seconds, 65535: no time set), rewards left u8, **bar u8, boss u8** |
| 5 end | reason u8 |

**Versions.** The bytes in bold came with version 2. A message without them is from an older server (version 1, where the boss was never locked): the client goes by the length. A client that only knows version 1 ignores them, as the rule above says, and still shows something true: its bar is `slain` of `monsters`, with a notch where the door opens.

**Order.** On every way in (opening, coming back after death, logging in inside) the client gets 1, then 2 with everything the group has explored so far, then 3 and 4. After that 2, 3 and 4 come when something changes, at most once a second each. 5 comes when the player leaves or the dungeon is gone.

**Same tick.** 1 and the 2 with what is explored are sent in the same tick as the teleport into the dungeon, and 5 in the same tick as the teleport out of it. On a login inside, also one that takes over a character whose connection was lost, they come with the first map tick. Going straight to another area (recall, or waking up after death) ends the connection to this server without a 5: what a connection said about a dungeon ends with it. So the client never has a tick in which the character is in the dungeon without its map, or outside with it.

**Positions.** The left and top edge in kind 1 are map positions of area 14, the same numbers the client uses for the character (`EXT_SV_PARTY` sends the members' places the same way). All `x` and `y` in kinds 2 and 3 count from that edge, 0 to width - 1 and 0 to height - 1. Width and height are 34 today and can differ by type: take them from the message. The next dungeon may lie at the same place, so throw everything away at each kind 1.

**1 start.** `number` is different for every dungeon until the area server restarts: the same number means the same dungeon as before. `flags`: 1 this player gets the reward for the first time at this level. `type name` is for the title, such as "Crypt". `version` is 2.

**2 tiles.** What the group knows, whoever of them saw it. 0 not explored, 1 floor, 2 wall, 3 door. A tile with 0 inside a run means "nothing new", leave what is there. A tile can come again with another value (the boss's door is 3 while it is sealed, and 1 when it is open), the last one counts. Nothing is ever sent about unexplored tiles, so there is nothing to hide on the client's side. The whole map fits in one message, at most 450 bytes at 34 x 34.

**3 marks.** Always the complete list, it replaces the one before. `id` stays the same for a mark as long as the dungeon lives. `what`:

| | | | |
|---|---|---|---|
| 1 | experience shrine, only from version 1 | 5 | old shrine, works once per character |
| 2 | military shrine | 6 | entrance, and the way out |
| 3 | enhancement shrine | 7 | boss |
| 4 | welding shrine | 8 | gate that opens when the boss of level 99 is dead |

An unknown `what` gets a neutral mark with its name. The boss comes when his door opens, or when somebody has seen his place. There is one shrine at most, and it comes when the boss is dead, never before, not even if somebody stood beside it: the message that brings it is the moment to show it. `flags`: 1 explored, somebody of the group has seen the place; without it the mark may lie in the dark: show the mark, no way to it. 2 done: this player has used the shrine, or the boss is dead; draw it dimmed. The name is for a tooltip, such as "Shrine of the Army".

**4 state.** `bar`: how full the bar is that opens the boss's door, 0 to 255, and 255 is never sent before the door is open. Every monster slain moves it, an elite more than others. Draw it as a bar without any number. `boss`: 0 behind his sealed door, 1 the door is open, 2 dead. `state`: 0 open, 1 the boss is dead, 2 closing. `slain`, `monsters` and `pay` are for clients that don't know the bar, don't show them: players are not to count. `closes in` is counted down by the server, sent when it starts, when it stops (65535) and every 10 seconds between: count down yourself in between. `rewards left`: 1 if the shrine is there and this player hasn't used it yet, else 0.

**5 end.** 0 the player is outside (he may come back while it is open), 1 the dungeon is closed. Put the map and the panel away for both.

**Sprites.** The crypt uses the tiles the old dungeons had, all of them in the 3D client's `tiles.csv`: walls 15246 to 15249, floor 15237 to 15245, skulls 15279 and 15280, steel door 20124 as the way out. The gate behind the last boss is 15541. New in use, each with a model already: 59391 experience (the shrine of continuity's, which the new dungeons don't have), 59396 military, 59402 welding (until now it looked like enhancement, 59394). The old shrines keep theirs, so a sprite tells the kind of shrine without any message.
