/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include "macro.h"

void macro_played(struct macro_ppd *p, int now) {
    int gap = now - p->last;

    if (p->played >= MACRO_PLAYED) return;
    if (p->last && gap > 0 && gap <= MACRO_GAP) p->played += gap;
    p->last = now;
}

int macro_may_ask(const struct macro_ppd *p, int level, int now) {
    return level >= MACRO_LEVEL && p->played >= MACRO_PLAYED && now >= p->nextcheck;
}

int macro_miss(struct macro_ppd *p) {
    if (p->missed) return 1;
    p->missed = 1;
    return 0;
}
