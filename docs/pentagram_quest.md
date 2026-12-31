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

Rank n takes n x n x n points. Ranks 1 to 24 (Warlord, 13,824 points) count in the rules, ranks 25 to 46 (97,336 points) are titles. All names stand in one table, `rankname` in `src/mission.c`.

A demon counts for one mission only: that of the player who did most of the damage, or in his party that of the member whose turn it is (`docs/groups.md`).

## The demon lord
When a player has slain the last demon of a governor's mission, the ground trembles, and five seconds later a demon lord comes to him: Earth, Fire or Ice, after the area. The mission itself is solved and paid as before; the lord is a fight on top. All numbers are in `src/mission.h` (`LORD_*`), the attacks in `src/lordattack.h`, the rest in `src/missionlord.c`.

- **He** has the level and skills of the mission's demons and the health of 3 of them per 100 (`LORD_HEALTH`): 1.5 after 50, 12 after 400. He casts nothing but his marked attacks. Silver missions and missions ended early bring no lord.
- **Whom he hunts**: the player whose mission it was. He strikes back at whoever strikes him, others may help, and the demons around stay out of it. If he can't reach or see the hunted for 8 seconds he appears near him again.
- **Marked attacks**, one every 7 seconds: he stands still and marks the ground, 2 seconds later whoever stands on a mark is hit as by the spell of a demon 1.5 times as skilled. The hunted always stands on a mark at first and can always walk out. Every attack that misses him gives him 15% of his hp and 60% of his mana back, since nothing regenerates in a fight. A longer mission's lord knows more attacks (`LORD_ATTACKS`: 1, 2, 3 and 4 after 50, 100, 200 and 400 demons):

| Lord | 1 | 2 | 3 | 4 |
|---|---|---|---|---|
| Earth: acid rain and mud on squares of 3x3, 4 seconds long | rain under you | mud on both sides of it | five squares like on a die | rain under you, then around it |
| Fire: a circle of fireballs from himself | 8 | 8, then 8 between them | three times 8 | 12, then 12 between them |
| Ice: lightning balls along lanes through you | one lane 3 wide | that and a narrow one across | both diagonals, then both straight | a lane, then the two beside it |

- **Reward**, at once: a share of what the mission pays (exp, military points, Mercenary money): 5%, 2.5% more per 100 demons, 1.5% more per level the demons are above the player. So a lord after 400 pays 15%, one after 50 6.2%, and ten short missions never beat a long one. Then the kill exp, the pay for a normal demon and its loot, one stone per 50 demons (at least one), and rare essence with a chance of 0.2% per demon: 10% after 50, 80% after 400, 100% after 500. Kills of normal demons stay strictly linear.
- **In a party** the hunted is paid, if the kill is his as a mission's demon would be: he, or somebody in his party, did most of the damage and he is near, not idle and within the 10 levels. The others get their usual share of the kill exp. One mission brings one lord, so a party gets no more of them than its kills are worth.
- **Losing**: if the hunted dies or is saved while the lord is out, by whatever, the lord has what he wanted and is gone. If the player leaves the area or the game, or nobody has hit the lord for 3 minutes, he goes too, but stays owed (saved as `DRD_LORD_PPD`) and comes back, unhurt, after the next demon of that level. One lord is owed at a time, the greatest (demons x level).

Rare essence is made in `src/essence.c` (`essence_drop()`), which comes with the bound gear. A server without it drops none.

How long he takes and what he pays by level and length: `python tools/builds/exprate.py lords`.
