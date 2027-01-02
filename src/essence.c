/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Demon Essence (Astonia 4), see essence.h.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "create.h"
#include "database.h"
#include "drvlib.h"
#include "item_id.h"
#include "log.h"
#include "map.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "trade.h"
#include "essence.h"

#define ESSENCE_VALUE 1000 // of one, in silver

int essence_in(int in) {
    unsigned int n;

    if (in < 1 || in >= MAXITEM || it[in].ID != IID_ESSENCE || it[in].driver != IDR_ESSENCE) return 0;
    memcpy(&n, it[in].drdata, sizeof(n));

    return n > ESSENCE_MOST ? 0 : n;
}

static void set_number(int in, int n) {
    memcpy(it[in].drdata, &n, sizeof(n));
    it[in].value = n * ESSENCE_VALUE;
    snprintf(it[in].description, sizeof(it[in].description), "%s Demon Essence%s.", bignumber(n), n == 1 ? "" : "s");
    it[in].flags |= IF_FORCEUPDATE;
}

int essence_create(int n) {
    int in;

    if (n < 1 || n > ESSENCE_MOST) return 0;
    if (!(in = create_item("essence"))) return 0;
    set_number(in, n);

    return in;
}

int essence_drop(int cn, int co, int n) {
    int in, slot;

    for (slot = 30; slot < INVENTORYSIZE && ch[cn].item[slot]; slot++);
    if (slot == INVENTORYSIZE || !(in = essence_create(n))) {
        elog("essence_drop(): could not give %d essences to %s", n, ch[cn].name);
        return 0;
    }
    ch[cn].item[slot] = in;
    it[in].carried = cn;
    tel("essence", "id=%d lvl=%d lord=%d n=%d", co ? ch[co].ID : 0, co ? ch[co].level : 0, ch[cn].level, n);

    return 1;
}

int essence_count(int cn) {
    int n, sum;

    for (sum = essence_in(ch[cn].citem), n = 30; n < INVENTORYSIZE; n++)
        if (!trade_locked(cn, ch[cn].item[n])) sum += essence_in(ch[cn].item[n]);

    return sum;
}

// takes up to n out of this item, returns how many
static int take_from(int in, int n) {
    int has = essence_in(in);

    if (!has) return 0;
    if (has > n) {
        set_number(in, has - n);
        return n;
    }
    remove_item_char(in);
    destroy_item(in);

    return has;
}

int essence_pay(int cn, int n) {
    int slot, left = n;

    if (n < 0 || essence_count(cn) < n) return 0;

    for (slot = 30; slot < INVENTORYSIZE && left; slot++)
        if (!trade_locked(cn, ch[cn].item[slot])) left -= take_from(ch[cn].item[slot], left);
    if (left) left -= take_from(ch[cn].citem, left);
    if (left) elog("essence_pay(): %d of %d missing from %s", left, n, ch[cn].name);
    ch[cn].flags |= CF_ITEMS;

    return 1;
}

// Used with an empty cursor: take one off the stack. With another stack on
// the cursor: put them together.
void essence_driver(int in, int cn) {
    int in2, has, more;

    if (!cn || it[in].carried != cn || !(has = essence_in(in))) return;

    if (!(in2 = ch[cn].citem)) {
        if (has < 2) {
            log_char(cn, LOG_SYSTEM, 0, "The smiths of Aston can move the magic of one item to another with this.");
            return;
        }
        if (!(in2 = essence_create(1))) return;
        set_number(in, has - 1);
        ch[cn].citem = in2;
        it[in2].carried = cn;
        ch[cn].flags |= CF_ITEMS;
        if (ch[cn].flags & CF_PLAYER) dlog(cn, in2, "took from a stack of %d essences", has);
        return;
    }

    if (!(more = essence_in(in2))) {
        log_char(cn, LOG_SYSTEM, 0, "Nothing happens.");
        return;
    }
    if (has + more > ESSENCE_MOST) {
        log_char(cn, LOG_SYSTEM, 0, "That is too much for one stack.");
        return;
    }
    if (ch[cn].flags & CF_PLAYER) dlog(cn, in2, "added to a stack of %d essences", has);
    ch[cn].citem = 0;
    destroy_item(in2);
    set_number(in, has + more);
    ch[cn].flags |= CF_ITEMS;
    log_char(cn, LOG_SYSTEM, 0, "%s", it[in].description);
}
