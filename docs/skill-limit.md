# Skills to 120, items without an end

Astonia 3.5 stops raised skills at 100, which everything that matters reaches around level 76, and items at +20. After that nobody gets better. Astonia 3 raised the limit for a price in gold. The user wanted neither a price nor, at first, a limit (2027-01-01). Now (2027-01-02) raised skills stop at 120, still for nothing but exp, and in version 4.1 a boss lifts that for who slays him.

**Off by default.** `no_skill_limit=1` in a config file or `AS35_NO_SKILL_LIMIT=1` switches it on, the same for every area server (the name is from when there was to be no limit). For the play server it is a line in `docker/play.yml`. A god can switch it on for one area server until that stops, to try it: `/nolimit on`, `/nolimit off`. Where the configuration has it on, `/nolimit off` is refused. For a server with players it is one way, see "Switching it on, and off again".

**Lifting it**: `RAISE_MAX_NEW` in `src/nolimit.h` is the 120, the flag `CF_LIMITLESS` on a character takes it away from him alone. Nothing in the game sets it yet; `/limitless <name>` does for gods. It is saved with him.

## What changes

| | 3.5 | With the switch on |
|---|---|---|
| Raised skills, arch | 100 | 120; with `CF_LIMITLESS` as far as the exp goes |
| Before arch, professions | 50; 25, arch 50 | the same |
| Price of a point | (raised - start + 6)^3 x factor / 10 | the same |
| + on an item | 20 | as far as its level goes (at most level 200) |
| Level an item asks for | +20 at level 63 | the table goes on by 10 levels for each 3: +24 at 76, +30 at 96, +36 at 116 |
| Difference between two skills | counts as it is | counts in proportion once their average is above 250, offense and defense above 750 |
| Force weld above +20 | none there | n x (n + 1) / 26 essences for +n |
| Stones, orbs, items | strength and complexity | a strength only, and an item has a condition |
| A unit of silver or gold | 1 strength | 2.5 (`METAL_PERCENT`) |
| Gear found | +1 | 70% of the best + somebody of the monster's level could wear (`DROP_PERCENT`) |
| Orb of one skill on gear above +1 | refused | for a price in stones (docs/skillorbs.md) |
| A dungeon's shrine of enhancement | 60% of the stones of the same time, 3.5's | the same with the new ones |
| Essences in a demon lord's rare drop | 1 | 1 (`LORD_ESSENCES`), 3 is prepared, see "Open" |
| What merchants see in strength | 10 silver pieces a point | 1 in orbs; 10 for the first 275 in gear, a tenth above |
| `MISSION_EXP_WORTH` | 16 | 13 (docs/missions.md) |

Every number is in `src/nolimit.h`, except the two that stand beside the numbers they go with (`WELD_PARTS` in `src/gearrule.h`, `MISSION_EXP_WORTH_NOLIMIT` in `src/mission.h`).

### Why differences count in proportion

Exp for a level grows with its fourth power and the price of a point with the third, so raised skills grow evenly with the level, and so does gear. Without a limit everybody is twice as strong at 100 as at 50, and so is every difference: what one item, one level or one better choice is worth in points. But 3.5's table for hits and resists ends 62 points from even. So without a correction the same advantage decides more and more, until all fights between builds are 90% or 10%.

`skill_difference()` is the one rule for it: up to an average of 250 (750 for offense and defense, which are made of three skills) a difference counts as it is, above it is scaled down to what it would be there. 250 is what the best builds have at level 50. **Two skills that are 250 or less on average fight exactly as in 3.5**, `nolimit_test.c` tries every pair; so nothing changes up to about level 50, and above it a fight at 100 is a fight at 50 with larger numbers. It is used for hits, spells against Immunity, Freeze, Warcry and Pulse, and it is meant for everybody: demons and their lords, Islena, the bosses of dungeons and every other monster fight by it too, since it stands in the formulas and asks nobody who he is.

What one item (of eleven) more is worth between two attack/parry warriors, from `tools/builds`:

