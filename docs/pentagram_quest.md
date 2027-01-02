# Pents

## Kill Experience
One big source of experience in pents is kill exp, by the rules of Astonia 3 (see "Dense pents" below). With dense pents off it is 3.5's: the demon's level in exp (a level 12 demon gives you 12 experience points), nothing from 11 levels above him on.

A governor's mission pays for every demon of the chosen level by the army rank: a bonus of a fifth at level 20, more than everything else together from level 70 on (docs/missions.md).

## Pentagram Solves
Solves are rather unpredictable as they depend on the number of players in the area, and their tempo/participation. It can tripple the kill exp, or it can be almost negligible.

## Earth, Fire, Ice and Hell Stones
Pents are the main source of the stones needed to enhance items, those of Hell (docs/hell.md) the only one of Hell Stones.

## Equipment
NPC drops are the only source of (enhance-able) equipment, and not all NPCs even drop special items. The demons in pents are the **best source of special items**, and with dense pents of armor and weapons too.

## Military Points
Governor missions pay strictly per demon (`src/mission.h` holds all numbers): military points by the demon's level, experience by the army rank and at least the demon's level, and money for the Mercenary profession. The formulas, tables and what else pays points: docs/missions.md. The player picks 50, 100, 200 or 400 demons and their level, within 10 of his own, as often as he likes. A mission ended early pays its share, and fractions are kept for the next one, so it never matters how the demons are split up.

Instead of demons he can dig for silver in the Mine (say "silver"). So many units count as one demon of the same level and pay exactly what that demon pays: `MISSION_SILVER`, one number for each part of the Mine (golems of level 10 to 80). They are set so that an hour of digging earns about the points of an hour of demon missions in dense pents, which `tools/builds/minerate.py` estimates. Only silver that comes out of a wall of the agreed part counts, for whoever opened it, before the bonus of the Miner profession. Silver bought, split, stored or taken from golems never counts. The digger keeps all of it.

Rank n takes n x n x n points. Ranks 1 to 24 (Warlord, 13,824 points) are Astonia 3's names, 25 to 46 (97,336 points) ours. What missions pay goes by the points, which have no end. All names stand in one table, `rankname` in `src/mission.c`.

A demon counts for the player who did most of the damage. In dense pents a group of demons counts for every member of his party who fights, each with (100 + 25 a further member) / members of a demon, in 3.5's pents for the member whose turn it is (`docs/groups.md`).

## The demon lord
When a player has slain the last demon of a governor's mission, the ground trembles, and five seconds later a demon lord comes to him: Earth, Fire, Ice or Hell, after the area. The mission itself is solved and paid as before; the lord is a fight on top. All numbers are in `src/mission.h` (`LORD_*`), the attacks in `src/lordattack.h`, the rest in `src/missionlord.c`.

- **He** has the level and skills of the mission's demons and more health by the length of the mission. In dense pents (below) he has no armor like the demons there, weapons count in full against him, and he has the health of 8 of 3.5's demons per 100 (`LORD_HEALTH_DENSE`): 4 after 50, 32 after 400. With `/pents old` he keeps his armor and has 3 per 100 (`LORD_HEALTH`): 1.5 after 50, 12 after 400. By the model that is a fight of 15 to 50 seconds after 50 demons and of 2 to 8 minutes after 400 at the player's own level, longer against stronger demons. He casts nothing but his marked attacks. Silver missions and missions ended early bring no lord.
- **Whom he hunts**: the player whose mission it was. He strikes back at whoever strikes him, others may help, and the demons around stay out of it. If he can't reach or see the hunted for 8 seconds he appears near him again.
- **How big he is for spells** (`src/lordbody.h`): he walks, blocks, strikes and is struck on one tile, but is drawn 3 x 3 tiles big, and spells go by what one sees.
  - His 3 x 3 body (`LORD_BODY`) stops fireballs like anybody's, also those aimed past his centre. A player's lightning balls and Frostbolts go through him as through every monster, and a bolt hits him once when it enters his body (`docs/classes.md`). A fireball's blast hits him when it touches the body.
  - Lightning (from a ball or a Flash, 3 tiles), Fire Ring (1), Freeze (3), Pulse (2), Warcry (10) and Whirlwind (2) reach him when they reach any tile of his 5 x 5 hitbox (`LORD_HITBOX`). Always once, however many tiles.
  - Never through walls: a tile counts only if he has sight of it from his own, and the spell too.
  - His body never stops what starts inside of it, nor anything in the first tile beside its caster, or those who stand close would lose their fireballs. Then his own tile counts, as for everybody.
  - The fight driver (lag, `/autopulse`, monsters) knows all this. Other monsters are one tile big as ever.
