/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Group loot (Astonia 4), see lootshare.h.
 */

#include <stdlib.h>
#include <strings.h>

#include "server.h"
#include "log.h"
#include "mem.h"
#include "create.h"
#include "container.h"
#include "demonkind.h"
#include "drvlib.h"
#include "item_id.h"
#include "killshare.h"
#include "lootrule.h"
#include "rareluck.h"
#include "telemetry.h"
#include "tool.h"
#include "lootshare.h"

// bits of struct kill.won; from 0 on: that "ritem" line of the template
#define WON_GEAR (1 << MAXLOOTRAND)
#define WON_ANYSLOT (2 << MAXLOOTRAND)
#define WON_ARMOR (4 << MAXLOOTRAND)

#define MAXBODIES 512 // the newest ones players are told about

// where an item of a monster comes from; not saved, and void once the item
// is another one or belongs to somebody else
struct mark {
    int serial, owner; // of the item, of the monster
    short int kind, tmp;
};

// what is known about a monster besides struct character
struct kill {
    int source, source_serial; // LOOTSRC_*, and its serial if somebody said so
    int ground; // its serial if it drops item[30] instead of leaving a body
    int serial; // its serial once a party killed it
    int cnt; // members with a share, the killer first
    int cn[PARTY_MAX], cserial[PARTY_MAX];
    unsigned int ID[PARTY_MAX];
    int rare; // a player killed it, so these count:
    int won[PARTY_MAX]; // RARE_* each of them finds, as bits
};

static struct mark *marks;
static struct kill *kills;

// the shares of the others between lootshare_die() and lootshare_body(),
// which die_char() calls one after the other
static int extra[PARTY_MAX][CONTAINERSIZE], extra_cnt[PARTY_MAX];
static int gold_made;

static struct {
    int in, serial;
} bodies[MAXBODIES];
static int next_body;

static int init(void) {
    if (!marks) marks = xcalloc(sizeof(struct mark) * MAXITEM, IM_BASE);
    if (!kills) kills = xcalloc(sizeof(struct kill) * MAXCHARS, IM_BASE);
    return marks && kills;
}

void loot_mark(int in, int cn, int kind, int tmp) {
    if (in < 1 || in >= MAXITEM || !init()) return;

    marks[in].serial = it[in].serial;
    marks[in].owner = ch[cn].serial;
    marks[in].kind = kind;
    marks[in].tmp = tmp;
}

void loot_source(int cn, int source) {
    if (!init()) return;
    kills[cn].source = source;
    kills[cn].source_serial = ch[cn].serial;
}

static int kind_of(int in, int cn) {
    if (marks[in].serial != it[in].serial || marks[in].owner != ch[cn].serial) return LOOT_NONE;
    return marks[in].kind;
}

void loot_on_ground(int cn) {
    if (!(ch[cn].flags & CF_NOBODY)) return;

    if (init()) kills[cn].ground = ch[cn].serial;
    if (ch[cn].item[30]) {
        ch[cn].flags &= ~(CF_NOBODY);
        ch[cn].flags |= CF_ITEMDEATH;
    }
}

int lootshare_percent(int members) {
    static const int percent[PARTY_MAX] = LOOTSHARE_PERCENT;

    return percent[max(1, min(members, PARTY_MAX)) - 1];
}

int lootshare_quest(const struct item *in) {
    int n;

    if (in->ID && in->ID != IID_ALCHEMY_INGREDIENT && in->ID != IID_GENERIC_SPECIAL) return 1; // keys, skulls, crystals
    if (!(in->flags & IF_QUEST)) return 0;
    for (n = 0; n < MAXMOD; n++)
        if (in->mod_value[n]) return 0; // the Ring of Light is called one only so that it can't be sold

    return 1;
}

int lootshare_whole(const struct item *in) {
    if (in->ID == IID_AREA15_HEAD) return 0; // swamp beast heads: Kelly pays gold for any number
    if (in->flags & IF_LABITEM) return 1;
    if (IDR_ONECARRY(in->driver)) return 1; // palace bomb and cap, clan jewel
    return in->ID == IID_ALCHEMY_INGREDIENT || lootshare_quest(in);
}

static int source_of(int cn) { return kills[cn].source_serial == ch[cn].serial ? kills[cn].source : LOOTSRC_TEMPLATE; }

// A party finds more demons in dense pents (PARTY_MORE), so there it wins as little by sharing as with the exp: 25% a member.
static int percent_of(int cn, int members) {
    if (source_of(cn) == LOOTSRC_TEMPLATE || members < 2) return lootshare_percent(members);
    return (100 + KILLSHARE_BONUS * (members - 1) + members / 2) / members;
}

