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
#include "telemetry.h"
#include "tool.h"
#include "lootshare.h"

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

void lootshare_kill(int cn, int co) {
    int who[PARTY_MAX], n;
    struct kill *k;

    if (!init()) return;
    k = kills + cn;
    k->cnt = 0;
    if (!co || (ch[cn].flags & CF_PLAYER)) return;

    k->serial = ch[cn].serial;
    k->cnt = killshare_looters(cn, co, who);
    for (n = 0; n < k->cnt; n++) {
        k->cn[n] = who[n];
        k->cserial[n] = ch[who[n]].serial;
        k->ID[n] = charID(who[n]);
    }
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
static void roll(int m, const struct loot_table *t, int percent, int ground, int dense) { // dense: level of the demon, 0: none
    int n, in;

    for (n = 0; n < MAXLOOTRAND; n++) {
        if (ground && extra_cnt[m]) return;
        if (!t->item[n] || lootshare_quest(item_template(t->item[n]))) continue;
        if (RANDOM(10000 * 100) < t->prob[n] * percent) give(m, create_item_nr(t->item[n]));
    }
    if (ground && extra_cnt[m]) return;
    if (t->special_prob && RANDOM(t->special_prob) == 0 && RANDOM(100) < percent) {
        if (!dense || !(in = demonkind_special(dense))) in = create_special_item(t->special_str, 5, 10000);
        give(m, in);
    }
    if (dense && RANDOM(100) < percent) give(m, demonkind_armor(dense));
}

int lootshare_die(int cn) {
    struct kill *k;
    struct loot_table t;
    int n, m, in, kind, cnt, percent, ground, part, any, all, source;

    if (!kills || (k = kills + cn)->cnt < 2 || k->serial != ch[cn].serial) return 0;

    ground = (ch[cn].flags & CF_ITEMDEATH) || ((ch[cn].flags & CF_NOBODY) && k->ground == ch[cn].serial);
    if (((ch[cn].flags & CF_NOBODY) && !ground) || // leaves nothing, ever
        ((ch[cn].flags & CF_ITEMDEATH) && (in = ch[cn].item[30]) && !(it[in].flags & IF_TAKE))) { // a pool of blood: there for everybody
        k->cnt = 0;
        return 0;
    }

    if (used_items > MAXITEM / 100 * LOOTSHARE_ITEMS) { // as if the killer were alone
        elog("group loot: %d of %d items in use, no shares", used_items, MAXITEM);
        k->cnt = 0;
        return 0;
    }

    cnt = k->cnt;
    percent = lootshare_percent(cnt);
    char_loot_table(ch[cn].tmp, &t);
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

    // what it might have carried
    source = k->source_serial == ch[cn].serial ? k->source : LOOTSRC_TEMPLATE;
    for (m = 1; m < cnt && source != LOOTSRC_NOTHING; m++) roll(m, &t, percent, ground, source == LOOTSRC_DENSE ? ch[cn].level : 0);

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
