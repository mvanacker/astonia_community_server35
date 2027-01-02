# Hell

The pentagrams of Astonia 3 above the ice, back in Astonia 4 as an area of their own: **area 27**. Demons of level 103 to 118, the hardest pentagrams there are, for players from level 100 on, and the only place with Hell Stones.

Astonia 3 had them in area 25, which 3.5 gave to Rodney's Warped World. That stays as it is. 27 was the first free number; 34 is kept for Teufelheim.

## The switch
**Hell is shut by default.** `hell_pents 1` in the config, or `AS35_HELL_PENTS=1`, and a restart of the servers open it. While it is shut the door in Brannington lets only gods through and the governor's strongest demons are those of level 102; the area itself runs, so that somebody inside can still leave. Its table is made for characters without any limit on raised skills (see "How strong they are"); with skills to 120 it is too strong and has to come down first (docs/skill-limit.md, "Open").

## The area
- **Way in**: the door in Brannington (area 29, at 223,173) that was Hell's in Astonia 3. 3.5 had left it pointing at area 25. One arrives at 53,3. A spare template in Aston (`zones/3/aston.itm`) leads there too but is on no map. **Way out**: the door beside the way in, back to Brannington. There is no teleport station, as in the other pentagram areas.
- **Map**: `zones/27/hell_pents.map`, Astonia 3's tile for tile: 108 x 256, eight sections of ash rock, lava, ice and snow with 24 to 27 pentagrams each, 202 in all, 34 lights. Section 1 calls demons of level 103 and 104, section 8 of 117 and 118. Like the ice they can be used by players up to 12 levels above the stronger demon of a section, so the last closes at level 130.
- **Clan spawners**: Astonia 3's doors to the spawners of level 160 (2) and 200 (1) in area 30 stand here again. They ask for what every spawner door asks for.
- **Six extra sections** (Astonia 3's `teufel.map`, same levels) are left out, and so are the six items on the floor that led there; the ground is ordinary floor now. They were made because the last level was crowded. Dense pentagrams call about three demons each, so Hell holds some 600, and if it is ever crowded, a second server for area 27 (a mirror) doubles that without a new map.
- **Names and sound**: section 143, "Hell Pents", with the sounds of a dry dungeon (`src/area.c`).

## The demons
Everything that holds for pentagrams holds here (docs/pentagram_quest.md): groups of about three, no armor, Astonia 3's weapon values, Pulse, extra fire damage, kill exp, lucky pentagrams, missions and lords. Which areas those are stands in one place, `pent_area()` in `src/demonkind.c`.

- **Strength**: the raised skills follow Astonia 3's Hell (121 at level 103 to 142 at 118) and go on from where the ice ends (125 at 102): 126 to 143. They have Fire and Freeze, Lightning and Heal, no Warcry. All in `zones/27/hell_pents.chr`. What makes them as hard as they are stands apart, see "How strong they are".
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

## How strong they are
**One table: `zones/27/hell_strength.itm`**, an entry for each level with what its demons, its boss and the lord have beyond their raised skills: offense, defense, Immunity, Fire and Lightning. The raised skills make the level, so the level stays whatever stands there. Each point counts in full (`IDR_STRENGTH`, `create.c` `update_char()`), not only up to half of the raised value as with gear, and does nothing for a player. After a change: `python tools/builds/hell.py groups --level 110`, and the two rows of numbers in `tests/unit/pents_test.c`.

It is made for characters **without a limit on raised skills**, where only the exp price holds them back. With the limit of 100 nobody lives here, not even five in the best gear (1.7 to 9 deaths an hour each), so this table belongs on a server together with that change.

| Demon | Attack | Defense | Immunity | Fire | Added by the table |
|---|---|---|---|---|---|
| ice 102 | 828 | 819 | 275 | none | |
| 103 | 1091 | 1082 | 377 | 327 | 260, 100, 50 |
| 118 | 1304 | 1295 | 448 | 378 | 350, 130, 60 |

For comparison, the best attack and defense of a warrior without the limit: about 1190 at level 100, 1300 at 110.

Without the table (all zeros) every class of level 100 in the best gear lives in every section alone, five blows a demon, and Hell would be no harder than the ice. Mages would even end a demon with two casts. That is why Immunity had to rise too, not only Attack and Parry.

## Who can hold out there
From the model (`tools/builds/hell.py`): dense pentagrams, missions running, 4 hours each, of 6 to 8 builds the one that earns most and dies at most once in four hours. Exp per hour, in brackets swings or casts for each demon, misses included. "Dies 2.2" is how often an hour if no build holds out. A group is players of one kind who share the demons evenly. The model knows no class skills, no Bless from others and no healer, so mixed groups do better. A Seyan'Du is taken for a warrior without Rage who casts nothing but Pulse, so the real one is a little better as well.

**Level 100, best gear**

| class | demons | alone | one of 2 | one of 3 | one of 5 |
|---|---|---|---|---|---|
| warrior | ice 102 | 418,999 (4) | 309,815 (5) | 250,663 (5) | 205,130 (3) |
| warrior | Hell 104 | 374,004 (6) | 318,292 (6) | 273,322 (6) | 224,222 (4) |
| warrior | Hell 110 | 292,077 (8) | 240,459 (8) | 213,172 (8) | 172,600 (6) |
| warrior | Hell 114 | dies 0.5 | 60,682 (14) | 71,888 (12) | 73,132 (8) |
| warrior | Hell 118 | dies 7.4 | dies 1.0 | 55,224 (19) | 61,815 (14) |
| mage | ice 102 | 548,641 (2) | 356,039 (3) | 302,138 (3) | 238,349 (2) |
| mage | Hell 104 | 529,920 (3) | 405,788 (4) | 343,331 (4) | 305,143 (2) |
| mage | Hell 110 | dies 4.2 | 322,655 (5) | 273,577 (5) | 228,410 (4) |
| mage | Hell 114 | dies 3.9 | 90,893 (7) | 102,108 (6) | 110,555 (4) |
| mage | Hell 118 | dies 6.2 | 61,792 (14) | 87,004 (9) | 105,853 (5) |
| Seyan'Du | ice 102 | 422,421 (5) | 322,819 (5) | 250,721 (5) | 202,274 (3) |
| Seyan'Du | Hell 104 | dies 0.5 | 298,936 (7) | 272,041 (6) | 222,910 (4) |
| Seyan'Du | Hell 110 | dies 7.9 | 215,241 (11) | 186,495 (11) | 158,484 (7) |
| Seyan'Du | Hell 114 | dies 5.7 | 39,799 (26) | 66,048 (16) | 61,125 (12) |
| Seyan'Du | Hell 118 | dies 9.3 | dies 5.2 | dies 1.0 | dies 0.5 |

**Level 100, ordinary gear**

| class | demons | alone | one of 2 | one of 3 | one of 5 |
|---|---|---|---|---|---|
| warrior | ice 102 | 390,738 (5) | 316,650 (5) | 267,866 (5) | 201,602 (3) |
| warrior | Hell 104 | 255,289 (9) | 249,263 (7) | 236,962 (7) | 205,176 (4) |
| warrior | Hell 110 | dies 9.0 | 154,205 (18) | 154,676 (14) | 129,455 (9) |
| warrior | Hell 114 | dies 2.7 | dies 0.5 | 53,136 (19) | 52,324 (14) |
| warrior | Hell 118 | dies 9.1 | dies 4.0 | dies 2.0 | 31,893 (36) |
| mage | ice 102 | 525,005 (2) | 362,935 (3) | 288,404 (3) | 241,081 (2) |
| mage | Hell 104 | dies 1.0 | 397,322 (4) | 331,759 (4) | 295,889 (2) |
| mage | Hell 110 | dies 4.2 | 247,345 (8) | 242,237 (6) | 223,661 (4) |
| mage | Hell 114 | dies 4.2 | 86,194 (7) | 94,558 (7) | 108,248 (5) |
| mage | Hell 118 | dies 8.4 | dies 4.2 | dies 2.7 | 87,061 (7) |
| Seyan'Du | ice 102 | 406,943 (5) | 296,844 (5) | 256,474 (5) | 203,087 (3) |
| Seyan'Du | Hell 104 | dies 3.9 | 229,243 (8) | 175,059 (12) | 190,147 (5) |
| Seyan'Du | Hell 110 | dies 8.7 | dies 1.2 | 116,670 (22) | 108,131 (15) |
| Seyan'Du | Hell 114 | dies 8.2 | dies 1.2 | 30,994 (37) | 32,315 (29) |
| Seyan'Du | Hell 118 | dies 9.3 | dies 5.2 | dies 5.7 | dies 1.5 |

**Level 110, best gear**

| class | demons | alone | one of 2 | one of 3 | one of 5 |
|---|---|---|---|---|---|
| warrior | ice 102 | 400,986 (4) | 296,115 (5) | 249,416 (5) | 199,743 (3) |
| warrior | Hell 104 | 388,085 (5) | 333,119 (5) | 289,179 (5) | 238,690 (3) |
| warrior | Hell 110 | 444,355 (6) | 363,955 (6) | 318,566 (6) | 252,279 (3) |
| warrior | Hell 114 | 438,919 (6) | 349,655 (7) | 305,194 (6) | 238,048 (5) |
| warrior | Hell 118 | dies 1.0 | 322,719 (8) | 274,080 (8) | 216,982 (6) |
| mage | ice 102 | 597,740 (2) | 408,547 (2) | 317,639 (2) | 233,489 (1) |
| mage | Hell 104 | 644,134 (2) | 436,712 (3) | 354,866 (3) | 307,497 (1) |
| mage | Hell 110 | 733,549 (2) | 502,783 (3) | 401,771 (3) | 319,026 (2) |
| mage | Hell 114 | 637,263 (3) | 463,911 (4) | 398,447 (4) | 334,015 (2) |
| mage | Hell 118 | dies 0.5 | 451,220 (4) | 385,940 (4) | 294,839 (3) |
| Seyan'Du | ice 102 | 394,007 (4) | 297,844 (5) | 238,149 (5) | 198,385 (3) |
| Seyan'Du | Hell 104 | 400,308 (5) | 311,420 (5) | 287,814 (5) | 236,613 (3) |
| Seyan'Du | Hell 110 | 400,773 (7) | 343,944 (6) | 308,587 (6) | 249,508 (3) |
| Seyan'Du | Hell 114 | dies 2.0 | 330,804 (7) | 310,872 (7) | 228,581 (5) |
| Seyan'Du | Hell 118 | dies 4.9 | 244,996 (11) | 229,228 (9) | 192,780 (7) |

**Level 118, ordinary gear**

| class | demons | alone | one of 2 | one of 3 | one of 5 |
|---|---|---|---|---|---|
| warrior | Hell 110 | 383,255 (6) | 322,714 (7) | 275,493 (6) | 226,261 (4) |
| warrior | Hell 114 | 431,516 (6) | 355,916 (7) | 305,236 (7) | 238,925 (5) |
| warrior | Hell 118 | dies 0.5 | 347,890 (9) | 307,845 (8) | 233,336 (6) |
| mage | Hell 110 | 574,722 (3) | 414,365 (4) | 350,833 (4) | 294,243 (2) |
| mage | Hell 114 | 672,080 (3) | 478,981 (4) | 403,341 (4) | 336,710 (2) |
| mage | Hell 118 | 787,742 (3) | 560,088 (4) | 440,464 (4) | 346,415 (3) |
| Seyan'Du | Hell 110 | 385,098 (6) | 305,986 (6) | 271,657 (6) | 215,220 (4) |
| Seyan'Du | Hell 114 | 341,047 (9) | 315,579 (7) | 288,089 (7) | 219,908 (5) |
| Seyan'Du | Hell 118 | dies 8.7 | dies 0.5 | 245,740 (9) | 219,472 (6) |

**Level 118, best gear**

| class | demons | alone | one of 2 | one of 3 | one of 5 |
|---|---|---|---|---|---|
| warrior | Hell 110 | 441,863 (5) | 356,115 (5) | 295,944 (5) | 250,928 (3) |
| warrior | Hell 114 | 510,116 (5) | 402,243 (5) | 342,575 (5) | 258,702 (4) |
| warrior | Hell 118 | 578,773 (6) | 439,081 (6) | 390,824 (6) | 287,827 (4) |
| mage | Hell 110 | 691,763 (2) | 469,102 (3) | 360,298 (3) | 298,623 (1) |
| mage | Hell 114 | 791,235 (2) | 551,265 (3) | 411,656 (3) | 339,671 (2) |
| mage | Hell 118 | 805,126 (3) | 584,541 (4) | 457,618 (4) | 388,725 (2) |
| Seyan'Du | Hell 110 | 390,370 (5) | 356,342 (5) | 297,636 (5) | 245,933 (3) |
| Seyan'Du | Hell 114 | 475,855 (6) | 382,221 (6) | 337,156 (5) | 256,946 (4) |
| Seyan'Du | Hell 118 | 496,292 (6) | 406,889 (7) | 356,932 (6) | 279,063 (5) |

- **Alone from about 100**: with the best gear a warrior holds the first four sections, a mage the first. A Seyan'Du needs a partner or a few levels more. In ordinary gear the warrior holds the first section, the others don't.
- **Alone at 110**: the best gear holds seven sections as warrior or mage, five as Seyan'Du.
- **The last section alone** is for the best gear of level 118, and for a mage in ordinary gear. Two warriors of 118 in ordinary gear do it, or two of any class of 110 in the best.
- **Groups**: two in ordinary gear hold the first section at level 100 in every class, three of them as warriors or mages six sections.
- **Exp**: most of it comes from missions, which pay by army rank (docs/missions.md; here everybody has the rank that goes with his level). The first section pays at level 100 what the last of the ice pays, the best section at 110 a tenth (warrior) to a fifth (mage) more. Who is drawn here comes for the Hell Stones, the bosses and the lord as well.
- **In a group** pentagrams call more demons, and they count for the missions of all who fight (docs/groups.md, docs/pentagram_quest.md). Demons more than 10 levels above somebody are no mission, so from there on a section pays a fraction.
- **Blows**: 5 to 9 swings a demon for a warrior or Seyan'Du who holds out alone, 4 to 5 at the end of the ice. The two blows of the lower pentagrams end before Hell, as decided.
- **Mages earn about a half more than warriors**, in the ice as well as here. Without the limit their Fire grows faster than the demons' Immunity everywhere, which is a question for the whole game, not for Hell.

## What Astonia 3's players had
Hell was played in Astonia 3, by characters ours with the limit of 100 can't match (`tools/builds/hell.py v3`, by its own formulas, all exp spent, gear at its limit).

- **A cap of 115 on raised skills**, 100 for a Seyan'Du, 7 more for hardcore, and gear up to half of that on top (72.5% for a Seyan'Du). All of it can be paid at about level 100.
- **Super Max** beyond it, up to 250: 3 million exp for a point of a skill, 6 million for an attribute, and 2,000 gold, on top of the normal price. It gave few points: a warrior of level 100 can have 2 in all, 17 at 110 and 31 at 118. At 110 it is worth 27 of a warrior's 1010 points of attack, so the cap and not Super Max made the difference.

