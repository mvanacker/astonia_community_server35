# Random dungeons

Area 14. The Apprentice opens one for a player and his group: rooms full of undead, the Skelly Lord at the end, shrines that pay for the monsters slain. Every dungeon is new. The mazes of 3.5 are still in the code, see "The switch".

Code: `src/dungeon.h` (every number there is to tune), `src/dungeongen.c` (layouts and their checker, types), `src/dungeonrule.c` (monsters, pay, who may what, messages), `src/dungeonlive.c` (the dungeons on the map), `src/dungeonmob.c` (monsters and boss), `zones/14/dungeon.itm` and `dungeon.chr`. 3.5's: `src/random.c`.

## For players

Said to the Apprentice: `create 20` (or `open`; without a number the highest level he may), `enter`, `list`, `help`.

- **Who may enter:** the opener and those of his group who stand in the Apprentice's hall at that moment, as long as the dungeon exists, whatever becomes of the group. Nobody else, by no way: others are put out at once. So a shrine of welding can't be sold.
- **One at a time:** nobody opens another while he, or anybody in his group, belongs to one whose boss lives. There is no starting anew. An unfinished one is given up by staying out of it until it collapses.
- **Coming back** is allowed, after death too: `enter`.
- **It collapses** when nobody has been inside for 10 minutes, or 1 minute after the boss is dead and everybody has taken his rewards. Those inside are told at 60, 30 and 10 seconds and then stand in the hall, so nobody needs a recall. It waits while a player in there is dying. What is left behind: see "Left behind". A rare shrine still unused gives 4 more minutes, and a member who left or died less than 5 minutes ago is waited for while he has rewards left.
- **Levels** 10 to 99. The dead boss opens the next one, for everybody inside (or there before it collapses, whether he slew anything or not) for whom he was at most one level above what they could open. What was reached in the old mazes counts. The shrines of continuity are gone, their exp is part of what the boss pays. Behind the boss of 99 the gate opens that the shrine of 99 opened: the hall with the Wizard of Yendor. If somebody or something is on its place, it opens on a free tile beside it, and if there is none, as soon as there is. (The Warped World was never behind it, it is open from the hall.)

