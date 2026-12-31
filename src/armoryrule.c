/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Clan armories (Astonia 4), see armoryrule.h.
 */

#include "server.h"
#include "armoryrule.h"
#include "bondrule.h"
#include "gearrule.h"

#define ON_LOAN (IF_NODEPOT | IF_NODROP | IF_NOJUNK | IF_NOENHANCE)

int armory_accepts(const struct item *in, unsigned int account) {
    if (in->armory || (in->flags & ON_LOAN)) return GEAR_SPECIAL;
    return gear_normal(in, account);
}

void armory_keep(struct item *in) {
    bond_clear(in);
    in->x = in->y = in->carried = in->contained = 0;
    in->flags &= ~IF_FORCEUPDATE;
}

void armory_lend(struct item *in, unsigned int nr, unsigned int loan, unsigned int account) {
    armory_keep(in);
    bond_item(in, account);
    in->armory = nr;
    in->loan = loan;
    in->flags |= IF_USED | ON_LOAN;
}

int armory_quality(const struct item *kept, int quality) {
    if (kept->complexity < 1) return kept->quality;
    return max(1, min(quality, (int)(kept->complexity * 12ll / 10)));
}
