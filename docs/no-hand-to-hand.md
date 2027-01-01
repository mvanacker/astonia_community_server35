# No Hand to Hand

Hand to Hand was a fifth weapon skill, for fighting without a weapon or in gloves. It is not a skill of players any more.

## What players notice

- The skill is gone from the list. The experience somebody had in it is free to spend again at his next login (`forget_hands()` in `src/skill.c`, a line in the log says how much). Nothing else of him changes.
- Without a weapon one still hits, as weakly as 3.5's at Hand to Hand 1: skill 1 plus up to 15 from Agility and Strength, plus what Tactics adds, and up to a dozen points of weapon value (`unarmed_skill()` in `src/balance.c`, `weaponrule_fists()`).
- No drop, shop, orb, trainer or potion has to do with it: magic items of Hand to Hand don't drop, Fiona in Arkhata doesn't teach it, Ruby has no gloves among his weapons, and the bones rune that raised it for warriors raises Parry. Agility, Strength and Life flowers together make the weak potion any other mix makes.
- The stone blackjack of the labyrinth (the one weapon that hurts the master there) is used with Dagger now, which everybody has.

## Things from before

`weaponrule_handless()` (`src/weaponrule.c`), at login, in the account depot, the clan armory, the things kept by the grave keeper and destroyed things that are bought back:

| Was | Is now |
|---|---|
| Gloves for the weapon hand | a steel dagger with the same stats, price and level. Its tier is the best whose skill isn't above the item's level: level 0 to 9 tier 1, level 30 tier 4 (Dagger 30), level 90 tier 10 |
| Hand to Hand on a weapon | the skill of that weapon, same number |
| Hand to Hand on anything else | Attack, same number; Parry, Tactics or Immunity if Attack is on it already |

A dagger because every class can use one and has the skill from the start. Who spends the freed experience on Dagger has a real weapon at once, where gloves were none.

## Monsters

They fight exactly as before. `V_HAND` is what a monster without a weapon hits with: nearly 900 lines in `zones/`, the random dungeons, the strategy area and the simulators use it. So the number 14, the name in zone files and its row in `skill[]` stay, and so do saves and old clients: a client hides a skill whose value is 0.

**For a new feature: never give `V_HAND` to a player or an item for players.**
