/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Enemy intent rules, see intent.h. Pure functions, no world state.
 */

#include "act.h"
#include "demonkind.h"
#include "intent.h"

int intent_kind(int action) {
    switch (action) {
    case AC_ATTACK1:
    case AC_ATTACK2:
    case AC_ATTACK3:
        return INTENT_MELEE;
    case AC_FIREBALL1:
        return INTENT_FIREBALL;
    case AC_BALL1:
        return INTENT_LBALL;
    case AC_FIRERING:
        return INTENT_FIRERING;
    case AC_FLASH:
        return INTENT_FLASH;
    case AC_FREEZE:
        return INTENT_FREEZE;
    case AC_WARCRY:
        return INTENT_WARCRY;
    case AC_EARTHRAIN:
        return INTENT_EARTHRAIN;
    case AC_EARTHMUD:
        return INTENT_EARTHMUD;
    case AC_SMASH:
        return INTENT_SMASH;
    default:
        return INTENT_NONE;
    }
}

// radii from the spell code: act_firering() maxdist 1, check_strike_near()
// 5 (flash), act_freeze() 3, act_warcry() 10, create_earthrain() and
// create_earthmud() the 3x3 square; fireball and lightning ball hit around
// the tile they reach
int intent_radius(int kind) {
    switch (kind) {
    case INTENT_FIREBALL:
        return 1;
    case INTENT_LBALL:
        return 1;
    case INTENT_FIRERING:
        return 1;
    case INTENT_FLASH:
        return 5;
    case INTENT_FREEZE:
        return 3;
    case INTENT_WARCRY:
        return 10;
    case INTENT_EARTHRAIN:
        return 1;
    case INTENT_EARTHMUD:
        return 1;
    case INTENT_SMASH:
        return SMASH_RADIUS;
    default:
        return 0;
    }
}

int intent_centred_on_caster(int kind) {
    return kind == INTENT_FIRERING || kind == INTENT_FLASH || kind == INTENT_FREEZE || kind == INTENT_WARCRY;
}

int intent_ticks_left(int duration, int step) {
    int left = duration - step;

    if (left < 0) return 0;
    if (left > 255) return 255;
    return left;
}

int intent_worth_showing(int ticks) {
    return ticks >= INTENT_MIN_TICKS;
}

int intent_telegraphed(int kind, int danger) {
    if (kind == INTENT_NONE || kind == INTENT_MELEE) return 0;
    if (kind == INTENT_SMASH) return 1;
    return danger >= INTENT_MIN_DANGER;
}

static int default_danger(int kind) {
    switch (kind) {
    case INTENT_MELEE:
        return INTENT_DANGER_LOW;
    case INTENT_FLASH:
    case INTENT_FREEZE:
    case INTENT_EARTHMUD:
        return INTENT_DANGER_MEDIUM;
    case INTENT_FIREBALL:
    case INTENT_LBALL:
    case INTENT_FIRERING:
    case INTENT_WARCRY: // a stun leaves you helpless
    case INTENT_EARTHRAIN:
    case INTENT_SMASH:
        return INTENT_DANGER_HIGH;
    default:
        return INTENT_DANGER_LOW;
    }
}

int intent_danger(int kind, int est_damage, int target_hp) {
    long long pct;

    if (est_damage < 0 || target_hp <= 0) return default_danger(kind);

    pct = (long long)est_damage * 100 / target_hp;
    if (pct >= 50) return INTENT_DANGER_DEADLY;
    if (pct >= 25) return INTENT_DANGER_HIGH;
    if (pct >= 10) return INTENT_DANGER_MEDIUM;
    return INTENT_DANGER_LOW;
}

static void put16(unsigned char *p, int v) {
    p[0] = (unsigned char)(v & 255);
    p[1] = (unsigned char)((v >> 8) & 255);
}

int intent_pack(unsigned char *buf, const struct intent_msg *m) {
    put16(buf + 0, m->attacker);
    buf[2] = (unsigned char)m->kind;
    buf[3] = (unsigned char)m->danger;
    buf[4] = (unsigned char)(m->ticks < 0 ? 0 : (m->ticks > 255 ? 255 : m->ticks));
    buf[5] = (unsigned char)m->radius;
    put16(buf + 6, m->target);
    put16(buf + 8, m->x);
    put16(buf + 10, m->y);
    return INTENT_PAYLOAD_LEN;
}
