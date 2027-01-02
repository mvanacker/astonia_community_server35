/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The big attacks of demon lords: he stands still, marks the ground, and
 * whoever stands on a mark when its time is up is hit. Which tiles, when and
 * for how long is worked out here, plain numbers in and out, no world state
 * (tests/unit/lordattack_test.c, which also walks out of every one of them).
 * missionlord.c carries them out, EXT_SV_INTENT tells the clients.
 */

#ifndef LORDATTACK_H
#define LORDATTACK_H

// ---- everything to tune ----
#define LORD_WINDUP 48 // ticks from the marks to the first hit, 2 seconds
#define LORD_QUICK 36 // the same for a boss of flesh or stone, 1.5 seconds
#define LORD_WAVE 18 // ticks between the waves of one attack
#define LORD_REACH 9 // tiles his lines are long; he attacks when the hunted is this near
#define LORD_RAIN 96 // ticks acid rain and mud stay on the ground

#define LORD_ELEMENTS 6
#define LORD_PATTERNS 4 // attacks of each element, a longer mission's lord knows more of them
#define LORD_MARKS 24 // most marks of one attack

enum {
    LORD_EARTH, // acid rain and mud on squares
    LORD_FIRE, // a circle of fireballs
    LORD_ICE, // barrages of lightning balls in lines
    LORD_HELL, // both: the circle drives one off his tile, the lines close where he went
    LORD_STONE, // blows that burst the ground in squares
    LORD_KNIVES, // a fan of knives
};

// The tiles within radius (a square) of a line from x1,y1 to x2,y2; a point
// if both ends are the same.
struct lord_mark {
    int x1, y1, x2, y2;
    int radius;
    int ticks; // until it hits
    int stay; // ticks it stays dangerous after that
    int kind; // INTENT_*
};

// Tile n of the line, 0 .. lord_line_length()
int lord_line_length(const struct lord_mark *m);
void lord_line_tile(const struct lord_mark *m, int n, int *x, int *y);

int lord_mark_hits(const struct lord_mark *m, int x, int y);

// Attack nr (0 .. LORD_PATTERNS - 1) of a lord at lx,ly on somebody at px,py,
// who always stands on a mark of the first wave (nobody flees from the blows
// of LORD_STONE by stepping straight back, but to the side). Lines end at walls, squares
// in a wall are left out. Fills m[LORD_MARKS] and returns how many.
int lord_pattern(int element, int nr, int lx, int ly, int px, int py, int (*wall)(int x, int y), struct lord_mark *m);

// One shot from lx,ly over px,py and on to the next wall. Fills *m and returns 1, 0: no way for it
int lord_shot(int lx, int ly, int px, int py, int (*wall)(int x, int y), struct lord_mark *m);

// Marks cross each other, but one wave hits somebody once. True if cn was not
// hit yet at this tick, and remembers him. Start with a zeroed struct.
#define LORD_ONCE 32
struct lord_once {
    int tick, cnt, cn[LORD_ONCE];
};
int lord_first_hit(struct lord_once *o, int tick, int cn);

// Append the marks to an EXT_SV_INTENT payload, relative to its target tile:
// count, then 8 bytes each (docs/protocol.md). Returns the bytes written.
#define LORD_MARK_LEN 8
int lord_pack(unsigned char *buf, const struct lord_mark *m, int cnt, int x, int y);

#endif
