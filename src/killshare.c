/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Shared kill exp, see killshare.h.
 */

#include "server.h"
#include "drdata.h"
#include "death.h"
#include "tool.h"
#include "drvlib.h"
#include "killshare.h"

struct killshare_hit {
    int cn, serial, dam, tick;
};

struct killshare {
    struct killshare_hit hit[KILLSHARE_SLOTS];
};

// Remember damage a player did to a monster.
void killshare_record(int victim, int attacker, int dam) {
    struct killshare *ks;
    int n, slot = -1, oldest = 0;

    if (dam <= 0 || !attacker || !(ch[attacker].flags & CF_PLAYER) || (ch[victim].flags & CF_PLAYER)) return;
    if (!(ks = set_data(victim, DRD_KILLSHARE, sizeof(struct killshare)))) return;

    for (n = 0; n < KILLSHARE_SLOTS; n++) {
        if (ks->hit[n].cn == attacker && ks->hit[n].serial == ch[attacker].serial) {
            slot = n;
            break;
        }
        if (!ks->hit[n].cn && slot == -1) slot = n;
        if (ks->hit[n].tick < ks->hit[oldest].tick) oldest = n;
    }
    if (slot == -1) slot = oldest;

    if (ks->hit[slot].cn != attacker || ks->hit[slot].serial != ch[attacker].serial) {
        ks->hit[slot].cn = attacker;
        ks->hit[slot].serial = ch[attacker].serial;
        ks->hit[slot].dam = 0;
    }
    ks->hit[slot].dam += dam;
    ks->hit[slot].tick = ticker;
}

static int still_here(int victim, struct killshare_hit *h) {
    int cn = h->cn;

    if (!cn || !ch[cn].flags || ch[cn].serial != h->serial) return 0;
    if (!(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_DEAD)) return 0;
    if (ticker - h->tick > KILLSHARE_MEMORY) return 0;
    if (char_dist(victim, cn) > KILLSHARE_RANGE) return 0;

    return 1;
}

// Give the kill exp for victim: shared among the players who did at least
// KILLSHARE_MIN_PERCENT of the players' damage recently and are still near;
// the killer always counts. Each share follows the 10-level rule for that
// player (kill_score).
void killshare_award(int victim, int killer) {
    struct killshare *ks;
    int who[KILLSHARE_SLOTS + 1], n, cnt = 0, total = 0, killer_in = 0;

    ks = get_data(victim, DRD_KILLSHARE, sizeof(struct killshare));

    if (ks) {
        for (n = 0; n < KILLSHARE_SLOTS; n++)
            if (still_here(victim, &ks->hit[n])) total += ks->hit[n].dam;
        for (n = 0; n < KILLSHARE_SLOTS; n++) {
            if (!still_here(victim, &ks->hit[n]) || !killshare_counts(ks->hit[n].dam, total)) continue;
            who[cnt++] = ks->hit[n].cn;
            if (ks->hit[n].cn == killer) killer_in = 1;
        }
    }
    if (killer && !killer_in && ((ch[killer].flags & CF_PLAYER) || !cnt)) who[cnt++] = killer;

    for (n = 0; n < cnt; n++) give_exp_bonus(who[n], killshare_split(kill_score(victim, who[n]), cnt));
}

// The player who did most of the damage to victim, else its killer. A
// governor's mission counts a monster once, for him: nobody can have the
// killing done by others and take the last hit.
int killshare_most(int victim, int killer) {
    struct killshare *ks;
    int n, best = killer, dam = 0;

    if (!(ks = get_data(victim, DRD_KILLSHARE, sizeof(struct killshare)))) return killer;

    for (n = 0; n < KILLSHARE_SLOTS; n++) {
        if (!still_here(victim, &ks->hit[n])) continue;
        if (ks->hit[n].dam > dam || (ks->hit[n].dam == dam && ks->hit[n].cn == killer)) {
            best = ks->hit[n].cn;
            dam = ks->hit[n].dam;
        }
    }
    return best;
}
