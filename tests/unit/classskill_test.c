/*
 * Unit test for src/classskill.c: the class skills' numbers against what
 * docs/classes.md promises about them, at skills from a new character's to
 * a level 100 arch's.
 */

#include <stdio.h>

#include "server.h"
#include "balance.h"
#include "classskill.h"

void btrace(char *msg) {
}

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

static void holds(const char *what, int at, int cond) {
    checks++;
    if (cond) return;
    printf("FAIL %s (at %d)\n", what, at);
    failures++;
}

static int fireball(int skill, int immunity) { // balance.c fireball_damage()
    return skilldiff2percent(skill - immunity) * 10 * FIREBALL_DAMAGE * (400 + skill) / 400;
}

static int freeze(int skill, int immunity) { // act.c freeze_someone(): speed
    return -2 * skilldiff2percent(skill - immunity);
}

int main(void) {
    int s, i, n, hp, shield;

    for (s = 16; s <= 250; s += 13) {
        // Whirlwind and Charge grow with the skill, and a third of it is the weapon skill
        holds("more spins", s, whirl_spins(s) >= whirl_spins(s - 13) && whirl_spins(s) >= WHIRL_SPINS && whirl_spins(s) <= WHIRL_SPINS_MAX);
        holds("a spin is more than a blow with Surround Hit, less than a charge", s, whirl_percent(s) >= whirl_percent(s - 13) && whirl_percent(s) > 100 && whirl_percent(s) < charge_percent(s));
        holds("a charge hits more than a blow", s, charge_percent(s) >= charge_percent(s - 13) && charge_percent(s) > 100);
        holds("weapon skill helps", s, classskill_power(s, s + 30) > classskill_power(s, s));
        holds("standard grows", s, banner_bonus(s) > banner_bonus(s - 13) && banner_hp(s) > 0);

        for (i = s - 49; i <= s + 49; i += 7) {
            // Frostbolt: always weaker than a fireball, less so on somebody frozen, in between when a little slowed
            int cold = frost_damage(s, i, 0), slowed = frost_damage(s, i, frost_slow(s, i, FROST_STACKS)), frozen = frost_damage(s, i, freeze(s, i)), fire = fireball(s, i);

            holds("so much of a fireball", s, cold >= fire * (FROST_LOW - 4) / 100 && cold <= fire * (FROST_LOW + 2) / 100);
            holds("weaker than a fireball on somebody frozen, too", s, frozen >= fire * (FROST_HIGH - 4) / 100 && frozen <= fire * (FROST_HIGH + 2) / 100);
            holds("slowed is between", s, slowed > cold && slowed < frozen);
            holds("no more than frozen", s, frost_damage(s, i, freeze(s, i) * 3) == frozen);

            // each hit slows more, never as much as a Freeze, and there is an end to it
            for (n = 1; n <= FROST_STACKS; n++) holds("one more slows more", n, frost_slow(s, i, n) < frost_slow(s, i, n - 1));
            expect("a fourth adds nothing", frost_slow(s, i, FROST_STACKS + 1), frost_slow(s, i, FROST_STACKS));
            holds("never up to a full Freeze", s, frost_slow(s, i, FROST_STACKS) > freeze(s, i));
        }
        expect("too weak to slow, as Freeze", frost_slow(s, s + 51, 3), 0);
        expect("too weak to stun, as Warcry", charge_stun(s, s + 51), 0);
        holds("stun is a slow", s, charge_stun(s, s) < 0);
    }

    // Heal: a point for a point of mana, on others
    expect("heal by skill", classheal_points(100, 1000000, 0), 100 * 10 * CLASSHEAL_PERCENT);
    expect("heal by mana", classheal_points(100, 7000, 0), 7000);
    expect("half as much for himself", classheal_points(100, 7000, 1), 3500);
    for (n = 0; n < 9001; n += 37) holds("never more mana than he has", n, classheal_mana(classheal_points(80, n, 1), 1) <= n && classheal_mana(classheal_points(80, n, 0), 0) <= n);

    // health first, the rest into the magic shield
    hp = 90000, shield = 5000;
    expect("used both", classheal_give(15000, &hp, 100000, &shield, 50000), 15000);
    expect("health full", hp, 100000);
    expect("rest in the shield", shield, 10000);
    hp = 90000, shield = 48000;
    expect("not over the top", classheal_give(15000, &hp, 100000, &shield, 50000), 12000);
    expect("shield full", shield, 50000);
    hp = 10000, shield = 0;
    classheal_give(5000, &hp, 100000, &shield, 50000);
    expect("hurt: all into health", hp, 15000);
    expect("hurt: none into the shield", shield, 0);
    hp = 100000, shield = 0;
    expect("a warrior gets no shield", classheal_give(5000, &hp, 100000, &shield, 0), 0);
    expect("no shield", shield, 0);
    hp = 110000, shield = 60000; // above the caps after losing an item: nothing is taken away
    classheal_give(5000, &hp, 100000, &shield, 50000);
    expect("health kept", hp, 110000);
    expect("shield kept", shield, 60000);

    // resistance: during the stun and a few seconds after it
    expect("a fresh one takes hold", classskill_resists(1000, 0), 0);
    n = classskill_resist_until(1000, 100);
    expect("not again at once", classskill_resists(1001, n), 1);
    expect("nor right after it ends", classskill_resists(1101, n), 1);
    expect("but later", classskill_resists(1100 + RESIST_TIME, n), 0);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
