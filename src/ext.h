/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Astonia 4 protocol extension (protocol version 4, see docs/protocol.md).
 * The old protocol has only a handful of free command codes, so every new
 * message travels inside one envelope with a sub-code and its own length:
 *
 *   server -> client  SV_EXT  [41][sub][len lo][len hi][len bytes]
 *   client -> server  CL_EXT  [42][sub][len][len bytes]   (len <= EXT_CL_MAX)
 *
 * Sub-codes are listed here; add new ones at the end and document them in
 * docs/protocol.md. A side that gets a sub-code it doesn't know skips it.
 */

#ifndef EXT_H
#define EXT_H

#define EXT_PROTOCOL 4 // first protocol version that has the envelope

#define EXT_CL_MAX 250 // payload limit for CL_EXT (the input buffer is 256 bytes)

// server -> client sub-codes
#define EXT_SV_HITCHANCE 1 // hit chance and its modifiers (Phase 2)
#define EXT_SV_INTENT 2 // enemy intent / attack telegraphs (Phase 2)
#define EXT_SV_ITEMIMPACT 3 // item-impact tooltip numbers (Phase 2)
#define EXT_SV_AREA 4 // smooth area transitions, if the server needs to say more (Phase 2)
#define EXT_SV_WORN 5 // what a player character in view wears (worn.h)
#define EXT_SV_LOOT 6 // area and auto looting (looting.h)
#define EXT_SV_MARKER 8 // quest marker above a character in view (dialogue.h)
#define EXT_SV_DIALOG 9 // dialogue window: a page, or close it (dialogue.h)
#define EXT_SV_COMBAT 7 // is the player in combat, which stops regeneration (regen.h)
#define EXT_SV_RECOVERY 11 // destroyed items that can be taken back (recovery.h)
#define EXT_SV_PARTY 10 // the party: members, their state, invitations (party.h)
#define EXT_SV_LOOTSHARE 12 // bodies with loot for each member of the party (lootshare.h, sent by looting.c)
#define EXT_SV_ARMORY 14 // the clan armory (armoryrule.h)
#define EXT_SV_CLASS 15 // class picks and the skills that came with them (classpick.h)
#define EXT_SV_QUESTS 16 // the open quests with their steps, places and the way there (questtrack.h)
#define EXT_SV_DUNGEON 17 // the random dungeon the player is in: explored parts, marks, state (docs/random-dungeons.md)
#define EXT_SV_LIMITS 18 // how far skills can be raised and items enhanced (nolimit.h)
#define EXT_SV_STASH 23 // the depot and bank of the account (stashrule.h)
#define EXT_SV_OPTIONS 20 // what the player can switch (options.h)
#define EXT_SV_MARKET 22 // the market (market.h)
#define EXT_SV_TRADE 21 // the trade window between two players (trade.h)
#define EXT_SV_PULSE 24 // demons in view that a Pulse would slay now (pulse.h)
#define EXT_SV_EFFECTS 25 // which effect places above the first 64 are in use (effectpick.h)

// client -> server sub-codes
#define EXT_CL_HITCHANCE 1 // ask for the hit chance against a character, if needed
#define EXT_CL_ITEMIMPACT 2 // ask for the impact of an item
#define EXT_CL_LOOT 3 // area and auto looting (looting.h)
#define EXT_CL_DIALOG 4 // dialogue window: subscribe, open, choose, close (dialogue.h)
#define EXT_CL_RECOVERY 6 // list, take back or describe destroyed items (recovery.h)
#define EXT_CL_KINDS 7 // the client can draw the kinds of demons (demonkind.h)
#define EXT_CL_AREA 8 // on a view of the next area: where the player is (preconnect.h)
#define EXT_CL_ARMORY 11 // the clan armory: list, give, borrow, return ... (armoryrule.h)
#define EXT_CL_CLASS 12 // class picks and the skills that came with them (classpick.h)
#define EXT_CL_QUESTS 13 // the quest log: subscribe, hide, guide, ask the way (questtrack.h)
#define EXT_CL_STASH 18 // the depot and bank of the account (stashrule.h)
#define EXT_CL_OPTIONS 15 // ask for the options, set one (options.h)
#define EXT_CL_MARKET 17 // the market (market.h)
#define EXT_CL_TRADE 16 // the trade window: ask, answer, offer, accept (trade.h)
#define EXT_CL_EFFECTS 19 // how many effects the client can hold at once (effectpick.h)

// Send an SV_EXT message to player nr; does nothing for clients below
// protocol 4. Returns 1 if sent.
int ext_send(int nr, int sub, const void *data, int len);

// Handle a CL_EXT message (called from player.c with the payload).
void ext_receive(int nr, int sub, const unsigned char *data, int len);

#endif
