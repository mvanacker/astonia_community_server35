#!/usr/bin/env bash
# Build and run the unit tests (needs gcc with 32-bit support, as for the
# server). Usage: tests/unit/run.sh [--update]
#   --update  rewrite the golden files after an intended rule change
set -euo pipefail
cd "$(dirname "$0")/../.."

CC=${CC:-gcc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/combat_test" tests/unit/combat_test.c src/combat.c src/terrain.c src/nolimit.c -lm
if ! "$out/combat_test" > "$out/combat.txt"; then
    grep MISMATCH "$out/combat.txt" || true
    echo "FAIL combat functions differ from the original code"
    exit 1
fi

# grep -q ends at the first match: what still writes to it fails then, and with it the pipe (pipefail)
if grep -nE '\| *grep -[A-Za-z]*q' tests/smoke/run.sh; then
    echo "FAIL tests/smoke/run.sh pipes into grep -q, use <<<"
    exit 1
fi

# a check in none of the smoke test's groups would never run
if command -v python3 > /dev/null; then
    if ! python3 tests/unit/smoke_groups_test.py; then
        echo "FAIL smoke test groups"
        exit 1
    fi
    echo "PASS smoke test groups"
elif [ -n "${CI:-}" ]; then
    echo "FAIL smoke test groups: python3 is missing"
    exit 1
else
    echo "SKIP smoke test groups: no python3 here, run tests/unit/smoke_groups_test.py"
fi

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/save_test" tests/unit/save_test.c src/save.c src/mission.c src/nolimit.c src/weaponrule.c src/bondrule.c src/earrings.c
if ! "$out/save_test"; then
    echo "FAIL save format checks"
    exit 1
fi
echo "PASS save format checks"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/savepace_test" tests/unit/savepace_test.c src/savepace.c
if ! "$out/savepace_test"; then
    echo "FAIL save pace"
    exit 1
fi
echo "PASS save pace"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/bond_test" tests/unit/bond_test.c src/bondrule.c src/lootrule.c src/recoveryrule.c
if ! "$out/bond_test"; then
    echo "FAIL bound items"
    exit 1
fi
echo "PASS bound items"
for f in 'int check_requirements(' 'int can_wear(' 'static int lacks_only_weapon_skill(' 'int check_can_wear_item('; do
    sed -n "/^$f/,/^}/p" src/tool.c | grep . || { echo "FAIL no $f in src/tool.c" >&2; exit 1; }
done > "$out/weaponrule_cut.inc"
$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -I"$out" -o "$out/weaponrule_test" tests/unit/weaponrule_test.c src/weaponrule.c
if ! "$out/weaponrule_test"; then
    echo "FAIL weapon values and requirements"
    exit 1
fi
echo "PASS weapon values and requirements"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/pulse_test" tests/unit/pulse_test.c src/pulse.c src/nolimit.c
if ! "$out/pulse_test"; then
    echo "FAIL Pulse rules"
    exit 1
fi
echo "PASS Pulse rules"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/effectpick_test" tests/unit/effectpick_test.c src/effectpick.c
if ! "$out/effectpick_test"; then
    echo "FAIL which effects a client is told of"
    exit 1
fi
echo "PASS which effects a client is told of"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/pulse_hook_test" tests/unit/pulse_hook_test.c src/pulse_hook.c -lz
if ! "$out/pulse_hook_test"; then
    echo "FAIL what a mage is told about Pulse"
    exit 1
fi
echo "PASS what a mage is told about Pulse"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/lordbody_test" tests/unit/lordbody_test.c src/lordbody.c src/effect.c src/los.c
if ! "$out/lordbody_test"; then
    echo "FAIL demon lords as targets of spells"
    exit 1
fi
echo "PASS demon lords as targets of spells"

sed -n '/^static int sees_tile(/,/^}/p; /^static int frost_may(/,/^void ef_frostbolt(/p' src/classfight.c | sed '$d' > "$out/frost_cut.inc"
sed -n '/^void ef_frostbolt(/,/^}/p' src/classfight.c | grep . >> "$out/frost_cut.inc" || { echo "FAIL no ef_frostbolt() in src/classfight.c" >&2; exit 1; }
$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -I"$out" -o "$out/frostbolt_test" tests/unit/frostbolt_test.c src/lordbody.c src/effect.c src/los.c src/classskill.c src/combat.c src/nolimit.c -lm
if ! "$out/frostbolt_test"; then
    echo "FAIL Frostbolt and its aura"
    exit 1
fi
echo "PASS Frostbolt and its aura"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -I"$out" -o "$out/piercing_test" tests/unit/piercing_test.c src/lordbody.c src/effect.c src/los.c src/classskill.c src/combat.c src/nolimit.c -lm
if ! "$out/piercing_test"; then
    echo "FAIL how lightning balls and Frostbolts fly"
    exit 1
fi
echo "PASS how lightning balls and Frostbolts fly"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/pentfire_test" tests/unit/pentfire_test.c src/pentfire.c src/nolimit.c
if ! "$out/pentfire_test"; then
    echo "FAIL extra fire damage against pentagram demons"
    exit 1
fi
echo "PASS extra fire damage against pentagram demons"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/stashrule_test" tests/unit/stashrule_test.c src/stashrule.c -lz
if ! "$out/stashrule_test"; then
    echo "FAIL stash rules"
    exit 1
fi
echo "PASS stash rules"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/armoryrule_test" tests/unit/armoryrule_test.c src/armoryrule.c src/gearrule.c src/special_item.c src/bondrule.c src/nolimit.c
if ! "$out/armoryrule_test"; then
    echo "FAIL clan armory rules"
    exit 1
fi
echo "PASS clan armory rules"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/marketrule_test" tests/unit/marketrule_test.c src/marketrule.c src/nolimit.c -lm
if ! "$out/marketrule_test"; then
    echo "FAIL market rules"
    exit 1
fi
echo "PASS market rules"

GEAR="src/gearrule.c src/special_item.c src/bondrule.c src/nolimit.c"
$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/gearrule_test" tests/unit/gearrule_test.c $GEAR
if ! "$out/gearrule_test"; then
    echo "FAIL force weld rules"
    exit 1
fi
$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/nolimit_test" tests/unit/nolimit_test.c $GEAR
if ! "$out/nolimit_test"; then
    echo "FAIL skills and items without a limit"
    exit 1
fi
echo "PASS skills and items without a limit"
$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/gearsmith_test" tests/unit/gearsmith_test.c src/gearsmith.c $GEAR
if ! "$out/gearsmith_test"; then
    echo "FAIL force weld"
    exit 1
fi
echo "PASS force weld"

$CC -m32 -O2 -Wall -Werror -Isrc -o "$out/mirror_test" tests/unit/mirror_test.c src/mirror.c
if ! "$out/mirror_test"; then
    echo "FAIL mirror choice"
    exit 1
fi
echo "PASS mirror choice"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/killshare_test" tests/unit/killshare_test.c src/killshare.c src/hardcore.c src/combat.c src/demonkind.c src/demonkind_hook.c src/nolimit.c -lm
if ! "$out/killshare_test"; then
    echo "FAIL shared kill exp"
    exit 1
fi
echo "PASS shared kill exp"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/hardcore_test" tests/unit/hardcore_test.c src/hardcore.c src/combat.c src/nolimit.c -lm
if ! "$out/hardcore_test"; then
    echo "FAIL hardcore rules"
    exit 1
fi
echo "PASS hardcore rules"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/hints_test" tests/unit/hints_test.c src/hints.c src/macro.c
if ! "$out/hints_test"; then
    echo "FAIL hints for newcomers and the Macro Daemon's rules"
    exit 1
fi
echo "PASS hints for newcomers and the Macro Daemon's rules"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/options_test" tests/unit/options_test.c src/options.c
if ! "$out/options_test"; then
    echo "FAIL options of a player"
    exit 1
fi
echo "PASS options of a player"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/starter_test" tests/unit/starter_test.c src/starter.c src/bondrule.c src/gearrule.c src/special_item.c src/nolimit.c -lm
if ! "$out/starter_test"; then
    echo "FAIL gear for new characters"
    exit 1
fi
echo "PASS gear for new characters"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/lootrule_test" tests/unit/lootrule_test.c src/lootrule.c
if ! "$out/lootrule_test"; then
    echo "FAIL looting rules"
    exit 1
fi
echo "PASS looting rules"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/usehint_test" tests/unit/usehint_test.c src/usehint.c
if ! "$out/usehint_test"; then
    echo "FAIL what using an item does"
    exit 1
fi
echo "PASS what using an item does"

if ! CC=$CC tests/unit/lootshare_test.sh; then
    echo "FAIL group loot"
    exit 1
fi
echo "PASS group loot"

if ! CC=$CC tests/unit/credit_test.sh; then
    echo "FAIL quest kills in a party"
    exit 1
fi
echo "PASS quest kills in a party"

$CC -m32 -O2 -Wall -Werror -Isrc -o "$out/party_test" tests/unit/party_test.c src/party_logic.c
if ! "$out/party_test"; then
    echo "FAIL parties"
    exit 1
fi
echo "PASS parties"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/recoveryrule_test" tests/unit/recoveryrule_test.c src/recoveryrule.c src/lootrule.c
if ! "$out/recoveryrule_test"; then
    echo "FAIL item recovery rules"
    exit 1
fi
echo "PASS item recovery rules"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/respec_test" tests/unit/respec_test.c src/respec.c src/skill.c src/nolimit.c
if ! "$out/respec_test"; then
    echo "FAIL respec"
    exit 1
fi
echo "PASS respec"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/classpick_test" tests/unit/classpick_test.c src/classpick.c src/skill.c src/nolimit.c
if ! "$out/classpick_test"; then
    echo "FAIL class picks"
    exit 1
fi
echo "PASS class picks"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/classskill_test" tests/unit/classskill_test.c src/classskill.c src/combat.c src/nolimit.c -lm
if ! "$out/classskill_test"; then
    echo "FAIL class skills"
    exit 1
fi
echo "PASS class skills"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/botcheck_test" tests/unit/botcheck_test.c src/botcheck.c -lm
if ! "$out/botcheck_test"; then
    echo "FAIL bot detection"
    exit 1
fi
echo "PASS bot detection"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/luck_test" tests/unit/luck_test.c src/luck.c
if ! "$out/luck_test"; then
    echo "FAIL fair randomness"
    exit 1
fi
echo "PASS fair randomness"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/demonkind_test" tests/unit/demonkind_test.c src/demonkind.c src/demonkind_hook.c
if ! "$out/demonkind_test"; then
    echo "FAIL kinds of demons"
    exit 1
fi
echo "PASS kinds of demons"

$CC -m32 -O2 -Wall -Werror -Isrc -o "$out/intent_test" tests/unit/intent_test.c src/intent.c
if ! "$out/intent_test"; then
    echo "FAIL enemy intent"
    exit 1
fi
echo "PASS enemy intent"

$CC -m32 -O2 -Wall -Werror -Isrc -o "$out/worn_test" tests/unit/worn_test.c src/worn.c
if ! "$out/worn_test"; then
    echo "FAIL worn items"
    exit 1
fi
echo "PASS worn items"

# in the real server, so it needs the finished build (CI runs make first)
if make -q server35 runtime/generic/simple_baddy.dll 2> /dev/null; then
    if ! CC=$CC tests/unit/regen_test.sh; then
        echo "FAIL regeneration out of combat"
        exit 1
    fi
    echo "PASS regeneration out of combat"
elif [ -n "${CI:-}" ]; then
    echo "FAIL regeneration out of combat: run make first"
    exit 1
else
    echo "SKIP regeneration out of combat: no finished build here, run make first"
fi

if make -q server35 runtime/generic/simple_baddy.dll runtime/generic/base.dll runtime/generic/pents.dll 2> /dev/null; then
    if ! CC=$CC tests/unit/pents_test.sh; then
        echo "FAIL dense pents: drops or finding the way"
        exit 1
    fi
    echo "PASS dense pents: drops and finding the way"
elif [ -n "${CI:-}" ]; then
    echo "FAIL dense pents: run make first"
    exit 1
else
    echo "SKIP dense pents: no finished build here, run make first"
fi

if make -q server35 runtime/14/random.dll runtime/3/gatekeeper.dll 2> /dev/null; then
    if ! CC=$CC tests/unit/dungeonlive_test.sh; then
        echo "FAIL random dungeons in the game"
        exit 1
    fi
    echo "PASS random dungeons in the game"
elif [ -n "${CI:-}" ]; then
    echo "FAIL random dungeons in the game: run make first"
    exit 1
else
    echo "SKIP random dungeons in the game: no finished build here, run make first"
fi

if make -q server35 runtime/generic/base.dll 2> /dev/null; then
    if ! CC=$CC tests/unit/earrings_test.sh; then
        echo "FAIL earrings instead of capes"
        exit 1
    fi
    echo "PASS earrings instead of capes"
elif [ -n "${CI:-}" ]; then
    echo "FAIL earrings instead of capes: run make first"
    exit 1
else
    echo "SKIP earrings instead of capes: no finished build here, run make first"
fi

if make -q server35 runtime/generic/clubmaster.dll runtime/generic/clanmaster.dll runtime/19/nomad.dll 2> /dev/null; then
    if ! CC=$CC tests/unit/economy_test.sh; then
        echo "FAIL gold and items: something is doubled or lost"
        exit 1
    fi
    echo "PASS gold and items"
elif [ -n "${CI:-}" ]; then
    echo "FAIL gold and items: run make first"
    exit 1
else
    echo "SKIP gold and items: no finished build here, run make first"
fi

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/trade_test" tests/unit/trade_test.c src/traderule.c
if ! "$out/trade_test"; then
    echo "FAIL trade rules"
    exit 1
fi
echo "PASS trade rules"

if make -q server35 runtime/generic/base.dll 2> /dev/null; then
    if ! CC=$CC tests/unit/tradeplay_test.sh; then
        echo "FAIL players trading"
        exit 1
    fi
    echo "PASS players trading"
elif [ -n "${CI:-}" ]; then
    echo "FAIL players trading: run make first"
    exit 1
else
    echo "SKIP players trading: no finished build here, run make first"
fi

if make -q server35 runtime/generic/clubmaster.dll runtime/generic/base.dll 2> /dev/null; then
    if ! CC=$CC tests/unit/exchange_test.sh; then
        echo "FAIL exchanges: a crash doubles or loses something"
        exit 1
    fi
    echo "PASS exchanges and crashes"
elif [ -n "${CI:-}" ]; then
    echo "FAIL exchanges and crashes: run make first"
    exit 1
else
    echo "SKIP exchanges and crashes: no finished build here, run make first"
fi

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/hitchance_test" tests/unit/hitchance_test.c src/hitchance.c src/combat.c src/nolimit.c -lm
if ! "$out/hitchance_test"; then
    echo "FAIL hit chance breakdown"
    exit 1
fi
echo "PASS hit chance breakdown"

$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/impact_test" tests/unit/impact_test.c src/impact.c src/combat.c src/nolimit.c -lm
if ! "$out/impact_test"; then
    echo "FAIL item impact"
    exit 1
fi
echo "PASS item impact"

$CC -m32 -O2 -Wall -Werror -Isrc -o "$out/preconnect_test" tests/unit/preconnect_test.c src/preconnect_logic.c
if ! "$out/preconnect_test"; then
    echo "FAIL area pre-connect"
    exit 1
fi
echo "PASS area pre-connect"

$CC -m32 -O2 -Wall -Werror -Isrc -o "$out/mission_test" tests/unit/mission_test.c src/mission.c src/nolimit.c -lm
if ! "$out/mission_test"; then
    echo "FAIL governor missions"
    exit 1
fi
echo "PASS governor missions"

$CC -m32 -no-pie -O2 -Wall -Werror -Wno-pointer-sign -Isrc -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -o "$out/skillorb_test" tests/unit/skillorb_test.c src/skillorb.c src/skill.c src/lootrule.c src/recoveryrule.c $GEAR
if ! "$out/skillorb_test"; then
    echo "FAIL orbs of one skill"
    exit 1
fi
echo "PASS orbs of one skill"

# what a demon lord leaves, with the real missionlord.c, essence.c and skillorb.c. What
# the test doesn't reach stays unresolved on purpose; calling it crashes.
$CC -m32 -no-pie -O2 -Wall -Werror -Wno-pointer-sign -Isrc -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all \
    -o "$out/lorddrop_test" tests/unit/lorddrop_test.c src/missionlord.c src/lordbody.c src/essence.c src/skillorb.c src/gearrule.c src/special_item.c src/bondrule.c src/rareluck.c src/hardcore.c src/combat.c src/luck.c src/skill.c src/mission.c src/nolimit.c -lm
if ! "$out/lorddrop_test"; then
    echo "FAIL what a demon lord leaves"
    exit 1
fi
echo "PASS what a demon lord leaves"

# 3,000 layouts of random dungeons and the numbers of their rewards
$CC -m32 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -Wshadow -Werror -Wno-pointer-sign -fno-strict-aliasing -Isrc \
    -o "$out/dungeon_test" tests/unit/dungeon_test.c src/dungeongen.c src/dungeoncave.c src/dungeonrule.c src/mission.c src/nolimit.c
if ! "$out/dungeon_test"; then
    echo "FAIL random dungeons: layouts or rewards"
    exit 1
fi
echo "PASS random dungeons: layouts and rewards"

$CC -m32 -O2 -Wall -Werror -Isrc -o "$out/lordattack_test" tests/unit/lordattack_test.c src/lordattack.c -lm
if ! "$out/lordattack_test"; then
    echo "FAIL attacks of demon lords"
    exit 1
fi
echo "PASS attacks of demon lords"

# with the real NPC drivers, see tests/unit/dialogue_test.c
for area in cameron aston; do
    $CC -m32 -O1 -Wall -Werror -Wno-pointer-sign -fno-strict-aliasing -Isrc $([ $area = aston ] && echo -DASTON) \
        -o "$out/dialogue_test" tests/unit/dialogue_test.c tests/unit/dialogue_stubs.c \
        src/dialogue.c src/dialogue_table.c src/questlog.c src/notify.c src/drdata.c src/respec.c src/skill.c src/mission.c src/$area.c src/nolimit.c
    if ! "$out/dialogue_test"; then
        echo "FAIL dialogue window and markers ($area.c)"
        exit 1
    fi
done
echo "PASS dialogue window and markers"

for area in exkordon swamp forest bran_forest brannington nomad below_aston2 caligar arkhata; do
    $CC -m32 -O1 -Wall -Werror -Wno-pointer-sign -fno-strict-aliasing -Isrc -DAREA_$area \
        -o "$out/dialogue_test" tests/unit/dialogue_areas_test.c tests/unit/dialogue_stubs.c \
        src/dialogue.c src/dialogue_table.c src/questlog.c src/notify.c src/drdata.c src/respec.c src/skill.c src/mission.c src/$area.c src/nolimit.c
    if ! "$out/dialogue_test"; then
        echo "FAIL dialogue windows of the other areas ($area.c)"
        exit 1
    fi
done
echo "PASS dialogue windows of the other areas"

# the quest log: every quest in every state, and what is sent
$CC -m32 -O1 -Wall -Werror -Wno-pointer-sign -fno-strict-aliasing -Isrc -o "$out/queststep_test" tests/unit/queststep_test.c \
    src/queststep.c src/questtrack.c src/questway.c src/questway_data.c src/dialogue_table.c src/questlog.c src/drdata.c
if ! "$out/queststep_test"; then
    echo "FAIL quest log steps and messages"
    exit 1
fi
echo "PASS quest log steps and messages"

# and its places and ways on the real maps
if command -v python3 > /dev/null; then
    $CC -m32 -O2 -Wall -Werror -Isrc -o "$out/questway_test" tests/unit/questway_test.c src/questway.c src/questway_data.c
    if ! python3 tests/unit/questway_maps.py "$out/maps.bin" || ! "$out/questway_test" "$out/maps.bin"; then
        echo "FAIL ways to the quests' places"
        exit 1
    fi
    echo "PASS ways to the quests' places"
elif [ -n "${CI:-}" ]; then
    echo "FAIL ways to the quests' places: python3 is missing"
    exit 1
fi

# every kind of quest item has its own number
if command -v python3 > /dev/null; then
    if ! python3 tests/unit/item_ids_test.py; then
        echo "FAIL item IDs"
        exit 1
    fi
    echo "PASS item IDs"
elif [ -n "${CI:-}" ]; then
    echo "FAIL item IDs: python3 is missing"
    exit 1
fi

# the keys' names: the same in the zone files and for keys from old saves
$CC -m32 -O2 -Wall -Werror -Wno-pointer-sign -Isrc -o "$out/keyname_test" tests/unit/keyname_test.c
if ! "$out/keyname_test"; then
    echo "FAIL names of keys from old saves"
    exit 1
fi
if command -v python3 > /dev/null; then
    if ! python3 tests/unit/keyname_test.py; then
        echo "FAIL names of keys"
        exit 1
    fi
    echo "PASS names of keys"
elif [ -n "${CI:-}" ]; then
    echo "FAIL names of keys: python3 is missing"
    exit 1
fi

# the map of Hell, and who has to know its area
if command -v python3 > /dev/null; then
    if ! python3 tests/unit/hell_test.py; then
        echo "FAIL Hell's map"
        exit 1
    fi
    echo "PASS Hell's map"
elif [ -n "${CI:-}" ]; then
    echo "FAIL Hell's map: python3 is missing"
    exit 1
fi

# docs/story-texts.md against the source
if command -v python3 > /dev/null; then
    if ! python3 tests/unit/story_texts_test.py; then
        echo "FAIL story texts: change a line in docs/story-texts.md and in src/ together"
        exit 1
    fi
    echo "PASS story texts"
elif [ -n "${CI:-}" ]; then
    echo "FAIL story texts: python3 is missing"
    exit 1
else
    echo "SKIP story texts: no python3 here"
fi

# tools/builds/combat.py (the build calculator's formulas) against the real code
if command -v python3 > /dev/null; then
    if ! tests/unit/combat_py_test.sh; then
        echo "FAIL build calculator formulas: make tools/builds/combat.py follow the rule change"
        exit 1
    fi
    echo "PASS build calculator formulas"
elif [ -n "${CI:-}" ]; then
    echo "FAIL build calculator formulas: python3 is missing"
    exit 1
else
    echo "SKIP build calculator formulas: no python3 here, see tests/unit/combat_py_test.sh"
fi

# tools/builds/character.py and solver.py: finals, costs and item rules against
# the real code, the search against brute force
if command -v python3 > /dev/null; then
    if ! tests/unit/builds_test.sh; then
        echo "FAIL build calculator characters: make tools/builds/character.py follow the rule change"
        exit 1
    fi
    if ! python3 tests/unit/builds_solver_test.py 24 || ! SKILL_LIMIT=120 python3 tests/unit/builds_solver_test.py 12 2; then
        echo "FAIL build calculator search"
        exit 1
    fi
    if ! python3 tests/unit/exprate_test.py || ! SKILL_LIMIT=120 python3 tests/unit/exprate_test.py; then
        echo "FAIL exp per hour model: make tools/builds/exprate.py follow the rule change"
        exit 1
    fi
    echo "PASS build calculator characters and search"
elif [ -n "${CI:-}" ]; then
    echo "FAIL build calculator characters: python3 is missing"
    exit 1
else
    echo "SKIP build calculator characters and search: no python3 here, see tests/unit/README.md"
fi

# tools/meta/group.c (its group fights): sight and Warcry's reach against src/los.c and src/path.c
$CC -O2 -Wall -Werror -Wno-unused-function -c -o "$out/group.o" tools/meta/group.c
$CC -O2 -Wall -Wno-pointer-sign -Wno-unused-variable -Isrc -o "$out/group_map_test" tests/unit/group_map_test.c "$out/group.o" src/los.c src/path.c -lm
if ! "$out/group_map_test"; then
    echo "FAIL group fight sight: make tools/meta/group.c follow src/los.c and src/path.c"
    exit 1
fi
echo "PASS group fight sight"

# tools/meta/fight.c (the metagame simulator's fights) against tools/builds/combat.py, support.c (parties) against worked examples
if command -v python3 > /dev/null; then
    if ! CC=$CC python3 tools/meta/meta_test.py; then
        echo "FAIL fight simulator: make tools/meta/fight.c follow the rule change"
        exit 1
    fi
    if ! CC=$CC python3 tools/meta/support_test.py; then
        echo "FAIL party simulator: make tools/meta/support.c follow the rule change"
        exit 1
    fi
    if ! CC=$CC python3 tools/meta/group_test.py; then
        echo "FAIL group fight simulator: make tools/meta/group.c follow the rule change"
        exit 1
    fi
    if ! CC=$CC python3 tools/meta/ball_test.py; then
        echo "FAIL Lightning Balls in the simulator: make tools/meta/fight.c follow the change in src/effect.c"
        exit 1
    fi
    if ! CC=$CC python3 tools/meta/islena_test.py; then
        echo "FAIL Islena simulator: make tools/meta/islena.c follow the rule change"
        exit 1
    fi
    echo "PASS fight simulator"
elif [ -n "${CI:-}" ]; then
    echo "FAIL fight simulator: python3 is missing"
    exit 1
else
    echo "SKIP fight simulator: no python3 here, run tools/meta/meta_test.py"
fi

if [ "${1:-}" = "--update" ]; then
    cp "$out/combat.txt" tests/unit/combat_golden.txt
    echo "updated tests/unit/combat_golden.txt"
elif diff -u tests/unit/combat_golden.txt "$out/combat.txt" > "$out/diff.txt"; then
    echo "PASS combat rules match the original code and the golden file"
else
    head -40 "$out/diff.txt"
    echo "FAIL combat results differ from tests/unit/combat_golden.txt (run with --update if the change is intended)"
    exit 1
fi
