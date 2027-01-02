/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Enemy intent (attack telegraphs), Astonia 4 protocol 4, EXT_SV_INTENT.
 * When a monster starts an attack or offensive spell aimed at a player, the
 * players who can see the monster are told what is coming, where, how soon
 * and how bad, so the client can draw a telegraph. This only exposes what
 * already happens: combat timing and monster behaviour are unchanged.
 *
 * The rules here are pure functions (tests/unit/intent_test.c); the game
 * glue that looks at characters and sends messages is in intent_hook.c.
 * Payload layout: docs/protocol.md.
 */

#ifndef INTENT_H
#define INTENT_H

// kinds of intent, sent as one byte (never renumber, add at the end)
#define INTENT_NONE 0
#define INTENT_MELEE 1 // AC_ATTACK1-3, target is a character
#define INTENT_FIREBALL 2 // AC_FIREBALL1, target is a tile, explodes there
#define INTENT_LBALL 3 // AC_BALL1 (lightning ball), target is a tile
#define INTENT_FIRERING 4 // AC_FIRERING, area around the caster
#define INTENT_FLASH 5 // AC_FLASH, lightning strikes around the caster
#define INTENT_FREEZE 6 // AC_FREEZE, slows everyone around the caster
#define INTENT_WARCRY 7 // AC_WARCRY, stuns everyone around the caster
#define INTENT_EARTHRAIN 8 // AC_EARTHRAIN, area at a tile
#define INTENT_EARTHMUD 9 // AC_EARTHMUD, area at a tile
#define INTENT_SMASH 10 // AC_SMASH, heavy blow, area at a tile
#define INTENT_CALL 11 // a servant is about to rise on this tile; as a mark of marked ground only, hurts nobody
#define INTENT_STRIKE 12 // the ground bursts on these tiles; as a mark only, like the next two
#define INTENT_SAND 13 // a cloud of sand, slows whoever stands in it
#define INTENT_MISSILE 14 // a knife or a bolt flies along the line

// danger levels, sent as one byte
#define INTENT_DANGER_LOW 0
#define INTENT_DANGER_MEDIUM 1
#define INTENT_DANGER_HIGH 2
#define INTENT_DANGER_DEADLY 3

// Actions that resolve sooner than this are not telegraphed: nobody can
// react to them (4 ticks is one sixth of a second at 24 ticks/s).
#define INTENT_MIN_TICKS 4

// Telegraph attacks by players (PvP) too? Off for now, see the PR.
#define INTENT_TELEGRAPH_PLAYERS 0

// Only dangerous attacks are telegraphed, and never plain melee swings: a
// telegraph is for attacks worth dodging (boss attacks, big spells), not for
// every monster's auto attack. A spell is shown from this danger level up.
#define INTENT_MIN_DANGER INTENT_DANGER_HIGH

#define INTENT_PAYLOAD_LEN 12

struct intent_msg {
    int attacker; // character number of the attacker
    int kind; // INTENT_*
    int danger; // INTENT_DANGER_*
    int ticks; // ticks until the action resolves (the swing lands, the spell goes off)
    int radius; // area radius in tiles around x,y (0: a single target)
    int target; // character number of the target, 0 if it is a tile or an area
    int x, y; // target tile (for melee: where the target stands; for areas: the centre)
};

// The intent kind of an action (AC_*), INTENT_NONE if it is not an attack.
int intent_kind(int action);

// Area radius of a kind in tiles, as the spell code uses it (0: one target).
int intent_radius(int kind);

// Area kinds centred on the caster rather than on a target tile.
int intent_centred_on_caster(int kind);

// Ticks until an action with this duration resolves, at this step.
int intent_ticks_left(int duration, int step);

// Is an action that resolves in this many ticks worth showing?
int intent_worth_showing(int ticks);

// Danger level: from the estimated damage relative to the target's current
// hit points (both in POWERSCALE units) when known (est_damage >= 0 and
// target_hp > 0), else a default by kind.
int intent_danger(int kind, int est_damage, int target_hp);

// Is an attack of this kind and danger level telegraphed? Never for melee,
// always for a heavy blow, which is made to be stepped out of, spells from
// INTENT_MIN_DANGER up.
int intent_telegraphed(int kind, int danger);

// Write the EXT_SV_INTENT payload (little-endian, INTENT_PAYLOAD_LEN bytes).
int intent_pack(unsigned char *buf, const struct intent_msg *m);

#endif
