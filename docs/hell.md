# Hell

The pentagrams of Astonia 3 above the ice, back in Astonia 4 as an area of their own: **area 27**. Demons of level 103 to 118, the hardest pentagrams there are, for players from level 100 on, and the only place with Hell Stones.

Astonia 3 had them in area 25, which 3.5 gave to Rodney's Warped World. That stays as it is. 27 was the first free number; 34 is kept for Teufelheim.

## The area
- **Way in**: the door in Brannington (area 29, at 223,173) that was Hell's in Astonia 3. 3.5 had left it pointing at area 25. One arrives at 53,3. A spare template in Aston (`zones/3/aston.itm`) leads there too but is on no map. **Way out**: the door beside the way in, back to Brannington. There is no teleport station, as in the other pentagram areas.
- **Map**: `zones/27/hell_pents.map`, Astonia 3's tile for tile: 108 x 256, eight sections of ash rock, lava, ice and snow with 24 to 27 pentagrams each, 202 in all, 34 lights. Section 1 calls demons of level 103 and 104, section 8 of 117 and 118. Like the ice they can be used by players up to 12 levels above the stronger demon of a section, so the last closes at level 130.
- **Clan spawners**: Astonia 3's doors to the spawners of level 160 (2) and 200 (1) in area 30 stand here again. They ask for what every spawner door asks for.
- **Six extra sections** (Astonia 3's `teufel.map`, same levels) are left out, and so are the six items on the floor that led there; the ground is ordinary floor now. They were made because the last level was crowded. Dense pentagrams call about three demons each, so Hell holds some 600, and if it is ever crowded, a second server for area 27 (a mirror) doubles that without a new map.
- **Names and sound**: section 143, "Hell Pents", with the sounds of a dry dungeon (`src/area.c`).

## The demons
Everything that holds for pentagrams holds here (docs/pentagram_quest.md): groups of about three, no armor, Astonia 3's weapon values, Pulse, extra fire damage, kill exp, lucky pentagrams, missions and lords. Which areas those are stands in one place, `pent_area()` in `src/demonkind.c`.

- **Strength**: the skills follow Astonia 3's Hell (121 at level 103 to 142 at 118) and go on from where the ice ends (125 at 102): 126 to 143. They have Fire and Freeze, Lightning and Heal, no Warcry. All in `zones/27/hell_pents.chr`.
- **Kinds**: small, big and caster as in earth and fire. The caster throws fireballs from afar and knows the spells of the ice demons too.
- **Drops**: a Hell Stone in 13% of the groups (earth 7, fire 9, ice 11). One group in 10,000 carries a potion of forgetfulness, as in Astonia 3, which takes back all professions and drops nowhere else. Magic items, weapons and armor as in the ice, of the highest tier.
- **Bosses**: one in each section, in a closed room behind a door that opens for 30 seconds after a solve and lets people out at any time. Level 104, 106 and so on to 118, always a big one with three times a big one's health (`HELLBOSS_HEALTH`), nearly always with a Hell Stone. He comes back after 10 minutes, as in Astonia 3.

## The lord of Hell
A mission for demons of up to level 118 (`MISSION_MAX_LEVEL`) ends with the Hell Demon Lord if its last demon falls here. He is built like the others (body of 3 x 3 tiles, essence, stones, orbs), his stones are Hell Stones. He uses fire and ice in turns, never both in the same wave, so one always sees which comes next. All marks are from the attacks of the fire and the ice lord (`src/lordattack.c`), and from every tile a way out of every attack is tested.

| After | First | Then | Last |
|---|---|---|---|
| 50 demons | 8 fireballs from himself | a narrow lane of lightning where you stood | |
| 100 | a lane 3 wide | 8 fireballs | |
| 200 | both diagonals | 12 fireballs | |
| 400 | 8 fireballs | a cross of two lanes | 8 fireballs between the first |

## Who can hold out there
From the model (`python tools/builds/exprate.py hell --level 110 --gear max`): dense pentagrams, missions running, every time the build that dies least, 4 hours each. In brackets: more than one death in two hours. "One of three" stands for a party of three warriors who take a demon of every group each, so his kills are single demons. The model knows no class skills, no blessings from others and no healer, so real groups do better.

Warriors, exp per hour, deaths per hour:

| Demons up to level | 100, best gear, alone | 100, best gear, one of three | 100, ordinary, one of three | 110, best gear, alone | 110, best gear, one of three | 110, ordinary, one of three | 120, best gear, one of three | 120, ordinary, one of three |
|---|---|---|---|---|---|---|---|---|
| 100 (ice) | 75,256, 0.0 | 71,619, 0.0 | 55,147, 0.0 | 30,300, 0.2 | 48,512, 0.0 | 35,981, 0.2 | pays nothing | pays nothing |
| 102 (ice) | 75,734, 0.0 | 70,426, 0.0 | 57,205, 0.0 | (27,266), 1.0 | 46,329, 0.0 | 32,356, 0.0 | pays nothing | pays nothing |
| 104 | (58,382), 2.2 | 72,190, 0.0 | 49,680, 0.5 | (13,249), 3.2 | 47,679, 0.0 | (23,574), 2.0 | pays nothing | pays nothing |
| 106 | (39,953), 3.2 | 65,220, 0.0 | (26,908), 3.2 | (20,445), 4.2 | 37,691, 0.2 | (20,655), 4.7 | pays nothing | pays nothing |
| 108 | (20,074), 6.2 | 58,673, 0.0 | (33,369), 2.5 | (2,507), 8.6 | 45,085, 0.5 | (28,075), 2.5 | pays nothing | pays nothing |
| 110 | (20,696), 5.7 | 56,337, 0.0 | 41,800, 0.5 | (16,014), 5.9 | 47,359, 0.0 | 36,685, 0.0 | 34,481, 0.0 | (22,548), 1.2 |
| 112 | (1,475), 9.1 | 43,478, 0.2 | (20,762), 5.0 | (228), 9.3 | 49,333, 0.0 | (29,225), 1.7 | 36,037, 0.0 | (10,097), 4.7 |
| 114 | (17,598), 6.4 | 50,720, 0.0 | 36,078, 0.0 | (17,396), 5.6 | 47,579, 0.0 | 31,621, 0.5 | 33,616, 0.2 | (13,656), 3.4 |
| 116 | (722), 9.5 | (32,829), 1.5 | (16,873), 4.2 | (1,329), 9.0 | (38,174), 1.7 | (24,013), 2.7 | (28,954), 0.7 | (14,312), 2.7 |
| 118 | (577), 9.4 | 34,268, 0.2 | (25,110), 1.5 | (730), 9.2 | (25,233), 3.4 | (10,633), 4.7 | (27,275), 1.5 | (17,403), 2.7 |

- **Alone** the best warriors stand the whole ice and no section of Hell for long. An ordinary one already dies now and then at the end of the ice.
- **Three good warriors** hold six sections safely and the last two with losses. Three ordinary ones hold the first and some of the middle.
- **Blows**: a warrior of level 100 in the best gear swings about 7 times for an average demon of the last ice section, misses included, 8 times in the first section of Hell, 13 times at demon level 110 and 15 times at 114. So the two blows of the lower pentagrams end before Hell, as decided.
- **Mages** can't live at the end of the ice in the model, and not here. That is the known gap from demon level 90 on (docs/pentagram_quest.md, "Pulse"), not something of Hell.
- **Above level 100 nobody gets stronger** by level alone: the caps of skills and gear are reached. So the level of a demon decides, not that of the player.
- **Exp**: one of three good warriors makes about as much as in the last ice section: 70,000 to 72,000 an hour in both at level 100, 46,000 to 49,000 at level 110. Alone the ice pays the best warrior 75,000 at level 100 and 30,000 at 110, as its demons are too far below him by then. At 120 it pays nothing and Hell about 35,000 in a group.
- **The next section up pays no more**: kills get slower about as fast as they get worth more. What draws people deeper are the level (from 110 on the first sections pay less and less), stones, bosses and missions.
- **If that is too hard**: 5% less skill makes the first section safe for the best warrior alone, 10% less the first six (one death an hour in the sixth). Only `zones/27/hell_pents.chr` and `hell_boss.chr` have to change; the level is reckoned from the skills, so what they lose in Attack and Parry has to go into something harmless, such as Regenerate and Meditate.

These numbers let the big demons of the ice strike their heavy blow as the server does. The older tables of `exprate.py` don't, and weren't made again.

## Sprites of the map
Checked against `Content/Data/tiles.csv` of the Unreal client (2027-01-01): **all are there**.

| What | Sprites | In the Unreal client |
|---|---|---|
| Ash rock, floor | 59002 to 59019 | floor Basalt |
| Lava | 14361 | floor Basalt and prop Lava_A |
| Ice, floor | 21370 to 21378, 21438 to 21441, 21661, 21751, 21754 to 21758 | floor Ice |
| Ice, slabs | 21600 | floor IceSlab |
| Snow | 21390 to 21398, 21400 to 21408 | props Snow_Field and Snow_Thin |
| Snow on the ground | 21730, 21732 to 21734 | ground layer 10 |
| Rock walls | 14303 to 14311, low ones 14312, 14315 to 14320, gate 14339, 14341 | props Basalt_*_Buttress, Basalt_Low_*, Basalt_Gate_Buttress |
| Ice walls | 21430 to 21433, 21500 | props Ice_*_Buttress, wall icemarble |
| Other walls | 14120 to 14123, 14129, 14130 | wall gloom |
| Pentagrams | 50482 and 50486 on walls, 50490 on the floor, lit ones 50483 to 50485, 50487 to 50489, 50491 to 50493 | props Pent_Wall, Pent_Floor and their colours |
| Doors | 14175 way out, 20124 bosses and clan spawners, 20666 the door in Brannington | props Door_Slab, Door_Steel, Door_Crypt |
| Light | 21660 | prop Ice_Lamp |

The demons have the new sprites **712 (small), 713 (big), 714 (caster) and 715 (lord)**, for clients that say 3 with `EXT_CL_KINDS` (docs/protocol.md). Until a client has models for them it gets the fire demons 703 to 705 and the fire lord 710, or without the message Astonia 3's sprite 361, which the community client has.

## Where the code names earth, fire and ice
For the next pentagram area. Changed for Hell:

| Place | What |
|---|---|
| `src/demonkind.c`, `demonkind.h` | `pent_area()`, sprites, `demonkind_look()` for older clients |
| `src/demonkind_hook.c`, `src/drvlib.c` (3 places) | ask `pent_area()` |
| `src/pents.c` `penter_kind()` | what stands on the map: big or caster, bosses by class |
| `src/missionlord.c`, `src/lordattack.c` | element, name, stone and attacks of the lord |
| `src/mission.h` | `MISSION_MAX_LEVEL` |
| `src/server.c`, `src/area.c`, `src/questway_data.c` | characters an area may hold, section name and sound, ways between areas (`tools/quests/ways.py`) |
| `src/database.c` | adds the area's row to a database made before there was Hell |
| `start`, `docker/Dockerfile`, `docker/docker-entrypoint.sh`, `docker/play.yml`, `install/merc.sql`, `tests/smoke/` | the list of areas, now 31 servers |
| `tools/builds/pentmap.py`, `demons.py`, `exprate.py` | the model |

Looked at and right as they are: `src/alchemy.c` and `src/tool.c` know the Hell Stone, `src/death.c` the classes 388 to 411 of Hell's demons, `src/pents.c` and `src/essence.c` go by level, `src/date.c` switches daylight for other areas, `src/create.c` is about players who look like demons, the military titles in `src/mission.c` ("Warden of the Ice Pentagrams") are names only.
