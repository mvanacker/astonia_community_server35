# Metagame simulator, stage 2: groups on the clan spawner

Which teams win a clan spawner, and with which builds? Two teams of up to 8 fight in the real room of the level, by the real jewel rules. Teams climb like stage 1's builds do: one change at a time (a build, an order, a member), and what beats the mix of the best teams joins it.

| Question | Command (from the repo root) |
|---|---|
| Is the engine still right? | `python tools/meta/group_test.py` (20 s, also in `tests/unit/run.sh`) |
| What does a room look like? | `python tools/meta/group.py 46` |
| Which teams win at level 46, 4 a side? | `python tools/meta/teams.py run --level 46 --size 4 --seed 1 --minutes 60` (goes on where it stopped) |
| Search until no style beats the mix any more | `teams.py settle --level 46 --seed 1 --minutes 20 --rounds 4` (hours); the result is the file ending in `_settled.json` |
| Show a result | `python tools/meta/teams.py show tools/meta/teams/46_4_1.json` |
| How good is a team that must have 1, 2 or 4 pure fire mages, freezers, ...? | `teams.py styles FILE --counts 1,2 --minutes 5 --only "mage fire"` |
| Do two searches agree? Does a team also win in another room or with potions? | `teams.py cross A B --room 48 --set potions=10` |
| Is there one best team or a circle? | `teams.py cycles FILE` plays the best teams against each other and counts circles (A beats B beats C beats A) |
| How much depends on how they play? | `teams.py roles FILE` |
| And with the class picks (`docs/classes.md`)? | `--set class_skills=1` on any of these: everybody chooses 2 of 4 class skills, and Frostbolt, the 4 seconds of resistance after a stun or Freeze, the new Heal, Whirlwind, Charge and Battle Standard work by the numbers in `src/classskill.h` |
| Other rules | `--set name=value`, the names are `RULES` in `engine.py` and `GRULES` in `group.py` |

## The rules of a clan spawner (3.5)
- 29 spawners in `zones/30/wr_spawner.map`, each a room of 29 x 29 tiles with one pedestal, 2 to 7 doors and a recall item. Level limits 5 to 200 (`zones/generic/clan.itm`, max_level on the doors; `src/clanmaster.c:893` on the pedestal; `src/base.c:985` on the door).
- A jewel comes every 3.5 hours, in turn at the levels below 40, 40 to 63, and 64 up (`src/clanmaster.c:867`), and disappears after an hour. It is worth 10 + level / 10 points.
- From that moment nobody gets in for 65 minutes (`src/base.c:1003`). Whoever dies is sent to his rest place with 1 hp and loses nothing (`src/death.c:545`), so the dead are out for good.
- Every 2 seconds the pedestal looks at the 24 tiles within 2 of it (`src/clanmaster.c:766` and `:800`). A new face there gets the place reserved and starts 120 seconds from zero. With two people there the faces alternate, so it never counts down, not even for two friends. The one it is reserved for may walk away; he can take the jewel 120 to 240 seconds after he was registered (`:925`).
- 15 to 45 minutes after the spawn the lock opens. Then whoever uses the pedestal takes the jewel, if nobody else stands on the 8 tiles around it (`:878`, `:913`).
- Everybody may attack everybody except his own clan and its allies (`src/tool.c:228`). Potions work here, unlike in areas 13 and 33.
- The pedestal blocks steps and stops fireballs, but not sight. So a fireball aimed at the stone explodes there and hits everybody beside it.
- Bless works on oneself only (`src/do.c:535`), Heal on any friend in sight.
- How open the rooms are differs a lot: a share of 16% (200) to 100% (20, 43, 45, 50, 52) of the floor sees the pedestal; at 46 it is 97%, at 48 34%, at 38 9%.

## How it works
- `group.c` uses `fight.c`'s formulas and adds walls, line of sight as in `src/los.c`, Warcry's way of finding its victims as in `src/path.c` (both compared with the C code by `tests/unit/group_map_test.c`), path finding, people in each other's way, fireballs that stop at friends and pillars, spells on several targets, healing friends and the jewel.
- Half of the fights start with both teams on their way (equally far from the pedestal), a quarter with either team already holding it and the other at a door. A team wins by taking the jewel or by being the last alive. After 4 minutes the lock opens (really 15 to 45), after 7 the fight is a draw.
- Orders per member: a role in two versions (front: goes for his man, dist says how close; guard: stays near the pedestal; sniper: finds a tile with the pedestal in the line of fire, or hunts from afar; diver: goes into them, or in, casts and out again; back: behind his friends, heals if he can), whom he goes for (nearest, weakest, whoever is at the pedestal, the healer), when he hides to rest, who carries, and when he goes for the pedestal. The search changes these like it changes the builds.
- With `class_skills=1`, `styles` asks the same of each pair of class picks. In a Seyan'Du's four picks there are two of each side.
- Pure fire (freeze, ...) means: casts nothing else, and the skill is within 15% of the highest there is at the level.

## What is simplified
- Everybody knows where everybody is, but needs line of sight to cast at him. Full light, no stealth.
- Orders are fixed for a fight; nobody calls targets, baits, dodges, or blocks a corridor on purpose. Fireballs are aimed with the game's own prediction (`drvlib.c` fireball_driver).
- The dead don't come back. No third team.
- No potions unless `potions=10`.
- Both sides have the same level, maxed gear and size.
- Battle Standard can't be knocked down.
