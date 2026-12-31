/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Items bound to an account (Astonia 4): enhancing an item binds it to the
 * account that did it. Every character of the account can use it, nobody
 * else. Drops and orbs stay free to trade. See docs/binding.md.
 */

#ifndef BOND_H
#define BOND_H

#include "bondrule.h"

#define BOND_CONFIRM 30 // seconds in which the player has to repeat what binds an item

int bond_mine(int cn, int in); // may cn have and wear the item?

// Something is about to bind item in. Returns 1 if the player may go ahead:
// it is bound to him already, or he was told and does it again. how: what he
// has to do again, as in "Use the orb".
int bond_confirm(int cn, int in, const char *how);

void bond_to(int cn, int in); // binds the item to cn's account and tells him

#endif
