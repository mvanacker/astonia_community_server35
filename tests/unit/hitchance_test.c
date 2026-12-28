/*
 * Unit test for src/hitchance.c: the shown hit chance must be the one the
 * original sub_attack() code rolled against, and the EXT_SV_HITCHANCE
 * payload must carry it as documented in docs/protocol.md.
 */

#include <stdio.h>
#include <string.h>

#include "combat.h"
#include "hitchance.h"

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got != want) {
        if (failures < 20) printf("FAIL %s: got %d, want %d\n", what, got, want);
        failures++;
    }
}

// The original sub_attack() arithmetic (before the extraction), with the
// world lookups turned into arguments: vco arrives with the position bonus
// already taken off, as act_attack() passed it.
static int oracle_chance(int vcn, int vco, int att_infrared, int def_infrared, int light_at_def, int light_at_att, int att_player, int def_player, int tpen_att, int tpen_def, int att_edemon, int att_demon1, int def_demon0, int def_edemon, int def_demon1) {
    int diff;

    if (!att_infrared && light_at_def < 2) vcn -= COMBAT_DARK_PENALTY;
    if (!def_infrared && light_at_att < 2) vco -= COMBAT_DARK_PENALTY;
    if (att_player) vcn -= tpen_att;
    if (def_player) vco -= tpen_def;
    diff = vcn - vco;
    if (att_edemon) {
        int red = att_demon1 - def_demon0;
        diff += (red > 0 ? red : 0) * 3;
    }
    if (def_edemon) {
        int d = def_demon1 - att_demon1;
        diff -= (d > 0 ? d : 0) * 3;
    }
    return combat_hit_chance(diff);
}

static int get16(const unsigned char *p) {
    return (short)(p[0] | (p[1] << 8));
}

int main(void) {
    int off, def, facing, back, dark, tp, demon, n = 0;
    struct hitchance h;
    unsigned char buf[HITCHANCE_WIRE_LEN];

    // the breakdown gives the original chance over a grid of setups
    for (off = 0; off <= 160; off += 7) {
        for (def = 0; def <= 160; def += 9) {
            for (facing = 0; facing < 2; facing++) {
                for (back = 0; back < 2; back++) {
                    for (dark = 0; dark < 4; dark++) {
                        for (tp = 0; tp < 3; tp++) {
                            for (demon = 0; demon < 4; demon++) {
                                int pos = combat_position_bonus(facing, back);
                                int att_inf = !(dark & 1), def_inf = !(dark & 2);
                                int tpa = tp * 5, tpd = tp * 3;
                                int ae = demon & 1, de = (demon & 2) != 0;
                                int a1 = 12, d0 = 4, d1 = 20;

                                memset(&h, 0, sizeof(h));
                                h.offense = off;
                                h.defense = def;
                                h.position = pos;
                                h.dark_att = att_inf ? 0 : COMBAT_DARK_PENALTY;
                                h.dark_def = def_inf ? 0 : COMBAT_DARK_PENALTY;
                                h.terrain_att = tpa;
                                h.terrain_def = tpd;
                                h.demon = (ae ? (a1 - d0) * 3 : 0) - (de ? (d1 - a1) * 3 : 0);
                                hitchance_sum(&h);
                                expect("chance matches sub_attack", h.chance, oracle_chance(off, def - pos, att_inf, def_inf, 0, 0, 1, 1, tpa, tpd, ae, a1, d0, de, d1));
                                n++;
                            }
                        }
                    }
                }
            }
        }
    }
    expect("setups checked", n > 10000, 1);

    // a few setups by hand: equal values, from behind, both in the dark
    memset(&h, 0, sizeof(h));
    h.offense = 50;
    h.defense = 50;
    hitchance_sum(&h);
    expect("even fight diff", h.diff, 0);
    expect("even fight chance", h.chance, combat_hit_chance(0));
    h.position = combat_position_bonus(0, 1);
    hitchance_sum(&h);
    expect("from behind diff", h.diff, 8);
    h.dark_att = COMBAT_DARK_PENALTY;
    h.dark_def = COMBAT_DARK_PENALTY;
    hitchance_sum(&h);
    expect("darkness on both sides cancels", h.diff, 8);

    // real probability: d100 (1..100) below chance
    expect("percent of 50", hitchance_percent(50), 49);
    expect("percent of 10", hitchance_percent(10), 9);
    expect("percent of 90", hitchance_percent(90), 89);
    expect("percent never negative", hitchance_percent(0), 0);

    // wire format
    memset(&h, 0, sizeof(h));
    h.offense = 70;
    h.defense = 60;
    h.position = 8;
    h.dark_att = 8;
    h.terrain_def = 3;
    h.demon = -6;
    hitchance_sum(&h);
    expect("encoded length", hitchance_encode(buf, 1234, 1, &h), HITCHANCE_WIRE_LEN);
    expect("cn", get16(buf + 0), 1234);
    expect("flags", buf[2], HITCHANCE_SHOWN);
    expect("percent", buf[3], hitchance_percent(h.chance));
    expect("offense", get16(buf + 4), 70);
    expect("defense", get16(buf + 6), 60);
    expect("position", get16(buf + 8), 8);
    expect("your darkness", get16(buf + 10), -8);
    expect("their darkness", get16(buf + 12), 0);
    expect("your terrain", get16(buf + 14), 0);
    expect("their terrain", get16(buf + 16), 3);
    expect("demon", get16(buf + 18), -6);
    expect("diff", get16(buf + 20), h.diff);
    expect("modifiers add up to diff", get16(buf + 4) - get16(buf + 6) + get16(buf + 8) + get16(buf + 10) + get16(buf + 12) + get16(buf + 14) + get16(buf + 16) + get16(buf + 18), h.diff);

    memset(buf, 0xff, sizeof(buf));
    expect("hidden length", hitchance_encode(buf, 77, 0, NULL), HITCHANCE_WIRE_LEN);
    expect("hidden cn", get16(buf), 77);
    expect("hidden flags", buf[2], 0);
    expect("hidden percent", buf[3], 0);

    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
