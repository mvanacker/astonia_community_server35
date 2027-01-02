/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The rules of hardcore characters, see hardcore.h.
 */

#include <limits.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "combat.h"
#include "hardcore.h"

int hardcore_on = 0;

int is_hardcore(int cn) {
    return hardcore_on && (ch[cn].flags & CF_PLAYER) && (ch[cn].flags & CF_HARDCORE);
}

// The normal loss of somebody with enough exp and no debt, times
// HARDCORE_DEATH, and then the normal rules on that: less while he is still
// behind from earlier deaths, never more than he has. The last point of exp
// stays, that is level 1. Level and skills are kept like everybody's: what
// he spent and doesn't have any more he has to earn again first.
int hardcore_loss(int level, int exp, int exp_used) {
    int loss = death_loss(level, INT_MAX, 0) * HARDCORE_DEATH, behind = exp_used - exp;

    if (loss <= 0 || exp <= 1) return 0;
    if (behind > 0) loss = loss * 3 / (behind / loss + 4);

    return min(loss, exp - 1);
}

static int more(int val, int percent) {
    long long sum = val + ((long long)val * percent + 50) / 100;

    return sum > INT_MAX ? INT_MAX : sum;
}

int hardcore_exp(int val) {
    return val > 0 ? more(val, HARDCORE_EXP) : val;
}

int player_death_loss(int cn) {
    if (is_hardcore(cn)) return hardcore_loss(ch[cn].level, ch[cn].exp, ch[cn].exp_used);

    return death_loss(ch[cn].level, ch[cn].exp, ch[cn].exp_used);
}

// Exp for a kill is shared first, as if nobody were hardcore. This comes last,
// on his own part, so it is nobody else's gain or loss.
int player_exp(int cn, int val) {
    return is_hardcore(cn) ? hardcore_exp(val) : val;
}

// In a party everybody rolls for himself, so this is nobody else's gain either.
// Both numbers grow, as 35% more than 1 in 300 is not 1 in 300 again.
void player_odds(int cn, int *num, int *den) {
    long long n = *num, d = *den;

    if (!is_hardcore(cn)) return;
    n *= 100 + HARDCORE_LOOT;
    d *= 100;
    while (n > INT_MAX || d > INT_MAX) n >>= 1, d >>= 1;
    *num = (int)n;
    *den = (int)d;
}

int hardcore_may_join(unsigned long long flags, int level, const struct hardcore_ppd *p) {
    if (!hardcore_on) return HC_OFF;
    if (flags & CF_HARDCORE) return HC_IS;
    if (p->left) return HC_LEFT;
    if ((flags & CF_WARRIOR) && (flags & CF_MAGE)) return HC_SEYAN;
    if (level >= HARDCORE_LEVEL) return HC_TOO_HIGH;

    return HC_MAY;
}

// Leaving must never be a way out of a death that is coming.
int hardcore_may_leave(int in_combat, int on_blue) {
    if (in_combat) return HC_FIGHT;
    if (!on_blue) return HC_PLACE;

    return HC_MAY;
}

int hardcore_answer(struct hardcore_ask *a, const char *word, int now) {
    int want = 0;

    if (!strcasecmp(word, "join")) want = HC_JOIN;
    if (!strcasecmp(word, "leave")) want = HC_LEAVE;

    if (want) {
        a->want = want;
        a->step = 1;
        a->time = now;
        return HC_ASK1;
    }
    if (a->want && now - a->time <= HARDCORE_ASK) {
        if (a->step == 1 && !strcasecmp(word, "yes")) {
            a->step = 2;
            a->time = now;
            return HC_ASK2;
        }
        if (a->step == 2 && !strcasecmp(word, "sure")) return HC_DONE; // the caller clears it
    }
    bzero(a, sizeof(*a)); // any other word takes the question back
    return HC_NOTHING;
}
