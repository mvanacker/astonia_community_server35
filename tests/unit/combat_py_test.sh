#!/usr/bin/env bash
# Check tools/builds/combat.py (the formulas of the build calculator) against
# the real combat code. Usage: tests/unit/combat_py_test.sh [output file]
# With an output file only the C half runs, for an image without python:
#   docker run --rm -v "$PWD:/w" -w /w astonia-builder:latest tests/unit/combat_py_test.sh out.txt
#   python tests/unit/combat_py_check.py < out.txt
# Without the limit on skills: NOLIMIT=1 for the first, SKILL_SCALE=250 for the second.
set -euo pipefail
cd "$(dirname "$0")/../.."

CC=${CC:-gcc}
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

FLAGS="-m32 -O2 -w -fno-strict-aliasing -Isrc -ffunction-sections -fdata-sections"
$CC $FLAGS -c -o "$dir/combat_py_test.o" tests/unit/combat_py_test.c
for f in balance combat nolimit create do effect escape hitchance see skill terrain tool death impact luck timer regen regen_hook weaponrule earrings pulse pentfire lordbody hardcore; do
    $CC $FLAGS -c -o "$dir/$f.o" "src/$f.c"
done
{ # Auto-Pulse, from a file that has the test's own names in it
    printf '#include "%s"\n' stdlib.h server.h tool.h act.h balance.h drvlib.h lordbody.h pulse.h
    grep '^#define HIGH_PRIO' src/drvlib.c
    sed -n '/^static int pulse_gain(/,/^}/p; /^static int check_pulse_field(/,/^}/p; /^int fight_driver_pulse_value(/,/^}/p' src/drvlib.c
} > "$dir/pulse_driver.c"
$CC $FLAGS -c -o "$dir/pulse_driver.o" "$dir/pulse_driver.c"
# Whatever the tests don't reach stays unresolved on purpose; calling it crashes.
$CC -m32 -no-pie -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all \
    -Wl,--wrap=create_item,--wrap=free_item,--wrap=destroy_item,--wrap=update_char,--wrap=hurt,--wrap=los_can_see \
    -o "$dir/combat_py_test" "$dir"/*.o -lm

if [ -n "${1:-}" ]; then
    "$dir/combat_py_test" > "$1"
    exit 0
fi

"$dir/combat_py_test" > "$dir/out.txt"
python3 tests/unit/combat_py_check.py < "$dir/out.txt"
NOLIMIT=1 "$dir/combat_py_test" > "$dir/out.txt" # and without the limit on skills (src/nolimit.h)
SKILL_SCALE=250 python3 tests/unit/combat_py_check.py < "$dir/out.txt"
