/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Melee hit chance arithmetic and wire format, see hitchance.h.
 */

#include <string.h>

#include "combat.h"
#include "hitchance.h"
#include "nolimit.h"

void hitchance_sum(struct hitchance *h) {
    h->vcn = h->offense - h->dark_att - h->terrain_att;
    h->vco = h->defense - h->position - h->dark_def - h->terrain_def;
    h->diff = melee_difference(h->vcn, h->vco) + h->demon;
    h->chance = combat_hit_chance(h->diff);
}

int hitchance_percent(int chance) {
    int p = chance - 1; // rolls 1 .. chance-1 hit

    if (p < 0) return 0;
    if (p > 100) return 100;
    return p;
}

static void put16(unsigned char *p, int v) {
    if (v < -32768) v = -32768;
    if (v > 32767) v = 32767;
    p[0] = (unsigned char)(v & 255);
    p[1] = (unsigned char)((v >> 8) & 255);
}

int hitchance_encode(unsigned char *buf, int co, int shown, const struct hitchance *h) {
    memset(buf, 0, HITCHANCE_WIRE_LEN);
    put16(buf + 0, co);
    if (!shown || !h) return HITCHANCE_WIRE_LEN;

    // every modifier as its effect on the difference: positive helps you
    buf[2] = HITCHANCE_SHOWN;
    buf[3] = (unsigned char)hitchance_percent(h->chance);
    put16(buf + 4, h->offense);
    put16(buf + 6, h->defense);
    put16(buf + 8, h->position);
    put16(buf + 10, -h->dark_att);
    put16(buf + 12, h->dark_def);
    put16(buf + 14, -h->terrain_att);
    put16(buf + 16, h->terrain_def);
    put16(buf + 18, h->demon);
    put16(buf + 20, h->diff);
    return HITCHANCE_WIRE_LEN;
}
