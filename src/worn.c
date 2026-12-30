/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What other players wear: fingerprint and payload, see worn.h.
 */

#include "worn.h"

unsigned int worn_signature(const unsigned int *sprite) {
    unsigned int sig = 2166136261u; // FNV-1a over whole sprites
    int n;

    for (n = 0; n < WORN_SLOTS; n++) {
        if (!(WORN_VISIBLE & (1 << n))) continue;
        sig = (sig ^ sprite[n]) * 16777619u;
        sig ^= sig >> 15; // let the high half of a sprite reach the low bits
    }

    return sig ? sig : 1;
}

int worn_encode(unsigned char *buf, int co, const unsigned int *sprite) {
    int n, len = 4, mask = 0;

    for (n = 0; n < WORN_SLOTS; n++) {
        if (!(WORN_VISIBLE & (1 << n)) || !sprite[n]) continue;
        mask |= 1 << n;
        buf[len++] = sprite[n] & 255;
        buf[len++] = (sprite[n] >> 8) & 255;
        buf[len++] = (sprite[n] >> 16) & 255;
        buf[len++] = (sprite[n] >> 24) & 255;
    }
    buf[0] = co & 255;
    buf[1] = (co >> 8) & 255;
    buf[2] = mask & 255;
    buf[3] = (mask >> 8) & 255;

    return len;
}
