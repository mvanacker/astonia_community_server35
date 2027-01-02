# Class picks

Warriors and mages choose 2 of the 4 skills that define their class, a Seyan'Du 2 from each side: 6 + 6 + 36 = 48 combinations. Everything is behind one switch that is **off by default**: `class_picks` in the config or `AS35_CLASS_PICKS=1` in the environment, the same for every area server. While it is off the game plays as before.

| Warrior | Mage |
|---|---|
| Warcry | Lightning |
| Whirlwind (new) | Fire |
| Charge (new) | Freeze, now with Frostbolt |
| Battle Standard (new) | Heal, changed |

Everything else (weapon skills, Attack, Parry, Immunity, Tactics, Magic Shield, Bless, Pulse, ...) stays with the class for everybody.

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

## How balls and bolts fly

Lightning balls and Frostbolts of players, since January 2027 (`shot_ends()` in `src/effect.c`, `tests/unit/piercing_test.c`):

- **Monsters don't stop them**, demon lords included. A ball strikes those within 3 tiles all along its 15 tiles, a bolt hits everybody it flies over once and flies its whole 10 tiles. Whoever stands in front of somebody else takes nothing from it.
- **Opponents do**, and in an arena or a clan area every player does, so one can stand in front of another. Elsewhere companions and bystanders don't.
- **Walls and closed doors do.** So do two walls that meet at a corner, for a shot that would pass exactly between them. One wall beside such a shot doesn't.
- **All directions are alike.** Straight left and right on the screen are diagonals of the map, which used to cross a tile beside the line first, so that an opponent there stopped the shot; straight up and down did not.
- **Players' fireballs** fly by the same rules for directions and corners since then, but go through nobody: they burst at the first character or wall in their way, as ever. Somebody beside the mage used to make a fireball vanish when it was thrown straight left or right. At a closed corner it bursts on the near side.
- **What monsters throw** flies as in 3.5 and ends at the first character, or demon casters would hit players over the heads of those in front.

What a cast does to a whole group in dense pentagrams, in points for each mana: a mage with typical gear and his best skill against demons of his level, who stand still, everything aimed as well as possible. Each cast takes about 1.3 seconds (Fire Ring 1.6), but a Flash works for nearly 6 and only one burns at a time. Damage beyond a demon's life is counted too. Real places are the earth pentagrams, filled with groups as they come.

| Level | Where | Ball | Frostbolt | Fireball | Flash | Fire Ring |
|---|---|---|---|---|---|---|
| 50 | one demon, 6 tiles away | 2.7 | 0.9 | 1.9 | - | - |
| 50 | three, 6 tiles away | 6.7 | 2.3 | 5.5 | - | - |
| 50 | eight, 6 tiles away | 9.6 | 5.4 | 10.7 | - | - |
| 50 | one beside him | 1.5 | 0.9 | - | 6.6 | 1.9 |
| 50 | three around him | 3.3 | 2.2 | - | 15.8 | 5.6 |
| 50 | eight around him | 3.8 | 4.6 | - | 18.4 | 14.9 |
| 100 | three, 6 tiles away | 3.8 | 1.3 | 6.0 | - | - |
| 100 | eight around him | 2.2 | 2.6 | - | 10.4 | 16.4 |
| 50 | real places, groups at rest | 7.8 (4.2 before) | 3.0 (2.3) | 4.6 | - | - |

A Frostbolt typically reaches 3 to 5 demons at rest (2 hit, the rest chilled) and 6 to 10 when they are around the mage (2 or 3 hit).

**Why balls keep their damage** although the table puts them ahead of a Fireball on groups at a distance: the table lets the mage stand still. In pentagrams nobody wants to, he runs from one to the next, and what a spell costs there is the time he stands still to cast it. So balls have hardly ever mattered there (the user, January 2027), and sharing their damage among the targets was tried and taken out again.

For the Frostbolt's tooltip in the Astonia 4 client, instead of "A bolt of ice at one enemy": "A bolt of ice that flies 10 steps, through monsters, and hits each one in its way. An opponent stops it. It slows a little, and up to 3 add up. Enemies it passes within 2 steps feel it too, half as hard."

## The new skills

All numbers are in `src/classskill.h` and `src/classskill.c`. "Power" is two thirds of the skill and one third of the weapon skill, so a warrior who trains his weapon fights better with them.

