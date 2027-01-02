/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * How big a demon lord (missionlord.h) is for spells, docs/pentagram_quest.md.
 * He walks, blocks, strikes and is struck on one tile, but is drawn several
 * tiles big, and spells go by what one sees: his body stops what flies (but not
 * what goes through monsters, see shot_by_player() in effect.c), and what reaches an area reaches him when it reaches a tile of his hitbox.
 *
 * A tile of his counts only if nothing that blocks sight is between it and his
 * own tile, so he can't be hit through a wall he stands beside.
 */

#ifndef LORDBODY_H
#define LORDBODY_H

// ---- everything to tune: tiles around his own, 1 is 3x3, 2 is 5x5 ----
#define LORD_BODY 1 // fireballs stop here, frostbolts hit him here; a fireball's blast reaches one tile further
#define LORD_HITBOX 2 // Lightning, Fire Ring, Freeze, Pulse, Warcry and Whirlwind reach him when they reach this
#define LORD_ROOM 2 // tiles something must have flown before his body stops it, else a fireball would be gone beside its caster

void lordbody_add(int cn); // he has come; who is dead or gone drops out by himself
int lordbody_is(int cn);
int lordbody_next(int *n); // for (n = 0; (co = lordbody_next(&n));) all lords alive, 0: no more. They may die meanwhile

int lordbody_has(int co, int x, int y, int size); // does this tile belong to him? size LORD_BODY or LORD_HITBOX
int lordbody_crossed(int cn, int co, int frx, int fry, int x, int y); // is what cn threw from frx,fry in his body at x,y?
int lordbody_stops(int cn, int frx, int fry, int x, int y); // the lord whose body ends the flight of cn's ball from frx,fry at x,y, or 0
int lordbody_blast(int co, int x, int y, int fromx, int fromy); // does a fireball that came from fromx,fromy and burst at x,y hit him?
int lordbody_reached(int co, int x, int y, int range); // does a spell at x,y reach him that reaches so many tiles and no wall?
int lordbody_seen(int cn, int co); // char_see_char(), but if co is a lord only for light: whoever asks has looked for walls with lordbody_reached()

#endif
