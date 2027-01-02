#!/usr/bin/env bash
# Random dungeons in the real server, see dungeonlive_test.c. Links the test with
# the server's own object files, so run make first.
set -euo pipefail
cd "$(dirname "$0")/../.."
CC=${CC:-gcc}

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

$CC -m32 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -Werror -Wno-pointer-sign -fno-strict-aliasing -Isrc -c -o "$out/test.o" tests/unit/dungeonlive_test.c

# the server without its main loop and without the chat server; the test steers the players itself (--wrap)
objs=$(ls .obj/*.o | grep -v -E '/(chatserver|server)\.o$')
objcopy --redefine-sym main=server_main .obj/server.o "$out/server.o"
# the test's own random.dll: its names stay its own, or the other libraries would call its driver()
ld -m elf_i386 -r --force-group-allocation -o "$out/all.o" "$out/test.o" .dllobj/random.o .dllobj/dungeonmob.o .dllobj/dungeongen.o .dllobj/dungeoncave.o .dllobj/dungeonrule.o
# and the gatekeeper's for the one thing he has to forget
ld -m elf_i386 -r --force-group-allocation -o "$out/gatekeeper.o" .dllobj/gatekeeper.o
objcopy --keep-global-symbol=turn_seyan "$out/gatekeeper.o"
wraps="char_driver item_driver ext_send party_members party_id party_near exchange_bury exchange_grave save_char log_player lord_pattern intent_check intent_send_marks"
keep="--keep-global-symbol=main"
wrapped=""
for name in $wraps; do
    keep="$keep --keep-global-symbol=__wrap_$name"
    wrapped="$wrapped -Wl,--wrap=$name"
done
objcopy $keep "$out/all.o"
$CC -m32 -rdynamic $wrapped -L/usr/lib/mysql -o "$out/dungeonlive_test" "$out/all.o" "$out/gatekeeper.o" "$out/server.o" $objs src/version.c -lmysqlclient -lm -lz -ldl -lpthread -largon2

# it looks for zones/ and runtime/ in its folder and writes its log there. Copies,
# not links: a 32-bit readdir() fails on the inode numbers of a Docker bind mount
mkdir -p "$out/zones" "$out/runtime/14"
cp -r zones/generic "$out/zones/generic"
cp -r zones/14 "$out/zones/14"
cp -r runtime/generic "$out/runtime/generic"
cd "$out"
if ! ./dungeonlive_test > result.txt 2>&1; then
    grep -E '^FAIL|^random dungeons|egmentation|FATAL' result.txt | head -60 || tail -20 result.txt
    [ -z "${KEEP_LOG:-}" ] || cp -r . "$KEEP_LOG"
    exit 1
fi
grep -E '^[0-9]+ dungeons|^twelve|^random dungeons' result.txt