| Level | Chance to hit, even | One item more | The other needs so much longer to kill: one item | typical against the best gear | only dropped gear against the best |
|---|---|---|---|---|---|
| 50 | 49% | 60% | 1.6 | 1.6 | 2.4 |
| 100, as they are | 49% | 62% | 1.7 | 1.7 | 4.8 |
| 100, in proportion | 49% | 61% | 1.7 | 1.7 | 3.5 |
| 118, limit lifted, as they are | 49% | 64% | 1.9 | 2.1 | 9.9 |
| 118, limit lifted, in proportion | 49% | 61% | 1.7 | 1.7 | 3.3 |

With skills at 120 at most the averages end at 331 and the rule changes little; it is there for who has his limit lifted, and for gear far apart.

Speed, Magic Shield, Bless, Tactics, Duration, regeneration and hp grow with the level like the damage they answer, and the strength of Freeze and Warcry follows the difference, so none of them got a correction of its own.

## Builds

The most a build reaches just before the next level, in the best gear, from `SKILL_LIMIT=120 python tools/builds/builds.py best` (`none` for who has the limit lifted). In brackets with 3.5's limit, where it is another number.

| Goal | 24 | 50 | 60 | 68 | 76 | 84 | 92 | 100 | 108, 118 | Stands still from |
|---|---|---|---|---|---|---|---|---|---|---|
| Warrior and Seyan'Du: offense and defense | 294 | 612 | 735 | 832 | 925 (826) | 990 | 993 | 993 | 993 | 84 |
| Warrior and Seyan'Du: offense and 3 x Immunity | 291 | 603 | 720 | 813 | 900 | 960 | 978 | 990 | 993 | 105 |
| Warrior: one skill (Warcry, Parry, Speed) | 118 | 246 | 286 | 308 | 326 | 331 | 331 | 331 | 331 | 78 |
| Warrior: Rage | - | 234 | 270 | 286 | 288 | 288 | 288 | 288 | 288 | 69 |
| Mage: one spell, Stealth or Perception | 121 | 252 | 295 | 318 | 324 (270) | 324 | 324 | 324 | 324 | 71 |
| Mage: Lightning and Freeze, or Fire and Magic Shield | 109 | 225 | 270 | 304 | 324 (270) | 324 | 324 | 324 | 324 | 74 |
| Mage: Lightning, Immunity and Magic Shield | 99 | 206 | 246 | 279 | 308 | 324 | 324 | 324 | 324 | 82 |
| Seyan'Du: Lightning and Freeze | 107 | 222 | 266 | 300 | 321 | 327 | 331 | 331 | 331 | 87 |
| hp, warrior | 75 | 174 | 180 | 180 | 180 | 180 | 180 | 180 | 180 | 54 |

Found by search in the best gear (a level or two either way); with less gear later, as it gives the last points.

So a goal of one or two skills stands still from about 71 to 84, not from 100: the three attributes of a spell and the spell at 120 are 25.6 million exp, level 72, and each more skill is 15 million. What goes on growing after that is how many things somebody has at 120: two skills at 80, three at 86, six at 100, nine at 110. **To keep one skill growing until level 100 the limit would have to be about 160** (150: level 95, 170: 108), and one number of `src/nolimit.h` decides that.

Late levels so make characters broader, and the gap between a specialist and an all-rounder closes above about 84, as it did above 76 in 3.5.

## Gear

How much of the strongest goal comes from gear, in the best gear, in typical gear (70%) and in gear as it drops in the model:

| Level | The best | Typical | Dropped | The best with +20 as the end | Typical with +20 as the end |
|---|---|---|---|---|---|
| 50 | 33% | 31% | 24% | 33% | 31% |
| 76 | 33% | 30% | 22% | 33% | 30% |
| 100 | 34% | 31% | 22% | 33% | 30% |
| 118 | 34% | 33% | 26% | 33% | 29% |
| 150 | 34% | 34% | 28% | 33% | 29% |

Warrior, offense and defense. The others are within a few points (Lightning and Freeze 34 / 32 / 27%, one skill 34 / 34 / 32%, offense and Immunity 34 / 31 / 24% at 118). The share can't be more than a third: gear adds at most half of what is raised. Once raised skills stand still at 120, gear counts up to 60 on each, so better gear than +20 is worth little for a build of one or two goals (1 to 6 points in a hundred) and something for broad ones. It is what goes on growing for who has his skills at 120, until the limit is lifted.

