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

`--json` gives the same as data. Goals separated by commas are kept level (the lowest is maximized); `offense` is weapon skill + 2 x Attack, `defense` weapon skill + 2 x Parry (Magic Shield for mages), as the game counts them.

## How exact is it?
The search is branch and bound with proof: "proven best" means no other spread or set of items does better under the assumptions below. When the time limit (`--seconds`, default 20) ends it first, it says how much better the best could still be at most. One or two goals with demands take around a second; three or more shared values (attack/parry plus speed plus survival, attack/immunity) often stop with 1 to 3% open, more with weaker gear (slots become scarce) or with Rage in the goal.

## Assumptions, all editable
- **Gear** (`--gear`): `max`, the default, fills eleven slots with the highest mods the level may wear, gold enhanced (works at 120%). `typical` (70% of that, quality as found) and `drops` (only the six slots whose items drop with mods) are guesses. Finer: `--slots`, `--strength`, `--eff`, `--item-max`.
- Items only carry the stat combinations of `special_item.c` (`--any-combo` lifts that). All mods on one item are equal, because orbs raise them together. No potions: they count inside the same 50% cap, so they add nothing on top of maxed gear.
- Metal armor and weapons are the heaviest of the best quality; `--armor light` trades 4.5 armor for 89 speed points.
- A character is arch from level 25 on (`--no-arch`), and has the exp of the start of the level (`--exp end`, or a number).
- `--survive` counts hits that land, without Rage.
- `rank` is a rough duel: both stand next to each other, use their fastest way to kill, freeze or warcry is up all the time, mana runs out. No stealth, running, healing or groups, so it undersells Warcry.

## Files
`builds.py` commands, `solver.py` search, `character.py` character and item rules, `combat.py` combat rules.
