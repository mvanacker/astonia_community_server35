# Build calculator

Which spread of experience and item mods gives the most of what you want? Plain Python 3.9 or newer, nothing to install. The rules are the server's own: `character.py` (what raises, gear and Bless add up to) and `combat.py` (every combat formula) are checked against the C code by `tests/unit/run.sh`, so CI fails when a rule changes and the calculator doesn't.

| Question | Command (in `tools/builds`) |
|---|---|
| Highest Fire at level 50 | `python builds.py best --class mage --level 50 --goal fire` |
| Lightning and Freeze level with each other, the rest into Immunity | `python builds.py best --class seyan --level 50 --goal lightning,freeze --then immunity` |
| Attack/parry as fight values | `python builds.py best --class warrior --level 60 --goal offense,defense --min hp=70` |
| Weighted: one point of Immunity is worth two of Fire | `python builds.py best --class mage --level 50 --goal "fire+2*immunity"` |
| Six fireballs from full mana, alive after three from the best level 50 mage | `python builds.py best --class mage --level 50 --goal fire --casts 6 --survive 3:fire@50` |
| The same with v3's 3 mana fireball | add `--cost fire=3` |
| See a stealther with 150 Stealth at 6 tiles | add `--see =150:6` (`--see @50:6`: the best stealther a level 50 can be) |
| Hide from Perception 100 at 8 tiles | add `--hide =100:8` |
| Fast enough, some points already spent | add `--min speed=40 --raised surround=30 --raised profession=10` |
| My own build: next useful raise, wasted points | `python builds.py check --class mage --level 50 --goal fire --raised wis=75,int=82,bless=55,fire=99 --mods wis=40,int=30,fire=60,bless=20` |
| Which build is strong at which level | `python builds.py rank --levels 20,50,90`, or `--levels spawner --exp end` (minutes) |

`--limit 120` on any of them answers the same for the server with `no_skill_limit` (docs/skill-limit.md), `--limit none` for a character whose limit is lifted; `SKILL_LIMIT=120` in the environment does it for every tool here and in `tools/meta`. Above 100 all of its rules hold: the + of items goes on too, and differences between high skills count in proportion (`SKILL_SCALE=0` leaves that out, another number tries another point where it begins). `exprate.py` and `exprate_builds.py` then use `pent_builds_nolimit.json` and `exprate_nolimit.json`.

`--json` gives the same as data. Goals separated by commas are kept level (the lowest is maximized); `offense` is weapon skill + 2 x Attack, `defense` weapon skill + 2 x Parry (Magic Shield for mages), as the game counts them.

## How exact is it?
The search is branch and bound with proof: "proven best" means no other spread or set of items does better under the assumptions below. When the time limit (`--seconds`, default 20) ends it first, it says how much better the best could still be at most. One or two goals with demands take around a second; three or more shared values (attack/parry plus speed plus survival, attack/immunity) often stop with 1 to 3% open, more with weaker gear (slots become scarce) or with Rage in the goal.

## Assumptions, all editable
- **Gear** (`--gear`): `max`, the default, fills eleven slots with the highest mods the level may wear, gold enhanced (works at 120%). `typical` (70% of that, quality as found) and `drops` (only the six slots whose items drop with mods) are guesses. Finer: `--slots`, `--strength`, `--eff`, `--item-max`.
- Items only carry the stat combinations of `special_item.c` (`--any-combo` lifts that). All mods on one item are equal, because orbs raise them together. No potions: they count inside the same 50% cap, so they add nothing on top of maxed gear.
- Weapons are mithril, of the highest tier the raised weapon skill allows (tier 1 at 1, tier 2 at 10, tier 10 at 90). A weapon counts in full against dense pents only (`combat.weapon_against`), elsewhere as in 3.5. The search itself doesn't see the steps: to train for the next weapon, demand it, or raise it with `next`.
- Metal armor is the heaviest of the best quality; `--armor light` trades 4.5 armor for 89 speed points.
- A character is arch from level 25 on (`--no-arch`), and has the exp of the start of the level (`--exp end`, or a number).
- `--survive` counts hits that land, without Rage.
- `rank` is a rough duel: both stand next to each other, use their fastest way to kill, freeze or warcry is up all the time, mana runs out. No stealth, running, healing or groups, so it undersells Warcry.

## Experience per hour (`exprate.py`)
How much a player earns by killing demons in the pentagram areas, lighting pentagrams and doing the governor's missions, alone, at each level. **Every number is modelled, none is measured.** The rules are the server's, how somebody plays is a guess.

