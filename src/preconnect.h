/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Area pre-connect (Astonia 4): seamless area changes through predictable
 * exits. The area a player stands in tells a protocol 4 client about a
 * nearby exit to another area (EXT_SV_AREA hint with a one-time pass); the
 * client opens a second, view-only connection to the target area with that
 * pass, and when the player steps through it shows that view instead of
 * freezing and fading. See docs/protocol.md, "Area pre-connect".
 */

#ifndef PRECONNECT_H
#define PRECONNECT_H

// low byte: protocol version; sent in place of the login magic 0x8fd461xx
#define PRECONNECT_MAGIC 0x8fd46a00

// the same for a login announced ahead: name and password as in a login,
// which follows later on the same connection
#define PRELOGIN_MAGIC 0x8fd46b00

// once per tick from the main loop: exit hints and viewers
void preconnect_tick(void);

// read_login(): a viewer login (magic PRECONNECT_MAGIC). Takes the login
// data from the input buffer.
void preconnect_login(int nr, const char *name, const char *pass, unsigned int magic);

// read_login(): name and password of a login to come (magic PRELOGIN_MAGIC)
void preconnect_early(int nr, const char *name, char *password);

// player_map() of a viewer: did the light come along with the player since
// the last call, and how much of it falls on a tile
int preconnect_view_moved(int nr);
int preconnect_view_light(int nr, int x, int y);

// tick_player(): input and checks of a viewer (state ST_VIEWER). Its map
// is sent by tick_player() while player[nr]->cn is set (the viewer is live).
void preconnect_viewer_tick(int nr);

// exit_player(): the connection of a viewer is going away
void preconnect_viewer_closed(int nr);

// change_area(): the character is about to be sent to area/x/y on
// server/port; tells the client if that is the exit it was hinted
void preconnect_depart(int cn, int area, int x, int y, unsigned int server, int port);

// teleport_driver(): a player steps on exit item in. If it is a paired
// edge exit, sets *x, *y to the mirrored spot in the target area, marks
// the character (CF_SEAMCROSS) and returns 1.
int preconnect_seam(int in, int cn, int *x, int *y);

// tick_login(): did this character arrive through a paired edge exit? Then
// it keeps its facing and is dropped without firing a step trap. Clears
// the mark.
int preconnect_arrive(int cn);

// database thread (DT_PRECONNECT)
void preconnect_db(char *opt1, char *opt2);

#endif
