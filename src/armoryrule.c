/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Clan armories (Astonia 4), see armoryrule.h.
 */

#include <string.h>

#include "server.h"
#include "armoryrule.h"
#include "bondrule.h"
#include "gearrule.h"

#define ON_LOAN (IF_NODEPOT | IF_NODROP | IF_NOJUNK | IF_NOENHANCE)

int armory_accepts(const struct item *in, unsigned int account) {
    if (in->armory || (in->flags & ON_LOAN)) return GEAR_SPECIAL;
    if (in->flags & IF_GIFT) return GEAR_GIFT;
    return gear_normal(in, account);
}

const char *armory_refusal(int code) {
    switch (code) {
    case GEAR_LEFT_HAND:
        return "The armory takes no shields or other things for the left hand.";
    case GEAR_GIFT:
        return "A gift of Ishtar is in that item, it can't be lent.";
    case GEAR_NOT_YOURS:
        return "That item is bound to another account.";
    default:
        return "The armory only takes normal gear: no quest items, no tools, nothing borrowed.";
    }
}

int armory_rights(int rank) {
    return (rank >= ARMORY_RANK_BORROW ? ARMORY_MAY_BORROW : 0) | (rank >= ARMORY_RANK_RECALL ? ARMORY_MAY_RECALL : 0) | (rank >= ARMORY_RANK_DESTROY ? ARMORY_MAY_DESTROY : 0);
}

static unsigned char *put32(unsigned char *p, unsigned int v) {
    p[0] = v & 255;
    p[1] = (v >> 8) & 255;
    p[2] = (v >> 16) & 255;
    p[3] = v >> 24;
    return p + 4;
}

static unsigned char *put_text(unsigned char *p, const char *text, size_t size) {
    size_t len = strnlen(text, size - 1);

    *p = len;
    memcpy(p + 1, text, len);
    return p + 1 + len;
}

int armory_pack(unsigned char *buf, const struct armory_entry *e) {
    unsigned char *p = buf;

    p = put32(p, e->nr);
    p = put32(p, e->sprite);
    *p++ = min(max(e->level, 0), 255);
    *p++ = e->who;
    p = put32(p, e->since);
    p = put_text(p, e->name, sizeof(e->name));
    p = put_text(p, e->stats, sizeof(e->stats));
    p = put_text(p, e->borrower, sizeof(e->borrower));

    return p - buf;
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
