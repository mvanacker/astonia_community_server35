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

#define PC_HINT_LEN 39
#define PC_CANCEL_LEN 5
#define PC_DEPART_LEN 5
#define PC_VIEWER_LEN 5

// one cross-area exit (an IDR_TELEPORT item with a target area)
struct pc_exit {
    int x, y; // where the exit is
    int area, tx, ty; // where it leads
    int min_level, max_level; // the door's level limits (0: none)
    int archonly; // only arches may pass
    int branonly; // only arches who have seen the Brannington transport
};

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
int pc_encode_hint(unsigned char *buf, unsigned int id, int area, int mirror, unsigned int server, int port, int x, int y, const char *pass, int ex, int ey);
int pc_encode_id(unsigned char *buf, int kind, unsigned int id); // cancel and depart
int pc_encode_viewer(unsigned char *buf, int x, int y);

#endif