**Gear found** in 3.5 is +1 from every monster (`enchant_new()` in `src/tool.c` was never finished). With the switch on it has 70% of the best + that somebody of the monster's level could wear with so many stats: a single stat +11 from a monster of 50, +21 from one of 100, three stats +7 and +13. That is the "dropped" of the table, for who finds or trades the right stats: most finds have one stat out of about 33, and the pentagrams' rolls give about one piece an hour. Who can fight the monster can wear it, and orbs make more at the same level. Merchants' own magic things stay +1. Finds are not bound, so good singles will be traded for welding. That shortens the way to a set for who buys them and should be watched (telemetry `raredrop`).

## Stones, orbs and condition

The user (2027-01-01): complexity goes, stones start at 100, with large jumps between the kinds and a small rise within them.

- **Stones**: earth 100, fire 250, ice 500, Hell 1,000, and 1% of it more for each level of the demon above the first of the kind (7, 39, 71, 103). No chance in it: earth 100 to 131, fire 250 to 327, ice 500 to 655, Hell 1,000 to 1,150. A lord's stones have his level. Stones no demon had (chests, staff) are like those of the first. As ingredients of potions they are what they were.
- **An orb used with an empty hand** asks, and used again takes every stone of the backpack. So it doesn't matter that stones of different demons differ.
- **Orbs** show their strength. **Items** show their condition, up to 120%.
- **Inside** nothing of the effect, wear or metal changes for an average item: 100% is what its bonuses cost. Only a welded item has a lower number in it, because a weld makes three bonuses from the strength of three single ones. That number (the old field) stays, out of sight, or a welded item would show 25%.

What was there before the switch keeps its worth, and the better reading counts:

| | Becomes |
|---|---|
| A stone | the highest of its strength, its complexity and a new one of its kind |
| An orb | the higher of strength and complexity |
| An item with more complexity than its bonuses cost | measured by what they cost, so in better condition |
| An item with unusually little complexity (good orbs, welds) | keeps it, and with it the advantage: cheaper to bring to 120% |

Stones and orbs are converted when they are loaded with their owner or taken out of a tab of the stash (`update_fix_item()`; doing it again changes nothing), items need nothing.

**What merchants pay** had to change with it. In 3.5 they pay 10 silver pieces for a point of strength, so a stone in an orb was worth what it was worth alone. With stones of 1,000 that would have been about 4,000G an hour at level 118, against 110G for all drops of an hour of pentagrams today. So a point in an orb counts 1, about the worth of a Hell stone itself, and in gear only the first 275 (any +1) count 10 as before and the rest a tenth: a found +21 is worth 91G, a +1 28G as today. Good gear from before loses worth for merchants as soon as it wears or is enhanced, not for players.

### What a set costs

Eleven items with three equal bonuses, the highest the level can wear, for one character who pents alone with the demon lords in between; made the cheapest way: orbs on single stats, two welds, orbs again. `python tools/builds/gearcost.py`:

| Level | Stones | Strength an hour | Best + | Hours for a set, 3.5's stones | Hours for a set now | One item | 120% with silver and gold: today, now | Silver for the wear of an hour: today, now |
|---|---|---|---|---|---|---|---|---|
| 20 | earth | 4,400 | +4 | 43 | 31 | 3 | 7, 3 | 0.1, 0.0 |
| 35 | earth | 4,700 | +7 | 129 | 50 | 5 | 21, 8 | 0.2, 0.1 |
| 40 | fire | 10,500 | +8 | 97 | 51 | 5 | 27, 18 | 0.3, 0.2 |
| 50 | fire | 11,700 | +10 | 151 | 60 | 5 | 41, 25 | 0.5, 0.3 |
| 68 | fire | 14,600 | +13 | 225 | 79 | 7 | 68, 39 | 0.9, 0.5 |
| 76 | ice | 27,000 | +15 | 198 | 79 | 7 | 89, 73 | 1.3, 1.1 |
| 100 | ice | 25,100 | +19 | 395 | 157 | 14 | 141, 132 | 2.6, 2.4 |
| 101 | Hell | 35,600 | +19 | 391 | 122 | 11 | 141, 156 | 2.6, 2.8 |
| 118 | Hell | 48,900 | +22 | 378 | 131 | 12 | 188, 231 | 3.1, 3.8 |

