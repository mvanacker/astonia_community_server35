/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Shared kill exp, see killshare.h.
 */

#include <strings.h>

#include "server.h"
#include "drdata.h"
#include "death.h"
#include "tool.h"
#include "los.h"
#include "drvlib.h"
#include "party.h"
#include "hardcore.h"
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

// Every rule for members who did no or little damage asks this (party_near()):
// exp, loot, quests, turns of missions, and whether somebody hears that he
// hasn't helped. Without the line of sight somebody could wait safely behind a
// wall, or six could hunt in six rooms and share.
static int near_enough(int dist, int cn, int x, int y) {
    if (dist <= KILLSHARE_RANGE) return 1;
    if (dist > KILLSHARE_PARTY_RANGE) return 0;
    return los_can_see(cn, ch[cn].x, ch[cn].y, x, y, DISTMAX) != 0;
}

int killshare_party_near(int victim, int cn) {
    return near_enough(char_dist(victim, cn), cn, ch[victim].x, ch[victim].y);
}

int killshare_place_near(int x, int y, int cn) {
    return near_enough(map_dist(ch[cn].x, ch[cn].y, x, y), cn, x, y);
}

static int still_here(int victim, struct killshare_hit *h) {
    int cn = h->cn;

    if (!cn || !ch[cn].flags || ch[cn].serial != h->serial) return 0;
    if (!(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & CF_DEAD)) return 0;
    if (ticker - h->tick > KILLSHARE_MEMORY) return 0;
    if (char_dist(victim, cn) > (party_id(cn) ? KILLSHARE_PARTY_RANGE : KILLSHARE_RANGE)) return 0; // he struck it, so he needn't see it now

    return 1;
}

// One player who did damage, or landed the last hit.
struct sharer {
    int cn, dam, party;
    int counts; // did a fair part, or killed it
};

// One party that did damage: how many of its members count as hitters, and
// who gets a share.
struct party_share {
    int ID, own, extra;
    int cnt, cn[PARTY_MAX], score[PARTY_MAX];
};

// Work out who in party ID gets a share. The members who did a fair part of
// the damage do; the others who are near do if the party as a whole did.
static void share_party(struct party_share *p, int victim, struct sharer *s, int cnt, int total) {
    int near[PARTY_MAX], nnear, n, m, dam = 0, hitters = 0, strongest = 0, level;

    for (n = 0; n < cnt; n++) {
        if (s[n].party != p->ID) continue;
        dam += s[n].dam;
        if (s[n].counts) hitters++;
    }
    if (!hitters && !killshare_counts(dam, total)) return;

    for (n = 0; n < cnt; n++) {
        if (s[n].party != p->ID || (hitters && !s[n].counts)) continue;
        if (ch[s[n].cn].level > strongest) strongest = ch[s[n].cn].level;
        if (!s[n].counts || p->cnt == PARTY_MAX) continue;
        p->cn[p->cnt] = s[n].cn;
        p->score[p->cnt++] = kill_score(victim, s[n].cn);
    }

    nnear = party_near(p->ID, victim, near);
    for (n = 0; n < nnear && p->cnt < PARTY_MAX; n++) {
        for (m = 0; m < p->cnt; m++)
            if (p->cn[m] == near[n]) break;
        if (m < p->cnt || !kill_score(victim, near[n])) continue;
        if (!(level = killshare_support_level(ch[victim].level, ch[near[n]].level, strongest))) continue;
        p->cn[p->cnt] = near[n];
        p->score[p->cnt++] = level;
    }

    if (!p->cnt) return;
    p->own = hitters ? hitters : 1; // each a little, together a fair part: they count as one
    p->extra = p->cnt - p->own;
}

// Everybody who had a part in the kill, at most KILLSHARE_SLOTS + 1.
static int sharers(int victim, int killer, struct sharer *s, int *total) {
    struct killshare *ks = get_data(victim, DRD_KILLSHARE, sizeof(struct killshare));
    int n, cnt = 0, killer_in = 0;

    *total = 0;
    for (n = 0; ks && n < KILLSHARE_SLOTS; n++) {
        if (!still_here(victim, &ks->hit[n])) continue;
        s[cnt].cn = ks->hit[n].cn;
        s[cnt].dam = ks->hit[n].dam;
        if (s[cnt].cn == killer) killer_in = 1;
        *total += s[cnt++].dam;
    }
    if (killer && !killer_in && (ch[killer].flags & CF_PLAYER)) {
        s[cnt].cn = killer;
        s[cnt++].dam = 0;
    }

    for (n = 0; n < cnt; n++) {
        s[n].party = party_id(s[n].cn);
        s[n].counts = s[n].cn == killer || killshare_counts(s[n].dam, *total);
    }

    return cnt;
}

// Did he himself do a fair part of the players' damage, or land the last hit?
// Whatever his party and his level: for rewards with rules of their own.
int killshare_helped(int victim, int killer, int cn) {
    struct killshare *ks;
    int n, co, dam = 0, total = 0;

    if (cn == killer) return 1;
    if (!(ks = get_data(victim, DRD_KILLSHARE, sizeof(struct killshare)))) return 0;
    for (n = 0; n < KILLSHARE_SLOTS; n++) {
        co = ks->hit[n].cn;
        if (!co || !(ch[co].flags & CF_PLAYER) || (ch[co].flags & CF_DEAD) || ch[co].serial != ks->hit[n].serial) continue;
        if (ticker - ks->hit[n].tick > KILLSHARE_MEMORY || char_dist(victim, co) > KILLSHARE_PARTY_RANGE) continue;
        total += ks->hit[n].dam;
        if (co == cn) dam = ks->hit[n].dam;
    }
    return dam && killshare_counts(dam, total);
}

