/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Trade between two players (Astonia 4), see traderule.h and docs/trade.md.
 */

#include <string.h>

#include "server.h"
#include "traderule.h"

void trade_begin(struct trade *t, int now) {
    memset(t, 0, sizeof(*t));
    t->stage = TRADE_OFFER;
    t->rev = 1;
    t->locked = now;
}

const char *trade_item_refused(const struct item *in) {
    if (!(in->flags & IF_USED) || (in->flags & IF_VOID) || !in->name[0]) return "The %s can't be traded.";
    if (in->flags & IF_MONEY) return "Gold has a field of its own, the %s can't be offered.";
    if (in->armory) return "The %s belongs to your clan's armory.";
    if (in->flags & IF_BONDACCOUNT) return "The %s is bound to your account and can't be traded.";
    if (in->flags & (IF_BONDTAKE | IF_BONDWEAR)) return "The %s is bound to you and can't be traded.";
    if (in->flags & IF_QUEST) return "The %s is a quest item and can't be traded.";
    if (in->flags & IF_LABITEM) return "The %s belongs in the labyrinth and can't be traded.";
    if (in->flags & IF_NODROP) return "The %s can't be given away.";
    if (!(in->flags & IF_TAKE) || in->content) return "The %s can't be traded.";
    return NULL;
}

void trade_item_copy(struct item *to, const struct item *in) {
    memcpy(to, in, sizeof(*to));
    to->flags &= ~IF_FORCEUPDATE;
    to->next = NULL;
}

int trade_item_same(const struct item *copy, const struct item *in) {
    struct item now;

    trade_item_copy(&now, in);
    return !memcmp(copy, &now, sizeof(now));
}

// Something on offer is different now. less: the other gets less than he was shown, or something else
static void changed(struct trade *t, int side, int less, int now) {
    t->side[0].ok = t->side[1].ok = 0;
    t->stage = TRADE_OFFER;
    t->locked = now + TRADE_LOCK;
    t->rev++;
    if (less) t->side[side].took_back = 1;
    if (t->shown) t->side[side].changed = 1;
}

static int find_slot(const struct trade_side *s, int slot) {
    int n;

    for (n = 0; n < TRADE_PLACES; n++)
        if (s->place[n].in && s->place[n].slot == slot) return n;
    return -1;
}

int trade_find(const struct trade *t, int side, int in) {
    int n;

    for (n = 0; n < TRADE_PLACES; n++)
        if (in && t->side[side].place[n].in == in) return n;
    return -1;
}

int trade_put(struct trade *t, int side, int slot, int in, const struct item *item, int now) {
    struct trade_side *s = t->side + side;
    int n;

    if (t->stage != TRADE_OFFER) return TRADE_NOT_NOW;
    if (find_slot(s, slot) >= 0 || trade_find(t, side, in) >= 0) return TRADE_NOTHING;
    for (n = 0; n < TRADE_PLACES && s->place[n].in; n++);
    if (n == TRADE_PLACES) return TRADE_FULL;

    s->place[n].in = in;
    s->place[n].slot = slot;
    s->place[n].marked = now + TRADE_MARK;
    trade_item_copy(&s->place[n].copy, item);
    changed(t, side, 0, now);
    return TRADE_DONE;
}

static void clear(struct trade *t, int side, int place, int now) {
    struct trade_place *p = t->side[side].place + place;

    memset(p, 0, sizeof(*p));
    p->marked = now + TRADE_MARK;
    changed(t, side, 1, now);
}

int trade_take(struct trade *t, int side, int slot, int now) {
    int n;

    if (t->stage != TRADE_OFFER) return TRADE_NOT_NOW;
    if ((n = find_slot(t->side + side, slot)) < 0) return TRADE_NOTHING;
    clear(t, side, n, now);
    return TRADE_DONE;
}

static void set_gold(struct trade *t, int side, unsigned int amount, int now) {
    struct trade_side *s = t->side + side;
    int less = amount < s->gold;

    s->gold = amount;
    s->gold_marked = now + TRADE_MARK;
    changed(t, side, less, now);
}

int trade_gold(struct trade *t, int side, unsigned int amount, unsigned int purse, int now) {
    if (t->stage != TRADE_OFFER) return TRADE_NOT_NOW;
    if (amount == t->side[side].gold) return TRADE_NOTHING;
    if (amount > purse || amount > TRADE_MAXGOLD) return TRADE_TOO_MUCH;
    set_gold(t, side, amount, now);
    return TRADE_DONE;
}

int trade_look(struct trade *t, int side, int place, int in, const struct item *item, int now) {
    struct trade_place *p = t->side[side].place + place;

    if (!p->in) return 0;
    if (in == p->in && trade_item_same(&p->copy, item)) return 0;
    if (in != p->in || item->serial != p->copy.serial || trade_item_refused(item)) {
        clear(t, side, place, now);
        return 1;
    }
    trade_item_copy(&p->copy, item); // the same one, but it isn't what it was
    p->marked = now + TRADE_MARK;
    changed(t, side, 1, now);
    return 1;
}

int trade_look_gold(struct trade *t, int side, unsigned int purse, int now) {
    if (t->side[side].gold <= purse) return 0;
    set_gold(t, side, purse, now);
    return 1;
}

int trade_count(const struct trade *t, int side) {
    int n, cnt;

    for (n = cnt = 0; n < TRADE_PLACES; n++)
        if (t->side[side].place[n].in) cnt++;
    return cnt;
}

int trade_empty(const struct trade *t, int side) {
    return !t->side[side].gold && !trade_count(t, side);
}

int trade_may(const struct trade *t, int side, int stage, unsigned int rev, int now) {
    if (t->stage != stage || t->rev != rev || now < t->locked || t->side[side].ok) return 0;
    return !trade_empty(t, 0) || !trade_empty(t, 1);
}

int trade_yes(struct trade *t, int side, int now) {
    t->side[side].ok = 1;
    if (!t->side[!side].ok) return 0;
    if (t->stage == TRADE_OFFER) {
        t->stage = TRADE_SURE;
        t->side[0].ok = t->side[1].ok = 0;
        t->locked = now + TRADE_LOCK;
        t->rev++;
        t->shown = 1;
    }
    return 1;
}

void trade_back(struct trade *t, int now) {
    if (t->stage != TRADE_SURE) return;
    t->stage = TRADE_OFFER;
    t->side[0].ok = t->side[1].ok = 0;
    t->side[0].changed = t->side[1].changed = 0; // from now on
    t->locked = now + TRADE_LOCK;
    t->rev++;
}

int trade_flags(const struct trade *t, int side) {
    const struct trade_side *other = t->side + !side;
    int flags = 0;

    if (trade_empty(t, !side)) flags |= TRADE_F_GETS_NOTHING;
    if (trade_empty(t, side)) flags |= TRADE_F_GIVES_NOTHING;
    if (other->took_back) flags |= TRADE_F_TOOK_BACK;
    if (other->changed) flags |= TRADE_F_CHANGED;
    return flags;
}

int trade_room(int spare, int gives, int gets) {
    return spare + gives >= gets;
}

int trade_gold_fits(unsigned int purse, unsigned int gives, unsigned int gets) {
    return gives <= purse && (gets <= gives || (purse - gives <= TRADE_MAXGOLD && gets <= TRADE_MAXGOLD - (purse - gives)));
}
