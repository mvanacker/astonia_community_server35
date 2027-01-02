# Unit tests

`tests/unit/run.sh` builds and runs the unit tests with the server's 32-bit gcc (CI runs it in the build job). Locally, run it inside the builder image:

```
docker run --rm -v "$PWD:/w" -w /w astonia35:builder tests/unit/run.sh
```

## combat_test.c

Checks the combat rules in `src/combat.c` (hit chance, damage, armor, magic shield, positional and swamp penalties, rage, action speed, death exp loss) two ways:

1. Against verbatim copies of the original inline code (the `oracle_*` functions), over about 47,000 inputs. These guard the extraction itself.
2. Against `combat_golden.txt`, a snapshot of every result (a hash per rule plus every 50th line). Any change to a combat rule changes the snapshot.

When you change a rule on purpose, update the oracle if it still describes the old code (or delete it once the rule has moved on), run `tests/unit/run.sh --update`, and commit the new golden file with the change, so the diff shows what the change does.

## mission_test.c

Checks the governor's missions (`src/mission.c`): however the same demons are split over missions, finished or ended early, they pay exactly the same exp, points and money, for every demon level, rank and Mercenary skill; the exp by rank follows Astonia 3's curve, ends where the demons no longer go with the rank, and is never less than the demon's level; silver from the Mine pays what the demons it stands for pay, down to single units, and counts only from the agreed part; which demon levels a character may ask for; what can be typed; the points and names of all 46 army ranks; the demon lord at the end: one long mission's lord pays more than those of shorter missions with the same demons, stronger demons pay more, no fraction is lost, and his health, attacks, essence and stones. `save_test.c` checks that a running mission of a 3.5 save goes on, demons or silver (save version 1 to 2), `killshare_test.c` for whom a demon counts.

## dungeon_test.c and dungeonlive_test.c

Random dungeons (docs/random-dungeons.md). `dungeon_test.c` makes 3,000 layouts, checks each with its own walk through it, also of somebody two and three tiles wide, and prints how many were refused and why (`dungeon_test 20000` for more, `dungeon_test show 7 1 0` draws one, `dungeon_test show 7 1 0 1` a mine); also the pay, the levels and every message. `dungeonlive_test.c` is the real server with area 14: who may open and enter, the boss's sealed door, monsters that get lost, the elites, the messages in the tick of the teleport, both ways of collapsing, what each reward pays and that it does so once, coming back after death, a small part of the fights, pay in groups of 1 to 6 beside somebody alone, one weld at a shrine, the gate with somebody on its place, dying while it collapses, what goes to the grave keeper, a new Seyan'Du, the boss, leaving marked ground while three strike, the run of the robber chief and his guards, and 49 dungeons at once without anything left behind. `SEED=7` gives other dungeons, `TYPE=1` only mines, `TYPE=2` only dens.

## lordattack_test.c

Every marked attack of the demon lords (`src/lordattack.c`) against a player on each of the 360 tiles around him: the first wave marks the player, everything fits the message, lines end at walls, and somebody who needs half a second to react and then walks slower than any character, without diagonal steps, can always get out unharmed.

## hardcore_test.c

Checks the rules of hardcore characters (`src/hardcore.c`, docs/hardcore.md): the loss at every level against the real `death_loss()`, dying on and on, the bonus for kills, who may choose it, and the two questions. `killshare_test.c` checks that it changes nobody else's share, `economy_test.c` plays it in the real server: which deaths cost what, no saves, the command, the mark.

## starter_test.c
The rules of gear for new characters (`src/starter.c`): who gets which gift at which level, nothing twice, every item template exists and fits class, place and trained skill, the bonuses stay below the best of the level, and a gift is bound, worth nothing and not to be enhanced. Reads the item templates in `zones/generic`.

## party_test.c and killshare_test.c

The rules of parties (`docs/groups.md`): who may invite and join, who leads when somebody leaves or stays away, the messages to the client; and who gets how much exp for a kill, alone, beside strangers and in parties, including that no mix gets more than the pool. Small demons that come in a group count as one kill for a mission, for the member whose turn it is. Who is near enough: 20 tiles in sight for a member, 8 behind a wall and for strangers, the same for exp, loot and missions.

## credit_test.c

Quests that ask for a kill, in a party (docs/groups.md): the real driver file of each area that has one, linked with the real killshare.c by `credit_test.sh`. A kill must count once for the killer and for each member who shares its exp, and for nobody else. A last build takes in party.c and checks what counts as helping and for how long.

## lootshare_test.c

Group loot (docs/looting.md). Dying, bodies, opening, taking and decay are the real code; `lootshare_test.sh` links the files. After each step every item must be in exactly one place. Checks that a kill with nobody to share it with leaves the monster's things, money and dice untouched and the body open for the same players as before; what each member of a party of 2 to 6 finds; that shares survive the end of the party and somebody leaving, and go with the body; and the odds, over 20,000 kills for each size. A mission's demon lord dies through the real `kill_char()`: his stones are there for each member, his essence for the hunted alone. A demon slain by Pulse (the real `act_pulse()`) counts as help, for the quest of each member, and leaves loot for each.

