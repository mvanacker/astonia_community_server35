/*
 * Which effects a client is told of, see effectpick.h.
 */

#include <stdlib.h>
#include <string.h>

#include "effect.h"
#include "effectpick.h"

#define CLASS 100 // more than any distance
#define STAYS 8 // one that is shown counts as so many tiles nearer

int effect_hurts(int type) {
    switch (type) {
    case EF_FIREBALL:
    case EF_BALL:
    case EF_FLASH:
    case EF_EARTHRAIN:
    case EF_EARTHMUD:
    case EF_EDEMONBALL:
    case EF_FIRERING:
    case EF_FROSTBOLT:
        return 1;
    }
    return 0;
}

int effect_score(int type, int hurts, int on_me, int by_me, int dist, int shown) {
    int class;

    if (hurts || on_me) class = 0;
    else if (by_me) class = 1;
    else {
        switch (type) {
        case EF_MAGICSHIELD: // they stay long and say little
        case EF_BLESS:
        case EF_HEAL:
        case EF_MIST:
        case EF_POTION:
        case EF_CAP:
        case EF_LAG:
        case EF_BUBBLE:
            class = 3;
            break;
        default:
            class = 2;
            break;
        }
    }
    return class * CLASS + dist + (shown ? 0 : STAYS);
}

static int by_score(const void *a, const void *b) {
    const struct effect_want *wa = a, *wb = b;

    if (wa->score != wb->score) return wa->score - wb->score;
    return wa->nr - wb->nr;
}

int effect_pick(struct effect_want *want, int cnt, int places) {
    if (cnt <= places) return cnt;
    qsort(want, cnt, sizeof(*want), by_score);
    return places;
}

#define HASH 1024 // a power of two, well above EFFECT_PLACES

void effect_place(const struct effect_want *want, int cnt, const int *held, const unsigned char *keep, int places, int *place, unsigned char *used) {
    short at[HASH]; // place + 1 of the effect with this number, 0: none
    int n, h, unused = 0, kept = 0;

    memset(at, 0, sizeof(at));
    memset(used, 0, places);

    for (n = 0; n < places; n++) {
        if (!held[n]) continue;
        for (h = held[n] & (HASH - 1); at[h]; h = (h + 1) & (HASH - 1))
            if (held[at[h] - 1] == held[n]) break;
        if (!at[h]) at[h] = n + 1;
    }

    for (n = 0; n < cnt; n++) {
        place[n] = -1;
        for (h = want[n].nr & (HASH - 1); at[h]; h = (h + 1) & (HASH - 1)) {
            if (held[at[h] - 1] != want[n].nr) continue;
            place[n] = at[h] - 1;
            used[place[n]] = 1;
            break;
        }
    }

    for (n = 0; n < cnt; n++) {
        if (place[n] >= 0) continue;
        while (unused < places && (used[unused] || keep[unused])) unused++;
        if (unused < places) {
            place[n] = unused;
        } else {
            while (kept < places && used[kept]) kept++;
            if (kept == places) continue; // more wanted than there are places
            place[n] = kept;
        }
        used[place[n]] = 1;
    }

    for (n = 0; n < places; n++)
        if (keep[n]) used[n] = 1;
}