// Does it drop things on the ground instead of leaving a body?
static int on_ground(int cn, const struct kill *k) {
    return (ch[cn].flags & CF_ITEMDEATH) || ((ch[cn].flags & CF_NOBODY) && k->ground == ch[cn].serial);
}

// Is there anything to find when it is dead?
static int leaves(int cn, const struct kill *k) {
    int in;

    if ((ch[cn].flags & CF_NOBODY) && !on_ground(cn, k)) return 0; // nothing, ever
    return !(ch[cn].flags & CF_ITEMDEATH) || !(in = ch[cn].item[30]) || (it[in].flags & IF_TAKE); // else a pool of blood: there for everybody
}

// A "ritem" that is gear with a stat (the Ring of Light)
static int rare_rolled(int tmp) {
    const struct item *in = item_template(tmp);
    int n;

    if (lootshare_quest(in)) return 0;
    for (n = 0; n < MAXMOD; n++)
        if (in->mod_value[n]) return 1;
    return 0;
}

// Is this one of the things players' own luck decides about?
static int is_rare(int in, int cn) {
    int kind = kind_of(in, cn);

    return kind == LOOT_RARE || (kind == LOOT_ROLLED && rare_rolled(marks[in].tmp));
}

// What member m wins of the rare things cn may drop: every roll at the
// template's chance, times his percentage in a party.
static int rare_wins(int cn, const struct kill *k, int m) {
    int n, den, in, won = 0, level = ch[cn].level, co = k->cn[m], percent = percent_of(cn, k->cnt), source = source_of(cn);
    struct loot_table t;

    if (source == LOOTSRC_NOTHING) return 0;
    if (on_ground(cn, k) && (in = ch[cn].item[30]) && !is_rare(in, cn)) return 0; // one thing at most, and it has one

    char_loot_table(ch[cn].tmp, &t);
    for (n = 0; n < MAXLOOTRAND; n++)
        if (t.item[n] && rare_rolled(t.item[n]) && rare_roll(co, RARE_ROLLED, t.prob[n] * percent, 10000 * 100)) won |= 1 << n;

    den = 100 * LOOT_GEAR * t.special_prob;
    if (source == LOOTSRC_DENSE) {
        if (rare_roll(co, RARE_GEAR, percent * (DENSE_ANYSLOT - 1), den * DENSE_ANYSLOT)) won |= WON_GEAR;
        if (rare_roll(co, RARE_ANYSLOT + demonkind_tier(level) - 1, percent, den * DENSE_ANYSLOT)) won |= WON_ANYSLOT;
        if (rare_roll(co, RARE_ARMOR + demonkind_gear(level) - 1, percent, 100 * DENSE_GEAR)) won |= WON_ARMOR;
    } else if (rare_roll(co, RARE_GEAR, percent, den)) won |= WON_GEAR;

    return won;
}

void lootshare_kill(int cn, int co) {
    int who[PARTY_MAX], n;
    struct kill *k;

    if (!init()) return;
    k = kills + cn;
    k->cnt = k->rare = 0;
    if (!co || (ch[cn].flags & CF_PLAYER)) return;

    k->serial = ch[cn].serial;
    k->cnt = killshare_looters(cn, co, who);
    for (n = 0; n < k->cnt; n++) {
        k->cn[n] = who[n];
        k->cserial[n] = ch[who[n]].serial;
        k->ID[n] = charID(who[n]);
    }

    if (k->cnt > 1 && used_items > MAXITEM / 100 * LOOTSHARE_ITEMS) { // as if the killer were alone
        elog("group loot: %d of %d items in use, no shares", used_items, MAXITEM);
        k->cnt = 1;
    }
    if (!(ch[co].flags & CF_PLAYER) || !leaves(cn, k)) return;

    // now, while they are all here: a roll made without the player's luck
    // because he just left would be one he could choose
    k->rare = 1;
    for (n = 0; n < k->cnt; n++) k->won[n] = rare_wins(cn, k, n);
}

// Put in into the share of member m, or do away with it
static void give(int m, int in) {
    if (!in) return;
    if (extra_cnt[m] < CONTAINERSIZE) extra[m][extra_cnt[m]++] = in;
    else free_item(in);
}

static int is_ore(int in) { return it[in].driver == IDR_ENHANCE && *(unsigned int *)(it[in].drdata + 1); }