| Skill | Command | What it does |
|---|---|---|
| Whirlwind | `/whirlwind` | 12 endurance. Spins 2 times, once more for every 45 power, 6 at most; each spin takes as long as a blow and may hit everybody within 2 tiles, with offense from the weapon skill and Whirlwind. A hit does 100% of a blow, 1% more for every 4 power, 150% at most. He cannot walk meanwhile |
| Charge | `/charge` | 10 endurance, every 8 seconds, up to 7 tiles. He runs to a free tile beside the target and always hits: 150% of a blow, 1% more for every 2 power, 250% at most. Stuns for 2 seconds as a Warcry of this power would |
| Battle Standard | `/standard` | 15 endurance, every 30 seconds, stands for 20. Everybody of his within 3 tiles gets 5 points, and 15% of the power, on Parry, Immunity and Magic Shield. It has 20 hit points and half the power |
| Frostbolt | `/frostbolt` | Part of Freeze. 6 mana, 10 tiles, hits every monster in its way once and ends at walls and opponents (see "How balls and bolts fly"); shares the one second pause with the fireball. 45% of a fireball's damage, up to 70% on somebody frozen. **Aura:** everybody it passes within 2 tiles, in sight and not spared as a friend, gets half of that damage and one step of the slow, once a bolt and never besides the hit itself. Each hit slows by a fifth of a Freeze, three hits at most, gone 4 seconds after the last. All freezers together fill the same three. Of Frostbolt, Freeze and Warcry only the strongest slow counts |
| Heal | as before | Half the skill in points over 8 seconds, for 1 mana each on another player and 2 on oneself. Health first, what is left goes into Magic Shield. Works beside a potion; a second Heal only replaces a weaker one. Monsters heal as in 3.5 |

Resistance: from the moment a Freeze, a Warcry or a Charge stuns somebody until 4 seconds after its end, no other one does. Their damage still counts. It holds for players and monsters. A Frostbolt is no stun: it always works.

- Charge and the standard say how long to wait. Warcry, Whirlwind, Charge and the standard cost endurance, which doesn't come back during a fight.
- Charge needs a straight way to a free tile beside the target. Nobody can charge through a door, a wall, somebody else, or across the border of a peace zone, an arena or a clan area.
- Whirlwind, the standard and the bolt need a line of sight. The standard helps its owner, his party and, in a clan area, his clan; two standards don't add up, the stronger one counts. It raises Parry, Immunity and Magic Shield, for those who have them, outside the limit of 50% from gear. Whoever may attack the owner may attack the standard; it gives no exp and leaves nothing.
- For the classic client a Whirlwind and a Charge look like blows, a Frostbolt like a fireball, and the standard is a statue. The Astonia 4 client draws them its own way.

## How the picks do in the simulator

`tools/meta/picks.py` breeds one build for each combination and lets them all fight (`--minutes 15 --seed 5`, one search per level, December 2026). Wins in duels against the other eleven combinations of warriors and mages, in percent:

| Pick | 10 | 25 | 50 | 75 | 100 | Four against four at 10 / 25 / 50 / 75 / 100 |
|---|---|---|---|---|---|---|
| Warcry + Whirlwind | 21 | 15 | 37 | 47 | 41 | 56 / 23 / 34 / 37 / 47 |
| Warcry + Charge | 44 | 28 | 45 | 19 | 75 | 59 / 60 / 45 / 9 / 47 |
| Warcry + Battle Standard | 30 | 23 | 54 | 39 | 66 | 60 / 66 / 62 / 70 / 76 |
| Whirlwind + Charge | 51 | 41 | 49 | 60 | 71 | 43 / 55 / 34 / 25 / 25 |
| Whirlwind + Battle Standard | 17 | 34 | 58 | 58 | 68 | 38 / 37 / 83 / 92 / 70 |
| Charge + Battle Standard | 43 | 48 | 68 | 42 | 59 | 46 / 65 / 28 / 65 / 31 |
| Lightning + Fire | 84 | 96 | 55 | 74 | 53 | 67 / 61 / 58 / 63 / 73 |
| Lightning + Freeze | 91 | 95 | 88 | 73 | 48 | 61 / 63 / 70 / 32 / 74 |
| Lightning + Heal | 93 | 81 | 99 | 94 | 60 | 72 / 69 / 76 / 69 / 70 |
| Fire + Freeze | 47 | 51 | 18 | 49 | 23 | 33 / 33 / 42 / 68 / 27 |
| Fire + Heal | 45 | 55 | 25 | 29 | 20 | 34 / 32 / 49 / 60 / 30 |
| Freeze + Heal | 36 | 33 | 5 | 16 | 16 | 35 / 40 / 5 / 5 / 26 |
| Seyan'Du, average of all 36 | 76 | 46 | 52 | 33 | 40 | |