- **Marked attacks**, one every 7 seconds: he stands still and marks the ground, 2 seconds later whoever stands on a mark is hit as by the spell of a demon 1.5 times as skilled. The hunted always stands on a mark at first and can always walk out. The lines end at walls and go on over lava, as fireballs do. Every attack that misses him gives him 15% of his hp and 60% of his mana back, since nothing regenerates in a fight. A longer mission's lord knows more attacks (`LORD_ATTACKS`: 1, 2, 3 and 4 after 50, 100, 200 and 400 demons):

| Lord | 1 | 2 | 3 | 4 |
|---|---|---|---|---|
| Earth: acid rain and mud on squares of 3x3, 4 seconds long | rain under you | mud on both sides of it | five squares like on a die | rain under you, then around it |
| Fire: a circle of fireballs from himself | 8 | 8, then 8 between them | three times 8 | 12, then 12 between them |
| Ice: lightning balls along lanes through you | one lane 3 wide | that and a narrow one across | both diagonals, then both straight | a lane, then the two beside it |
| Hell: both, fire from himself and ice along lanes through you | 8, then a narrow lane | a wide lane, then 8 | both diagonals, then 12 | 8, then both straight, then 8 between the first |

- **You can always walk off a mark.** Nobody is held by blows (since January 2027; before that whoever was struck got away in 1 try of 20 without Stealth, one try a second). That goes for players and monsters. Bodies still block: one strikes only straight ahead, and a diagonal step needs both tiles beside it free, so four around you leave no way at all. Demon lords mark the ground even then, bosses of random dungeons don't.
- **What they cost** (`python tools/builds/exprate.py lordhits`, dense pents, builds in typical gear, lord of your level to 5 above): one hit takes 7 to 15% of a warrior's life and 3 to 6% of a mage's (life counts hp and Magic Shield), staying in for 4 seconds of rain or two waves 14 to 30% and 6 to 13%. Right beside a fire lord three waves can hit. That is as much as 2 to 35 seconds of his blows for a warrior and 1 to 6 for a mage. Marks that cross hit once in each wave. Against a lord without marked attacks the fight is 1.2 to 1.7 times as long, as he can't be struck while you step out; after 100 demons 27 to 101 seconds for a warrior and 37 to 260 for a mage. In the model, which steps out of 85% of the attacks, both win all of these fights.

| Level, lord of the same level | His blows a second | One hit | Staying in | After 100 demons, without and with the attacks |
|---|---|---|---|---|
| 20 warrior / mage | 0.5 / 1.0 | 3 (9%) / 3 (4%) | 5 (17%) / 5 (7%) | 23 and 33 s / 50 and 66 s |
| 40 | 0.4 / 1.4 | 7 (14%) / 8 (6%) | 14 (28%) / 17 (12%) | 26 and 37 s / 50 and 83 s |
| 60 | 0.2 / 2.3 | 9 (12%) / 10 (5%) | 17 (25%) / 20 (10%) | 21 and 31 s / 57 and 76 s |
| 80 | 0.4 / 3.9 | 10 (11%) / 11 (5%) | 20 (22%) / 22 (10%) | 33 and 48 s / 86 and 125 s |
| 100 | 1.9 / 5.1 | 11 (11%) / 13 (5%) | 23 (23%) / 25 (11%) | 68 and 95 s / 164 and 234 s |

