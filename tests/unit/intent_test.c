/*
 * Unit test for src/intent.c: which actions are telegraphed, how many ticks
 * are left, the danger level and the EXT_SV_INTENT payload layout.
 */

#include <stdio.h>
#include <string.h>

#include "act.h"
#include "intent.h"

static int failures = 0, checks = 0;

static void expect(const char *what, long got, long want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %ld, want %ld\n", what, got, want);
    failures++;
}

int main(void) {
    unsigned char buf[INTENT_PAYLOAD_LEN + 4];
    static const unsigned char want[INTENT_PAYLOAD_LEN] = {0x34, 0x02, INTENT_FIREBALL, INTENT_DANGER_HIGH, 9, 1, 0x05, 0x00, 0x10, 0x01, 0xff, 0x00};
    struct intent_msg m;
    int a;

    // kinds
    expect("attack1 is melee", intent_kind(AC_ATTACK1), INTENT_MELEE);
    expect("attack2 is melee", intent_kind(AC_ATTACK2), INTENT_MELEE);
    expect("attack3 is melee", intent_kind(AC_ATTACK3), INTENT_MELEE);
    expect("fireball", intent_kind(AC_FIREBALL1), INTENT_FIREBALL);
    expect("fireball follow-through is not an intent", intent_kind(AC_FIREBALL2), INTENT_NONE);
    expect("lightning ball", intent_kind(AC_BALL1), INTENT_LBALL);
    expect("lightning ball follow-through", intent_kind(AC_BALL2), INTENT_NONE);
    expect("fire ring", intent_kind(AC_FIRERING), INTENT_FIRERING);
    expect("flash", intent_kind(AC_FLASH), INTENT_FLASH);
    expect("freeze", intent_kind(AC_FREEZE), INTENT_FREEZE);
    expect("warcry", intent_kind(AC_WARCRY), INTENT_WARCRY);
    expect("earth rain", intent_kind(AC_EARTHRAIN), INTENT_EARTHRAIN);
    expect("earth mud", intent_kind(AC_EARTHMUD), INTENT_EARTHMUD);
    expect("heavy blow", intent_kind(AC_SMASH), INTENT_SMASH);
    expect("a heavy blow is always shown", intent_telegraphed(INTENT_SMASH, INTENT_DANGER_LOW), 1);
    expect("a heavy blow is at a tile", intent_centred_on_caster(INTENT_SMASH), 0);
    expect("radius of a heavy blow", intent_radius(INTENT_SMASH), 1);
    for (a = 0; a <= AC_DIE; a++) {
        if (a >= AC_ATTACK1 && a <= AC_ATTACK3) continue;
        if (a == AC_FIREBALL1 || a == AC_BALL1 || a == AC_FIRERING || a == AC_FLASH || a == AC_FREEZE || a == AC_WARCRY || a == AC_EARTHRAIN || a == AC_EARTHMUD || a == AC_SMASH) continue;
        expect("other actions are no intent", intent_kind(a), INTENT_NONE);
    }

    // radius and centre
    expect("melee has no radius", intent_radius(INTENT_MELEE), 0);
    expect("warcry radius", intent_radius(INTENT_WARCRY), 10);
    expect("fire ring is around the caster", intent_centred_on_caster(INTENT_FIRERING), 1);
    expect("fireball is at a tile", intent_centred_on_caster(INTENT_FIREBALL), 0);

    // ticks
    expect("ticks left at step 1 of 14", intent_ticks_left(14, 1), 13);
    expect("ticks never negative", intent_ticks_left(3, 5), 0);
    expect("ticks fit a byte", intent_ticks_left(400, 0), 255);
    expect("below the threshold is not shown", intent_worth_showing(INTENT_MIN_TICKS - 1), 0);
    expect("the threshold is shown", intent_worth_showing(INTENT_MIN_TICKS), 1);

    // what is telegraphed: never melee, spells only when dangerous
    expect("melee is never telegraphed", intent_telegraphed(INTENT_MELEE, INTENT_DANGER_DEADLY), 0);
    expect("no attack is not telegraphed", intent_telegraphed(INTENT_NONE, INTENT_DANGER_DEADLY), 0);
    expect("a low danger fireball is not", intent_telegraphed(INTENT_FIREBALL, INTENT_DANGER_LOW), 0);
    expect("a medium danger flash is not", intent_telegraphed(INTENT_FLASH, INTENT_DANGER_MEDIUM), 0);
    expect("a high danger fireball is", intent_telegraphed(INTENT_FIREBALL, INTENT_DANGER_HIGH), 1);
    expect("a deadly fire ring is", intent_telegraphed(INTENT_FIRERING, INTENT_DANGER_DEADLY), 1);
    expect("a lightning ball (high by default) is", intent_telegraphed(INTENT_LBALL, intent_danger(INTENT_LBALL, -1, 0)), 1);

    // danger
    expect("unknown damage: melee default", intent_danger(INTENT_MELEE, -1, 50000), INTENT_DANGER_LOW);
    expect("unknown damage: warcry default", intent_danger(INTENT_WARCRY, -1, 50000), INTENT_DANGER_HIGH);
    expect("no hp: default", intent_danger(INTENT_FREEZE, 1000, 0), INTENT_DANGER_MEDIUM);
    expect("5% of hp is low", intent_danger(INTENT_MELEE, 5000, 100000), INTENT_DANGER_LOW);
    expect("10% of hp is medium", intent_danger(INTENT_MELEE, 10000, 100000), INTENT_DANGER_MEDIUM);
    expect("25% of hp is high", intent_danger(INTENT_MELEE, 25000, 100000), INTENT_DANGER_HIGH);
    expect("50% of hp is deadly", intent_danger(INTENT_FIREBALL, 50000, 100000), INTENT_DANGER_DEADLY);
    expect("more than the hp is deadly", intent_danger(INTENT_MELEE, 900000, 1000), INTENT_DANGER_DEADLY);
    expect("immortal target (0 damage) is low", intent_danger(INTENT_FIREBALL, 0, 1000), INTENT_DANGER_LOW);

    // payload
    memset(buf, 0xee, sizeof(buf));
    m.attacker = 0x234;
    m.kind = INTENT_FIREBALL;
    m.danger = INTENT_DANGER_HIGH;
    m.ticks = 9;
    m.radius = 1;
    m.target = 5;
    m.x = 0x110;
    m.y = 0xff;
    expect("payload length", intent_pack(buf, &m), INTENT_PAYLOAD_LEN);
    expect("payload bytes", memcmp(buf, want, INTENT_PAYLOAD_LEN), 0);
    expect("nothing written past the payload", buf[INTENT_PAYLOAD_LEN], 0xee);
    m.ticks = 1000;
    intent_pack(buf, &m);
    expect("ticks clamp to a byte", buf[4], 255);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