In the groups two of the pick fight beside two of the other class, and are compared only with the picks of their own class.

Points a second on somebody who only stands there:

| Pick | 10 | 25 | 50 | 75 | 100 |
|---|---|---|---|---|---|
| Fire + Heal | 0.55 | 1.58 | 3.49 | 6.43 | 6.42 |
| Lightning + Heal | 1.70 | 2.47 | 2.95 | 4.19 | 4.48 |
| Freeze + Heal | 0.52 | 0.55 | 1.86 | 3.14 | 3.58 |

- **Lightning is too strong in duels up to 75**, and Lightning with Heal the best mage at 10, 50, 75 and 100. It was the best mage in 3.5 too (`tools/meta/README.md`). Double its mana or a fifth less damage did not change that at 25 and 50 (tried with an earlier Frostbolt and Heal). Its numbers are still 3.5's: a decision for later.
- **The table is no verdict on Heal and Freeze.** They are there for the others, and in these fights nobody heals a friend. What they are worth to a party is below.
- Among the warriors no pick is best or worst at every level. Warcry and Whirlwind, the weakest pair in duels, are both meant for groups.
- Heal on oneself costs 2 mana a point because at 1 the Seyan'Du with Heal beat nearly everybody (79% on average at 50, the best 89%). At 10 every kind of Seyan'Du is still ahead, as in 3.5.
- **Frostbolt's aura came later** (January 2027) and is not in the table. With the same builds, each fight learned anew, it changes no mage's wins in duels by more than 7 points; Freeze + Heal, the weakest, gains most at 75 (14 to 21). In four against four the same pair gains at 75 (6 to 18), and the Lightning mages lose up to 8 there. Exp in pentagrams stays as it was. `--set frost_aura=0` in `tools/meta` plays without it.
- **How far to trust it:** one search per level. A second one (seed 4, with a stronger Frostbolt) moved single picks by up to 47 points. Read 90 against 20 as a finding, 60 against 40 as noise. An open field without walls, simple players, no potions.

### Heal and Freeze in a party

`tools/meta/support.py` lets parties hunt in dense pentagrams and fight the lord of a mission: two mages beside one warrior, two warriors, a warrior and a third mage, or just a third mage. One of the two always has Lightning + Fire, the other what stands in the first column. Exp an hour for each member, less what deaths cost, against two damage mages; then the seconds and the deaths for the strongest lord a mission offers (January 2027, average of the four parties):

| Beside a Lightning + Fire mage | 25 | 50 | 75 | 100 | Lord at 50 | Lord at 50, double damage |
|---|---|---|---|---|---|---|
| another Lightning + Fire | 23,700 | 43,400 | 65,800 | 53,400 | 56 s, 0.01 | 91 s, 0.13 |
| Lightning + Heal | 100% | 105% | 100% | 99% | 51 s, 0.00 | 68 s, 0.04 |
| Fire + Heal | 98% | 106% | 98% | 98% | 67 s, 0.00 | 85 s, 0.04 |
| Lightning + Freeze | 97% | 105% | 100% | 97% | 55 s, 0.01 | 78 s, 0.13 |
| Fire + Freeze | 97% | 103% | 98% | 92% | 63 s, 0.01 | 102 s, 0.13 |
| Freeze + Heal | 91% | 93% | 93% | 96% | 61 s, 0.00 | 88 s, 0.02 |

- **One support mage costs a party almost nothing.** Only the mage who took both support picks earns 4 to 9% less. Differences up to about 5% are noise.
- **In pentagrams support gains nothing either**: a party of three or four hardly dies there. It fights for a third of the hour and walks, rests or waits for the rest.
- **Heal pays where it is dangerous.** Against a lord who hits twice as hard as today's, a party with a healer has a third of the deaths or fewer, and with Lightning + Heal it is also a quarter faster. At three and a half times today's damage it has a fifth to two fifths fewer deaths. Today's lord is too weak to need a healer.
- **Freeze shows no gain of its own**, neither in pentagrams nor against a lord. What it does in fights between players, or to let somebody get away, is not measured here.

## Code

`src/classpick.c` (rules of the choice) and `src/classskill.c` (numbers of the skills) are plain functions with tests in `tests/unit/`; `src/classchoice.c` (commands, trainer, messages) and `src/classfight.c` (the skills in the game) tie them to the server. The messages are in `docs/protocol.md`, the telemetry event is `classpick`. `class_picks()` in `tests/smoke/smoke_test.py` plays it through.
