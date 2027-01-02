/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Looting rules (Astonia 4), see lootrule.h.
 */

#include <string.h>

#include "server.h"
#include "drvlib.h"
#include "lootrule.h"

static int ends_with(const char *text, const char *end) {
    size_t a = strlen(text), b = strlen(end);

    return a >= b && !strcmp(text + a - b, end);
}

int loot_trash(const struct item *in) {
    int n, stats = 0, kind = 0;

    if (!(in->flags & IF_TAKE)) return 0;
    if (in->flags & (IF_QUEST | IF_NOJUNK | IF_NODROP | IF_NODEPOT | IF_MONEY | IF_BONDTAKE | IF_BONDWEAR | IF_BONDACCOUNT | IF_LABITEM | IF_NOENHANCE)) return 0;
    if (in->ID || in->content || in->value > LOOT_MAXVALUE) return 0;

    for (n = 0; n < MAXMOD; n++) {
        if (!in->mod_value[n] || in->mod_index[n] < 0) continue; // below 0: a requirement
        switch (in->mod_index[n]) {
        case V_ARMOR:
        case V_WEAPON:
        case V_SPEED:
        case V_OFFENSE:
        case V_DEFENSE:
        case V_LIGHT:
            break; // comes with the kind of gear
        default:
            stats = 1;
        }
    }

    if (in->flags & (IF_WEAR | IF_WEAPON)) {
        int low = ends_with(in->description, "made of iron.") || ends_with(in->description, "made of steel.");

        // only gear from the smith's lists, known by its text: rings, robes and anything special stay
        if (in->driver || (!low && !ends_with(in->description, "made of mithril."))) return 0;
        if (low) kind |= LOOT_LOWGEAR;
        if (!stats) kind |= LOOT_NOSTATS;
        return kind;
    }

    if (in->driver == IDR_FLASK) return !in->drdata[1] && !in->drdata[2] && !stats ? LOOT_FLASKS : 0;
    if (in->driver == IDR_FOOD) return LOOT_JUNK;
    if (!in->driver && (!strcmp(in->name, "Used Potion") || !strcmp(in->name, "Tooth") || !strcmp(in->name, "Ale"))) return LOOT_JUNK;

    return 0;
}

int loot_destroys(const struct item *in, int flags) {
    int kind = loot_trash(in);

    if (!(flags & LOOT_AUTO) || !(flags & LOOT_DESTROY) || !(kind & flags) || in->value > LOOT_TRIFLE) return 0;

    return !(in->flags & (IF_WEAR | IF_WEAPON)) || (kind & LOOT_NOSTATS);
}

void loot_reach(const unsigned char blocked[LOOT_SIDE][LOOT_SIDE], unsigned char reach[LOOT_SIDE][LOOT_SIDE]) {
    int step, x, y, dx, dy, nx, ny;

    memset(reach, 0, LOOT_SIDE * LOOT_SIDE);
    reach[LOOT_REACH][LOOT_REACH] = 1; // steps + 1

    for (step = 1; step <= LOOT_REACH; step++) {
        for (y = 0; y < LOOT_SIDE; y++) {
            for (x = 0; x < LOOT_SIDE; x++) {
                if (reach[y][x] != step) continue;
                for (dy = -1; dy <= 1; dy++) {
                    for (dx = -1; dx <= 1; dx++) {
                        nx = x + dx;
                        ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= LOOT_SIDE || ny >= LOOT_SIDE || reach[ny][nx] || blocked[ny][nx]) continue;
                        if (dx && dy && blocked[y][nx] && blocked[ny][x]) continue;
                        reach[ny][nx] = step + 1;
                    }
                }
            }
        }
    }
}