## luck_test.c

Checks the fair hit rolls in `src/luck.c`: every number from 1 to 100 still comes up, each ten rolls use each slice of ten once, a 70% chance gives exactly 7 hits per ten with misses never running past 6, changing chances keep their exact odds, and chances of 1 and 101 never and always hit. For rare drops (`luck_track()`): each of the first 60 kills of 200,000 new players has exactly its chance, the number of drops is never further than one (and a roll) from what the chances add up to, also for somebody who picks his monsters by how long ago his last drop was, and the longest dry streak stays under two times the average. That the game rolls this way, alone, in parties, in dense pents and for things on the ground, is in lootshare_test.c.

## pulse_test.c

The rules of the Pulse spell (`src/pulse.c`) against Astonia 3's formulas: whom it works on, strength, cost, power and the 75%. The cast itself, with real characters, the mana it brings and who is left alone, is part of `combat_py_test.c`.

## lordbody_test.c

Demon lords as targets of spells (`src/lordbody.c`): the real fireballs, lightning balls, Flash (`src/effect.c`) and sight (`src/los.c`) on an empty map, the rest of the server stubbed. Fireballs from every tile around him at him and past him, from inside and beside him, behind walls and in corridors, two lords in one blast, and that lightning reaches 3 tiles on every side.

## frostbolt_test.c

Frostbolt and its aura (`src/classfight.c`, the functions cut out of it): a demon on every tile beside, before and behind its path gets the hit, the aura or nothing, never two of them; who is spared, walls, and demon lords.

## pentfire_test.c

The extra fire damage against pentagram demons (`src/pentfire.c`): Astonia 3's formula over every skill and Immunity, nothing up to demon level 75, half of the difference from 95 on, evenly between, never less than without. Real fireballs and fire rings on a pentagram demon and on somebody else are part of `combat_py_test.c`.

## weaponrule_test.c

Checks the weapon tables in `zones/` against the values and skill requirements of the Astonia 3 server, the conversion of weapons made by 3.5 (`src/weaponrule.c`), bare hands, and who may put a weapon on or keep it on at login (cut out of `src/tool.c`). `save_test.c` runs the conversion through whole saves.

## earrings_test.c

Earrings instead of capes (docs/earrings.md), in the real server like `pents_test.c`: every item that was a cape has its old price, ID, flags, stats and requirements, one from an old save becomes exactly what is made today and only once, enchanted ones keep their text, nothing else is touched. Who may wear them, the Leopard Cloak, the daemon that looks for Elias, drop chances, welds and orbs, and that only an arch has the body with a cape. `save_test.c` converts whole saves, `exchange_test.c` the account depot, the grave keeper's items and the clan armory. `earrings_test.sh` fails if a zone file has a new item called a cape.

## impact_test.c

Checks the expected damage per second behind the item-impact tooltip (`src/impact.c`): hand-checked hit chances, average 3d6 hits after armor, swing speed, duels and packs with position bonuses and surround hits, and monotonicity (more weapon, offense or speed never lowers damage dealt; more armor or defense never raises damage taken; a bigger pack never hurts less).

## dialogue_test

`dialogue_test.c` checks the quest markers and the dialogue window (docs/dialogue.md). The NPC drivers (`src/cameron.c`, `src/aston.c`), the quest log and the message queues are the real ones, the world is stubbed. It puts a player into every state of every quest giver, with and without the item, with earlier quests undone, done or done again, and with every condition at every value, asks for the marker, and then plays the driver to see whether the marker told the truth. Then it plays quests through the window. When you change a quest in a driver, this test tells you to change its row in `src/dialogue_table.c`. Built once per area. `dialogue_world.h` is the stubbed world, `dialogue_stubs.c` has functions that must not be called.

`dialogue_areas_test.c` does the same for the nine files outside Cameron and Aston, each in its own build: every state in 32 situations, every quest giver has a choice besides "Farewell" while their quest is open, every item can be handed in through the window, and some whole quests.

## regen_test.c

Checks regeneration out of combat (`src/regen.h`) in the real server: links everything `make` built except the main loop and the chat server, starts it on an empty map and lets monsters run their real driver. Covers the rate standing, walking and with orders in between, every way into and out of combat (blows, misses, spells, traps, healing a friend, a monster chasing in and out of sight, giving up, dying, breaking off to rest), players against players, and what must not hold a player in combat for good: monsters that can't get to him, weak demons that run from him, one that hunts somebody else, a door that stays shut.

Needs a finished `make`; `run.sh` skips it otherwise (and fails in CI).

## pents_test.c
Dense pents in the real server, like `regen_test.c`, with the demons of all three areas on an empty map: the pieces, tiers and rates of what a group carries, groups with their real driver round a fence, round a corner, through a shut door and through a gap, and the step a fireball caster makes to the side for a clear line. The rates come from thousands of groups with a fixed seed, so a failure is never chance. Needs a finished `make`.

