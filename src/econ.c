/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Economy telemetry (Astonia 4), see econ.h and docs/telemetry.md.
 */

#include <string.h>

#include "server.h"
#include "telemetry.h"
#include "tool.h"
#include "econ.h"

struct econ_sum {
    unsigned int cnt;
    long long in, out; // silver
};

static struct econ_sum sum[ECON_SOURCES][ECON_BANDS];

static const char *const source_name[] = {"loot", "chest", "quest", "heads", "shop", "mission", "shrine", "junk", "fee", "clan", "decay", "market", "god"};
_Static_assert(ARRAYSIZE(source_name) == ECON_SOURCES, "every source needs a name");

void econ_gold(int cn, enum econ_source src, int amount) {
    struct econ_sum *s;
    int band = 0;

    if (!amount || src >= ECON_SOURCES) return;
    if (cn) {
        if (!(ch[cn].flags & CF_PLAYER)) return;
        if (ch[cn].flags & CF_GOD) src = ECON_GOD;
        band = max(0, min((int)ch[cn].level / 10, ECON_BANDS - 1));
    }

    s = &sum[src][band];
    s->cnt++;
    if (amount > 0) s->in += amount;
    else s->out -= amount;

    if (amount >= ECON_BIG || amount <= -ECON_BIG) {
        tel("biggold", "id=%d lvl=%d src=%s amount=%d", cn ? ch[cn].ID : 0, cn ? (int)ch[cn].level : 0, source_name[src], amount);
    }
}

void econ_item(int cn, enum econ_source src, int in, int made) {
    if (in < 1 || in >= MAXITEM || src >= ECON_SOURCES) return;
    if (it[in].value < ECON_ITEM || (it[in].flags & IF_MONEY)) return;
    if (cn) {
        if (!(ch[cn].flags & CF_PLAYER)) return;
        if (ch[cn].flags & CF_GOD) src = ECON_GOD;
    }

    tel("item", "id=%d lvl=%d src=%s act=%s value=%d item=%X name=\"%s\"", cn ? ch[cn].ID : 0, cn ? (int)ch[cn].level : 0, source_name[src], made ? "new" : "gone", it[in].value, it[in].ID, it[in].name);
}

void econ_flush(void) {
    int src, band;

    for (src = 0; src < ECON_SOURCES; src++) {
        for (band = 0; band < ECON_BANDS; band++) {
            struct econ_sum *s = &sum[src][band];

            if (!s->cnt) continue;
            tel("gold", "src=%s lvl=%d n=%u in=%lld out=%lld", source_name[src], band * 10, s->cnt, s->in, s->out);
            memset(s, 0, sizeof(*s));
        }
    }
}
