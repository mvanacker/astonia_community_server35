/*
 * Tests of the Pulse rules (src/pulse.c, see src/pulse.h). The spell itself,
 * act_pulse() with real characters, runs in combat_py_test.c.
 */

#include <stdio.h>

#include "../../src/server.h"
#include "../../src/pulse.h"

static int failed;

static void expect(const char *what, int got, int want) {
    if (got == want) return;
    printf("%s: got %d, expected %d\n", what, got, want);
    failed = 1;
}

// Astonia 3's own formulas, tool.c immunity_reduction_no_bonus and pulse_damage
static int v3_power(int skill, int val, int immunity) {
    double stren = 1.0 + (skill - immunity) / 25.0;
    int str;

    if (stren < 0.1) stren = 0.1;
    str = (int)(stren * POWERSCALE + 1e-6); // its long doubles never fell below a whole percent
    return val * str / 10;
}

int main(void) {
    int skill, immunity, val;

    expect("works on demons of dense pentagrams", pulse_works_on(1, 0), 1);
    expect("not on other monsters", pulse_works_on(0, 0), 0);
    expect("not on players", pulse_works_on(0, 1), 0);

    expect("strength is the skill", pulse_strength(100, 50 * POWERSCALE), 100);
    expect("or what the mana pays for", pulse_strength(100, 5 * POWERSCALE), 40);
    expect("nothing without mana", pulse_strength(100, 0), 0);
    expect("costs an eighth", pulse_cost(100), 12500);
    for (skill = 1; skill < 300; skill += 7)
        for (val = 0; val < 40 * POWERSCALE; val += 777)
            if (pulse_cost(pulse_strength(skill, val)) > val) expect("never costs more than there is", pulse_cost(pulse_strength(skill, val)), val);

    expect("a tenth against equal Immunity", pulse_power(100, 100, 100), 10 * POWERSCALE);
    expect("twice as much 25 points above", pulse_power(125, 100, 100), 20 * POWERSCALE);
    expect("a tenth of that far below", pulse_power(10, 100, 200), 1 * POWERSCALE);
    for (skill = 1; skill < 330; skill += 3)
        for (immunity = 0; immunity < 330; immunity += 5)
            for (val = 1; val <= skill; val += 40)
                if (pulse_power(skill, val, immunity) != v3_power(skill, val, immunity)) {
                    printf("skill %d strength %d immunity %d: %d, Astonia 3 %d\n", skill, val, immunity, pulse_power(skill, val, immunity), v3_power(skill, val, immunity));
                    return 1;
                }

    expect("takes all he has", pulse_kills(10000, 10000, 20000, PULSE_WEAK), 1);
    expect("a bit too little", pulse_kills(9999, 10000, 20000, PULSE_WEAK), 0);
    expect("at 75%", pulse_kills(99999, 15000, 20000, PULSE_WEAK), 1);
    expect("above 76%", pulse_kills(99999, 15300, 20000, PULSE_WEAK), 0);
    expect("not with full life", pulse_kills(99999, 20000, 20000, PULSE_WEAK), 0);
    expect("no overflow", pulse_kills(500000000, 100000000, 200000000, PULSE_WEAK), 1);

    return failed;
}
