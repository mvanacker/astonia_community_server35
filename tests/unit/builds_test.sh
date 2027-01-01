#!/usr/bin/env bash
# tools/builds/character.py against the server's own update_char(), skill
# costs and item rules, over 20000 random characters. Needs gcc -m32 and
# python3; run.sh calls it.
#   builds_test.sh <file>  only write the reference values (no python needed)
set -euo pipefail
cd "$(dirname "$0")/../.."

CC=${CC:-gcc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

cut_function() { # file, start of the first line
    sed -n "/^$2/,/^}/p" "$1" | grep . || { echo "no $2 in $1" >&2; exit 1; }
}
{
    cut_function src/create.c 'int fist_weapon_value(int cn) {'
    cut_function src/create.c 'void update_char(int cn) {'
    cut_function src/tool.c 'void item_requirements(struct item \*in) {'
    cut_function src/tool.c 'void set_item_requirements_sub(int in) {'
    cut_function src/tool.c 'int _get_complexity_cost(const struct item \*in) {'
} > "$out/builds_cut.inc"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Wno-maybe-uninitialized -Isrc -I"$out" -o "$out/builds_ref" tests/unit/builds_test.c src/special_item.c src/skill.c src/weaponrule.c src/balance.c src/pentfire.c src/combat.c src/terrain.c src/nolimit.c -lm
if [ -n "${1:-}" ]; then
    "$out/builds_ref" > "$1"
    exit 0
fi
"$out/builds_ref" > "$out/ref.txt"
python3 tests/unit/builds_test.py "$out/ref.txt"
NOLIMIT=1 "$out/builds_ref" > "$out/ref.txt" # and without the limit on skills (src/nolimit.h)
SKILL_LIMIT=none python3 tests/unit/builds_test.py "$out/ref.txt"