// Silver and gold ore is as good as money
static void less_ore(int in, int percent) {
    unsigned int *amount = (unsigned int *)(it[in].drdata + 1), old = *amount;

    if (!is_ore(in)) return;

    *amount = max(1, old * percent / 100);
    it[in].value = it[in].value / old * *amount;
    snprintf(it[in].description, sizeof(it[in].description), "%s units of %s.", bignumber(*amount), it[in].name);
}

// May member m have one like in? No second one of what can be carried once.
static int wants(const struct kill *k, int m, int in) {
    int cn = k->cn[m];

    if (!ch[cn].flags || ch[cn].serial != k->cserial[m]) return 1; // went off a moment ago
    return can_carry(cn, in, 1);
}

// The rolls of a template for member m, one item at most if it lies on the ground.
// level: of who had it
static void roll(int m, const struct loot_table *t, int percent, int ground, int level) {
    int n, in;

    for (n = 0; n < MAXLOOTRAND; n++) {
        if (ground && extra_cnt[m]) return;
        if (!t->item[n] || lootshare_quest(item_template(t->item[n])) || rare_rolled(t->item[n])) continue;
        if (RANDOM(10000 * 100) >= t->prob[n] * percent) continue;
        if ((in = create_item_nr(t->item[n]))) stone_from(in, level);
        give(m, in);
    }
    if (ground && extra_cnt[m]) return;
    if (t->special_prob && RANDOM(t->special_prob) == 0 && RANDOM(LOOT_GEAR) && RANDOM(100) < percent) give(m, create_special_potion(t->special_str));
}

// Make thing number n of what member m won, 0: there are no more.
static int make_rare(int cn, const struct kill *k, int m, const struct loot_table *t, int *n) {
    static const char *const what[] = {"gear", "anyslot", "armor"};
    int in, level = ch[cn].level;

    for (; *n < MAXLOOTRAND + 3; (*n)++) {
        if (!(k->won[m] & (1 << *n))) continue;
        if (*n < MAXLOOTRAND) in = create_item_nr(t->item[*n]);
        else if (1 << *n == WON_GEAR) in = create_special_item(t->special_str, 1, 10000, level);
        else if (1 << *n == WON_ANYSLOT) in = demonkind_anyslot(level);
        else in = demonkind_piece(level);
        if (!in) continue;
        tel("raredrop", "id=%d what=%s monster=%d members=%d item=\"%s\"", k->ID[m] & 0x7fffffff, *n < MAXLOOTRAND ? "rolled" : what[*n - MAXLOOTRAND], level, k->cnt, it[in].name);
        (*n)++;
        return in;
    }
    return 0;
}

// What the killer won goes to what the monster carries.
static void killer_wins(int cn, const struct kill *k, const struct loot_table *t, int ground) {
    int in, slot, n = 0;

    while ((in = make_rare(cn, k, 0, t, &n))) {
        for (slot = 30; slot < INVENTORYSIZE && ch[cn].item[slot]; slot++);
        if (slot == INVENTORYSIZE || (ground && slot > 30)) {
            free_item(in);
            continue;
        }
        ch[cn].item[slot] = in;
        it[in].carried = cn;
    }
}

