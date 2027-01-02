/*
 * Which effects (spells, balls, rain, shields) a client is told of when more
 * are in view than it has places for, and in which place each goes. Pure
 * rules, used by player_map() in player.c. See docs/protocol.md,
 * "EXT_CL_EFFECTS".
 */

#ifndef EFFECTPICK_H
#define EFFECTPICK_H

#define EFFECT_PLACES_OLD 64 // what every client has; SV_UEFFECT has a bit for each
#define EFFECT_PLACES 256 // the most: SV_CEFFECT names the place in one byte
#define EFFECT_WANTED 4096 // in view of one client, more are not looked at

struct effect_want {
    int nr; // number of the effect
    int score; // effect_score(), the lowest come first
};

// How much the client needs to see it, lower is more. hurts: it may hurt the
// player himself. on_me: it is on him, by_me: he made it. dist: tiles from him
// to the nearest tile with it. shown: he sees it already, which keeps two
// equal ones from taking each other's place every tick.
int effect_score(int type, int hurts, int on_me, int by_me, int dist, int shown);

// Could an effect of this type hurt somebody by being where it is?
int effect_hurts(int type);

// Keep the `places` most needed of cnt, returns how many are left. Nothing is
// sorted as long as all fit.
int effect_pick(struct effect_want *want, int cnt, int places);

// Give every wanted effect a place. held: the effect in each place, 0 for none.
// keep: 1 for a place whose effect isn't wanted now but still lives (it goes on
// being shown as long as there is room). Writes the place of each to `place`:
// its old one if it has one, else a free one, else one of those kept. cnt must
// not be above places. Sets used[] for all places that are in use afterwards.
void effect_place(const struct effect_want *want, int cnt, const int *held, const unsigned char *keep, int places, int *place, unsigned char *used);

#endif
