/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Items bound to an account (Astonia 4), the part without world state. See
 * docs/binding.md.
 */

#ifndef BONDRULE_H
#define BONDRULE_H

struct item;

// May a character of this account have and wear the item?
int bond_allows(const struct item *in, unsigned int account);

void bond_item(struct item *in, unsigned int account);

// Takes the binding off, and anything else in the fields that were reserved
// before save version 4.
void bond_clear(struct item *in);

// Gifts for new characters (starter.h) have IF_GIFT, and so has whatever one of
// them was welded into. It stays bound for good, can't be lent, and nobody pays
// for it. Whoever works on gear sets value anew, so ask here what it is worth.
int item_price(const struct item *in);

// Somebody put something of his own into it: no later gift replaces it. Does
// nothing to anything else.
void gift_worked_on(struct item *in);

#endif
