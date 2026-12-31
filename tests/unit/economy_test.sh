#!/usr/bin/env bash
# Where gold and items could be doubled or lost, see economy_test.c. Links the
# test with the server's own object files, so run make first.
set -euo pipefail
cd "$(dirname "$0")/../.."
CC=${CC:-gcc}

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

$CC -m32 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Werror -Wno-pointer-sign -Wno-unused-function -fno-strict-aliasing -Isrc -c -o "$out/economy_test.o" tests/unit/economy_test.c

# the server without its main loop and without the chat server; the database
# is a list of queries and canned answers in the test (--wrap)
objs=$(ls .obj/*.o | grep -v -E '/(chatserver|server)\.o$')
objcopy --redefine-sym main=server_main .obj/server.o "$out/server.o"
wrap=
for f in mysql_query mysql_store_result mysql_free_result mysql_fetch_row mysql_fetch_lengths mysql_num_rows mysql_affected_rows mysql_errno mysql_error mysql_real_escape_string argon2id_verify_password tel_leave tel log_char; do
    wrap="$wrap -Wl,--wrap=$f"
done
$CC -m32 -rdynamic $wrap -L/usr/lib/mysql -o "$out/economy_test" "$out/economy_test.o" "$out/server.o" $objs src/version.c -lmysqlclient -lm -lz -ldl -lpthread -largon2

# as regen_test.sh: its own zones/ and runtime/, copies instead of links
mkdir "$out/zones" "$out/runtime"
cp -r zones/generic "$out/zones/generic"
cp -r runtime/generic runtime/19 "$out/runtime/"
cd "$out"
if ! ./economy_test > result.txt 2>&1; then
    grep -E '^(FAIL|economy:)|no room|runtime error|egmentation' result.txt | head -40 || tail -20 result.txt
    exit 1
fi
tail -1 result.txt
