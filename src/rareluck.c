/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Fair randomness for rare drops, see rareluck.h.
 */

#include <stdlib.h>

#include "server.h"
#include "drdata.h"
#include "hardcore.h"
#include "rareluck.h"

static int dice(int n) { return RANDOM(n); }

int rare_dice(int cn, int num, int den) {
    player_odds(cn, &num, &den);
    return num > 0 && den > 0 && dice(den) < num;
}

int rare_roll(int cn, int track, int num, int den) {
    struct rareluck_ppd *ppd = NULL;

    player_odds(cn, &num, &den);

    if (track >= 0 && track < RARE_TRACKS) ppd = set_data(cn, DRD_RARELUCK_PPD, sizeof(struct rareluck_ppd));
    if (!ppd) return num > 0 && den > 0 && dice(den) < num;

    // The first one of a character comes after half an average wait at the
    // earliest, one and a half at the latest. Else a new character for each
    // would find them in 0.58 of the time, and these can be traded.
    if (track == RARE_SKILLORB && !ppd->track[track].mark) {
        ppd->track[track].pos = LUCK_UNIT / 2;
        ppd->track[track].mark = 1;
    }

    return luck_track(&ppd->track[track], dice, num, den);
}
