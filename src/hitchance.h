/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Melee hit chance with its modifiers (Astonia 4). act.c gathers the values
 * from the world (hitchance_gather) and sub_attack rolls against the result,
 * so the number shown to the player is always the one the game uses. The
 * arithmetic and the wire format are pure (tests/unit/hitchance_test.c).
 */

#ifndef HITCHANCE_H
#define HITCHANCE_H

struct hitchance {
    // inputs
    int offense; // attacker's combat value (offense or surround skill, with rage)
    int defense; // defender's combat value (defense, with rage)
    int position; // side/back bonus, taken off the defense (combat_position_bonus)
    int dark_att; // taken off the offense: defender stands in the dark (COMBAT_DARK_PENALTY or 0)
    int dark_def; // taken off the defense: attacker stands in the dark
    int terrain_att; // taken off the offense: attacker fights in swamp/mud
    int terrain_def; // taken off the defense: defender fights in swamp/mud
    int demon; // added to the difference: earth demon rules (signed)

    // results (hitchance_sum)
    int vcn, vco; // offense and defense after the modifiers
    int diff; // vcn - vco + demon
    int chance; // combat_hit_chance(diff): a hit is a d100 roll below this
};

#define HITCHANCE_WIRE_LEN 22 // EXT_SV_HITCHANCE payload size, see docs/protocol.md
#define HITCHANCE_SHOWN 1 // EXT_SV_HITCHANCE flag: the numbers are valid

// Fill in vcn, vco, diff and chance from the inputs.
void hitchance_sum(struct hitchance *h);

// The real probability of a hit in percent: a d100 (1..100) below chance.
int hitchance_percent(int chance);

// Write the EXT_SV_HITCHANCE payload for target co into buf
// (HITCHANCE_WIRE_LEN bytes). With shown == 0 only cn is filled in and the
// client hides the chance. Returns the length.
int hitchance_encode(unsigned char *buf, int co, int shown, const struct hitchance *h);

// Server side of EXT_CL_HITCHANCE (hitchance_net.c).
void hitchance_receive(int nr, const unsigned char *data, int len);

// World side (act.c): gather the modifiers for an attack of cn on co with
// the given base values, and the full setup of a plain melee attack.
void hitchance_gather(int cn, int co, int offense, int defense, int position, struct hitchance *h);
void hitchance_melee(int cn, int co, struct hitchance *h);

#endif
