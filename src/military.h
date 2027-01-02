/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#ifndef MILITARY_H
#define MILITARY_H

#include "mission.h"

// Saved with the character. Changing it needs a new SAVE_VERSION and a
// migration, see save.h.
struct military_ppd {
    int master_state;

    int military_pts; // exp gained towards ranks
    unsigned int normal_exp; // exp given out, nothing reads it

    struct mission_rest rest;

    struct mission mis;

    int pick_level; // demon level he asked for last, 0: none yet
    int pick_depth; // and part of the Mine, 10 .. 80
    int offered; // the governor has asked him how many: MISSION_DEMONS or MISSION_DIG + 1, 0: he has not
};

#endif