**Left behind.** What somebody left in the dungeon goes to the grave keeper when it collapses and is in his depot at his next login: everything in the bodies of players, and of the rest what is worth something, also what lay at his feet because his backpack was full. On the ground whoever put it down counts as the owner (if that isn't known, the opener), in the body of a monster each member gets his own share back. Money, potions and what the looting rules call trash (`src/lootrule.h`) go with the dungeon, and so does what has decayed before, 5 minutes after the kill or the drop as everywhere. Only what the boss gave doesn't decay. `keep_things()` in `src/dungeonlive.c`, `exchange_grave()` in `src/exchange.c`.

## Pay

Every shrine and the boss pay by the share of monsters slain **while that player was inside**: 90% of them (`DUN_FULL_PAY`) pay everything. With less, a shrine says what it would pay and wants a second touch. The rare shrines need the full share. So running past everything to the boss opens the next level, and pays next to nothing until the others are slain too.

**The first time at a level counts from 50% of the full pay on** (`DUN_FIRST_SHARE`, so 45% of the monsters). Below that the boss gives neither its exp and points nor the item, and the level isn't marked as paid: it can be had in full another day. At 50% or more it is marked, pays by the share, and grows with every monster slain afterwards. That holds too for who died early or came in after the boss was dead: he may reach the 50% with the monsters that are left. Who has slain nothing gets the next level and nothing else. At a level that is paid already, the chances of the boss's item and orb are worth the share.

| | Once at each level | Every time |
|---|---|---|
| Boss | exp: a tenth of that level (`DUN_FIRST_LEVEL`), at least twice a run's; 5 + level / 3 military points; an item for any slot | such an item in 1 of 6 runs; an orb of one skill (docs/skillorbs.md) in 1 of 100 |
| Shrine of Experience | | what is missing from his own part of the monsters' exp to the same time's pay in the pentagrams, at least 30% of it. Finding it shows the group where the other shrines are |
| Shrine of the Army | | military points, 1.73 on average at level 10 to 4.53 at 90 |
| Shrine of Enhancement | | strength for the orb in the backpack: 60% of the stones found in the pentagrams in the same time |
| Shrine of Welding | | in 1 of 250 dungeons, from level 40 on. One weld for each member: the shrine itself remembers who had his (`GEARSMITH_HERE`) |
| One of 3.5's other shrines | each works once per character | in 1 of 8, one that the opener hasn't used: saves, military, bribes and so on (`dun_old[]`) |

Points, strength, orbs of one skill and welding shrines count in full down to 5 levels below oneself and 5% less for each level below that, so nobody races through easy dungeons for them. Exp is paid as if the dungeon were at most 5 levels above oneself.

**Military points** count as part of what a run is worth, beside exp, strength for orbs and items, since the exp of missions grows with rank (docs/missions.md). A run pays the fair points of that table for its 8 minutes, so somebody who spends his time on dungeons and somebody who hunts demons keep the same rank. The first runs of all levels together give 2,055 points on top, rank 12 by themselves.

**Beside the pentagrams**, for a run of 8 minutes at one's own level (`DUN_RUN_TIME`):

| Level | Pentagrams, exp in 8 minutes | Dungeon again | Dungeon, first time, on top | Points: pentagrams, again, first time |
|---|---|---|---|---|
| 10 | 2,266 | 2,266 | 4,532 | 1.73, 1.73, 8 |
| 20 | 4,266 | 4,266 | 8,532 | 1.73, 1.73, 11 |
| 30 | 6,666 | 6,666 | 13,332 | 2.00, 2.00, 15 |
| 40 | 10,400 | 10,400 | 26,576 | 2.80, 2.80, 18 |
| 50 | 16,000 | 16,000 | 51,520 | 3.33, 3.33, 21 |
| 60 | 21,866 | 21,866 | 88,584 | 3.86, 3.86, 25 |
| 70 | 30,533 | 30,533 | 140,168 | 4.40, 4.40, 28 |
| 80 | 38,666 | 38,666 | 208,672 | 4.53, 4.53, 31 |
| 90 | 41,600 | 41,600 | 296,496 | 4.53, 4.53, 35 |

The pentagrams' numbers are the table of docs/missions.md (a normal player with the normal rank, missions included; a model), written into `rate[]` and `point_rate[]` in `src/dungeonrule.c`. They hold only with missions that pay by rank: on a server without those, dungeons pay up to three times what pentagrams do. Its numbers from 80 to 100 are about 30% uncertain. The hell pentagrams (level 103 to 118) pay more than any dungeon, which ends at 99. A group shares the exp of its kills as everywhere, and each member has his own shrines. His shrine of experience takes off only the part of the kills he had himself, so a run brings each member of a group 95% to 98% of what it brings somebody alone (levels 20 to 99, 2 to 6 players, `tests/unit/dungeonlive_test.c`). Who stays away from the fights has at least the part of an even split taken off, and so earns less.

`python tools/builds/dungeonrate.py` plays runs with the same model. Normal players in typical gear take 290 to 430 seconds at their own level, so about 8 minutes with the breaks between two runs. Warriors live at every level up to 90. Mages live up to 60 and in 83% to 92% of the runs from 70 to 90; five levels above oneself they die in 8% to 50%. A model, not measured with players: watch `ev=dungeon` (docs/telemetry.md) and set `DUN_RUN_TIME`.

**Levels 90 to 99 alone**, 30 runs of the same model for each, the best of the builds (so a little too kind), for players of level 90 and 100:

| Lives through a run | Level 90 dungeon | 93 | 96 | 99 |
|---|---|---|---|---|
| Warrior, typical or best gear | 100% | 100% | 100% | 100% |
| Mage, typical gear | 77% | 60% | 57 to 60% | 40 to 43% |
| Mage, best gear | 83 to 87% | 67 to 100% | 73 to 87% | 43 to 87% |

All deaths were on the way, none at the boss. Whoever dies may come back and go on. Warriors manage here what they don't against the demons of the pentagrams, since the monsters' values grow more slowly above 55 (`dun_value[]`). If mages should do as well, weaken `CASTER` or the last lines of that table.

**To level 100** the model counts 454 hours with pentagrams only and 405 with every dungeon done once on the way, so the first runs fit the aim of 400 to 500. With the sixth of a level that 3.5's shrine of continuity paid it would be 373: `DUN_FIRST_LEVEL` is that number.

## Groups

Monsters for 1 to 6 players: 100, 130, 155, 175, 190, 200% as many, with 100, 135, 170, 210, 250, 290% of the hitpoints (`dun_size_count`, `dun_size_hp`). It goes by how many were there at the opening.

## Layouts

34 x 34 tiles, cut into rooms again and again, a tree of doors and a few more, eight shapes of rooms, groups of monsters with one always in the way out of a room, shrines spread over it. `dun_check()` refuses what isn't good, and the next seed is tried:

| Refused because | of 42,219 |
|---|---|
| no room fit for the boss | 24.2% |
| the boss less than 40 steps from the entrance | 13.3% |
| fewer than 60 or more than 90 monsters (one player) | 7.1% |
| fewer than 4 groups on the way to the boss | 3.4% |
| a dead end of 10 steps or more with nothing in it | 3.2% |
| shrines less than 12 steps apart | 1.4% |
| together | 52.6% |

It also wants everything reachable, no spot that blocks the way, no empty rooms, and nobody within 8 steps of the entrance; the generator never failed those. At most 15 were refused in a row.

## On the map

49 at once in one process of area 14 (7 x 7). Monsters are made when a player sees their group within 14 tiles or comes within 6, and go back into the layout when nobody has been near for 20 seconds and they are unhurt. Measured with all 49 open and a player fighting in the middle of each: 2 to 7 ms of work a tick (41.7 ms is all there is), 1,300 to 1,700 of the area's 2,048 characters, up to 9,600 items. Opening takes up to 13 ms. Beyond four fifths of the characters the Apprentice opens no more. For more players, run a mirror of area 14.

In a dungeon worn items give at most what is reasonable for its level (docs/binding.md).

## A new type

An entry in `dun_type[]` (`src/dungeongen.c`): name, boss with his template and the kind of his marked attacks, wall and floor sprites, size of the rooms, table of groups, and the template of each kind of monster in `zones/14`. `RANDOM(dun_types)` picks one at the opening. `tests/unit/dungeon_test.c` checks every type in the table.

## The switch

`new_dungeons 0` in the config, or `AS35_NEW_DUNGEONS=0`, and a restart of the servers: the mazes of 3.5 are back, with shrines of continuity, and demon lords leave orbs of one skill again.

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
