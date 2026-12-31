# Pents

## Kill Experience
One big source of experience in pents is kill exp, by the rules of Astonia 3 (see "Dense pents" below). With dense pents off it is 3.5's: the demon's level in exp (a level 12 demon gives you 12 experience points), nothing from 11 levels above him on.

A governor mission essentially mirrors the kill exp you get for demons at the chosen level. In the end, that is a 50% kill exp bonus, since you get demons of two different levels in each section.

## Pentagram Solves
Solves are rather unpredictable as they depend on the number of players in the area, and their tempo/participation. It can tripple the kill exp, or it can be almost negligible.

## Earth, Fire and Ice Stones
Pents are the main source of the stones needed to enhance items.

## Equipment
NPC drops are the only source of (enhance-able) equipment, and not all NPCs even drop special items. The demons in pents are the **best source of special items**, and with dense pents of armor and weapons too.

## Military Points
Governor missions pay strictly per demon (`src/mission.h` holds all numbers): 8 military points per 100 demons, the demon's level as experience, and money for the Mercenary profession. The player picks 50, 100, 200 or 400 demons and their level, within 10 of his own, as often as he likes. A mission ended early pays its share, and fractions are kept for the next one, so it never matters how the demons are split up.

Instead of demons he can dig for silver in the Mine (say "silver"). So many units count as one demon of the same level and pay exactly what that demon pays: `MISSION_SILVER`, one number for each part of the Mine (golems of level 10 to 80). They are set so that an hour of digging earns about the points of an hour of demon missions, which `tools/builds/minerate.py` estimates. Only silver that comes out of a wall of the agreed part counts, for whoever opened it, before the bonus of the Miner profession. Silver bought, split, stored or taken from golems never counts. The digger keeps all of it.

Rank n takes n x n x n points. Ranks 1 to 24 (Warlord, 13,824 points) count in the rules, ranks 25 to 46 (97,336 points) are titles.

A demon counts for one mission only: that of the player who did most of the damage, or in his party that of the member whose turn it is (`docs/groups.md`).


## Dense pents (Astonia 4)
Every pentagram of the three areas (earth 4, fire 7, ice 9) calls a group of demons with less life instead of 3.5's one demon, so a warrior cuts through them in about 2 blows each. All numbers are in `src/demonkind.h` and the tables of `src/demonkind.c`. A demon is made from its template `penterN` and changed into its kind, so level, class, Immunity and drops stay the same.

### The switch
| Where | How |
|---|---|
| The whole server, at the start | `dense_pents=0` in a config file, or `AS35_DENSE_PENTS=0`. On (1) without it |
| One area, while it runs | a god says `/pents old` or `/pents dense` there; `/pents` alone tells which it is. Until that area server restarts |

After `/pents` the demons at each pentagram are replaced within 2 to 7 seconds. The 32 demons that stand on the map by themselves keep their kind until they are slain. Off means 3.5: one demon, its life, armor, exp and drops, a call in 35, and weapons that count as in 3.5.

### The demons
| Kind | Hit points | Speed | Fights | Kill exp |
|---|---|---|---|---|
| small | 40% | a step in 7 ticks (3.5's demon: 9 to 10) | weaker blows, no spells | 1x |
| big | 147% | a step in 14 to 15 ticks | ordinary blows and, every 6 s, a heavy one that lands after 1.75 s on the 3x3 tiles around where you stood | 3x |
| caster, earth and fire | 40% | a step in 11 to 12 ticks | fireballs as strong as before, 60% more mana; backs off for 2 s, then stands for 6 | 1x |
| caster, ice | 40% | as before | 3.5's ice demon: Freeze, Lightning, Warcry and Heal | 1x |

None of them has armor. Kill exp is the demon's level times the kind's factor times what Astonia 3 paid for the difference in levels: 100% for a demon 5 or more levels above you, 5% less for each level less, so 75% at your own level and 60% at 3 below, then 40%, 20% and nothing from 6 below on. The first kill bonus is the full 5 x level for any kind.

Groups: three small ones 40%, a caster behind two small ones 25%, a big and a small one 25%, five small ones 10%. That is 2.95 demons to a pentagram. An empty pentagram calls the next group with one timer call in 25 (every 2 to 7 s), once all of the last group are dead, and at once when it is touched or reset.

A group drops as much as one demon did (its first carries it), and counts once for a governor's mission, with its last demon.

They come on the free tiles nearest to the pentagram, up to 3 away, that can be reached from it on foot: not behind walls or closed doors, never on a tile somebody stands on, and beside a player only when nothing else is free. If there is no room, fewer come. 64 characters are kept free for players and their company, pentagrams wait when an area is fuller than that. The areas hold 2,048, 1,760 and 1,600 characters.

### Weapons
Weapons have the values of Astonia 3 (8 to 107 points, `src/weaponrule.h`). They count in full against the demons of dense pents only. Monsters elsewhere, and players, have the life and armor of 3.5, made for weapons of 20 to 25 points, so there a weapon counts as in 3.5: 19.8 points and a twentieth of its value. `WEAPON_ELSEWHERE` says how much of the difference counts there, in percent (0). The display of the weapon value is the full one everywhere. The comparison of a hovered item (`docs/protocol.md`, EXT_SV_ITEMIMPACT) reckons with a demon without armor in dense pents and with a normal monster elsewhere.

### Drops
| What | How often |
|---|---|
| Any slot | 1 in 4 of the magic items demons carry is made from the 21 kinds of Astonia 3, armor, helmets and weapons included. The tier of armor and weapons goes by the demon's level: 1 up to 9, then one more every 7 levels, 10 from 66 on. The others are 3.5's ring, cape, belt, amulet or boots |
| Demon armor | 1 group in 2,000 carries a piece of Astonia 3's demon armor: `zones/generic/demonskin.itm`, three sets (earth, fire, ice). The metal pieces protect like tier 5, 8 and 10, the cloth ones like cloth, none can be enhanced |

### Clients
A client that says it knows the kinds (`EXT_CL_KINDS`) gets the sprites 700 to 702 for earth demons, 703 to 705 for fire and 706 to 708 for ice demons, in the order small, big, caster. Others get 3.5's one demon of the element.
