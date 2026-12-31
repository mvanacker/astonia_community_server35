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

#define PC_RADIUS 32 // hint exits within this many tiles (Chebyshev distance)
#define PC_SEAM_RADIUS 46 // paired edge exits from further away: past the view distance (40), so the next area is there before its edge comes into view
#define PC_DOOR_RADIUS 5 // near a paired exit another one is hinted only from this close
#define PC_PASS_LEN 16 // pass length in characters (fits the login password field)
#define PC_PASS_SECONDS 60 // a pass must be used within this many seconds
#define PC_HINT_SECONDS 120 // a hint is renewed (new pass) after this long
#define PC_VIEWER_SECONDS 150 // a viewer is closed after this long, whatever happens
#define PC_VIEWER_IDLE_SECONDS 20 // a viewer whose client sent nothing for this long is closed
#define PC_MAX_VIEWERS 32 // viewers per area server, and as many early logins
#define PC_EARLY_SECONDS 60 // an early login's password is checked again after this long

// EXT_SV_AREA kinds (first payload byte)
#define PC_KIND_HINT 1 // an exit near you leads to another area: here is a pass to look there
#define PC_KIND_CANCEL 2 // forget that hint (you moved away, it was renewed, or you left)
#define PC_KIND_DEPART 3 // you are using the hinted exit now; SV_SERVER follows
#define PC_KIND_VIEWER 4 // on a viewer connection: the pass was accepted, map data follows

#define PC_HINT_LEN 53 // 39 before the seam offset was added, 44 before the passage box; older clients read only those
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
    int side; // PC_SIDE_*: where its passage lies when that is not one of the map's borders (PC_SIDE_NONE: the border tells)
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
// (east meets west, north meets south). A passage further inland or in a
// corner of the map says on which side of its land it lies (pc_exit.side):
// past it the maker of the map has nothing one can reach from there. Both
// sides then use one seam offset: the passages' inner edges meet across the crossing axis and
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
    int side; // as in struct pc_exit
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

// The same with paired edge exits first, from PC_SEAM_RADIUS on: the land
// across the border belongs to the picture all the time, a door inland
// matters only to the one who stands at it (nearer, within PC_DOOR_RADIUS).
// Who stands on this area's own land past an inland passage gets no view of
// it: the next area would lie over the ground under his feet.
int pc_pick_hint(const struct pc_exit *exits, int count, const struct pc_who *w);

// which border a passage lies on
#define PC_SIDE_NONE 0
#define PC_SIDE_W 1
#define PC_SIDE_E 2
#define PC_SIDE_N 3
#define PC_SIDE_S 4

struct pc_box {
    int x0, y0, x1, y1; // the first and last tiles, inclusive
};

// The passage exit n belongs to: its box; returns the border it lies on.
int pc_passage(const struct pc_exit *exits, int count, int n, struct pc_box *b);

// A view across a paired exit follows the player: he says where he is (in
// the coordinates of the area he looks at), and the view's eye goes to the
// tile of the passage where he would arrive from there. Never further in.
void pc_eye(const struct pc_box *b, int x, int y, int *ex, int *ey);

// Light his own torch throws on a tile, as add_light() does. His distance
// to it, but never less than that of the eye at the passage: he can't put
// his light deeper into the area than he could stand.
int pc_torch(int strength, int x, int y, int eye_x, int eye_y, int tx, int ty);

// The mark that keeps regeneration waiting (regen.h) crosses a paired
// border in the save, as ticks left. since: seconds between save and load.
int pc_carry_ticks(int left, int since, int ticks_per_second, int longest);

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
#define PC_HINT_BOX 2 // the passage's box and side follow, the view takes EXT_CL_AREA positions and the target an early login (PRELOGIN_MAGIC)

int pc_encode_hint(unsigned char *buf, unsigned int id, int area, int mirror, unsigned int server, int port, int x, int y, const char *pass, int ex, int ey, int dx, int dy, int flags, const struct pc_box *box, int side);

// EXT_CL_AREA on a view: [PC_CL_POS][x s16][y s16], where the player is, in the viewed area's coordinates
#define PC_CL_POS 1
int pc_decode_pos(const unsigned char *p, int len, int *x, int *y);
int pc_encode_id(unsigned char *buf, int kind, unsigned int id); // cancel
int pc_encode_depart(unsigned char *buf, unsigned int id, int x, int y, int dir); // where the player will arrive, facing which way
int pc_encode_viewer(unsigned char *buf, int x, int y);

#endif
