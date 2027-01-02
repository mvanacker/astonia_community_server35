/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Trade between two players (Astonia 4): a window in which both see what they
 * give and get, and which asks twice. What is on offer stays in its owner's
 * backpack until both have confirmed, and is locked there. See docs/trade.md
 * and docs/protocol.md, "Trade window". Pure rules in traderule.h.
 */

#ifndef TRADE_H
#define TRADE_H

void trade_receive(int nr, const unsigned char *data, int len); // EXT_CL_TRADE
void trade_tick(void); // once a tick: ends what is no longer possible
void trade_send(int nr); // what changed for this player

int trade_open(int cn); // does he have the window open?
int trade_locked(int cn, int in); // is the item on offer?
unsigned int trade_gold_offered(int cn); // silver he offers. It stays in his purse, so who takes some from there asks
int trade_refuses(int cn, int in); // the same, and tells him. For everything that moves, uses or sells an item of the backpack

#endif
