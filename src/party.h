/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Parties (Astonia 4): players who chose to play together, up to PARTY_MAX.
 * They share kill exp when near (killshare.c), have a chat channel, and
 * don't hurt each other with area spells. docs/groups.md has the design.
 *
 * The code says party because "group" is taken: ch[].group is the NPC
 * faction and chat channel 11 (Group) is for finding partners.
 *
 * party_logic.c holds the rules without the server (tests/unit/party_test.c),
 * party.c the database, the messages between areas, commands and sending.
 */

#ifndef PARTY_H
#define PARTY_H

#define PARTY_MAX 6 // members in one party

#define PARTY_INVITE_SECONDS 60 // an invitation can be accepted this long
#define PARTY_DECLINE_SECONDS 300 // no new invitation from the same player after a no
#define PARTY_INVITES_OUT 5 // open invitations one player can have sent
#define PARTY_INVITES_IN 5 // open invitations one player can have received
#define PARTY_AWAY_SECONDS 600 // a member who is offline longer than this has left
#define PARTY_SEEN_SECONDS 60 // how often online members are written down as seen
#define PARTY_HELP_SECONDS 120 // a blow, a spell or a heal counts this long: later, no share of kills others make
#define PARTY_FIGHT_SECONDS 30 // and this long he is fighting: pentagrams call more demons for him (demonkind.h)
#define PARTY_VIEW_TILES DISTMAX // clients get the position of members this near

#define PARTY_CHANNEL 14 // chat channel, see cname[] in chat.c
#define PARTY_CHAT_CHANGED 1040 // messages between areas: "<party>:<cID>,<cID>,...", these characters' party changed
#define PARTY_CHAT_INVITE 1041 // "<cID>:<inviter cID>:<seconds>:<inviter name>"
#define PARTY_CHAT_STATUS 1042 // "<party>:<cID>:<hello>:<level>:<class>:<hp>:<mana>:<area>:<mirror>"

// ----- rules (party_logic.c) -----

struct party_row {
    int cID;
    int joined, seen; // unix time
    int class; // CF_WARRIOR, CF_MAGE, CF_ARCH
    int exp;
    char name[40];
};

struct party {
    int ID; // 0: no party
    int leader; // cID
    int cnt;
    struct party_row m[PARTY_MAX]; // oldest member first
};

enum {
    PARTY_OK,
    PARTY_SELF,
    PARTY_NOT_LEADER,
    PARTY_FULL,
    PARTY_HAS_PARTY, // the target is in a party already
    PARTY_ASKED, // an invitation is still open
    PARTY_DECLINED, // said no a moment ago
    PARTY_OUTBOX, // too many open invitations sent
    PARTY_INBOX, // too many open invitations received
    PARTY_STALE // the invitation leads nowhere any more
};

struct party_asked { // what the database knows about earlier invitations
    int age; // seconds since the last one from this player to this target, -1: none
    int declined; // that one was declined
    int out, in; // open ones the player sent, the target received
};

int party_find(const struct party *p, int cID); // index or -1
int party_add(struct party *p, const struct party_row *r); // 0: full or already in
int party_remove(struct party *p, int cID, int now); // 0: not a member; passes the lead on
int party_prune(struct party *p, int now, struct party_row gone[PARTY_MAX]); // removes who was away too long, returns how many
int party_over(const struct party *p); // nobody left to play with
int party_may_invite(const struct party *p, int cID, int target, int target_has_party, const struct party_asked *asked);
int party_may_accept(const struct party *p, int inviter);

// a member as sent to clients
struct party_view {
    int cID, cn; // cn 0: not near
    int flags; // PVF_*
    int level, class; // class: 1 warrior, 2 mage, 4 arch
    int hp, mana; // percent
    int area, mirror; // 0: offline
    int x, y; // 0: not near
    char name[40];
};

#define PVF_LEADER 1
#define PVF_YOU 2
#define PVF_ONLINE 4

#define PARTY_KIND_ROSTER 1
#define PARTY_KIND_UPDATE 2
#define PARTY_KIND_INVITE 3

#define PARTY_REC_LEN 18 // a member without the name
#define PARTY_WIRE_MAX (8 + PARTY_MAX * (PARTY_REC_LEN + 1 + 40))

int party_same_view(const struct party_view *a, const struct party_view *b);
int party_encode_roster(unsigned char *buf, int ID, const struct party_view *v, int cnt);
int party_encode_update(unsigned char *buf, const struct party_view *now, const struct party_view *old, int cnt); // 0: nothing changed
int party_encode_invite(unsigned char *buf, int cID, int seconds, const char *name);

// ----- server (party.c) -----

int party_id(int cn); // the party player cn is in, 0: none

// The characters (cID) of player cn's party, himself included; 0: he has none.
int party_members(int cn, int cID[PARTY_MAX]);

// Which members of a party are near character co (a kill), take part and may
// share in it: online in this area, alive, connected, has helped lately, near
// by killshare_party_near(). Fills who[] with character numbers, returns how many.
int party_near(int ID, int co, int who[PARTY_MAX]);

// The members who are near a place and have helped within PARTY_FIGHT_SECONDS.
int party_fighting(int ID, int x, int y, int who[PARTY_MAX]);

// Player cn struck at co, hit or miss, cast something at him or healed him.
// Counts as help if co is a monster or a member of his party.
void party_help(int cn, int co);

// Things that come one at a time go round: when player cn last had a turn
// (0: not yet), and he takes one now. Forgotten when he leaves the area.
int party_fights(int cn); // has he helped within PARTY_FIGHT_SECONDS
unsigned int party_last_turn(int cn);
void party_take_turn(int cn);

// Area spells spare members of the caster's party where PvP would let them
// hit. A duel between two members in an arena is still a fight.
int party_spares(int cn, int co);

int party_command(int cn, char *ptr); // chat commands: -1 not one of ours, 0 try again next tick, 1 done
void party_chat(int channel, char *text); // a PARTY_CHAT_* message arrived
void party_tick(void); // main loop
void party_db(char *opt1, char *opt2); // database thread

#endif
