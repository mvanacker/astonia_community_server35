/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include "server.h"
#include "log.h"
#include "talk.h"
#include "btrace.h"
#include "balance.h"
#include "nolimit.h"
#include "demonkind.h"
#include "pentfire.h"
#include "weaponrule.h"
#include "craft.h"

int crafts_on = 0; // here and not in craft.c: tests of the combat rules link only this file

// Players have no skill for it (Astonia 4, docs/no-hand-to-hand.md): without a
// weapon they fight as 3.5's did at Hand to Hand 1. Monsters have V_HAND.
int unarmed_skill(int cn) {
    int val;

    if (ch[cn].value[1][V_HAND] || !(ch[cn].flags & CF_PLAYER)) return ch[cn].value[0][V_HAND];

    val = 1 + min(15, (ch[cn].value[0][V_AGI] + ch[cn].value[0][V_STR] * 2) / 5);
    if (ch[cn].value[1][V_TACTICS]) val += tactics2skill(ch[cn].value[0][V_TACTICS]);
    return val;
}

int get_fight_skill(int cn) {
    int in, m = 0;

    if (cn < 1 || cn >= MAXCHARS) {
        elog("get_fight_skill(): called with illegal character %d", cn);
        return 0;
    }

    in = ch[cn].item[WN_RHAND];

    if (in < 0 || in >= MAXITEM) {
        elog("get_fight_skill(): character %s (%d) is wielding illegal item %d. Removing.", ch[cn].name, cn, in);
        ch[cn].item[WN_RHAND] = 0;
        in = 0;
    }

    if (!in || !(it[in].flags & IF_WEAPON)) { // not wielding anything, or not wielding a weapon
        return unarmed_skill(cn);
    }

    if (it[in].flags & IF_DAGGER) m = max(m, ch[cn].value[0][V_DAGGER]);
    if (it[in].flags & IF_STAFF) m = max(m, ch[cn].value[0][V_STAFF]);
    if (it[in].flags & IF_SWORD) m = max(m, ch[cn].value[0][V_SWORD]);
    if (it[in].flags & IF_TWOHAND) m = max(m, ch[cn].value[0][V_TWOHAND]);

    return m;
}

double get_spell_average(int cn) {
    return (ch[cn].value[0][V_BLESS] +
            ch[cn].value[0][V_HEAL] +
            ch[cn].value[0][V_FREEZE] +
            ch[cn].value[0][V_MAGICSHIELD] +
            ch[cn].value[0][V_FLASH] +
            ch[cn].value[0][V_FIRE]) /
        6.0;
}

int tactics2skill(int val) {
    return val * 15 / 100;
}

int spellpower(int cn, int v) {
    return ch[cn].value[0][v];
}

int get_parry_skill(int cn) {
    int val;

    if (ch[cn].value[1][V_PARRY]) val = get_fight_skill(cn) + ch[cn].value[0][V_PARRY] * 2;
    else if (ch[cn].flags & CF_EDEMON) val = get_fight_skill(cn) * 3.5;
    else if (ch[cn].value[1][V_MAGICSHIELD]) val = get_fight_skill(cn) + ch[cn].value[0][V_MAGICSHIELD] * 2 - min(10, ch[cn].level / 2);
    else val = get_fight_skill(cn) + get_spell_average(cn) * 2;

    return val;
}

int get_attack_skill(int cn) {
    int val;

    if (ch[cn].value[1][V_ATTACK]) val = get_fight_skill(cn) + ch[cn].value[0][V_ATTACK] * 2;
    else if (ch[cn].flags & CF_EDEMON) val = get_fight_skill(cn) * 3.5;
    else {
        val = get_fight_skill(cn) + get_spell_average(cn) * 2 - ch[cn].level * 3 - 20;
        if (val < 0) val = 0;
    }

    return val;
}

int get_surround_attack_skill(int cn) {
    int val;

    if (ch[cn].value[1][V_SURROUND]) val = get_fight_skill(cn) +
        ch[cn].value[0][V_SURROUND] * 2 - 20;
    else return 0;

    return val;
}

