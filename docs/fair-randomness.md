# Fair randomness

Bad luck can't run long, and the average is exactly what it was. Nobody hits more often or finds more; the hits and the finds only come more evenly.

| Roll | How | Code |
|---|---|---|
| Hitting with a weapon, also the blows of Whirlwind, Charge and the surround hit | ten rolls use each tenth of the 1 to 100 range once, in random order, per character | `luck_d100()` |
| Rare drops | one drop in every stretch of chances that add up to one, per player and kind of drop | `luck_track()`, `src/rareluck.h`, `src/lootshare.c` |
| Critical hits | there are none: no attack or spell in the game rolls for extra damage. A class skill that gets one should use `luck_track()` or the hit bag | |

## Rare drops

Each player has a track for each kind of rare drop. A kill with a chance of 1 in 500 moves him 1/500 along it. Every stretch of length 1 holds one drop at a random place, and when he passes the place, he gets it. So:

- each single kill has the chance it always had, the very first one of a new character too;
- the number of drops is never more than one off from what the chances add up to;
- between two drops lie less than two times the average number of kills. With plain dice 1 player in 7 waited longer than that each time, and 1 in 20 longer than three times.

| Drop | Where | Chance | Average | At most |
|---|---|---|---|---|
| Gear with a stat (3.5's ring, earrings (its cape), belt, amulet, boots) | most monsters | 1 in 500 | 500 kills | 1,000 |
| The same | dense pents: earth, fire, ice | 1 in 333, 267, 220 | 333, 267, 220 groups | 667, 534, 440 |
| Magic item of any slot, of the tier of the demon's level | dense pents: earth, fire, ice | 1 in 1,000, 800, 660 | as many groups | 2,000, 1,600, 1,320 |
| Demon armor | dense pents | 1 in 2,000 | 2,000 groups | 4,000 |
| Orb of one skill (docs/skillorbs.md) | the boss and the elites of a random dungeon (docs/random-dungeons.md) | the boss 1 in 200, each of the first three elites 1 in 600, later ones 1 in 1,800 | 100 runs with three elites, about 12 hours | twice that |
| The same with the old dungeons | the demon lord of a mission | 1 in 9 to 13 after 400 demons of the player's own level | about 40 hours | twice that |
| Ring of Light | guards of the Ice Palace | 1 in 50 | 50 kills | 100 |

The chances themselves are where they were: `special_prob` and `rprob` of the monsters (zones), `LOOT_GEAR` (src/lootshare.h), `DENSE_ANYSLOT` and `DENSE_GEAR` (src/demonkind.h). The kinds of tracks are in `src/rareluck.h`.

Not on a track: potions and stones (common, so luck evens out by itself), quest items (rolled once for the whole party), money, and everything that always drops, such as the stones of a demon lord. His essence is common enough for plain dice. Chests, shrines, mining and the trader's goods are as before.

### When it is rolled

When a player lands the kill (`lootshare_kill()`), not when the monster is made. What the monster was made with counts only if no player killed it. In a party each member rolls on his own tracks at the party's percentage (docs/looting.md), so a kill at 90% also moves him only 90% as far. If the thing would lie on the ground and its place is taken, nobody rolls and nobody's luck is used.

### Why it can't be played

- **Saving up on weak monsters, cashing in on strong ones:** a track only holds drops that are worth the same whatever monster they come from. Gear with a stat is the same item from a rat and from a demon; magic items of any slot have a track per tier, demon armor one per strength. Somebody close to a drop on the track for tier 1 has gained nothing for tier 10. And each kill moves him by its own chance, so many unlikely kills are worth what few likely ones are.
- **Logging out, changing area:** the tracks are saved with the character (`DRD_RARELUCK_PPD`) and go where he goes. The roll is made in the moment of the kill, when everybody is there, so leaving before the body falls changes nothing.
- **Changing or leaving the party:** the tracks are the player's own; the percentage is of the chance, as before.
- **Watching the track:** nobody is told where he is on it. Somebody who could guess it and stopped or went on at the right moment would still never be more than one drop per track ahead of plain chance, however long he plays: it only moves by killing, and no stretch has more than one drop.
- **New characters:** a new one starts at a random place, or its first kills would not have the old chance. So somebody who makes a new character after each first drop needs on average 0.58 times the kills for it. That is under half an item of strength 1 per character and track, for levelling a new character; the alternatives are worse chances for new players or no limit on their first wait. Orbs of one skill are worth a lot and can be traded, so there it is the other way round: a character's first one comes after half an average wait at the earliest and one and a half at the latest, one on average, and making new characters brings nothing.

A new rare drop: if it is worth the same as one that has a track, use that one, else add a track at the end of the list in `src/rareluck.h`. Never share one between drops of different worth.

Telemetry: `raredrop` (docs/telemetry.md). Tests: `tests/unit/luck_test.c` (average, longest wait, each single kill), `tests/unit/lootshare_test.c` (in the game's own code, alone and in parties).