Tactics and Rage count about the same in both games.

| Warrior | Attack | Over the demon of 103 | 110 | 118 |
|---|---|---|---|---|
| v3, level 100 | 989 | +139 | +58 | -36 |
| v3, level 110 | 1010 | +160 | +79 | -15 |
| v3, level 118 | 1030 | +180 | +99 | +5 |
| ours with the limit, any level from 95, against v3's demons | 868 | +42 | -36 | -127 |

Astonia 3's demons fought with 826 at level 103, 904 at 110 and 995 at 118, and up to 4% more where nobody had been for long. By this measure a maxed warrior could hold all but the last sections alone there too, so ours should be about as hard as it was.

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
| `start`, `docker/Dockerfile`, `docker/docker-entrypoint.sh`, `docker/play.yml`, `install/merc.sql`, `tests/smoke/` | the list of areas, now 30 servers |
| `tools/builds/pentmap.py`, `demons.py`, `exprate.py`, `hell.py` | the model |
| `src/create.c`, `src/drvlib.h` | `IDR_STRENGTH`, what the demons of Hell have beyond their skills |

Looked at and right as they are: `src/alchemy.c` and `src/tool.c` know the Hell Stone, `src/death.c` the classes 388 to 411 of Hell's demons, `src/pents.c` and `src/essence.c` go by level, `src/date.c` switches daylight for other areas, `src/create.c` is about players who look like demons, the military titles in `src/mission.c` ("Warden of the Ice Pentagrams") are names only.