"Today" is the same gear made with 3.5's stones, at 118 as if +20 were no limit. The mine is a rough model: the deepest walls, half or more of the metal from golems.

- Typical gear (70%) takes about half: 47 hours at 76, 75 at 100, 59 at 118.
- **An account with alts**: what is welded is bound to the account, so characters of one class at 84, 92 and 100 wear the same set, and all of them find stones and essences. Three who pent as much as one alone need a third of the hours each.
- **Essences** limit a set as much as stones do: 1.1 to 1.4 an hour. With three times as many a set would take 28 to 52 hours at 40 to 76 and 81 to 93 at 100 to 118. Still stronger stones would save little.
- **Strong stones handed down**: with stones of Hell a set for level 20 takes 16 hours instead of 31, for 50 34 instead of 60, because the essences stay. By orbs alone a set for level 20 is 8 hours instead of 69. Enhanced gear is bound, so others can only be sold the stones: one of Hell is worth ten of earth in an orb, and earth stones sell only to who has no better ones and to alchemists.
- **Silver and gold** go by the strength in an item, which grew, because the cheapest way with strong stones welds earlier and puts in more: 1.5 times as much at 50, 2 at 76, 2.3 at 100, 3.1 at 118, in typical gear 1.8, 2.5, 2.5 and 2.9. So a unit counts 2.5 times. 5 times would have made it half to a third of today's hours.
- **Wear** goes by the same strength, and the same number keeps it where it is. Each blow or spell takes a 500,000th of an item, so a set loses about half a percent an hour. To make that good costs hours in the mine at the top, today and then: the last columns. A Smith needs less.

## Who wins

Duels between the best builds found, best gear, alone, `SKILL_LIMIT=120 python tools/meta/meta.py run` with two or three searches a level of 20 minutes each. Kinds of build are to be trusted, exact shares are not.

**A fighter with Immunity against a mage whose only attack spell is Fire**, both bred against each other:

| Level | The fighter wins, limit 120 | Without any limit | Best fighter |
|---|---|---|---|
| 76 | 77% | 3% | attack, Immunity, parry |
| 100 | 79% | 29% | attack, Immunity, Warcry |
| 118 | 72% | - | attack, Immunity, parry |

So with the limit of 120 Immunity as second skill does its work, and **nothing has to be corrected**. Fire ends at 324 while Immunity goes on to 331 by 105. Fireballs a fighter of his own level takes from a fire mage, attack and parry first or attack and Immunity first: 8 / 8 at 50, 9 / 14 at 76, 10 / 24 at 84, 12 / 49 at 100, 14 / 57 at 118. In 3.5 attack and Immunity takes 40 at 76 already. Somebody whose limit is lifted brings the old question back.

**Everybody against everybody:**

- **76**: mages with Lightning, Immunity and Magic Shield (56 to 85% of what was found) and fighters with attack, Immunity and parry (15 to 44%). Seyan'Du with attack and Immunity are close behind, 48 to 49% against the mixes. Two searches, neither settled, and 51 to 98% of the fights run out of time.
- **100**: three searches. Two found half warriors, half the same mages. The third settled on one warrior, two-handed with attack, parry and Immunity all at 331, who beats the other two mixes 81 and 86%; the best mage found against him wins 22%.
- **118**: the same warrior, 88% against the other search's mix, the best mage against him 32%.
- **A mage with Fire alone** is in no mix, as in 3.5. He loses to the fighters above and, from 100 on, 87 to 94% to that warrior. With Fire as second attack spell beside Lightning he wins 42 to 45% at 100.

