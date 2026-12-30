# Pents

## Kill Experience
One big source of experience in pents is kill exp. You get the demon's level in exp (i.e. a level 12 demon gives you 12 experience points).

A governor mission essentially mirrors the kill exp you get for demons at the chosen level. In the end, that is a 50% kill exp bonus, since you get demons of two different levels in each section.

## Pentagram Solves
Solves are rather unpredictable as they depend on the number of players in the area, and their tempo/participation. It can tripple the kill exp, or it can be almost negligible.

## Earth, Fire and Ice Stones
Pents are the main source of the stones needed to enhance items.

## Equipment
NPC drops are the only source of (enhance-able) equipment, and not all NPCs even drop special items. The demons in pents are the **best source of special items**.

## Military Points
Governor missions pay strictly per demon (`src/mission.h` holds all numbers): 8 military points per 100 demons, the demon's level as experience, and money for the Mercenary profession. The player picks 50, 100, 200 or 400 demons and their level, within 10 of his own, as often as he likes. A mission ended early pays its share, and fractions are kept for the next one, so it never matters how the demons are split up.

Instead of demons he can dig for silver in the Mine (say "silver"). So many units count as one demon of the same level and pay exactly what that demon pays: `MISSION_SILVER`, one number for each part of the Mine (golems of level 10 to 80). They are set so that an hour of digging earns about the points of an hour of demon missions, which `tools/builds/minerate.py` estimates. Only silver that comes out of a wall of the agreed part counts, for whoever opened it, before the bonus of the Miner profession. Silver bought, split, stored or taken from golems never counts. The digger keeps all of it.

Rank n takes n x n x n points. Ranks 1 to 24 (Warlord, 13,824 points) count in the rules, ranks 25 to 46 (97,336 points) are titles.

A demon counts for one mission only: that of the player who did most of the damage, or in his party that of the member whose turn it is (`docs/groups.md`).

