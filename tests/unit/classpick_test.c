/*
 * Unit test for src/classpick.c with the real skill table and costs: who
 * may pick what and when, what happens to his values and experience, and
 * that nothing happens to anybody while the switch is off or to those who
 * were made before the picks.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "config.h"
#include "skill.h"
#include "classpick.h"

#undef calloc

struct character *ch;
struct config_data config_data;

void update_char(int cn) {
}
void dlog(int cn, int in, char *format, ...) {
}
int check_levelup(int cn) {
    return 0;
}

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

#define CN 1

static const int warrior_has[] = {V_SWORD, V_ATTACK, V_PARRY, V_WARCRY, V_TACTICS, V_IMMUNITY, 0};
static const int mage_has[] = {V_DAGGER, V_BLESS, V_HEAL, V_FREEZE, V_MAGICSHIELD, V_FLASH, V_FIRE, V_IMMUNITY, V_PULSE, 0};

// a character as the 3.5 templates make him
static void make(unsigned long long flags, int level) {
    const int *v;

    memset(ch + CN, 0, sizeof(ch[CN]));
    ch[CN].flags = CF_USED | CF_PLAYER | flags;
    ch[CN].level = level;
    if (flags & CF_WARRIOR) {
        for (v = warrior_has; *v; v++) ch[CN].value[1][*v] = 1;
    }
    if (flags & CF_MAGE) {
        for (v = mage_has; *v; v++) ch[CN].value[1][*v] = 1;
    }
    ch[CN].exp = 1000000;
    ch[CN].exp_used = calc_exp(CN);
}

static void raise_to(int v, int to) {
    while (ch[CN].value[1][v] < to && raise_value(CN, v));
}

static int same_values(const struct character *old) {
    return !memcmp(old->value, ch[CN].value, sizeof(old->value)) && old->exp == ch[CN].exp && old->exp_used == ch[CN].exp_used;
}

int main(void) {
    struct classpick_ppd p;
    struct character old;
    int used, exp, n, pool;

    ch = calloc(4, sizeof(struct character));

    // names, as players type them
    expect("whirlwind by name", classpick_find("WhirlWind", 9), V_WHIRLWIND);
    expect("battle standard", classpick_find("battle standard", 15), V_BANNER);
    expect("without the blank", classpick_find("battlestandard", 14), V_BANNER);
    expect("only the given length", classpick_find("charge 5", 7), V_CHARGE);
    expect("lightning", classpick_find("lightning", 9), V_FLASH);
    expect("not a pool skill", classpick_find("sword", 5), -1);
    expect("nothing", classpick_find("", 0), -1);
    for (pool = 0; pool < POOLS; pool++) {
        for (n = 0; n < PICK_POOL; n++) {
            expect("skill in its pool", classpick_pool(classpick_skill(pool, n)), pool);
            expect("skill can be raised", skill[classpick_skill(pool, n)].cost, 1);
        }
    }

    // made before the picks: untouched, whatever the switch says
    for (n = 0; n < 2; n++) {
        config_data.class_picks = n;
        make(CF_WARRIOR | CF_MAGE, 60);
        raise_to(V_WARCRY, 30);
        raise_to(V_HEAL, 20);
        old = ch[CN];
        memset(&p, 0, sizeof(p));
        expect("old character: nothing to fit", classpick_fit(&p, CN), 0);
        expect("old character: same values", same_values(&old), 1);
        expect("old character: can't pick", classpick_choose(&p, CN, V_CHARGE), n ? PICK_OLD : PICK_OFF);
        expect("old character: can't change", classpick_change(&p, CN, V_WARCRY, V_CHARGE), n ? PICK_OLD : PICK_OFF);
        expect("old character: no open picks", classpick_open(&p, CN, POOL_WARRIOR), 0);
        expect("old character: still the same", same_values(&old), 1);
    }

    // a new warrior
    config_data.class_picks = 1;
    make(CF_WARRIOR, 1);
    memset(&p, 0, sizeof(p));
    classpick_start(&p, CN);
    expect("starts without Warcry", ch[CN].value[1][V_WARCRY], 0);
    expect("keeps Sword", ch[CN].value[1][V_SWORD], 1);
    expect("can't raise what he didn't choose", raise_value(CN, V_WARCRY), 0);
    expect("nor by a gift", raise_value_exp(CN, V_CHARGE), 0);
    expect("one pick at level 1", classpick_open(&p, CN, POOL_WARRIOR), 1);
    expect("none of the mage's", classpick_open(&p, CN, POOL_MAGE), 0);
    expect("no mage skill", classpick_choose(&p, CN, V_FIRE), PICK_NOT_A_PICK);
    expect("no basic skill", classpick_choose(&p, CN, V_SWORD), PICK_NOT_A_PICK);
    expect("garbage", classpick_choose(&p, CN, 250), PICK_NOT_A_PICK);
    expect("picks Charge", classpick_choose(&p, CN, V_CHARGE), PICK_OK);
    expect("has it", ch[CN].value[1][V_CHARGE], 1);
    expect("can raise it", raise_value(CN, V_CHARGE), 1);
    expect("not twice", classpick_choose(&p, CN, V_CHARGE), PICK_HAVE);
    expect("second too early", classpick_choose(&p, CN, V_WARCRY), PICK_LEVEL);
    ch[CN].level = PICK_LEVEL2;
    expect("second at level 10", classpick_choose(&p, CN, V_WARCRY), PICK_OK);
    expect("no third", classpick_choose(&p, CN, V_BANNER), PICK_FULL);
    expect("nothing open", classpick_open(&p, CN, POOL_WARRIOR), 0);
    expect("exp used is right", ch[CN].exp_used, calc_exp(CN));

    // a change: the exp goes along
    raise_to(V_CHARGE, 40);
    used = ch[CN].exp_used, exp = ch[CN].exp;
    expect("first change is free", classpick_change_price(&p), 0);
    expect("not from what he lacks", classpick_change(&p, CN, V_BANNER, V_WHIRLWIND), PICK_NOT_CHOSEN);
    expect("not to what he has", classpick_change(&p, CN, V_CHARGE, V_WARCRY), PICK_HAVE);
    expect("not across", classpick_change(&p, CN, V_CHARGE, V_FIRE), PICK_NOT_A_PICK);
    expect("refusals cost no change", p.changes, 0);
    expect("changes", classpick_change(&p, CN, V_CHARGE, V_WHIRLWIND), PICK_OK);
    expect("old one gone", ch[CN].value[1][V_CHARGE], 0);
    expect("new one as high", ch[CN].value[1][V_WHIRLWIND], 40);
    expect("same exp spent", ch[CN].exp_used, used);
    expect("same exp in all", ch[CN].exp, exp);
    expect("the next one has a price", classpick_change_price(&p), PICK_CHANGE_ESSENCE);

    // switch off: plays 3.5 with all its skills, exp back; on again: his picks
    config_data.class_picks = 0;
    expect("off: fitted", classpick_fit(&p, CN), 1);
    expect("off: no Whirlwind", ch[CN].value[1][V_WHIRLWIND], 0);
    expect("off: has Warcry", ch[CN].value[1][V_WARCRY], 1);
    expect("off: exp is back", ch[CN].exp_used, calc_exp(CN));
    expect("off: less spent", ch[CN].exp_used < used, 1);
    expect("off: exp untouched", ch[CN].exp, exp);
    expect("off: no change", classpick_change(&p, CN, V_WARCRY, V_CHARGE), PICK_OFF);
    config_data.class_picks = 1;
    classpick_fit(&p, CN);
    expect("on: Whirlwind again", ch[CN].value[1][V_WHIRLWIND], 1);
    expect("on: no more to fit", classpick_fit(&p, CN), 0);

    // a mage who becomes a Seyan'Du keeps his picks and chooses the warrior's
    make(CF_MAGE, 30);
    memset(&p, 0, sizeof(p));
    classpick_start(&p, CN);
    expect("mage: Fire", classpick_choose(&p, CN, V_FIRE), PICK_OK);
    expect("mage: Freeze", classpick_choose(&p, CN, V_FREEZE), PICK_OK);
    expect("mage: Bless and Magic Shield stay", ch[CN].value[1][V_BLESS] && ch[CN].value[1][V_MAGICSHIELD], 1);
    expect("mage: so does Pulse, a basic skill beside his two picks", ch[CN].value[1][V_PULSE], 1);
    expect("mage: Pulse is no pick", classpick_choose(&p, CN, V_PULSE), PICK_NOT_A_PICK);
    expect("mage: and can be raised", raise_value(CN, V_PULSE), 1);
    expect("mage: a change can't take it", classpick_change(&p, CN, V_PULSE, V_HEAL), PICK_NOT_CHOSEN);
    expect("mage: Freeze for Heal", classpick_change(&p, CN, V_FREEZE, V_HEAL), PICK_OK);
    expect("mage: Pulse is as it was", ch[CN].value[1][V_PULSE], 2);
    config_data.class_picks = 0;
    classpick_fit(&p, CN);
    expect("mage: with the switch off as well", ch[CN].value[1][V_PULSE], 2);
    config_data.class_picks = 1;
    classpick_fit(&p, CN);
    expect("mage: and on again", ch[CN].value[1][V_PULSE], 2);
    classpick_change(&p, CN, V_HEAL, V_FREEZE);
    make(CF_MAGE | CF_WARRIOR, 1);
    ch[CN].value[1][V_WARCRY] = 1;
    classpick_seyan(&p, CN);
    expect("Seyan: Fire", ch[CN].value[1][V_FIRE], 1);
    expect("Seyan: Freeze", ch[CN].value[1][V_FREEZE], 1);
    expect("Seyan: Pulse", ch[CN].value[1][V_PULSE], 1);
    expect("Seyan: no Heal", ch[CN].value[1][V_HEAL], 0);
    expect("Seyan: no Warcry yet", ch[CN].value[1][V_WARCRY], 0);
    expect("Seyan: one warrior pick", classpick_open(&p, CN, POOL_WARRIOR), 1);
    expect("Seyan: Warcry", classpick_choose(&p, CN, V_WARCRY), PICK_OK);
    ch[CN].level = 10;
    expect("Seyan: Banner", classpick_choose(&p, CN, V_BANNER), PICK_OK);
    expect("Seyan: full", classpick_choose(&p, CN, V_CHARGE), PICK_FULL);
    expect("Seyan: stays on its side", classpick_change(&p, CN, V_FIRE, V_CHARGE), PICK_SAME_POOL);

    // an old character chooses anew: every point of exp comes back
    make(CF_MAGE, 40);
    raise_to(V_FLASH, 30);
    raise_to(V_HEAL, 10);
    exp = ch[CN].exp;
    memset(&p, 0, sizeof(p));
    classpick_start(&p, CN);
    expect("anew: no Lightning", ch[CN].value[1][V_FLASH], 0);
    expect("anew: nothing spent", ch[CN].exp_used, calc_exp(CN));
    expect("anew: exp kept", ch[CN].exp, exp);
    expect("anew: two to pick", classpick_open(&p, CN, POOL_MAGE), 2);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