int lootshare_die(int cn) {
    struct kill *k;
    struct loot_table t;
    int n, m, in, kind, cnt, percent, ground, part, any, all, source, made;

    if (!kills || (k = kills + cn)->cnt < 1 || k->serial != ch[cn].serial) return 0;

    if (!k->rare || !leaves(cn, k)) {
        k->cnt = 0;
        return 0;
    }

    ground = on_ground(cn, k);
    cnt = k->cnt;
    percent = percent_of(cn, cnt);
    char_loot_table(ch[cn].tmp, &t);

    // the rare things it was made with don't count: everybody had his own roll
    for (n = 30; n < INVENTORYSIZE; n++) {
        if (!(in = ch[cn].item[n]) || !is_rare(in, cn)) continue;
        free_item(in);
        ch[cn].item[n] = 0;
    }

    if (cnt < 2) { // alone: nothing else changes
        killer_wins(cn, k, &t, ground);
        k->cnt = 0;
        if (ground) {
            ch[cn].flags &= ~(CF_NOBODY | CF_ITEMDEATH);
            ch[cn].flags |= ch[cn].item[30] ? CF_ITEMDEATH : CF_NOBODY;
        }
        return 0;
    }

    bzero(extra_cnt, sizeof(extra_cnt));
    gold_made = 0;

    if (ground) { // everything else it carries is lost, as in die_char()
        for (n = 0; n < INVENTORYSIZE; n++) {
            if (n == 30 || !(in = ch[cn].item[n])) continue;
            free_item(in);
            ch[cn].item[n] = 0;
        }
        if ((in = ch[cn].citem)) free_item(in);
        ch[cn].citem = 0;
        ch[cn].gold = 0;
    }

    // what it carries: the killer's share. What everybody needs is copied for the others, what every
    // monster of the kind carries (its gear above all) is rolled for each, or a party would sell it all
    for (n = 0; n < INVENTORYSIZE; n++) {
        if ((n > 11 && n < 30) || !(in = ch[cn].item[n])) continue;

        kind = kind_of(in, cn);
        all = (kind == LOOT_FIXED && (is_ore(in) || lootshare_whole(it + in))) || (kind == LOOT_ROLLED && lootshare_quest(it + in));
        if (all) less_ore(in, percent);
        for (m = 1; m < cnt && (all || kind == LOOT_FIXED); m++) {
            if (!all && RANDOM(100) >= percent) continue;
            if (wants(k, m, in)) give(m, marks[in].tmp && !is_ore(in) ? create_item_nr(marks[in].tmp) : copy_item(in));
        }
        if (all) continue;
        if (kind != LOOT_NONE && RANDOM(100) >= percent) {
            free_item(in);
            ch[cn].item[n] = 0;
        }
    }

    // what they won, and what it might have carried
    killer_wins(cn, k, &t, ground);
    source = source_of(cn);
    for (m = 1; m < cnt && source != LOOTSRC_NOTHING; m++) {
        made = 0;
        while ((in = make_rare(cn, k, m, &t, &made)))
            if (ground && extra_cnt[m]) free_item(in);
            else give(m, in);
        roll(m, &t, percent, ground, ch[cn].level);
    }

    if (ch[cn].gold) {
        part = max(1, (long long)ch[cn].gold * percent / 100);
        gold_made = part * cnt - ch[cn].gold;
        for (m = 1; m < cnt; m++) give(m, create_money_item(part));
        ch[cn].gold = part;
    }

    if (!ground) return 0;

    for (m = 1, any = ch[cn].item[30]; m < cnt; m++) any |= extra_cnt[m];
    ch[cn].flags &= ~(CF_NOBODY | CF_ITEMDEATH);
    if (any) return 1;
    ch[cn].flags |= CF_NOBODY;
    k->cnt = 0;
    return 0;
}

void lootshare_body(int in, int cn) {
    struct kill *k;
    int n, m, ct, made = 0;
    unsigned int worth = 0;

    if (!kills || (k = kills + cn)->cnt < 2 || k->serial != ch[cn].serial) return;

    if (in) con[it[in].content].killer = k->ID[0]; // the killer may be gone by now, and his number another's
    for (m = 1; m < k->cnt; m++) {
        ct = in ? add_item_share(in, k->ID[m]) : 0;
        for (n = 0; n < extra_cnt[m]; n++) {
            if (!ct || !add_item_container(ct, extra[m][n], -1)) {
                free_item(extra[m][n]);
                continue;
            }
            if (it[extra[m][n]].flags & IF_MONEY) continue;
            made++;
            worth += it[extra[m][n]].value;
        }
        extra_cnt[m] = 0;
    }
    if (in) {
        if (made || gold_made) tel("grouploot", "id=%d class=%d lvl=%d members=%d items=%d worth=%u gold=%d", k->ID[0] & 0x7fffffff, ch[cn].class, ch[cn].level, k->cnt, made, worth, gold_made);
        bodies[next_body].in = in;
        bodies[next_body].serial = it[in].serial;
        next_body = (next_body + 1) % MAXBODIES;
    }
    k->cnt = 0;
}

int lootshare_near(int cn, int dist, int trash, struct lootshare_view *list, int max) {
    int b, n, in, ct, state, cnt = 0;

    for (b = 0; b < MAXBODIES && cnt < max; b++) {
        if (!(in = bodies[b].in)) continue;
        if (!it[in].flags || it[in].serial != bodies[b].serial) { // decayed
            bodies[b].in = 0;
            continue;
        }
        if (!it[in].x || abs(it[in].x - ch[cn].x) > dist || abs(it[in].y - ch[cn].y) > dist || !(ct = container_for(cn, in))) continue;

        for (n = 0, state = LOOTSHARE_EMPTY; n < CONTAINERSIZE && state != LOOTSHARE_LOOT; n++)
            if (con[ct].item[n]) state = loot_trash(it + con[ct].item[n]) & trash ? LOOTSHARE_TRASH : LOOTSHARE_LOOT;
        list[cnt].in = in;
        list[cnt++].state = state;
    }
    return cnt;
}