- **The switch**: `lord_attacks=0` in a config file or `AS35_LORD_ATTACKS=0` for the whole server, or a god says `/lords plain` and `/lords mark` for one area until it restarts (`/lords` alone tells which it is). Without the attacks he only strikes, and the hunted gets the 15% and 60% back every 9 seconds, or a mage would run dry. Pay and loot stay.
- **Reward**, at once: a share of what the mission pays (exp, military points, Mercenary money): 5%, 2.5% more per 100 demons, 1.5% more per level the demons are above the player. In dense pents he pays at least this share of 2.5 times the demons' level as exp (`LORD_EXP_DENSE`), for whoever has too low a rank to get more; points and money stay. So a lord after 400 pays 15%, one after 50 6.2%, and ten short missions never beat a long one. Then the kill exp, the pay for a normal demon and its loot, one stone per 50 demons (at least one), and rare essence with a chance of 0.2% per demon: 10% after 50, 80% after 400, 100% after 500. Kills of normal demons stay strictly linear.
- **In a party** the hunted is paid, if the kill is his as a mission's demon would be: he, or somebody in his party, did most of the damage and he struck him, or is near and helping (`docs/groups.md`). The others get their usual share of the kill exp. The body is his and theirs (`docs/looting.md`, group loot): each finds all the stones in his share, the essence and an orb are only in the share of the hunted. One mission brings one lord, so a party gets no more of them than its kills are worth.
- **Losing**: if the hunted dies or is saved while the lord is out, by whatever, the lord has what he wanted and is gone. If the player leaves the area or the game, or nobody has hit the lord for 3 minutes, he goes too, but stays owed (saved as `DRD_LORD_PPD`) and comes back, unhurt, after the next demon of that level. One lord is owed at a time, the greatest (demons x level).

Rare essence (the Demon Essence, docs/forceweld.md) is made in `src/essence.c` (`essence_drop()`) and lies in his body. Orbs of one skill come from the bosses of random dungeons; from demon lords only with `new_dungeons 0` (docs/skillorbs.md).

How long he takes and what he pays by level and length: `python tools/builds/exprate.py lords`.

## Dense pents (Astonia 4)
Every pentagram of the four areas (earth 4, fire 7, ice 9, Hell 27) calls a group of demons with less life instead of 3.5's one demon, so a warrior cuts through them in about 2 blows each. All numbers are in `src/demonkind.h` and the tables of `src/demonkind.c`. A demon is made from its template `penterN` and changed into its kind, so level, class, Immunity and drops stay the same.

### The switch
| Where | How |
|---|---|
| The whole server, at the start | `dense_pents=0` in a config file, or `AS35_DENSE_PENTS=0`. On (1) without it |
| One area, while it runs | a god says `/pents old` or `/pents dense` there; `/pents` alone tells which it is. Until that area server restarts |
| For tests, one area | a god says `/pents group 1` there: a pentagram he touches calls the first group of the table in `src/demonkind.c`, in place of the one that is there, and tells him their character numbers. `/pents group 1 20` asks for level 20, `/pents group 0` is as rolled again. Other players and the timers are not concerned. Until that area server restarts |

After `/pents` the demons at each pentagram are replaced within 2 to 7 seconds. The 32 demons of earth, fire and ice and the 8 bosses of Hell that stand on the map by themselves keep their kind until they are slain. Off means 3.5: one demon, its life, armor, exp and drops, a call in 35, and weapons that count as in 3.5.

