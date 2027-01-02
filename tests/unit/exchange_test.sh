#!/usr/bin/env bash
# A crash at every point of every exchange, see exchange_test.c. Links the
# test with the server's own object files, so run make first.
set -euo pipefail
cd "$(dirname "$0")/../.."
CC=${CC:-gcc}

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

$CC -m32 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Werror -Wno-pointer-sign -Wno-unused-function -fno-strict-aliasing -Isrc -c -o "$out/exchange_test.o" tests/unit/exchange_test.c

# the server without its main loop and without the chat server; the database
# is a list of queries and canned answers in the test (--wrap)
objs=$(ls .obj/*.o | grep -v -E '/(chatserver|server)\.o$')
objcopy --redefine-sym main=server_main .obj/server.o "$out/server.o"
wrap=
for f in mysql_query mysql_store_result mysql_free_result mysql_fetch_row mysql_fetch_lengths mysql_num_rows mysql_affected_rows mysql_insert_id mysql_errno mysql_error mysql_real_escape_string mysql_close mysql_real_connect sleep time ext_send argon2id_verify_password; do
    wrap="$wrap -Wl,--wrap=$f"
done
$CC -m32 -rdynamic $wrap -L/usr/lib/mysql -o "$out/exchange_test" "$out/exchange_test.o" "$out/server.o" $objs src/version.c -lmysqlclient -lm -lz -ldl -lpthread -largon2

# as regen_test.sh: its own zones/ and runtime/, copies instead of links
mkdir "$out/zones" "$out/runtime"
cp -r zones/generic "$out/zones/generic"
cp -r runtime/generic runtime/19 "$out/runtime/"
if [ "${1:-}" = bench ]; then # what an hour of saves costs with so many players, see docs/saves.md
    file=${3:+$(realpath "$3")}
    cd "$out"
    ./exchange_test "$2" $file
    exit
fi
cd "$out"
if ! ./exchange_test > result.txt 2>&1; then
    [ -z "${KEEP:-}" ] || cp result.txt "$KEEP"
    grep -E '^(FAIL|exchange:)|no room|runtime error|egmentation' result.txt | head -40 || tail -20 result.txt
    exit 1
fi
tail -1 result.txt
