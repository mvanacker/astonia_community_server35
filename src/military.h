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
    int normal_exp; // exp given out

    int points_rest; // fractions of a point and of a silver piece
    int pay_rest; // not paid out yet, see mission_pay()

    struct mission mis;

    int pick_level; // demon level he asked for last, 0: none yet
    int offered; // bool: the governor has asked him how many
};

#endif
