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
Each governor mission gives the player 7-13 mil-pts. While sufficient at lower levels it quickly becomes too little to keep your rank rising along with your level.


## The kinds of earth demons (Astonia 4)
Each earth pentagram (area 4) calls one group instead of one demon. All numbers are in the tables of `src/demonkind.c`; a demon is made from its template `penterN` and changed into its kind, so level, class, Immunity and drops stay the same.

| Kind | Hit points | Speed | Fights | Kill exp |
|---|---|---|---|---|
| small | 35% | a step in 7 ticks (3.5's demon: 9 to 10) | weaker blows, no spells | 25% of its level |
| big | 150% | a step in 14 to 15 ticks | ordinary blows and, every 6 s, a heavy one that lands after 1.75 s on the 3x3 tiles around where you stood | 160% |
| caster | 50% | a step in 11 to 12 ticks | fireballs as strong as before, 60% more mana; backs off for 2 s, then stands for 6 | 95% |

Groups: three small ones 40%, a big one 20%, a caster 25%, a caster behind two small ones 15%. A group drops as much as one demon did (its first carries it), and counts once for a governor's mission, with its last demon. The first kill bonus is the full 5 x level for any kind. The next group comes when the last one is dead.
