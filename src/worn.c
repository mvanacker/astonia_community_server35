/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What other players wear: fingerprint and payload, see worn.h.
 */

#include "worn.h"

// server.h, which the unit test does without
#define MOD_ARMOR 7
#define MOD_WEAPON 8
#define MOD_LIGHT 11
#define MOD_SPEED 12
#define MOD_DEMON 36
#define MOD_COLD 39

int worn_power(const short *mod_index, const short *mod_value, int mods) {
    int n, high = 0;

    for (n = 0; n < mods; n++) {
        switch (mod_index[n]) {
        case MOD_ARMOR:
        case MOD_WEAPON:
        case MOD_LIGHT:
        case MOD_SPEED:
        case MOD_DEMON:
        case MOD_COLD:
            break;
        default: // negative ones are requirements
            if (mod_index[n] >= 0 && mod_value[n] > high) high = mod_value[n];
            break;
        }
    }

    return high > 255 ? 255 : high;
}

unsigned int worn_signature(const unsigned int *sprite, const unsigned char *power) {
    unsigned int sig = 2166136261u; // FNV-1a over whole sprites
    int n;

    for (n = 0; n < WORN_SLOTS; n++) {
        if (!(WORN_VISIBLE & (1 << n))) continue;
        sig = (sig ^ sprite[n]) * 16777619u;
        sig ^= sig >> 15; // let the high half of a sprite reach the low bits
        sig = (sig ^ (sprite[n] ? power[n] : 0)) * 16777619u;
    }

    return sig ? sig : 1;
}

int worn_encode(unsigned char *buf, int co, const unsigned int *sprite, const unsigned char *power) {
    int n, len = 4, mask = 0;

    for (n = 0; n < WORN_SLOTS; n++) {
        if (!(WORN_VISIBLE & (1 << n)) || !sprite[n]) continue;
        mask |= 1 << n;
        buf[len++] = sprite[n] & 255;
        buf[len++] = (sprite[n] >> 8) & 255;
        buf[len++] = (sprite[n] >> 16) & 255;
        buf[len++] = (sprite[n] >> 24) & 255;
    }
    for (n = 0; n < WORN_SLOTS; n++) {
        if (mask & (1 << n)) buf[len++] = power[n];
    }
    buf[0] = co & 255;
    buf[1] = (co >> 8) & 255;
    buf[2] = mask & 255;
    buf[3] = (mask >> 8) & 255;

    return len;
}
