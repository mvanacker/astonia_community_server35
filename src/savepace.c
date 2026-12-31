/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * When the next player is saved, see savepace.h.
 */

#include "server.h"
#include "savepace.h"

// One save every g ticks from the last one on reaches the player in place n
// after (n + 1) * g ticks. g may be as long as everybody can still wait: it is
// time as soon as one of them couldn't if the next save came a tick later.
int save_due(const int *left, int cnt, int since) {
    int n;

    for (n = 0; n < cnt; n++)
        if (left[n] + since < (since + 1) * (n + 1)) return 1;

    return 0;
}
