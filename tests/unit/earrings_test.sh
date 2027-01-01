#!/usr/bin/env bash
# Earrings instead of capes, see earrings_test.c. Links the test with the
# server's own object files, so run make first.
set -euo pipefail
cd "$(dirname "$0")/../.."
CC=${CC:-gcc}

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

# every zone file with something to wear in that place is in the test
files="zones/10/ice.itm zones/11/palace.itm zones/2/below2_generic.itm zones/22/lab2.itm"
found=$(grep -rlE '^flag=IF_WNEARRINGS' zones | grep -v '^zones/generic/' | LC_ALL=C sort | tr '\n' ' ')
if [ "$found" != "$files " ]; then
    echo "FAIL earrings in $found, but the test knows $files"
    exit 1
fi
if grep -rnE '^name="?.*([Cc]ape|[Cc]loak)' zones --include=*.itm | grep -v 'zones/26/dungeon.itm:.*Leopard Cloak'; then
    echo "FAIL an item is called a cape: capes are only the look of an arch (docs/earrings.md)"
    exit 1
fi

$CC -m32 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -Werror -Wno-pointer-sign -Wno-discarded-qualifiers -fno-strict-aliasing -Isrc -c -o "$out/earrings_test.o" tests/unit/earrings_test.c

# the server without its main loop and without the chat server
objs=$(ls .obj/*.o | grep -v -E '/(chatserver|server)\.o$')
objcopy --redefine-sym main=server_main .obj/server.o "$out/server.o"
$CC -m32 -rdynamic -L/usr/lib/mysql -o "$out/earrings_test" "$out/earrings_test.o" "$out/server.o" $objs src/version.c -lmysqlclient -lm -lz -ldl -lpthread -largon2

# as pents_test.sh: its own zones/ and runtime/, copies instead of links
mkdir -p "$out/zones/99" "$out/runtime"
cp -r zones/generic "$out/zones/generic"
cp $files zones/26/dungeon.itm "$out/zones/99/"
cp -r runtime/generic "$out/runtime/generic"
cd "$out"
if ! ./earrings_test > result.txt 2>&1; then
    grep -E '^FAIL|^earrings:|egmentation' result.txt | head -60 || tail -20 result.txt
    exit 1
fi
tail -1 result.txt