// reduce skill_strength according to subjects immunity
// skill_strength is in the usual bounds (about 7...200)
// subject's immunity will be about the same
int immunity_reduction(int caster, int subject, int skill_strength) {
    int immun, stren, diff, dam;
    extern int showspell;

    immun = ch[subject].value[0][V_IMMUNITY];
    if (ch[subject].value[1][V_RAGE]) immun += ch[subject].rage / POWERSCALE / RAGEMOD;

    diff = skill_difference(skill_strength, immun);

    dam = skilldiff2percent(diff);

    stren = (dam / 100.0) * POWERSCALE;

    if (showspell) say(caster, "skill=%d, immun=%d, diff=%d, stren=%.2f", skill_strength, immun, diff, stren / 1000.0);

    return stren;
}

// returns the resulting speed reduction for cn casting freeze on co
// str>=0 means freeze would fail.
int freeze_value(int cn, int co) {
    int str, dam, diff, immun;

    immun = ch[co].value[0][V_IMMUNITY];
    if (ch[co].value[1][V_RAGE]) immun += ch[co].rage / POWERSCALE / RAGEMOD;

    str = spellpower(cn, V_FREEZE);

    diff = skill_difference(str, immun);
    if (diff < -50) return 0;

    dam = skilldiff2percent(diff);

    str = dam;

    if ((ch[cn].flags & CF_IDEMON) && ch[co].value[0][V_COLD] > ch[cn].value[1][V_DEMON]) {
        str -= (ch[co].value[0][V_COLD] - ch[cn].value[1][V_DEMON]) * 10;
    }

    return -str;
}

// returns the resulting speed reduction for cn casting warcry on co
// str>=0 means warcry would fail.
int warcry_value(int cn, int co, int pwr) {
    int str, immun, diff, dam;

    immun = ch[co].value[0][V_IMMUNITY];
    if (ch[co].value[1][V_RAGE]) immun += ch[co].rage / POWERSCALE / RAGEMOD;

    diff = skill_difference(pwr, immun);
    if (diff < -50) return 0;

    dam = skilldiff2percent(diff);
    str = dam;

    return -str * (1.0 + str / 400.0);
    ;
}

int warcry_damage(int cn, int co, int pwr) {
    return immunity_reduction(cn, co, pwr);
}

int staff_percent(int tier, int level) {
    int best = min(STAFF_TIERS, max(0, level) / 10 + 1);

    return max(0, STAFF_BONUS - max(0, best - tier) * STAFF_BEHIND);
}

// dam of a spell of cn on co, with what his staff adds. A Seyan'Du has no
// Staff skill, and none may come from an item either.
int staff_damage(int cn, int co, int dam) {
    int in, place, tier = 1, part;

    if (!crafts_on || (ch[cn].flags & (CF_PLAYER | CF_MAGE | CF_WARRIOR)) != (CF_PLAYER | CF_MAGE)) return dam;
    if (!(in = ch[cn].item[WN_RHAND]) || !(it[in].flags & IF_STAFF)) return dam;

    if (weaponrule_need(it + in, &place)) tier = it[in].mod_value[place] / 10 + 1;
    part = staff_percent(tier, ch[cn].level) * ((ch[co].flags & CF_PLAYER) ? STAFF_PVP : 100);
    return dam + (int)((long long)dam * part / 10000);
}

int fireball_damage(int cn, int co, int str) {
    int dam = immunity_reduction(cn, co, str) * FIREBALL_DAMAGE * (1.0 + str / 400.0);

    if (demonkind_of(co)) dam = pentfire_damage(dam, str, ch[co].value[0][V_IMMUNITY], ch[co].level);
    return staff_damage(cn, co, dam);
}

int strike_damage(int cn, int co, int str) {
    return staff_damage(cn, co, immunity_reduction(cn, co, str) * STRIKE_DAMAGE * (1.0 + str / 400.0));
}
