# Class picks

Warriors and mages choose 2 of the 4 skills that define their class, a Seyan'Du 2 from each side: 6 + 6 + 36 = 48 combinations. Everything is behind one switch that is **off by default**: `class_picks` in the config or `AS35_CLASS_PICKS=1` in the environment, the same for every area server. While it is off the game plays as before.

| Warrior | Mage |
|---|---|
| Warcry | Lightning |
| Whirlwind (new) | Fire |
| Charge (new) | Freeze, now with Frostbolt |
| Battle Standard (new) | Heal, changed |

Everything else (weapon skills, Attack, Parry, Immunity, Tactics, Magic Shield, Bless, ...) stays with the class for everybody.

## Choosing

- `/class` shows the choice, `/class pick charge` makes it, `/class raise charge 5` spends exp (today's client has no button for the three new skills). The first pick is open from the start, the second at level 10. Not choosing yet is fine, the game reminds you at every login.
- Exp can only go into chosen skills. A skill that isn't chosen has a raised value of 0, which 3.5 already treats as not having it: items that raise it do nothing.
- Maren in Aston, who also lowers skills, changes a pick: say "change charge to battle standard". The exp in the old skill goes into the new one as far as it fits, the rest is free to spend. A warrior's skill can only give way to a warrior's skill and a mage's to a mage's. Not in combat. The first change is free; later ones are to cost 1 demon essence. `classpick_pay()` in `src/classchoice.c` is the place to take it: until the force weld with its essences is merged it takes nothing, so every change is free.
- Becoming a Seyan'Du keeps what was chosen, at 1 as everything else, and opens the picks of the other side: one at once, the second at level 10.

## Characters made before, and the switch

- A character made while the switch was off is **not touched**, whether it is on or off: every skill of 3.5, same values. The record of the choice (`struct classpick_ppd`, `src/classpick.h`) doesn't exist for him. He may give that up: say "choose anew" and then "choose anew yes" to Maren. All exp in the class skills comes back and he chooses like a new character. There is no way back.
- He does fight by the new rules while the switch is on, as everybody: the new Heal, the resistance after a stun, and Frostbolt if he has Freeze.
- A character who chose and logs in with the switch off becomes one of 3.5: all the 3.5 skills of his class, those he hadn't chosen at 1, the new skills gone and their exp free to spend. Switched on again, he has his picks back, what was gone at 1. Exp is never lost.
- No new save version was needed (`docs/saves.md`).

`/classpicks on` and `/classpicks off`, for gods, switch only the area server they stand in and only until it stops. They are for tests; characters that go between areas with different switches are refitted at every border.

## The new skills

All numbers are in `src/classskill.h` and `src/classskill.c`. "Power" is two thirds of the skill and one third of the weapon skill, so a warrior who trains his weapon fights better with them.

| Skill | Command | What it does |
|---|---|---|
| Whirlwind | `/whirlwind` | 12 endurance. Spins 2 times, once more for every 45 power, 6 at most; each spin takes as long as a blow and may hit everybody within 2 tiles, with offense from the weapon skill and Whirlwind. A hit does 100% of a blow, 1% more for every 4 power, 150% at most. He cannot walk meanwhile |
| Charge | `/charge` | 10 endurance, every 8 seconds, up to 7 tiles. He runs to a free tile beside the target and always hits: 150% of a blow, 1% more for every 2 power, 250% at most. Stuns for 2 seconds as a Warcry of this power would |
| Battle Standard | `/standard` | 15 endurance, every 30 seconds, stands for 20. Everybody of his within 3 tiles gets 5 points, and 15% of the power, on Parry, Immunity and Magic Shield. It has 20 hit points and half the power |
| Frostbolt | `/frostbolt` | Part of Freeze. 6 mana, 10 tiles, one target, the first one in its way; shares the one second pause with the fireball. 66% of a fireball's damage, up to 100% on somebody frozen. Each hit slows by a fifth of a Freeze, three hits at most, gone 4 seconds after the last. All freezers together fill the same three. Of Frostbolt, Freeze and Warcry only the strongest slow counts |
| Heal | as before | Half the skill in points over 8 seconds, for 1 mana each on another player and 2 on oneself. Health first, what is left goes into Magic Shield. Works beside a potion; a second Heal only replaces a weaker one. Monsters heal as in 3.5 |

Resistance: from the moment a Freeze, a Warcry or a Charge stuns somebody until 4 seconds after its end, no other one does. Their damage still counts. It holds for players and monsters. A Frostbolt is no stun: it always works.

- Charge and the standard say how long to wait. Warcry, Whirlwind, Charge and the standard cost endurance, which doesn't come back during a fight.
- Charge needs a straight way to a free tile beside the target. Nobody can charge through a door, a wall, somebody else, or across the border of a peace zone, an arena or a clan area.
- Whirlwind, the standard and the bolt need a line of sight. The standard helps its owner, his party and, in a clan area, his clan; two standards don't add up, the stronger one counts. It raises Parry, Immunity and Magic Shield, for those who have them, outside the limit of 50% from gear. Whoever may attack the owner may attack the standard; it gives no exp and leaves nothing.
- For the client a Whirlwind and a Charge look like blows, a Frostbolt like a fireball, and the standard is a statue, until Astonia 4 has graphics of its own.

@NUMBERS@

## Code

`src/classpick.c` (rules of the choice) and `src/classskill.c` (numbers of the skills) are plain functions with tests in `tests/unit/`; `src/classchoice.c` (commands, trainer, messages) and `src/classfight.c` (the skills in the game) tie them to the server. The messages are in `docs/protocol.md`, the telemetry event is `classpick`. `class_picks()` in `tests/smoke/smoke_test.py` plays it through.
