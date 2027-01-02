/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Rules and data of the stash, see stashrule.h.
 */

#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "mem.h"
#include "depot.h"
#include "item_id.h"
#include "stashrule.h"

// The old depots are read as raw memory: never change these, see docs/stash.md
_Static_assert(MAXDEPOT == 120 && offsetof(struct depot_ppd, itm) == 64, "3.5's account depots have 120 places after 64 bytes");
_Static_assert(STASH_TABS <= 64, "stash.changed has a bit for each tab");
_Static_assert(MAXDEPOT == STASH_OLD_TABS * STASH_SIZE && STASH_OLD_TABS <= STASH_FREE, "an old depot fits into the first tabs, and older clients see them");
_Static_assert(STASH_TABS < STASH_ANY && STASH_SIZE < STASH_ANY, "tabs and places are sent as a byte");

int stash_accepts(const struct item *in) {
    if (in->flags & (IF_NODEPOT | IF_QUEST | IF_BONDTAKE)) return STASH_NO_ITEM;
    if (in->flags & IF_MONEY) return STASH_IS_MONEY;
    return STASH_YES;
}

int stash_usable(const struct stash *st) {
    return min(STASH_TABS, STASH_FREE + max(0, st->bought));
}

int stash_used(const struct stash_tab *tab) {
    int n, cnt = 0;

    if (tab)
        for (n = 0; n < STASH_SIZE; n++) cnt += tab->itm[n].flags != 0;
    return cnt;
}

int stash_shown(const struct stash *st) {
    int n;

    for (n = STASH_TABS; n > stash_usable(st) && !stash_used(st->tab[n - 1]); n--);
    return n;
}

struct stash_tab *stash_tab(struct stash *st, int n) {
    if (n < 0 || n >= STASH_TABS) return NULL;
    if (!st->tab[n]) st->tab[n] = xcalloc(sizeof(struct stash_tab), IM_DATABASE);
    return st->tab[n];
}

int stash_room(const struct stash *st, int first, int last, int *tab, int *place) {
    int t, n;

    for (t = first; t <= last; t++) {
        for (n = 0; n < STASH_SIZE; n++) {
            if (st->tab[t] && st->tab[t]->itm[n].flags) continue;
            *tab = t;
            *place = n;
            return 1;
        }
    }
    return 0;
}

unsigned int stash_number(const struct item *in) {
    unsigned int nr;

    if (!in->flags) return 0;
    nr = crc32(0, (const unsigned char *)in, sizeof(*in));
    return nr ? nr : 1;
}

void stash_set(struct stash_tab *tab, int place, const struct item *in) {
    struct item *to = tab->itm + place;

    if (in) {
        *to = *in;
        to->x = to->y = to->carried = to->contained = 0;
        to->next = NULL;
    } else memset(to, 0, sizeof(*to));
    tab->nr[place] = stash_number(to);
}

static int item_cmp(const void *a, const void *b) {
    int qual_a, qual_b;

    if (!((struct item *)(a))->flags && !((struct item *)(b))->flags) return 0;
    if (!((struct item *)(a))->flags) return 1;
    if (!((struct item *)(b))->flags) return -1;

    if (((struct item *)(b))->value < ((struct item *)(a))->value) return -1;
    if (((struct item *)(b))->value > ((struct item *)(a))->value) return 1;

    if (((struct item *)(a))->ID == IID_ALCHEMY_INGREDIENT &&
        ((struct item *)(b))->ID == IID_ALCHEMY_INGREDIENT &&
        ((struct item *)(a))->complexity > 0 &&
        ((struct item *)(b))->complexity > 0) {
        qual_a = ((struct item *)(a))->quality * 100 / ((struct item *)(a))->complexity;
        qual_b = ((struct item *)(b))->quality * 100 / ((struct item *)(b))->complexity;

        if (qual_b < qual_a) return -1;
        if (qual_b > qual_a) return 1;
    }

    if (((struct item *)(b))->sprite < ((struct item *)(a))->sprite) return -1;
    if (((struct item *)(b))->sprite > ((struct item *)(a))->sprite) return 1;

    return strncmp(((struct item *)(a))->name, ((struct item *)(b))->name, 35);
}

void stash_sort(struct stash_tab *tab) {
    int n;

    qsort(tab->itm, STASH_SIZE, sizeof(tab->itm[0]), item_cmp);
    for (n = 0; n < STASH_SIZE; n++) tab->nr[n] = stash_number(tab->itm + n);
}

void stash_name(char *to, const char *from, int len) {
    int n, cnt = 0;

    for (n = 0; n < len && from[n] && cnt < STASH_NAME; n++) {
        unsigned char c = from[n];

        if (c < ' ' || (c >= 127 && c < 161) || c == 176) continue; // 176 starts a colour code
        if (c == ' ' && !cnt) continue;
        to[cnt++] = c;
    }
    while (cnt && to[cnt - 1] == ' ') cnt--;
    to[cnt] = 0;
}

int stash_from_depot(struct stash *st, const struct depot_ppd *old) {
    struct stash_tab *to;
    int n, tab, place, left = 0;

    for (n = 0; n < MAXDEPOT; n++) {
        if (!old->itm[n].flags) continue;
        tab = n / STASH_SIZE; // everything stays where it was, if it can
        place = n % STASH_SIZE;
        if (st->tab[tab] && st->tab[tab]->itm[place].flags && !stash_room(st, 0, STASH_TABS - 1, &tab, &place)) {
            left++;
            continue;
        }
        if (!(to = stash_tab(st, tab))) {
            left++;
            continue;
        }
        stash_set(to, place, old->itm + n);
        st->changed |= 1ull << tab;
    }
    st->gold = min((long long)st->gold + max(0, old->gold), INT_MAX);
    st->tokens += old->payment_tokens;
    st->graves += old->grave_items;
    st->head = 1;
    return left;
}

void stash_free(struct stash *st) {
    int n;

    if (!st) return;
    for (n = 0; n < STASH_TABS; n++)
        if (st->tab[n]) xfree(st->tab[n]);
    xfree(st);
}
