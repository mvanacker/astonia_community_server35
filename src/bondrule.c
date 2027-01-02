/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Items bound to an account (Astonia 4), see bondrule.h.
 */

#include <string.h>

#include "server.h"
#include "item_id.h"
#include "bondrule.h"

int bond_allows(const struct item *in, unsigned int account) {
    return !(in->flags & IF_BONDACCOUNT) || (account && in->bond_account == account);
}

void bond_item(struct item *in, unsigned int account) {
    if (!account) return;
    in->flags |= IF_BONDACCOUNT;
    in->bond_account = account;
}

void bond_clear(struct item *in) {
    in->flags &= ~IF_BONDACCOUNT;
    in->bond_account = 0;
    in->armory = in->loan = 0;
    memset(in->dummy, 0, sizeof(in->dummy));
}

int item_price(const struct item *in) {
    return (in->flags & IF_GIFT) ? 0 : in->value;
}

void gift_worked_on(struct item *in) {
    if (in->ID == IID_STARTER_GIFT) in->ID = IID_GENERIC_SPECIAL;
}
