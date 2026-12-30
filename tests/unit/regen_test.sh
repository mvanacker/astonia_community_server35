#!/usr/bin/env bash
# Regeneration out of combat, see regen_test.c. Links the test with the
# server's own object files, so run make first.
set -euo pipefail
cd "$(dirname "$0")/../.."
CC=${CC:-gcc}

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

$CC -m32 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Werror -Wno-pointer-sign -fno-strict-aliasing -Isrc -c -o "$out/regen_test.o" tests/unit/regen_test.c

# the server without its main loop and without the chat server; the test
# steers the players itself (--wrap)
objs=$(ls .obj/*.o | grep -v -E '/(chatserver|server)\.o$')
objcopy --redefine-sym main=server_main .obj/server.o "$out/server.o"
$CC -m32 -rdynamic -Wl,--wrap=char_driver -L/usr/lib/mysql -o "$out/regen_test" "$out/regen_test.o" "$out/server.o" $objs src/version.c -lmysqlclient -lm -lz -ldl -lpthread -largon2

# it looks for zones/ and runtime/ in its folder and writes its log there. Copies,
# not links: a 32-bit readdir() fails on the inode numbers of a Docker bind mount
mkdir "$out/zones" "$out/runtime"
cp -r zones/generic "$out/zones/generic"
cp -r runtime/generic "$out/runtime/generic"
cd "$out"
if ! ./regen_test > result.txt 2>&1; then
    grep -v -E 'Allocated|Processing' result.txt | uniq | head -40
    exit 1
fi
tail -1 result.txt
