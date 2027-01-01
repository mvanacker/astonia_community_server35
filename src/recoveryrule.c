/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Item recovery rules (Astonia 4), see recoveryrule.h.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "drvlib.h"
#include "lootrule.h"
#include "save.h"
#include "recoveryrule.h"

_Static_assert(SAVE_ITEM_SIZE == 252 && RECOVERY_FORMAT == 1, "struct item changed: the save migration must convert the items in DRD_RECOVERY_PPD, too (docs/saves.md). Then raise RECOVERY_FORMAT and correct this line");

#define WORTH_MAX 2000000000
#define RECOVERY_SKILLORB (10000 * 100) // what an orb of one skill counts as: its price is low so that nobody sells it

// The orb strength that went into an item, in silver: the arithmetic of
// _get_complexity_cost() (tool.c), at the 10 silver a point is priced at.
static long long enhancement(const struct item *in) {
    long long cost = 0;
    int n, v, cnt = 0;

    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_index[n] < 0 || (v = in->mod_value[n]) < 1) continue;
        switch (in->mod_index[n]) {
        case V_WEAPON:
        case V_ARMOR:
        case V_SPEED:
        case V_DEMON:
        case V_COLD:
        case V_LIGHT:
            break;
        default:
            cost += v * (v + 1) * 125;
            cnt++;
        }
    }
    if (cnt >= 2) cost *= 2;
    if (cnt >= 3) cost *= 2;

    return cost * 10;
}

int recovery_worth(const struct item *in) {
    long long worth = in->value;

    // Enhancements count on top of a price that may hold them already: what
    // was enhanced can't be bought again, what is merely expensive can. The
    // level needed puts the better of two similar things first.
    if (in->driver == IDR_SKILLORB) worth += RECOVERY_SKILLORB;
    if (in->flags & IF_WEAR) worth += 2 * enhancement(in) + in->min_level * 100;

    return worth > WORTH_MAX ? WORTH_MAX : (int)worth;
}

int recovery_keeps(const struct item *in) {
    int trash;

    if (!(in->flags & IF_TAKE) || in->content) return 0;
    if (in->flags & (IF_QUEST | IF_LABITEM | IF_MONEY | IF_VOID | IF_PLAYERBODY)) return 0; // whoever gave a quest item gives it again
    if (IDR_DONTSAVE(in->driver) || IDR_ISSPELL(in->driver) || IDR_ONECARRY(in->driver)) return 0;

    // empty flasks and the like, and plain iron and steel
    trash = loot_trash(in);
    if (trash & (LOOT_FLASKS | LOOT_JUNK)) return 0;
    if ((trash & LOOT_LOWGEAR) && (trash & LOOT_NOSTATS)) return 0;

    return 1;
}

void recovery_expire(struct recovery_ppd *ppd, int now) {
    int n;

    for (n = 0; n < RECOVERY_MAX; n++)
        if (ppd->slot[n].id && now - ppd->slot[n].time >= RECOVERY_KEEP) memset(ppd->slot + n, 0, sizeof(ppd->slot[n]));
}

// Is a the better one to keep and to list first? Of equals the newer one.
static int better(const struct recovery_item *a, const struct recovery_item *b) {
    if (a->worth != b->worth) return a->worth > b->worth;
    return a->id > b->id;
}

int recovery_add(struct recovery_ppd *ppd, const struct item *in, int paid, int now) {
    struct recovery_item new, *worst = NULL;
    int n;

    if (!recovery_keeps(in)) return 0;
    recovery_expire(ppd, now);

    memset(&new, 0, sizeof(new));
    new.id = ppd->last_id + 1;
    new.time = now;
    new.worth = recovery_worth(in);
    new.paid = paid;
    new.item = *in;
    new.item.x = new.item.y = new.item.carried = new.item.contained = 0;
    new.item.serial = 0;
    new.item.next = NULL;

    for (n = 0; n < RECOVERY_MAX; n++) {
        if (!ppd->slot[n].id) {
            worst = ppd->slot + n;
            break;
        }
        if (!worst || better(worst, ppd->slot + n)) worst = ppd->slot + n;
    }
    if (worst->id && !better(&new, worst)) return 0;

    ppd->last_id++;
    *worst = new;
    return 1;
}

int recovery_list(const struct recovery_ppd *ppd, int *slots) {
    int n, m, cnt = 0;

    for (n = 0; n < RECOVERY_MAX; n++) {
        if (!ppd->slot[n].id) continue;
        for (m = cnt++; m > 0 && better(ppd->slot + n, ppd->slot + slots[m - 1]); m--) slots[m] = slots[m - 1];
        slots[m] = n;
    }
    return cnt;
}

int recovery_wait(const struct recovery_ppd *ppd, int now) {
    if (!ppd->last_use || now - ppd->last_use >= RECOVERY_PAUSE) return 0;
    return RECOVERY_PAUSE - (now - ppd->last_use);
}

int recovery_check(const struct recovery_ppd *ppd, const int *ids, int cnt, int room, int gold, int now, int *slots, int *price) {
    int i, j, n;

    *price = 0;
    if (cnt < 1) return RECOVERY_NOTHING;
    if (recovery_wait(ppd, now)) return RECOVERY_WAIT;
    if (cnt > RECOVERY_PER_USE) return RECOVERY_TOOMANY;

    for (i = 0; i < cnt; i++) {
        for (n = 0; n < RECOVERY_MAX; n++)
            if (ids[i] && ppd->slot[n].id == ids[i]) break;
        if (n == RECOVERY_MAX || now - ppd->slot[n].time >= RECOVERY_KEEP) return RECOVERY_GONE;
        for (j = 0; j < i; j++)
            if (slots[j] == n) return RECOVERY_GONE; // named twice, but there is only one
        slots[i] = n;
        *price += ppd->slot[n].paid;
    }
    if (cnt > room) return RECOVERY_NOROOM;
    if (*price > gold) return RECOVERY_NOGOLD;

    return RECOVERY_OK;
}

void recovery_done(struct recovery_ppd *ppd, const int *slots, int cnt, int now) {
    int i;

    for (i = 0; i < cnt; i++) memset(ppd->slot + slots[i], 0, sizeof(ppd->slot[0]));
    ppd->last_use = now;
}

int recovery_parse(const char *text, int max, int *places) {
    char seen[RECOVERY_MAX + 1] = {0}, *end;
    long from, to;
    int cnt = 0;

    if (max > RECOVERY_MAX) max = RECOVERY_MAX;
    while (isspace((unsigned char)*text)) text++;

    if (!strncasecmp(text, "all", 3)) {
        for (text += 3; isspace((unsigned char)*text); text++);
        if (*text) return -1;
        for (cnt = 0; cnt < max; cnt++) places[cnt] = cnt;
        return cnt;
    }

    while (*text) {
        if (!isdigit((unsigned char)*text)) return -1;
        from = to = strtol(text, &end, 10);
        if (*end == '-') {
            text = end + 1;
            if (!isdigit((unsigned char)*text)) return -1;
            to = strtol(text, &end, 10);
        }
        if (from < 1 || to < from || to > max) return -1;
        for (; from <= to; from++) {
            if (seen[from]) continue;
            seen[from] = 1;
            places[cnt++] = from - 1;
        }
        for (text = end; isspace((unsigned char)*text) || *text == ','; text++);
    }
    return cnt;
}
