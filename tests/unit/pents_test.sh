#!/usr/bin/env bash
# Dense pents: drops and finding the way, see pents_test.c. Links the test with the
# server's own object files, so run make first.
set -euo pipefail
cd "$(dirname "$0")/../.."
CC=${CC:-gcc}

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

$CC -m32 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -Werror -Wno-pointer-sign -fno-strict-aliasing -Isrc -c -o "$out/pents_test.o" tests/unit/pents_test.c

# the server without its main loop and without the chat server; the test
# steers the players itself (--wrap)
objs=$(ls .obj/*.o | grep -v -E '/(chatserver|server)\.o$')
objcopy --redefine-sym main=server_main .obj/server.o "$out/server.o"
$CC -m32 -rdynamic -Wl,--wrap=char_driver -Wl,--wrap=tel -Wl,--wrap=party_id -Wl,--wrap=party_fighting -L/usr/lib/mysql -o "$out/pents_test" "$out/pents_test.o" "$out/server.o" $objs src/version.c -lmysqlclient -lm -lz -ldl -lpthread -largon2

# it looks for zones/ and runtime/ in its folder and writes its log there. Copies,
# not links: a 32-bit readdir() fails on the inode numbers of a Docker bind mount
mkdir -p "$out/zones/99" "$out/runtime"
cp -r zones/generic "$out/zones/generic"
cp zones/4/pents.chr zones/4/pents.itm zones/7/fire_pents.chr zones/9/ice_pents.chr zones/27/hell_pents.chr zones/27/hell_boss.chr zones/27/hell_strength.itm "$out/zones/99/" # demons of every level, no map
find "$out/zones/generic" -name '*.chr' ! -name player.chr -delete # with the demons of four areas they would be more than MAXTCHARS
cp -r runtime/generic "$out/runtime/generic"
cd "$out"
if ! ./pents_test > result.txt 2>&1; then
    grep -E '^FAIL|^dense pents:|egmentation' result.txt | head -60 || tail -20 result.txt
    exit 1
fi
tail -1 result.txt