| Question | Command |
|---|---|
| The tables, with the loss at death that costs 15, 45, 60 or 120 minutes | `python exprate.py show` (reads `exprate.json`) |
| What a death costs in hours, normal and hardcore (docs/hardcore.md) | `python exprate.py hardcore` (reads `exprate.json`) |
| What missions pay by rank, the rank a player has at each level and the hours to get there (docs/missions.md) | `python exprate.py missions` (reads `exprate.json`) |
| Simulate everything again after a rule change | `python exprate.py run` (about 10 minutes on five cores) |
| One case | `python exprate.py one --class warrior --level 50 --style normal --gear max --missions linear` |
| Another guess | add `--set walk=1.4 --set loot=2` (names in `ASSUME`) |
| Which guess moves the result most | `python exprate.py sweep --level 50` |
| 3.5's regeneration (standing) against Astonia 4's (out of combat, walking too, `src/regen.h`) | `python exprate.py regen` (`run`, `show` and `sweep` use 3.5's; `one --regen short` the new one) |
| How long the demon lord after a mission takes and what he pays, by level and length | `python exprate.py lords` (2 to 3 minutes) |
| Hours of penting for an orb of one skill (docs/skillorbs.md), by level, class and style | `python exprate.py orbs` (about 8 minutes, reads `exprate.json`) |
| Kill exp capped at your own level + 5 | add `--cap 5` |
| 3.5's pentagrams against dense ones, with the swings per demon, and one fight with each group | `python exprate.py kinds --level 25` (1 to 5 minutes a level) |
| Warriors against mages without and with Pulse in dense pents, and the lord after 100 demons | `python exprate.py pulse --level 50` (1 to 3 minutes a level) |
| What a member of a party of 2 to 6 earns in dense pents against somebody alone, with the more demons of `PARTY_MORE` or others (docs/pentagram_quest.md) | `python partymore.py` (5 to 10 minutes) |
| Who lives in Hell (docs/hell.md) and at the end of the ice, for characters without a limit on raised skills: all classes, alone and groups of 2, 3 and 5, and what it pays | `python hell.py groups --level 110 --gear max` (2 to 5 minutes, levels 100, 110 and 118) |
| How strong Astonia 3's characters were with its caps and Super Max, against its Hell and ours | `python hell.py v3` |
| Stones per hour with either, and the chance per group that keeps 3.5's number | `python exprate.py stones` (reads `exprate.json`) |
| Hours for a full set of the best gear by level, with 3.5's stones and those without complexity (docs/skill-limit.md) | `python gearcost.py`, `--share 0.7` for typical gear, `--kind hell` for stones handed down |
| Mages against warriors from level 75 on, played by /autopulse and played well | `python ../meta/pentwatch.py` (2 to 5 minutes a level) |
| New builds | `python exprate_builds.py` (about 45 minutes, writes `pent_builds.json`; `missing` only adds what is not in it) |

- **Fight**: ticks as on the server. Demons spend their mana as `fight_driver_attack_enemy()` ranks it (Freeze and Warcry, Heal below half, fire or lightning), then hit. The player swings with Surround Hit, or uses Flash or Fire Ring, Pulse and Magic Shield on what stands beside him, and rests in between. A mage doesn't stand and throw: what a ball costs in pentagrams is the time, not the mana, and players run from one pentagram to the next. So he throws one Fireball at a group on his way in and no Lightning Balls (`THROWS=stand` in the environment lets him, which pays the model's mage a third more at 50: it lets demons come to him while he throws, and hardly counts the steps he could have made). Against lords, in mines and in dungeons he throws all he has. Nobody kites, flees or freezes, so mages fall short above level 70: the averages take only the warrior from 80 on. From 100 on nobody alone survives the demons that still pay, and what is left is missions against lower ones. No clan bonus, professions, or help from others.
- **Pentagrams**: the real positions and walking distances from the zone files, one demon each, one more when touched, resets and the slow respawn by the timers of `pents.c`, 20 to 33 pentagrams per solve when alone.
- **Missions**: `linear` is what the server does now (`src/mission.h`): no limit, 400 demons at a time, a demon level within 10 of the character's, exp for the normal rank of the level, (level - 5) / 5; `bare` in `exprate.json` is without missions, `novice` with rank 1. `day` is 3.5 (one per game day, which is 2 real hours, at any demon level), `free` the same missions without that limit. Only demons of the exact level count, half of those in an area. `show` also prints the hours to each army rank.
- **Demon lord**: a demon of the mission's level without spells and with more health (`LORD_*` in `src/mission.h`). Every 7 seconds he stands still and marks the ground, and the player steps out of 85% of that (a guess: `LORD_DODGE`, 90% prudent, 75% daring) or takes the hit. The table shows seconds, exp, and exp per hour of fighting him as a multiple of penting with missions, first in 3.5's pentagrams, then in dense ones. `run` and `show` leave him out.
- **Silver missions** (`minerate.py`, prints its table in seconds): the same builds digging a tunnel in the part of the Mine of their own level. 8 uses per wall, 1.5 steps to the next one, the endurance, silver in 1 wall of 15 (twice the wall's base amount on average), a golem behind 1 of 10 that is fought as above, the same trips to the governor. The demon side is dense pents, `--old` 3.5's. `MISSION_SILVER` in `src/mission.h` comes from the last column without `--old`, rounded to numbers that divide `MISSION_PARTS`.
- **Styles**: `prudent` only goes where his Immunity stops the spells, never under half his hp. `normal` takes what pays most without dying, at most 15 potions an hour. `daring` takes the highest demons he survives, 60 potions an hour.
- **Dense pents** (docs/pentagram_quest.md): `kinds` and the `dense` entries of `exprate.json` play with them, everything else (`one`, `sweep`, `regen`, the tables of `show`) with 3.5's one demon. The tables are read from `src/demonkind.c`. Guesses, both in `ASSUME`: a player steps out of 7 in 10 heavy blows (`dodge`), and a caster behind others has a clear line 4 in 10 times (`clear`).
- **Builds**: `typical` and `max` gear as above, offense and defense level (warrior) or attack spell and Magic Shield level (mage), with floors for hp, Immunity, mana, Surround Hit and Rage, see `exprate_builds.py`.

## Files
`exprate.py` the penting model, `exprate_builds.py` its builds, `demons.py` the demons and `pentmap.py` the pentagrams read from zones/. `builds.py` commands, `solver.py` search, `character.py` character and item rules, `combat.py` combat rules.
