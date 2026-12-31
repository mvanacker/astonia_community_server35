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

#endif