## economy_test.c

Places where gold or items were once doubled or lost (docs/economy.md), in the real server with the real drivers, like `regen_test.c`. The database is a list of the queries that were sent and a few canned answers (`--wrap` on the MySQL functions), so a test can say what must be written at a shutdown, at a login or at a death. One function per problem: add yours when you fix one. Needs a finished `make`.

## stashrule_test.c

The depot and bank of an account (`src/stashrule.c`, docs/stash.md): what may go in, free and bought tabs and an account with more things than tabs, places, names, the number of an item, sorting, and 3.5's depot of 120 places moved into tabs, also a second one into what is there. Areas, crashes and two characters at once are in `exchange_test.c`.

## exchange_test.c

Exchanges and crashes (docs/saves.md, "Exchanges"), in the real server like `economy_test.c`, but with a small database that keeps its rows and knows transactions. Every exchange in the list `scenario[]` is played again and again, each time in a process of its own that is killed one point later, with somebody else saved in between and with a database thread that lags behind. Afterwards every item and every coin in the database is counted. The same with a lost connection and a deadlock at every query of a save. Takes about a minute. A new way to hand something over needs one entry: a function that sets it up, one that plays it with `step()` between any two steps.

It also lets three players online be saved in turn for 20 minutes, two of them always sharing something, and stops the database for a while; and it drops their connections: whoever loses his is saved at once and keeps his turn until his character leaves. `tests/unit/exchange_test.sh bench 200 queries.sql` measures instead what an hour of saves costs with 200 players and writes the queries of the first 2 minutes to a file (docs/saves.md, "How often").

## smoke_groups_test.py

Every check of the smoke test is in one of its groups (`GROUPS` in `tests/smoke/smoke_test.py`), and `tests/smoke/run.sh` and both smoke jobs of the workflow know the same groups. It also spoils copies of these files in five ways and must notice each. Needs only Python: `python tests/unit/smoke_groups_test.py`.

## savepace_test.c

When the next player is saved (`src/savepace.c`): an hour each with 1 to 255 players who come together, come and go in crowds, or meet a database that stands still. Nobody waits longer than 2 minutes, and the saves come evenly spread.

## combat_py_test

Checks the formulas of the build calculator, `tools/builds/combat.py`, against the game: `combat_py_test.c` runs the real source files (act.c, balance.c, combat.c, create.c, death.c, do.c, effect.c, escape.c, see.c, tool.c and others) in a small world with a player and a few monsters and prints what they do, about 130,000 results; `combat_py_check.py` asks the Python functions the same questions. When you change a combat rule, change the function in `combat.py` that names it.

The builder image has no Python. Locally, let it write the results and compare them outside:

```
docker run --rm -v "$PWD:/w" -w /w astonia-builder:latest tests/unit/combat_py_test.sh out.txt
python tests/unit/combat_py_check.py < out.txt
```

## builds_test and builds_solver_test

`builds_test.sh` checks `tools/builds/character.py`: it cuts `update_char()`, the item level rule and the orb strength rule out of `src/create.c` and `src/tool.c`, links `src/skill.c` and `src/balance.c`, sends 20,000 random characters (all classes, arch or not, with worn, plain and gold enhanced items and Bless) through them and compares every final value, about 780,000 in all. The skill table, raise costs and the list of item stat combinations are compared too. `builds_solver_test.py [rounds] [seed]` solves small random problems with `tools/builds/solver.py` and by trying every spread and every set of items; the answers must be equal.

```
docker run --rm -v "$PWD:/w" -w /w astonia-builder:latest tests/unit/builds_test.sh /w/ref.txt
python tests/unit/builds_test.py ref.txt
python tests/unit/builds_solver_test.py 60
```

## demonkind_test

`demonkind_test.c` checks `src/demonkind.c` and `src/demonkind_hook.c`, the groups of dense pents: what a pentagram pays and has in hit points at every level, that three areas full of them fit the character limits, Astonia 3's kill exp by level, the switch, only casters have fire, a group counts once for a mission, level and class stay, a caster backs off only part of the time, and clients that don't know the new sprites get the old one, demon lords included, for whom a client from before their sprites says less.

## exprate_test

`exprate_test.py` checks `tools/builds/exprate.py`, the model of exp per hour in the pentagrams: the lines of `src/` it copies its rules from must still be there, the demons and pentagrams read from `zones/` must have the levels written there, a solve worked out by hand must agree, and a simulated hour must stay within what respawns and the daily mission allow. For `tools/builds/minerate.py` an hour in each part of the Mine must earn within a quarter the points of an hour of demon missions. Plain Python, 15 seconds.

## story_texts_test

`story_texts_test.py` compares docs/story-texts.md with the source: every quoted line must stand there word for word, and no library book may have a text that isn't in the document.
