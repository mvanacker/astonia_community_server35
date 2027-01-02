#!/usr/bin/env bash
# Build the server, start it with a fresh database, create a character,
# run the smoke test against it, then tear everything down.
#
# Usage: tests/smoke/run.sh            (from anywhere)
#        KEEP=1 tests/smoke/run.sh     (leave the stack running afterwards)
#        tests/smoke/run.sh --keep     (same, for shells that cannot pass KEEP)
#        SANITIZE=1 tests/smoke/run.sh (AddressSanitizer + UBSan build)
#        SMOKE_HOST=127.0.0.31 tests/smoke/run.sh (another address of this computer: a stack of its own beside the others)
#        tests/smoke/run.sh --group play (one group of the checks, as CI does; GROUPS in smoke_test.py)
set -euo pipefail

groups="play together pentagrams" # as in smoke_test.py
chosen=$groups
while [ $# -gt 0 ]; do
    case "$1" in
        --keep) KEEP=1 ;;
        --group)
            chosen=${2:-}
            if [ -z "$chosen" ] || [[ " $groups " != *" $chosen "* ]]; then
                echo "--group needs one of: $groups"
                exit 2
            fi
            shift ;;
        *) echo "unknown option $1"; exit 2 ;;
    esac
    shift
done

# "if only GROUP" around a check of the server log whose lines only that group makes; what is outside of it is checked in every group
only() {
    if [[ " $groups " != *" $1 "* ]]; then
        echo "FAIL run.sh has a check for the group $1, which doesn't exist"
        exit 1
    fi
    [[ " $chosen " == *" $1 "* ]]
}

export MSYS_NO_PATHCONV=1   # Git Bash on Windows: don't rewrite container paths
cd "$(dirname "$0")"

