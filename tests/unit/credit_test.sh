#!/usr/bin/env bash
# Build and run credit_test.c, once for each area whose quests ask for kills.
set -euo pipefail
cd "$(dirname "$0")/../.."

CC=${CC:-gcc}
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

FLAGS="-m32 -O2 -fno-strict-aliasing -Isrc -ffunction-sections -fdata-sections"
# Whatever the test doesn't reach stays unresolved on purpose; calling it crashes.
LINK="-m32 -no-pie -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all"
for f in killshare hardcore combat nolimit; do $CC $FLAGS -w -c -o "$dir/$f.o" "src/$f.c"; done
for area in brannington bran_forest arkhata exkordon fdemon forest swamp; do
    $CC $FLAGS -Wall -Werror -Wno-pointer-sign -DAREA_$area -c -o "$dir/test.o" tests/unit/credit_test.c
    $CC $FLAGS -w -c -o "$dir/area.o" "src/$area.c"
    $CC $LINK -o "$dir/credit_test" "$dir/test.o" "$dir/area.o" "$dir/killshare.o" "$dir/hardcore.o" "$dir/combat.o" "$dir/nolimit.o" -lm
    "$dir/credit_test"
done
$CC $FLAGS -w -DPARTY_REAL -c -o "$dir/test.o" tests/unit/credit_test.c
$CC $LINK -o "$dir/credit_test" "$dir/test.o" "$dir/killshare.o" "$dir/hardcore.o" "$dir/combat.o" "$dir/nolimit.o" -lm
"$dir/credit_test"
