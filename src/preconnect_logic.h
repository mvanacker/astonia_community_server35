/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Area pre-connect (Astonia 4), the pure parts: which exit to hint, whether
 * a viewer pass is good, and the EXT_SV_AREA payloads. No game state here,
 * so tests/unit/preconnect_test.c can check it on its own. The game side is
 * in preconnect.c; the protocol is in docs/protocol.md ("Area pre-connect").
 */

#ifndef PRECONNECT_LOGIC_H
#define PRECONNECT_LOGIC_H

#define PC_RADIUS 32 // hint exits within this many tiles (Chebyshev distance): past the view distance, so the next area is there before its edge comes into view
#define PC_PASS_LEN 16 // pass length in characters (fits the login password field)
#define PC_PASS_SECONDS 60 // a pass must be used within this many seconds
#define PC_HINT_SECONDS 120 // a hint is renewed (new pass) after this long
#define PC_VIEWER_SECONDS 150 // a viewer is closed after this long, whatever happens
#define PC_VIEWER_IDLE_SECONDS 20 // a viewer whose client sent nothing for this long is closed
#define PC_MAX_VIEWERS 32 // viewers per area server

// EXT_SV_AREA kinds (first payload byte)
#define PC_KIND_HINT 1 // an exit near you leads to another area: here is a pass to look there
#define PC_KIND_CANCEL 2 // forget that hint (you moved away, it was renewed, or you left)
#define PC_KIND_DEPART 3 // you are using the hinted exit now; SV_SERVER follows
#define PC_KIND_VIEWER 4 // on a viewer connection: the pass was accepted, map data follows

#define PC_HINT_LEN 44 // 39 before the seam offset was added; older clients read only those
#define PC_CANCEL_LEN 5
#define PC_DEPART_LEN 10 // 5 before the arrival spot and direction were added
#define PC_VIEWER_LEN 5

// one cross-area exit (an IDR_TELEPORT item with a target area)
struct pc_exit {
    int x, y; // where the exit is
    int area, tx, ty; // where it leads
    int min_level, max_level; // the door's level limits (0: none)
    int archonly; // only arches may pass
    int branonly; // only arches who have seen the Brannington transport
    int group; // index of the first exit with the same area and arrival (one passage)
    int paired; // an edge passage that meets one of the other area (pc_pair_exits())
    int dx, dy; // paired: seam offset, other area minus this area
};

// Paired edge exits (Astonia 4). Area servers don't load each other's
// maps, so each publishes its cross-area exits (table area_exits) and
// reads the exits that lead back to it. A passage (the exits of one area
// with the same target and arrival) near this map's border is paired with
// a passage of the target area that leads back, when each side's arrival
// lies near the other side's exits and the two lie on opposite borders
// (east meets west, north meets south). Both sides then use one seam
// offset: the passages' inner edges meet across the crossing axis and
// their middles line up along the border. Computed the same way from both
// sides, the offsets are each other's negation.
#define PC_MAP_MIN 1 // first and last tiles a character may stand on
#define PC_MAP_MAX 254
#define PC_PAIR_BORDER 8 // a paired passage lies within this many tiles of its border
#define PC_PAIR_REACH 8 // each arrival lies within this many tiles of the other passage
#define PC_DEPART_SLACK 16 // a paired crossing may arrive this far from the hinted spot

// a row of area_exits: an exit of another area
struct pc_link {
    int area, x, y; // the exit, in its own area
    int to_area, tx, ty; // where it leads
};

// Set group on each exit.
void pc_group_exits(struct pc_exit *exits, int count);

// Pair this area's exits with the links of other areas that lead here
// (rows with to_area == own_area; others are ignored). Sets paired, dx and
// dy on each exit; needs pc_group_exits() first. Returns how many exits
// came out paired.
int pc_pair_exits(struct pc_exit *exits, int count, int own_area, const struct pc_link *links, int nlinks);

// Where an exit sends a player: the mirrored spot for a paired exit (its
// own position plus the seam offset), else its fixed arrival.
void pc_arrival(const struct pc_exit *e, int *x, int *y);

// what the door checks about the player
struct pc_who {
    int x, y;
    int level;
    int arch; // CF_ARCH
    int bran; // has seen the Brannington transport
};

// May this player pass this exit? Same rules as teleport_driver().
int pc_may_pass(const struct pc_exit *e, const struct pc_who *w);

// The exit to hint: the nearest one within radius the player may pass
// (ties: the first in the list). Returns its index, or -1.
int pc_pick_exit(const struct pc_exit *exits, int count, const struct pc_who *w, int radius);

// a pass row as the database has it
struct pc_pass {
    char name[40]; // character it was issued for
    int to_area, to_mirror; // where it may be used
    int x, y; // the arrival spot the viewer will see
    unsigned int ip; // the address the player was connected from
    int expires; // unix time
    int used; // already used before this attempt
};

#define PC_OK 0
#define PC_BAD_UNKNOWN 1 // no such pass
#define PC_BAD_USED 2 // used before
#define PC_BAD_EXPIRED 3
#define PC_BAD_AREA 4 // issued for another area or mirror
#define PC_BAD_NAME 5 // issued for another character
#define PC_BAD_IP 6 // used from another address
#define PC_BAD_FORMAT 7 // not a well-formed pass

// Check a pass row against the viewer login (row NULL: not found).
int pc_check_pass(const struct pc_pass *row, const char *name, unsigned int ip, int area, int mirror, int now);

// A well-formed pass: exactly PC_PASS_LEN characters from [a-z0-9].
int pc_pass_wellformed(const char *pass, int len);

// Make a pass from PC_PASS_LEN random bytes; out gets PC_PASS_LEN chars and a 0.
void pc_make_pass(const unsigned char *rnd, char *out);

const char *pc_reason(int code);

// Payloads (little-endian, see docs/protocol.md). Each returns its length.
// flags in the hint
#define PC_HINT_PAIRED 1 // a paired edge exit: the player arrives on the mirrored spot, facing the same way

int pc_encode_hint(unsigned char *buf, unsigned int id, int area, int mirror, unsigned int server, int port, int x, int y, const char *pass, int ex, int ey, int dx, int dy, int flags);
int pc_encode_id(unsigned char *buf, int kind, unsigned int id); // cancel
int pc_encode_depart(unsigned char *buf, unsigned int id, int x, int y, int dir); // where the player will arrive, facing which way
int pc_encode_viewer(unsigned char *buf, int x, int y);

#endif
