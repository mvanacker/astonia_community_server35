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

## luck_test.c

Checks the fair hit rolls in `src/luck.c`: every number from 1 to 100 still comes up, each ten rolls use each slice of ten once, a 70% chance gives exactly 7 hits per ten with misses never running past 6, changing chances keep their exact odds, and chances of 1 and 101 never and always hit.

## impact_test.c

Checks the expected damage per second behind the item-impact tooltip (`src/impact.c`): hand-checked hit chances, average 3d6 hits after armor, swing speed, duels and packs with position bonuses and surround hits, and monotonicity (more weapon, offense or speed never lowers damage dealt; more armor or defense never raises damage taken; a bigger pack never hurts less).
