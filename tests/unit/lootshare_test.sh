#!/usr/bin/env bash
# Build and run lootshare_test.c with the real code round a monster's death.
set -euo pipefail
cd "$(dirname "$0")/../.."

CC=${CC:-gcc}
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

FLAGS="-m32 -O2 -fno-strict-aliasing -Isrc -ffunction-sections -fdata-sections"
sed -n '/^struct lord_ppd {/,/^};/p; /^struct lord_data {/,/^};/p' src/missionlord.c > "$dir/lord_data.inc"
sed -n '/^int pulse_target(/,/^}/p; /^int pulse_damage(/,/^}/p; /^int pulse_finishes(/,/^}/p; /^int pulse_reaches(/,/^}/p' src/tool.c > "$dir/pulse_cut.inc"
$CC $FLAGS -I"$dir" -Wall -Werror -Wno-pointer-sign -c -o "$dir/lootshare_test.o" tests/unit/lootshare_test.c
for f in lootshare luck rareluck lootrule container exchange death do expire killshare hardcore combat nolimit econ mission missionlord lordbody pulse; do
    $CC $FLAGS -w -c -o "$dir/$f.o" "src/$f.c"
done
sed 's/^static int act(int cn) {/int act(int cn) {/' src/act.c > "$dir/act.c" # the test calls it
$CC $FLAGS -w -c -o "$dir/act.o" "$dir/act.c"
# Whatever the test doesn't reach stays unresolved on purpose; calling it crashes.
$CC -m32 -no-pie -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all -o "$dir/lootshare_test" "$dir"/*.o -lm
"$dir/lootshare_test"