// val is his own share already
static void kill_exp(int cn, int val) {
    give_exp_bonus(cn, val); // and there more for a hardcore character, on his own part only
}

// Give the kill exp for victim: shared among the players who did at least
// KILLSHARE_MIN_PERCENT of the players' damage recently and are still near;
// the killer always counts. A party shares what its hitters get among its
// members nearby (killshare_party()). Each share follows the 10-level rule
// for that player (kill_score).
void killshare_award(int victim, int killer) {
    struct sharer s[KILLSHARE_SLOTS + 1];
    struct party_share p[KILLSHARE_SLOTS + 1];
    int n, m, cnt, parties = 0, total, hitters = 0;

    cnt = sharers(victim, killer, s, &total);
    for (n = 0; n < cnt; n++)
        if (!s[n].party && s[n].counts) hitters++;
    for (n = 0; n < cnt; n++) {
        if (!s[n].party) continue;
        for (m = 0; m < parties; m++)
            if (p[m].ID == s[n].party) break;
        if (m < parties) continue;
        bzero(p + m, sizeof(p[m]));
        p[m].ID = s[n].party;
        share_party(p + m, victim, s, cnt, total);
        hitters += p[m].own;
        parties++;
    }

    if (!hitters) { // no player had a part in it: an NPC's kill
        if (killer) kill_exp(killer, kill_score(victim, killer));
        return;
    }

    for (n = 0; n < cnt; n++)
        if (!s[n].party && s[n].counts) kill_exp(s[n].cn, killshare_split(kill_score(victim, s[n].cn), hitters));
    for (m = 0; m < parties; m++)
        for (n = 0; n < p[m].cnt; n++) kill_exp(p[m].cn[n], killshare_party(p[m].score[n], hitters, p[m].own, p[m].extra));
}

// Who finds loot in the body: the killer, and if he is in a party the members
// who get exp for the kill. Like the exp it is the same whoever of them landed
// the last hit. Returns how many, the killer first.
int killshare_looters(int victim, int killer, int who[]) {
    struct sharer s[KILLSHARE_SLOTS + 1];
    struct party_share p;
    int n, cnt, total, looters = 1;

    who[0] = killer;
    bzero(&p, sizeof(p));
    if (!(ch[killer].flags & CF_PLAYER) || !(p.ID = party_id(killer))) return looters;

    cnt = sharers(victim, killer, s, &total);
    share_party(&p, victim, s, cnt, total);
    for (n = 0; n < p.cnt && looters < PARTY_MAX; n++)
        if (p.cn[n] != killer && p.score[n]) who[looters++] = p.cn[n];

    return looters;
}

void killshare_credit(int victim, int killer, void (*credit)(int victim, int cn)) {
    int who[PARTY_MAX], n, cnt;

    if (!killer) return;
    cnt = killshare_looters(victim, killer, who); // before the first credit(): it may teleport somebody
    for (n = 0; n < cnt; n++)
        if (ch[who[n]].flags & CF_PLAYER) credit(victim, who[n]);
}

// The player who did most of the damage to victim, else its killer.
// Without a party a governor's mission counts a monster once, for him:
// nobody can have the killing done by others and take the last hit.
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

// Who of party ID had a part in the kill, for missions: whoever did damage, and
// the members near who help (party_near()). Whatever his level: exp falls off
// for somebody far above the monster, a mission never does.
static int helpers(int ID, int victim, int killer, int who[PARTY_MAX]) {
    struct sharer s[KILLSHARE_SLOTS + 1];
    int near[PARTY_MAX], n, m, nnear, cnt, total, found = 0;

    cnt = sharers(victim, killer, s, &total);
    for (n = 0; n < cnt && found < PARTY_MAX; n++)
        if (s[n].party == ID) who[found++] = s[n].cn;

    nnear = party_near(ID, victim, near);
    for (n = 0; n < nnear && found < PARTY_MAX; n++) {
        for (m = 0; m < found && who[m] != near[n]; m++);
        if (m == found) who[found++] = near[n];
    }

    return found;
}

// Whose governor's mission the kill counts for outside dense pents (there:
// killshare_fighters()): always one player, so a party finishes no more
// missions than its kills are worth. If the one who did most of the damage is
// in a party, its members who had a part in the kill and whose mission wants
// it take turns; the one whose last turn is longest ago is next.
int killshare_mission(int victim, int killer, int (*wants)(int cn, int victim)) {
    int who[PARTY_MAX], n, cnt, ID, best = 0, most = killshare_most(victim, killer);

    if (!(ID = party_id(most))) return most;

    cnt = helpers(ID, victim, killer, who);
    for (n = 0; n < cnt; n++) {
        if (!wants(who[n], victim)) continue;
        if (!best || party_last_turn(who[n]) < party_last_turn(best)) best = who[n];
    }
    if (!best) return most;

    party_take_turn(best);
    return best;
}

int killshare_fighters(int victim, int killer, int who[]) {
    int had[PARTY_MAX], n, cnt, ID, fighters = 1;

    who[0] = killshare_most(victim, killer);
    if (!(ID = party_id(who[0]))) return fighters;

    cnt = helpers(ID, victim, killer, had);
    for (n = 0; n < cnt && fighters < PARTY_MAX; n++)
        if (had[n] != who[0] && party_fights(had[n])) who[fighters++] = had[n];

    return fighters;
}
