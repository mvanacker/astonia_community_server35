# Metagame simulator, stage 1: duels

Which builds win at a level when everybody may pick the best answer? Builds fight each other in a small engine with the server's combat rules, a search nudges their exp and item mods, and what survives is an approximate Nash equilibrium: a mix of builds that no further nudge beats by more than a margin.

Needs a C compiler and Python 3.9 or newer; `meta.py` also needs numpy.

| Question | Command (from the repo root) |
|---|---|
| Is the engine still right? | `python tools/meta/meta_test.py` (2 s, also in `tests/unit/run.sh`) |
| What is the mix at level 46? | `python tools/meta/meta.py run --level 46 --seed 1` (5 to 20 minutes on one core, `--minutes` limits it) |
| Several levels and seeds at once | `python tools/meta/runs.py "15 24 34 46" "1 2"` (`JOBS=8` at most; logs and results in `tools/meta/out`) |
| Show a result again | `python tools/meta/meta.py show tools/meta/out/46_1.json` |
| Did two searches find the same strength? | `python tools/meta/meta.py cross out/46_1.json out/46_2.json` (50% means yes) |
| Go on from earlier results | `python tools/meta/meta.py run out/46_1.json out/46_2.json --level 46 --seed 3`; the files `claims` writes work too |
| How well does each known style (pure fire, attack/parry, ...) do against the mix? | `python tools/meta/meta.py claims out/46_1.json` |
| Warriors against Seyan'Du, both at their best | `python tools/meta/meta.py classes --level 46 --pair warrior,seyan` |
| Which teams win a clan spawner? | see [GROUPS.md](GROUPS.md) |
| At which level does a player beat Islena alone? | see [ISLENA.md](ISLENA.md) |
| Does every class pick win something (`docs/classes.md`)? | `python tools/meta/picks.py --level 50 --minutes 15 --seed 1` breeds a build for each of the 48 combinations, `--show` prints the file again, `--groups` lets the same builds fight four against four. Duels say nothing about Heal and Freeze, see the next line |
| What are Heal and Freeze worth to a party? | `python tools/meta/support.py run --level 50 --seed 1` (`--goal lord` for a mission's lord), `polish` goes on from all seeds, `show tools/meta/out/support_*.json` prints them |
| Another rule | `--set flash_cost=9000 heal_slot=1 potions=5` on `run` or `classes`; the names are `RULES` in `engine.py` |

## How it works
- `fight.c`: the fight, 24 ticks a second, 20 to 60 microseconds each. Hits, armor, spells, speed, Rage, Freeze, Warcry, Magic Shield, heal over time, fleeing and mana follow the C code of the server (each function names its source). Teams up to 16 work already, for stage 2.
- `support.c` and `support.py`: a party of three or four in dense pentagrams for hours, and against a demon lord (see "Parties" below).
- `build.py`: builds from `tools/builds/character.py`: all exp short of the next level (a parked alt), eleven items at the highest mods the level allows.
- `meta.py`, per matchup: both sides search how to play (distance, which spells, when to renew the shield, mana kept back, holding the middle or not), answering each other for up to three rounds. The result is the value of that small game, not one player's best against a fool.
- `meta.py`, over builds: start with 15 archetypes (`--start solver` takes them from the build calculator), solve the win matrix, then climb from the builds in the mix and from outsiders with 80 nudges a round. A build that beats the mix by more than `--margin` (0.03) in fresh fights joins. It stops after 9 searches in a row that found nothing.

## What is simplified
- An open square field of 21 x 21 tiles without obstacles, in daylight, nobody hidden. Duelists start 6 to 10 tiles apart, blessed, with full Magic Shield and no Rage.
- 90 seconds. Then the winner is whoever held the middle (within 2 tiles, as at a clan spawner, looked at every 2 seconds) for at least a third of the fight longer, else whoever has the larger share of hp left. This rule decides fights between two turtles, so it matters; `--set hold=0` makes them draws.
- Players are simple: they follow a fixed order of priorities, always target the nearest enemy, know the cooldowns, and need 0 to 4 ticks extra per spell. Nobody dodges fireballs on purpose or baits.
- Regeneration follows `src/regen.h`: hp and mana 10 seconds after the last hostile act, walking too. `--set regen_wait=0` is 3.5 (4 seconds, only standing), which the files in `mixes/` were found with. Over those mixes the change moves a matchup by 0 to 2 points on average, 30 at most. In the pairs that changed, 3.5's rule never paid anything; the largest changes (level 64) are all in fights that run out of time.
- Movement picks the best next tile; no path finding.
- `class_skills=1` (`picks.py` sets it) adds the class skills of `src/classskill.c`: Whirlwind, Charge, Battle Standard, Frostbolt, the new Heal and the resistance after a stun.
- `SKILL_LIMIT=120 python ...` is the server with the switch of docs/skill-limit.md on, `none` a character whose limit is lifted, in all these tools.
- Lightning Balls can be thrown past somebody (policy `ball` 2), also from right beside him (rule `ball_beside`, 0 for 3.5's ban). Balls and Frostbolts fly as `shot_tile()` and `shot_ends()` in `src/effect.c` say: two walls that meet at a corner stop them, any fighter does too, except with the rule `pierce` (monsters). `ball_test.py` runs them next to the server's own functions. Results from before that, all in `mixes/`, underrate them.
- Lightning strikes from 3 tiles, as on the server: `los_can_see()` with 5 says yes up to 3. The results below and the files in `mixes/` were found with 5.
- No potions unless `potions` is set; heals and potions share a slot as in 3.5.
- Weapons of the best quality the raised skill allows, metal armor of the best at every level, arch from 25. No poison, demons, pulses or profession bonuses.
- The search is local. A mix is "no better answer found", not a proof.

- **Duels say little about support picks.** Heal and Freeze are for the others in a party, so read the table of `picks.py` in `docs/classes.md` for the damage picks only.

## Parties
`support.py` compares parties that differ in one mage: two of the same damage picks, or one of them and one with Heal, Freeze or both. Beside them stand one warrior, two warriors, a warrior and a third mage, or one more mage. A search breeds builds, orders, pentagram level, how many groups they take on at once and how long they rest, for the exp of an hour less what deaths cost, or for the time a lord takes. Each party is searched several times, then `polish` goes on from all results and lets the parties take over each other's members, so that a party is not worse only because its search was.

- Heal on a friend follows the server: 1 mana a point, half the skill over 8 seconds, health first and then Magic Shield, a second one doesn't add up. Whom to heal and from how much life on is part of the search.
- Pentagrams, pay, missions and the breaks of players come from `tools/builds/exprate.py`, the demons' ways of fighting from `src/demonkind.h` and `src/missionlord.c`, the shares of a party from `src/combat.c`.
- Gear is `typical` (70% of the best mods) unless `--gear max`. `--harder 200` doubles the damage the party takes, to see from where on support pays.
- Simplified: an open field for each fight, everybody stays together, a fixed chance to step out of a marked attack, no potions, no Seyan'Du, a dead member is back after 5 minutes.
- How far to trust it: after `polish` the parties of one level lie within about 5% of each other where nothing speaks for a difference; single searches before it were up to 25% off. At level 100 lords without a warrior still differ between searches.

The results are in `docs/classes.md`: one support mage costs a party almost nothing, and gains it something only where the demons are more dangerous than today's.

## Results, 3.5 rules, no potions (December 2026)
The mixes are in `mixes/<level>.json` (`show` prints them). They come from four searches per level: two from different seeds and starts, one that went on from both, and one more that also got the best counters of every known style.

| Level | Mix | Warrior beats Seyan'Du | Warrior beats mage | Mage beats Seyan'Du | Best counter found afterwards |
|---|---|---|---|---|---|
| 5 | Seyan'Du attack/immunity with Lightning | 8% | 86% | 8% | 53% |
| 15 | Seyan'Du attack/immunity with Lightning or parry | 2% | 7% | 14% | 51% |
| 24 | mage 41%, Seyan'Du 59% | 3% | 1% | 43% | 51% |
| 34 | mage 84%, warrior 16% | 32% | 4% | 99% | 60% |
| 46 | mage 66%, warrior attack/immunity 34% | 30% | 20% | 99% | 68% |
| 64 | mage 65%, Seyan'Du attack/immunity 34% | 82% | 2% | 58% | 44% |
| 92 | warrior 56%, mage 45% | 81% | 66% | 21% | 50% |
| 160 | warrior 57%, mage 43% | 75% | 65% | 25% | 63% |

The mage is the same everywhere: Lightning, Immunity and Magic Shield. The last column is the best win rate of any style bred against the final mix (`claims`; at 5 and 15 from the last search itself). Class columns are separate searches with the best builds of both sides (`classes`), many stopped by the time limit.

How far to trust it: which kinds of build are in the mix is stable between searches, the exact builds and shares are not. Two independent searches at one level found the same kinds but beat each other by up to 87 to 13, and counters found afterwards still win 60 to 68% at 34, 46 and 160. Treat 34 against 46 or a 60:40 share as noise, 0 against 99 as a finding. How people play matters as much: playing well against playing by habit moves a matchup by 16 to 38 points on average, and up to 100.

What the rules around the fight change: at 64 and above many fights run into the 90 seconds. At 64 a limit of 180 seconds, or draws instead of holding the middle, left the same mix, and at 92 draws did too. Five potions each make every fight run out of time and move the mix: Seyan'Du at 92, freeze mages at 24.