So fighters who bring everything to the limit are ahead from about 100 on, in the open, one against one, without potions. In 3.5 it was even above 92. Whether that is a fault of the limit, of the search (mages need more skill to play) or none at all in groups should be seen in play first; raising the limit moves it the other way (without one, 99% of what was found at 100 was mages, and every fight ran out of time).

## Pentagrams, and hours to 100

Normal player, typical gear, alone, missions at the normal rank, `SKILL_LIMIT=120 python tools/builds/exprate.py missions`. Mages run on and burn what comes at them (Flash or Fire Ring, Pulse, one Fireball in passing), nobody stands and throws.

| Level | Warrior hunts | exp an hour | Mage hunts | exp an hour | The same in 3.5: warrior, mage |
|---|---|---|---|---|---|
| 50 | 56 | 93,000 | 56 | 96,000 | 100,000, 104,000 |
| 60 | 66 | 123,000 | 58 | 116,000 | 138,000, 129,000 |
| 70 | 72 | 175,000 | 80 | 168,000 | 210,000, 162,000 |
| 80 | 86 | 239,000 | 90 | 265,000 | 249,000, dies |
| 90 | 90 | 304,000 | 94 | 333,000 | 273,000, dies |
| 100 | 90 | 358,000 | 90 | 391,000 | 336,000, dies |
| 110 | 102 | 373,000 | 102 | 415,000 | - |
| 120 | 102 | 424,000 | 102 | 480,000 | - |