### The demons
| Kind | Hit points | Speed | Fights | Kill exp |
|---|---|---|---|---|
| small | 40% | a step in 7 ticks (3.5's demon: 9 to 10) | weaker blows, no spells | 1x |
| big | 147% | a step in 14 to 15 ticks | ordinary blows and, every 6 s, a heavy one that lands after 1.75 s on the 3x3 tiles around where you stood | 3x |
| caster, earth and fire | 40% | a step in 11 to 12 ticks | fireballs as strong as before, 60% more mana; backs off for 2 s, then stands for 6 | 1x |
| caster, Hell | 40% | as earth and fire | fireballs like them, and Freeze, Lightning and Heal of the ice | 1x |
| caster, ice | 40% | as before | 3.5's ice demon: Freeze, Lightning, Warcry and Heal | 1x |

None of them has armor. Kill exp is the demon's level times the kind's factor times what Astonia 3 paid for the difference in levels: 100% for a demon 5 or more levels above you, 5% less for each level less, so 75% at your own level and 60% at 3 below, then 40%, 20% and nothing from 6 below on. The first kill bonus is the full 5 x level for any kind.

Groups: three small ones 40%, a caster behind two small ones 25%, a big and a small one 25%, five small ones 10%. That is 2.95 demons to a pentagram. An empty pentagram calls the next group with one timer call in 25 (every 2 to 7 s), once all of the last group are dead, and at once when it is touched or reset.

A group drops as much as one demon did (its first carries it), and counts once for a governor's mission, with its last demon.

They come on the free tiles nearest to the pentagram, up to 4 away, that can be reached from it on foot: not behind walls or closed doors, never on a tile somebody stands on, and beside a player only when nothing else is free. `tests/unit/pents_test.c` plays groups that have to go round a fence, round a corner, through a shut door and through a gap. If there is no room, fewer come. 64 characters are kept free for players and their company, pentagrams wait when an area is fuller than that. The areas hold 2,048, 2,016, 1,856 and, in Hell, 1,024 characters. 2,048 is the most the server and the client can count, and Earth would need nearly all of it, so pentagrams nobody touches stop filling up while fewer than 256 characters are free: in Earth about one in ten stands empty until it is touched.

### More demons for a party
A party (docs/groups.md) splits the exp of a kill, 25% more a member, so each gets 63, 50, 44, 40 or 38% of it in a party of 2 to 6, and as much of a group counts for his mission. Alone everybody earned more. So a pentagram calls more demons for a party. The demons themselves never change: same blows to kill, same Immunity, same exp. All numbers are in `src/demonkind.h` (`PARTY_MORE` and what follows it).

| Members who fight | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|
| groups on top of the usual one | 2 | 3 | 4 | 5 | 6 |

- **When**: a member touches a pentagram and its group comes. The others come with it in the same moment, so that area spells and Surround Hit find all of them together. None follow later. What stands at a pentagram when the party arrives was called while nobody was near, and is one group as ever. Nothing more comes from a touch that solves the quest, as before.
- **Who counts**: members of the toucher's party who are near (`killshare_place_near()`: 8 tiles, or 20 in sight), have struck, cast at an enemy or healed a member within the last 30 seconds (`PARTY_FIGHT_SECONDS`), whatever their level. They are counted when the pentagram is touched.
- **Strangers** change nothing: whoever else stands near, a party gets its demons.
- **When members leave**: the demons who are there stay. Once no player at all has been within 20 tiles for 30 seconds the added groups go, and whoever comes next finds the usual one.
- **Missions, loot**: each added group is a group like any other: it counts for the missions of all who fight (`docs/groups.md`), and its first demon carries loot. Drops of dense pents go by the same 25% a member as the exp, not by the higher percentages of docs/looting.md.
- **Room**: added groups come only while 128 characters are free, and those that find no room stay away for good, the usual ones while 64 are. The 256 left free by untouched pentagrams are for them (`MORE_IDLE`).
- **The switch**: `party_pents=0` in a config file or `AS35_PARTY_PENTS=0` for the whole server, or a god says `/pents party 0` and `/pents party 1` for one area until it restarts.

What each member earns against somebody alone, exp with missions and drops, from `python tools/builds/partymore.py` (levels 20, 50 and 75, warriors and mages, typical and the best gear, each at the demons that pay him most). The aim was 100, 105 and 110% for 2, 3 and 4 or more.

| Members | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|
| exp before | 81% | 71% | 64% | 61% | 56% |
| exp now | 100% | 111% | 119% | 124% | 129% |
| drops before (with this 25%) | 84% | 79% | 74% | 73% | 70% |
| drops now | 122% | 130% | 136% | 146% | 149% |

Before is without added groups and with a group counting for one member's mission. The model is higher than the real server for big parties, probably because it lets a party find and split its fights without losing time.

Scripted warriors with typical gear on a real server, with all demons coming at once, in parties of 2, 3 and 5 against one alone: three rounds of seven minutes for each number, at pentagrams of level 24, 36 and 45. In brackets the lowest and the highest round. Exp is kill exp and the missions, which are counted from the groups slain; solves are left out, and so is the exp lost by dying.

| | Alone | 2 members | 3 members | 5 members |
|---|---|---|---|---|
| level 50, kills an hour of all | 740 | 990, 133% (118 to 151) | 1,020, 137% (100 to 171) | 1,190, 161% (122 to 215) |
| level 75 | 810 | 1,200, 147% (139 to 160) | 1,500, 184% (163 to 208) | 1,680, 205% (184 to 222) |
| level 100 | 640 | 950, 148% (143 to 159) | 1,210, 190% (171 to 203) | 1,690, 265% (242 to 287) |
| level 50, exp of each | 100% | 86% (78 to 91) | 71% (52 to 88) | 62% (48 to 84) |
| level 75 | 100% | 90% (88 to 93) | 93% (89 to 103) | 81% (70 to 90) |
| level 100 | 100% | 92% (86 to 100) | 98% (93 to 102) | 114% (105 to 119) |
| deaths at 50, 75 and 100 | 0, 0, 2 | 0, 1, 11 | 1, 0, 4 | 0, 1, 11 |

- **A group kills more demons an hour than one alone**, at every size and level. Only one round of 27 came out the same as alone: three at level 50, who fought just a third of the time.
- **Each member gets his share of that.** With 25% more for each further member a party has to kill 1.6, 2 and 2.5 times as much for 2, 3 and 5 to earn as much each as alone. Five at level 100 do; five at level 50 get to 1.6 times. They kill 1.7 times as fast while they fight, and they spend less of the time fighting: 54% instead of 58%. Everybody waits until the last of 20 demons is down, and not all of them have one to strike.
- **Dying**: hardly at 50 and 75: three deaths in 7.7 hours, every member's time added up. At 100 it is one in 10 minutes of each member's play alone, 4 minutes in a pair, 16 in three and 10 in five. Each had ten potions and had drunk seven to all ten of them by the end of a round at 100; somebody with a full bag should live longer. Nobody healed.
- Rounds are short (4 to 13 pentagrams touched at the right level), so read the brackets, not the last digit. Before, when a third stood by without fighting, nobody gained: each got 79 to 89%. Mages and healers were not measured.

### Weapons
Weapons have the values of Astonia 3 (8 to 107 points, `src/weaponrule.h`). They count in full against the demons of dense pents only. Monsters elsewhere, and players, have the life and armor of 3.5, made for weapons of 20 to 25 points, so there a weapon counts as in 3.5: 19.8 points and a twentieth of its value. `WEAPON_ELSEWHERE` says how much of the difference counts there, in percent (0). The display of the weapon value is the full one everywhere. The comparison of a hovered item (`docs/protocol.md`, EXT_SV_ITEMIMPACT) reckons with a demon without armor in dense pents and with a normal monster elsewhere.

### Pulse
Mages and Seyan'Du have Astonia 3's Pulse again, with its numbers (`src/pulse.h`). It slays every weakened demon within 2 tiles and gives the caster the life it had left as mana.

- **Who**: whoever has at most 75% of his life left, if the spell takes all of the rest. Everybody else around isn't touched.
- **Power**: a tenth of the strength against as much Immunity as the caster has Pulse, as much again for every 25 points more, never less than a hundredth. The strength is the caster's Pulse, or 8 per point of mana if he has less.
- **Cost**: an eighth of the strength in mana, so 12.5 at 100.
- **What he is told**: the client gets the demons that a Pulse would slay now (`EXT_SV_PULSE`, docs/protocol.md), by the same rule as the spell (`pulse_finishes()`). A Pulse that finds nobody costs the same and tells him in a line, at most every 5 seconds. `/autopulse` never casts such a one, it asks the same rule.
- **Where**: only against the demons of dense pents, demon lords included (their last bit of life). Never against players or other monsters. Elsewhere, and with `/pents old`, it is refused and costs nothing. `PULSE_ELSEWHERE` widens that: 1 other monsters, 2 players too.
- **Sound**: Freeze's (31). In Astonia 3 Pulse was silent.
- **The skill** costs as much to raise as Bless and starts at 1. New mages and Seyan'Du have it, others get it at their next login. Magic items "of Pulse" drop again (as rare as those of Freeze), and Astonia 3's five potions with Pulse can be brewed: 2 Strength and 1 Endurance; Lightning or Fire with Magic Shield and Pulse; Lightning or Fire with Immunity and Pulse (the recipes are listed in `src/alchemy.c`).
- **Commands**: `/autopulse` casts it by itself as soon as it would slay one demon (off at first). It doesn't wait for more, even if the one brings less mana than the spell costs. In the model, against casting only when it pays, that is 24% less exp per hour at level 40, 16% less at 50 and 9% less at 60, then 11% more at 70, 14% more at 80 and 10% more at 90 (`PULSE_WORTH` in `tools/builds/exprate.py`), so a young mage gains most by casting it himself. (Until January 2027 it waited until it brought more mana than it cost. The fight a lost connection goes on with still does.) `/nopulse` keeps it out of the fight a lost connection goes on with.

**Exp per hour** in the model (`tools/builds`, `python exprate.py pulse`): typical gear, 8 hours at a time, each with the build and pentagram that pay him most while he practically never dies, missions included, and Pulse cast by the old rule of `/autopulse`, when it brings more mana than it costs. In brackets the skill in Pulse. "Lord" is the time for the demon lord after 100 demons of his own level.

| Level | Warrior | Mage without Pulse | Mage with Pulse | Lord: warrior | Lord: mage with Pulse |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 8 | 11,500 | 132% | 136% (24) | 36 s | 40 s |
| 10 | 13,900 | 140% | 153% (27) | 31 s | 38 s |
| 20 | 22,000 | 145% | 135% (54) | 37 s | 66 s |
| 25 | 31,600 | 129% | 116% (93) | 29 s | 53 s |
| 30 | 38,500 | 100% | 106% (93) | 34 s | 83 s |
| 40 | 51,700 | 91% | 114% (159) | 41 s | 98 s |
| 50 | 66,200 | 106% | 125% (185) | 37 s | 89 s |
| 60 | 76,500 | 95% | 114% (213) | 35 s | 89 s |
| 70 | 96,200 | 86% | 99% (250) | 39 s | 106 s |
| 80 | 99,300 | 77% | 90% (219) | 50 s | 125 s |
| 90 | 85,100 | 0% | 56% (248) | 76 s | 175 s |
| 100 | 39,700 | 0% | 0% (248) | 164 s | 234 s |

- Differences below about 10% mean little: the choice of build and place is that noisy. At 20 and 25 Pulse isn't worth its exp yet, a mage leaves it alone there. 0% means that he survives only where demons are too low to pay him.
- From level 80 on the table includes the extra fire damage below; without it a mage with Pulse has 84%, 51% and 0%.
- **Up to level 70 mages keep up with warriors, from 80 on Pulse alone is not enough.** Demons gain Immunity faster than a mage can gain fire, so his fireballs hardly weaken them to the 75% that Pulse needs. Against the lord Pulse does next to nothing: he is alone, and it takes only his last bit of life.
- What would close the gap, tried in the model only and not built (one run each): half as much damage again from fire brings level 80 to 99% but level 90 only to 61%. Astonia 3's own fireball damage against these demons, as warriors have its weapon values, gives 137% at 70, 129% at 80, 115% at 90 and 104% at 100, so it is too much below 80.

### Extra fire damage
From demon level 75 on, Fireball and Fire Ring do more damage to the demons of dense pents, demon lords included. All numbers are in `src/pentfire.h`.

- **How much**: half of what Astonia 3's formula gives more than ours (`PENTFIRE_PERCENT` 50, 0 switches it off). Nothing up to demon level 75, a quarter of the difference at 85, the full half from 95 on (`PENTFIRE_FROM`, `PENTFIRE_FULL`), evenly between. Before armor, a mage whose Fire equals the demon's Immunity of 200 does 6 points without it and 10.5 against a demon of level 95. Where Astonia 3's formula gives less, nothing changes.
- **Where**: whom Pulse works on, so only demons of dense pents. Other monsters, players, and `/pents old` are as before, and so are Lightning and the lord's own attacks.
- **Who**: whoever casts Fire, so Seyan'Du as well.

Exp per hour of a mage with Pulse as a share of a warrior's in the same gear, and the time for the lord after 100 demons of his own level; each pair is without / with the extra damage. "Auto" casts Pulse when it brings more mana than it costs, as `/autopulse` did until January 2027, "well" sets off a Flash in the group first and never makes a mistake, so real players are between the two.

| Level | Gear | Warrior | Mage, auto | Mage, well | Lord: warrior | Lord: mage, well |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 75 | typical | 101,157 | 82% / 85% | 106% / 115% | 42 s | 121 s / 121 s |
| 80 | typical | 99,198 | 84% / 91% | 99% / 109% | 51 s | 91 s / 104 s |
| 90 | typical | 88,495 | 49% / 49% | 55% / 91% | 70 s | 274 s / 133 s |
| 95 | typical | 76,216 | 0% / 40% | 0% / 62% | 85 s | 499 s / 163 s |
| 100 | typical | 50,282 | 0% / 0% | 74% / 99% | 124 s | 297 s / 185 s |
| 75 | max | 110,689 | 114% / 118% | 115% / 120% | 37 s | 112 s / 106 s |
| 80 | max | 107,174 | 103% / 113% | 113% / 123% | 44 s | 77 s / 115 s |
| 90 | max | 97,353 | 64% / 115% | 116% / 129% | 60 s | 133 s / 101 s |
| 95 | max | 91,964 | 46% / 99% | 87% / 119% | 69 s | 188 s / 130 s |
| 100 | max | 78,716 | 0% / 68% | 65% / 72% | 81 s | 260 s / 173 s |

**To watch it**: after every change to pents, gear or mage skills run `python tools/meta/pentwatch.py` (about 5 minutes a level; `--gear max`, `--level 90`, `--extra 0 50 100` for other values of `PENTFIRE_PERCENT`) and compare with this table. If gear, skills or demons changed, solve the builds again first (`python tools/builds/exprate_builds.py mage 90`, the same for `warrior`). Differences below 10 points mean little. "Level" is the player's: at 75 he already fights demons of level 76 to 80. The lord is timed with the build that earns the most exp, so his time can go up when another build takes over (80 in max gear). Here warriors may pick builds of up to 20 levels before, so at 90 and 100 they earn more than in the table of Pulse. It is a model: no play by people is in it.

### Drops
| What | How often |
|---|---|
| Any slot | 1 in 4 of the magic items demons carry is made from the 21 kinds of Astonia 3, armor, helmets and weapons included. The tier of armor and weapons goes by the demon's level: 1 up to 9, then one more every 7 levels, 10 from 66 on. The others are 3.5's ring, earrings (its cape), belt, amulet or boots |
| Demon armor | 1 group in 2,000 carries a piece of Astonia 3's demon armor: `zones/generic/demonskin.itm`, three sets (earth, fire, ice). The metal pieces protect like tier 5, 8 and 10, the cloth ones like cloth, none can be enhanced |

#### Stones per hour (open, the user decides)
The chance of a stone per group is still 3.5's chance per demon: 7% at the earth pentagrams, 9% at the fire ones and 11% at the ice ones, as well as 13% in Hell, which 3.5 didn't have (`rprob` in `zones/4/pents.chr`, `zones/7/fire_pents.chr` and `zones/9/ice_pents.chr`, in 10,000ths). Groups fall faster than 3.5's demons did, so an hour brings more stones, in the middle of the rows below about a third more. This is what the chance per group would have to be to bring as many stones as 3.5 did. Nothing is changed yet.

| Level | Class | 3.5: demons | kills/h | stones/h | Dense: demons | groups/h | stones/h | Change | Chance now | Chance that keeps 3.5's |
|---|---|---|---|---|---|---|---|---|---|---|
| 10 | warrior | 8 | 169 | 11.8 earth | 12 | 268 | 18.7 earth | +59% | 7% | 4.4% |
| 10 | mage | 14 | 192 | 13.4 earth | 14 | 293 | 20.5 earth | +53% | 7% | 4.6% |
| 20 | warrior | 18 | 199 | 13.9 earth | 18 | 308 | 21.6 earth | +55% | 7% | 4.5% |
| 20 | mage | 18 | 252 | 17.6 earth | 24 | 274 | 19.2 earth | +9% | 7% | 6.4% |
| 25 | warrior | 24 | 186 | 13.0 earth | 28 | 224 | 15.7 earth | +21% | 7% | 5.8% |
| 25 | mage | 26 | 216 | 15.1 earth | 28 | 292 | 20.4 earth | +35% | 7% | 5.2% |
| 30 | warrior | 24 | 214 | 15.0 earth | 34 | 215 | 15.0 earth | +0% | 7% | 7.0% |
| 30 | mage | 28 | 246 | 17.2 earth | 34 | 224 | 15.7 earth | -9% | 7% | 7.7% |
| 40 | warrior | 36 | 186 | 13.0 earth | 46 | 205 | 18.4 fire | +42% | 9% | 6.3% |
| 40 | mage | 38 | 266 | 18.6 earth | 44 | 206 | 18.6 fire | -0% | 9% | 9.0% |
| 50 | warrior | 42 | 157 | 14.2 fire | 56 | 210 | 18.9 fire | +34% | 9% | 6.7% |
| 50 | mage | 56 | 171 | 15.4 fire | 56 | 229 | 20.6 fire | +34% | 9% | 6.7% |
| 60 | warrior | 54 | 157 | 14.2 fire | 66 | 205 | 18.4 fire | +30% | 9% | 6.9% |
| 60 | mage | 58 | 217 | 19.5 fire | 60 | 257 | 23.1 fire | +18% | 9% | 7.6% |
| 70 | warrior | 62 | 174 | 15.7 fire | 76 | 227 | 25.0 ice | +59% | 11% | 6.9% |
| 70 | mage | 62 | 197 | 17.8 fire | 76 | 193 | 21.3 ice | +20% | 11% | 9.2% |
| 80 | warrior | 76 | 104 | 11.4 ice | 90 | 190 | 20.9 ice | +83% | 11% | 6.0% |
| 90 | warrior | 82 | 86 | 9.4 ice | 94 | 165 | 18.1 ice | +92% | 11% | 5.7% |
| 90 | mage | 58 | 201 | 18.1 fire | 58 | 240 | 21.6 fire | +19% | 9% | 7.6% |
| 100 | warrior | 90 | 64 | 7.0 ice | 90 | 193 | 21.2 ice | +202% | 11% | 3.6% |
| 100 | mage | 58 | 205 | 18.5 fire | 58 | 242 | 21.8 fire | +18% | 9% | 7.6% |
| 110 | warrior | 58 | 186 | 16.8 fire | 58 | 249 | 22.4 fire | +34% | 9% | 6.7% |
| 110 | mage | 58 | 204 | 18.4 fire | 58 | 236 | 21.2 fire | +16% | 9% | 7.8% |
| 120 | warrior | 58 | 184 | 16.6 fire | 58 | 252 | 22.7 fire | +37% | 9% | 6.6% |
| 120 | mage | 58 | 205 | 18.5 fire | 58 | 246 | 22.2 fire | +20% | 9% | 7.5% |

One number per area comes closest with **5.7% earth, 7.3% fire and 6.3% ice** (`rprob` 570, 730 and 630), the averages of the rows of each area. No single number fits everybody: the ends are 4.4 to 7.7% earth, 6.3 to 9.0% fire, 3.6 to 9.2% ice.

From the model (`python tools/builds/exprate.py stones`): alone, typical gear, the normal way of playing, missions running, everybody where he gets the most exp. With dense pents that is often against stronger demons, so at 40 and 70 a player gets stones of the next kind; the table counts stones, not what they are worth. Mages have no row at 80, the model has none that survives there.

### Clients
A client that says it knows the kinds (`EXT_CL_KINDS`) gets the sprites 700 to 702 for earth demons, 703 to 705 for fire and 706 to 708 for ice demons, in the order small, big, caster, and if it says it knows the lords too, 709 to 711 for the demon lords of earth, fire and ice. With the byte 3 it knows Hell too: 712 to 714 and the lord 715. Others get 3.5's one demon of the element, and for Hell what docs/hell.md says.