export SMOKE_HOST=${SMOKE_HOST:-127.0.0.1}
PROJECT=astonia-smoke
[ "$SMOKE_HOST" = 127.0.0.1 ] || PROJECT=astonia-test-${SMOKE_HOST##*.}
COMPOSE="docker compose -p $PROJECT -f docker-compose.yml"
PYTHON=$(command -v python3 || command -v python)

cleanup() {
    status=$?
    if [ "$status" -ne 0 ]; then
        echo "--- server log (last 60 lines) ---"
        $COMPOSE logs --tail 60 server || true
    fi
    if [ -z "${KEEP:-}" ]; then
        $COMPOSE down -v --remove-orphans >/dev/null 2>&1 || true
    fi
    exit "$status"
}
trap cleanup EXIT

echo "Building and starting server..."
$COMPOSE down -v --remove-orphans >/dev/null 2>&1 || true
$COMPOSE up -d --build --wait

echo "Creating test account and character..."
$COMPOSE exec -T server /entrypoint.sh create_account smoke@test.invalid smokepass1
$COMPOSE exec -T server /entrypoint.sh create_character 1 Smoketest MW
$COMPOSE exec -T server /entrypoint.sh create_character 1 Savetest FM
$COMPOSE exec -T server /entrypoint.sh create_character 1 Godtest MWG
$COMPOSE exec -T server /entrypoint.sh create_character 1 Dialogtest MWG # plays Lydia's quest through the dialogue window
$COMPOSE exec -T server /entrypoint.sh create_character 1 Typetest MWG # and by typing
$COMPOSE exec -T server /entrypoint.sh create_character 1 Questtest MWG # and with the quest log's messages
$COMPOSE exec -T server /entrypoint.sh create_character 1 Vaulttest MWG # and the three of the Imperial Vault
$COMPOSE exec -T server /entrypoint.sh create_character 1 Fighttest MW
$COMPOSE exec -T server /entrypoint.sh create_character 1 Healtest FM
$COMPOSE exec -T server /entrypoint.sh create_character 1 Oldtest MW
$COMPOSE exec -T server /entrypoint.sh create_character 1 Pulsetest FMG # a mage in the pentagrams
$COMPOSE exec -T server /entrypoint.sh create_account other@test.invalid smokepass1 # another player
$COMPOSE exec -T server /entrypoint.sh create_character 2 Othertest MW
$COMPOSE exec -T server /entrypoint.sh create_character 1 Picktest MWG # chooses class skills: never logs in before
$COMPOSE exec -T server /entrypoint.sh create_character 1 Bolttest FMG
$COMPOSE exec -T server /entrypoint.sh create_character 1 Hardtest MW # becomes hardcore: no god, never logs in before
$COMPOSE exec -T server /entrypoint.sh create_character 1 Hinttest MWG # first_hour(): never logs in before
$COMPOSE exec -T server /entrypoint.sh create_character 1 Newwarrior MW # the three of starter_gear()
$COMPOSE exec -T server /entrypoint.sh create_character 1 Newmage FM
$COMPOSE exec -T server /entrypoint.sh create_character 1 Newseyan MS
$COMPOSE exec -T server /entrypoint.sh create_character 1 Opttest MW # player_options(): no god, never logs in before
$COMPOSE exec -T server /entrypoint.sh create_account third@test.invalid smokepass1 # a third player, for the market
$COMPOSE exec -T server /entrypoint.sh create_character 3 Markettest MWG

mirrors=$($COMPOSE exec -T db mariadb -uroot -pastonia merc35 -N -e "select distinct mirror from chars")
if [ "$mirrors" = "1" ]; then
    echo "PASS new characters start on mirror 1"
else
    echo "FAIL new characters got mirrors: $(echo $mirrors)"
    exit 1
fi

SMOKE_GROUPS="$chosen" SMOKE_DB_CMD="$COMPOSE exec -T db mariadb -uroot -pastonia merc35" SMOKE_SERVER_CMD="$COMPOSE exec -T server" SMOKE_LOG_CMD="$COMPOSE logs --no-color --since 5m server" "$PYTHON" smoke_test.py "$SMOKE_HOST" Smoketest smokepass1

echo "Checking that no area server crashed..."
running=$($COMPOSE exec -T server pgrep -c server35)
if [ "$running" -lt 30 ]; then
    echo "FAIL only $running of 30 area servers still running"
    exit 1
fi
echo "PASS all 30 area servers still running"

if [ "${SANITIZE:-0}" = "1" ]; then
    echo "Checking the server log for sanitizer reports..."
    if $COMPOSE logs server | grep -E "ERROR: AddressSanitizer|runtime error:" ; then
        echo "FAIL sanitizer reported errors (see above)"
        exit 1
    fi
    echo "PASS no sanitizer reports"
fi

echo "Checking the pentagram areas..."
# every minute: characters, time of a tick (41,666 us is all there is at 24 a second), ticks that took longer
online=$($COMPOSE logs server | grep " TEL .*ev=online" || true)
for area in 4 7 9 27; do
    lines=$(echo "$online" | grep " a=$area " | sed 's/.*ev=online //')
    echo "    area $area: $(echo "$lines" | awk '{ for (n = 1; n <= NF; n++) { split($n, a, "="); v[a[1]] = a[2] } if (v["chars"] > c) c = v["chars"]; if (v["tick_us"] > t) t = v["tick_us"]; if (v["tick_max_us"] > m) m = v["tick_max_us"]; s += v["slow"]; k++ } END { print k " minutes, up to " c " characters, average tick at most " t " us, longest " m " us, " s " ticks over 41,666 us" }')"
    chars=$(echo "$lines" | sed 's/.*chars=\([0-9]*\).*/\1/' | sort -n | tail -1)
    ticks=$(echo "$lines" | sed 's/.*tick_us=\([0-9]*\).*/\1/' | sort -n | tail -1)
    if [ "$chars" -lt $([ "$area" = 27 ] && echo 450 || echo 1000) ]; then
        echo "FAIL dense pentagrams of area $area call few demons"
        exit 1
    fi
    if [ "${SANITIZE:-0}" != "1" ] && [ "$ticks" -gt 20000 ]; then
        echo "FAIL the ticks of area $area take half of the time there is"
        exit 1
    fi
done
$COMPOSE logs server | grep " TEL .*ev=pents " | sed 's/.*\( a=\(4\|7\|9\|27\)\) .*ev=pents/   \1/' || true
echo "PASS the pentagram areas are full and keep 24 ticks a second"

echo "Checking terrain..."
# read the log first: grep -q would end the pipe early and fail it under pipefail
terrain=$($COMPOSE logs server | grep "terrain:" || true)
if grep -qE "terrain: area 15 has [1-9][0-9]* shallow swamp, [1-9][0-9]* swamp, [1-9][0-9]* deep swamp, [1-9][0-9]* mud" <<<"$terrain"; then
    echo "PASS area 15 loaded its swamp and mud tiles"
else
    echo "FAIL area 15 terrain missing from the server log"
    echo "$terrain" | tail -5
    exit 1
fi

echo "Checking move delay..."
# Not the walks with a wolf after us (regeneration() in smoke_test.py: from the /goto before it to "/goto 126 179"):
# whoever is hit while he stands still hits back, and his next walk rightly waits for that blow.
waits=$($COMPOSE logs server | awk '
    /: goto [0-9]+ [0-9]+/ { if (!/: goto 126 179 /) printf "%s", part; part = "" }
    /ev=move_wait/ { sub(/.*ticks=/, ""); part = part $0 + 0 "\n" }
    END { printf "%s", part }')
if [ -z "$waits" ] && ! only together; then # that one always has some, across the borders
    echo "    no walks to measure in this group"
elif [ -n "$waits" ] && ! grep -qv '^1$' <<<"$waits"; then
    echo "PASS every walk started 1 tick after its move order ($(echo "$waits" | wc -l) walks)"
else
    echo "FAIL a walk waited more than 1 tick for its move order: $(echo $waits)"
    exit 1
fi

echo "Checking telemetry..."
tel=$($COMPOSE logs server | grep " TEL " || true)
if grep -q "ev=login id=" <<<"$tel" && grep -qE "ev=leave id=.* cmds=[1-9]" <<<"$tel"; then
    echo "PASS telemetry logged login and leave with input counts"
    echo "$tel" | sed 's/.*TEL /    TEL /' | tail -4
else
    echo "FAIL telemetry lines missing"
    echo "$tel" | tail -5
    exit 1
fi

if only together; then
    # Fighttest and Healtest at a guard with 7 silver: 6 for each are 5 more than there were
    if grep -qE "ev=grouploot id=[0-9]+ .*members=2 items=[0-3] worth=[0-9]* gold=5" <<<"$tel"; then
        echo "PASS telemetry logged what group loot made"
    else
        echo "FAIL grouploot line missing"
        echo "$tel" | grep grouploot | tail -5 || true
        exit 1
    fi
fi

if only together; then
    if [ "$(grep -cE "ev=trade id1=[0-9]+ .*gold2=[0-9]+ secs=[0-9]+" <<<"$tel")" = 2 ]; then
        echo "PASS telemetry has one line for each of the two trades that were done"
    else
        echo "FAIL trade lines missing or too many"
        grep "ev=trade" <<<"$tel" | tail -5 || true
        exit 1
    fi
fi

# somebody is online most of the time, so there are saves in turn (src/savepace.h); none may come late
saves=$(echo "$tel" | grep "ev=saves " | sed 's/.* a=\([0-9]*\) .*ev=saves /    area \1: /' || true)
if [ -n "$saves" ] && ! echo "$saves" | sed 's/.*oldest_s=//' | awk '$1 > 125 { late = 1 } END { exit !late }'; then
    echo "PASS everybody in the game is saved within 2 minutes ($(echo "$saves" | wc -l) lines, the largest:)"
    echo "$saves" | sort -t= -k4 -n -r | head -3
else
    echo "FAIL saves missing or late"
    echo "$saves" | tail -5
    exit 1
fi

refused=$(echo "$tel" | grep -e "ev=saverefused " -e "ev=savelate " || true)
if [ -z "$refused" ]; then
    echo "PASS no save was refused or had to wait"
else
    echo "FAIL saves were refused or had to wait (docs/saves.md)"
    echo "$refused" | head -5
    exit 1
fi

if only together; then
    echo "Checking area pre-connect..."
    # the viewer is not a player online: Aston (empty at that point) logs 0 online
    viewer=$($COMPOSE logs server | grep "preconnect: viewer for Godtest" || true)
    if grep -qE "preconnect: viewer for Godtest at 251,2(2[1-9]|3[0-9]|4[0-4]) \(1 viewers, 0 online\)" <<<"$viewer"; then
        echo "PASS the view of Aston opened without counting as a player online"
    else
        echo "FAIL pre-connect viewer log line missing or counted online"
        echo "$viewer" | tail -3
        exit 1
    fi

    # the Aston/Cameron passage is paired from both sides with one seam (docs/protocol.md "Paired edge exits")
    paired=$($COMPOSE logs server | grep "preconnect: paired exit" || true)
    if grep -q "to area 1, seam offset -247,-218" <<<"$paired" && grep -q "to area 3, seam offset 247,218" <<<"$paired"; then
        echo "PASS Aston and Cameron pair their edge exits with one seam offset ($(echo "$paired" | grep -o 'paired exit at.*' | sort -u | wc -l) paired passages in all)"
    else
        echo "FAIL Aston/Cameron edge exits not paired symmetrically"
        echo "$paired" | tail -5
        exit 1
    fi
fi

# last, so what these players do is in none of the checks above; not with sanitizers, which cost several times as much
if [ "${SANITIZE:-0}" != "1" ] && only pentagrams; then
    echo "Checking many players at once..."
    crowd="Crowda Crowdb Crowdc Crowdd Crowde Crowdf Crowdg Crowdh Crowdi Crowdj Crowdk Crowdl Crowdm Crowdn Crowdo Crowdp"
    for name in $crowd; do
        $COMPOSE exec -T server /entrypoint.sh create_character 1 "$name" MWG >/dev/null
    done
    "$PYTHON" crowd.py "$SMOKE_HOST" smokepass1 150 $crowd
    # the minutes at whose end all of them were there, but the first, which had their arrival in it
    minutes=$($COMPOSE logs server | grep " TEL .* a=4 .*ev=online players=16 " | sed 's/.*ev=online //' | tail -n +2 || true)
    echo "$minutes" | sed 's/^/    area 4: /'
    if ! echo "$minutes" | awk '{ for (n = 1; n <= NF; n++) { split($n, a, "="); v[a[1]] = a[2] } if (v["tick_us"] > 20000) bad = 1; k += v["players"] == 16 } END { exit bad || !k }'; then
        echo "FAIL 16 players in the earth pentagrams take half of the time there is, or were never there for a whole minute"
        exit 1
    fi
    running=$($COMPOSE exec -T server pgrep -c server35)
    if [ "$running" -lt 30 ]; then
        echo "FAIL only $running of 30 area servers still running"
        exit 1
    fi
    echo "PASS the earth pentagrams keep 24 ticks a second with 16 players"
fi

# last of all, for it restarts the area servers
if only play; then
    echo "Checking the switch of docs/skill-limit.md on a world that was played without it..."
    $COMPOSE exec -T server /entrypoint.sh create_character 1 Switchtest MWG >/dev/null
    "$PYTHON" switch_test.py "$SMOKE_HOST" smokepass1 before
    AS35_NO_SKILL_LIMIT=1 $COMPOSE up -d --wait --no-deps server
    "$PYTHON" switch_test.py "$SMOKE_HOST" smokepass1 on
    $COMPOSE up -d --wait --no-deps server
    "$PYTHON" switch_test.py "$SMOKE_HOST" smokepass1 off
fi

if [ -n "${KEEP:-}" ]; then
    echo "Stack left running. Stop it with: docker compose -p $PROJECT -f tests/smoke/docker-compose.yml down -v"
fi
