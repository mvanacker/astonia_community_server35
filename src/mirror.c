/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Mirror choice. Players should meet each other, so everyone fills mirror 1
 * of an area and a further mirror only takes players once the ones before
 * it are full (cap players). A character's own mirror (chars.mirror, set by
 * the teleport mirror selector or /mirror) wins while it has room.
 */

#include "mirror.h"

// running[n] and players[n] describe mirror n, for 1 <= n < maxmirror.
// Returns the mirror to use, or 0 if none of them is running.
int mirror_choose(int wanted, const int *running, const int *players, int maxmirror, int cap) {
    int n;

    if (wanted < 1 || wanted >= maxmirror) wanted = MIRROR_DEFAULT;

    // the character's own mirror, while it has room
    if (running[wanted] && players[wanted] < cap) return wanted;

    // else the first mirror with room
    for (n = 1; n < maxmirror; n++)
        if (running[n] && players[n] < cap) return n;

    // all full: the original rule, own mirror or the nearest one below, else the first above
    for (n = wanted; n > 0; n--)
        if (running[n]) return n;
    for (n = wanted + 1; n < maxmirror; n++)
        if (running[n]) return n;

    return 0;
}
