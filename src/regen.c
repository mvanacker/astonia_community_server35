/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Regeneration out of combat: the rules, see regen.h.
 */

#include "server.h"
#include "act.h"
#include "regen.h"

void regen_note(struct regen_mark *mark, int now, int pvp) {
    mark->fight = max(mark->fight, now + REGEN_TIME);
    if (pvp) mark->pvp = max(mark->pvp, now + REGEN_TIME_PVP);
}

void regen_note_help(struct regen_mark *helper, const struct regen_mark *friend_) {
    helper->fight = max(helper->fight, friend_->fight);
    helper->pvp = max(helper->pvp, friend_->pvp);
}

int regen_state(const struct regen_mark *mark, int now) {
    if (now <= mark->pvp) return REGEN_PVP;
    if (now <= mark->fight) return REGEN_FIGHT;
    return REGEN_FREE;
}

int regen_action_hostile(int action) {
    switch (action) {
    case AC_ATTACK1:
    case AC_ATTACK2:
    case AC_ATTACK3:
    case AC_FIREBALL1:
    case AC_FIREBALL2:
    case AC_BALL1:
    case AC_BALL2:
    case AC_FLASH:
    case AC_FREEZE:
    case AC_WARCRY:
    case AC_EARTHRAIN:
    case AC_EARTHMUD:
    case AC_FIRERING:
    case AC_WHIRLWIND:
    case AC_CHARGE:
    case AC_FROSTBOLT1:
    case AC_FROSTBOLT2:
    case AC_PULSE:
        return 1;
    default:
        return 0;
    }
}

int regen_action_help(int action) {
    return action == AC_HEAL1 || action == AC_HEAL2 || action == AC_BLESS1 || action == AC_BLESS2;
}

int regen_action_chase(int action, int fleeing, int unseen) {
    if (fleeing) return 0;
    if (unseen > REGEN_CHASE_UNSEEN) return 0;

    switch (action) {
    case AC_IDLE:
    case AC_MAGICSHIELD:
    case AC_BLESS_SELF:
    case AC_HEAL_SELF:
        return 0;
    default:
        return 1;
    }
}

int regen_per_tick(int skill) {
    return (skill ? skill : 7) * 15;
}
