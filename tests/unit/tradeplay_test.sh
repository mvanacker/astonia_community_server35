#!/usr/bin/env bash
# Players trading, step by step and at random, see tradeplay_test.c. Links the
# test with the server's own object files, so run make first.
# Usage: tradeplay_test.sh [random steps] [seed]
set -euo pipefail
cd "$(dirname "$0")/../.."
CC=${CC:-gcc}

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

$CC -m32 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Werror -Wno-pointer-sign -Wno-unused-function -fno-strict-aliasing -Isrc -c -o "$out/tradeplay_test.o" tests/unit/tradeplay_test.c

# the server without its main loop and without the chat server; what it sends
# and says goes to the test (--wrap). Nothing asks the database
objs=$(ls .obj/*.o | grep -v -E '/(chatserver|server)\.o$')
objcopy --redefine-sym main=server_main .obj/server.o "$out/server.o"
wrap=
for f in tel log_char ext_send exchange; do
    wrap="$wrap -Wl,--wrap=$f"
done
$CC -m32 -rdynamic $wrap -L/usr/lib/mysql -o "$out/tradeplay_test" "$out/tradeplay_test.o" "$out/server.o" $objs src/version.c -lmysqlclient -lm -lz -ldl -lpthread -largon2

# as regen_test.sh: its own zones/ and runtime/, copies instead of links
mkdir "$out/zones" "$out/runtime"
cp -r zones/generic "$out/zones/generic"
cp -r runtime/generic "$out/runtime/"
cd "$out"
if ! ./tradeplay_test "$@" > result.txt 2>&1; then
    grep -E '^(FAIL|trade:)|runtime error|egmentation' result.txt | head -40 || tail -20 result.txt
    exit 1
fi
tail -2 result.txt