- The last row is with Hell shut, when the governor's strongest demons are those of level 102 for everybody. Above level 114 nobody can use their pentagrams, but demons come to unused ones by themselves. Since the rank counts in full (docs/missions.md) a maxed character hunts the weakest demons the governor offers.
- **Level 100 after 459 hours** (50: 98, 76: 260, 92: 384), in 3.5's rules 471 (92, 247, 384). That is what 13 instead of 16 for missions is for: with 16 it would be 423. Hardcore about 340. Up to 80 it goes 4 to 6% slower than without the switch, above 90 faster.
- From 90 on nobody is stuck with the demons of 90 any more, and mages can hunt alone there, whom today's limit keeps out of the ice from about 80 on.
- From 105 on the last ice demons (102) are more than 10 levels below at some point; that is where Hell takes over. An earlier run, without an end at 120: in the best gear a warrior of 100 alone to demons of 110 and one of 110 to 118, mages 4 levels less.
- **Random dungeons** keep their own table (`rate[]` in `src/dungeonrule.c`) and hold their place: 120,000 an hour at 50 against 94,000 here, 290,000 at 80 against 252,000 and 312,000 at 90 against 319,000. From 90 on they fall behind, as they don't pay by rank: 289,000 at 100 against 375,000, and about 300,000 in dungeons of level 108 or 109, as deep as somebody of 110 or 120 gets alone in typical gear, against 394,000 at 110 and 452,000 at 120. To level 90 the hours above hold for who mixes both; the first run of every level on top saves about a tenth.
- **A death** costs a normal character 8, 13, 10 and 6 minutes at 25, 50, 75 and 100 (3.5's rules 8, 12, 9, 6), a hardcore one 2.5, 3.9, 3.0 and 1.7 hours with his bonus. Both only from the exp an hour; the loss itself is unchanged.

**Groups** earn less each than somebody alone. With 3.5's rules, exp an hour for each, alone / 2 / 3 / 5: level 50 warriors 96 / 88 / 82 / 73 thousand, mages 84 / 76 / 76 / 78; level 76 warriors 224 / 180 / 152 / 128, mages 191 / 134 / 128 / 104; level 100 warriors 254 / 180 / 157 / 140, mages 129 / 113 / 117 in groups, alone none lives. Kill exp isn't the reason, the 25% more for each member keep a share about as large as alone. Missions are: a demon counts for one member only, and two, three or five together clear only 1.5, 1.5 to 2 and 1.9 to 2 times as many groups as one, because they walk more. What members do for each other (healing, freezing) isn't in the model. Nothing was changed.

## Switching it on, and off again

**On**, for somebody who has reached the limits: nothing he has is taken or recalculated. Raised skills stay, and what he could not spend at 100 is exp he still has and can spend at once. His level, hp and gear stay; the fights above an average of 250 follow the new rule from the first blow. Stones and orbs become at least what new ones are (above), items show their condition. Gear at +20 can be enhanced further if the next + is not above his reach, orbs work on it as before.

**Treat it as one way.** It can be switched off and nobody loses anything, but the game is not 3.5's again: raised skills above 100 and items above +20 stay and work, they only can't go further; exp spent on them comes back by unlearning as always, but no skill takes it above 100. The level table ends at 76 again, so an item above +24 asks for less as soon as somebody works on it. Stones and orbs that have become strong stay strong, with as much complexity, in a game where 3.5's stones drop again.

They are not money then. Everything whose strength was made, converted or changed with the switch on has a mark (`IF_NEWWORTH`), merchants count it by the new, low worth for good, and it passes to whatever the strength goes into: from a stone to an orb, from an orb to an item, from an item to the one it is welded into (`set_worth()` in `src/nolimit.c`). A Hell stone in an old orb makes the whole orb worth less to merchants, never more.

## Open

For the user to decide:

1. **Essences**: proposed 3 in a demon lord's rare drop instead of 1 (`LORD_ESSENCES`, built, set to 1). A set of the best gear at 50 takes 60 hours, and the way from 50 to 60 takes 54, so it is outgrown before it is finished; with 3 it takes 39, 42 instead of 79 at 76 and 81 to 93 instead of 157 and 131 at 100 and 118. Essences hold a set back there, not stones. The duels say what it is worth: the best gear against typical gear makes the other need 1.7 times as long to kill.
2. **Immunity against mages with one spell**: no correction proposed, see "Who wins".
3. **The number 120**: one skill stands still from level 71 to 78. About 160 would keep it growing to 100, and Immunity would then need looking at again.

4. **Hell** (docs/hell.md) was made for characters without any limit, 1,190 attack at 100, and with 120 they end at 993. As it is, nobody lives there alone in the best gear at 100, 110 or 118, two or three warriors only in some sections, mages not even in threes. Proposed before it is opened: half of the attack and defense in `zones/27/hell_strength.itm`, and nothing added to Immunity, Fire and Lightning. Then at 110 a warrior alone lives up to demons of 110 (260,000 to 305,000 an hour, the ice 313,000), and threes of warriors or of mages everywhere (180,000 to 236,000 each). Mages alone die in all of these. Not changed, Hell stays shut.

## Places that knew the limits

Changed: raising (`src/skill.c`), class picks, the professor in Cameron, the shrine of vitality, orbs and the level of items (`src/tool.c`, `src/base.c`, `src/gearrule.c`), welds, names of items ("Mythical" above +20, `src/special_item.c`), all tools in `tools/builds` and `tools/meta`.

Left as they are: the Gatekeeper and his trial (made for level 50), monsters (their skills are in zones/), the choice between spells of 3.5's autofight, which prefers some too much above 166, and the lowest level of an item, a byte, which is why items end at level 200.

### For the clients

- `EXT_SV_LIMITS` (docs/protocol.md) says how far skills and items go: (120, 0) with the switch on. The Unreal client has the 100 in `FAstoniaConnection::RaiseLimit()` (`AstoniaConnection.cpp`) and must take it from there, 0 being no end. The community client asks the server when raising.
- The look text of a stone or orb is now one line, `Strength: 500`, and of an item `Condition: 104%`, in place of the heading "Magical Structure:" with "Strength, Complexity, Quality, Effectivity" below it. `AstoniaInterface.cpp` has that heading in its list. Nothing else in either client reads these words.
- Item names may start with "Mythical".

## Tests

`tests/unit/nolimit_test.c` (limits, level table, differences, stones), `tests/unit/economy_test.c` (old and new stones and orbs, what an item shows, 35% for hardcore), the calculator and the duel engine against the C code with and without the limits (`tests/unit/run.sh`), `tests/unit/skillorb_test.c` and `gearrule_test.c` (the price of a skill orb on enhanced gear), `no_limit()` in `tests/smoke/smoke_test.py`. `tests/smoke/switch_test.py`: a character plays without the switch, the area servers restart with it on, then with it off, and nothing he has is lost.
