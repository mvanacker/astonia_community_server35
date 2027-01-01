/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Fair randomness for rare drops, see rareluck.h.
 */

#include <stdlib.h>

#include "server.h"
#include "drdata.h"
#include "rareluck.h"

static int dice(int n) { return RANDOM(n); }

int rare_roll(int cn, int track, int num, int den) {
    struct rareluck_ppd *ppd = NULL;

    if (track >= 0 && track < RARE_TRACKS) ppd = set_data(cn, DRD_RARELUCK_PPD, sizeof(struct rareluck_ppd));
    if (!ppd) return num > 0 && den > 0 && dice(den) < num;

    return luck_track(&ppd->track[track], dice, num, den);
}
