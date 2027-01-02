/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Force weld, unbinding and shrines of enhancement, see gearrule.h.
 */

#include "server.h"
#include "bondrule.h"
#include "gearrule.h"
#include "item_id.h"
#include "special_item.h"
#include "tool.h"

// Three single-stat items at +10 cost 41,250 orb strength and an orb would
// want 165,000 for the same three stats on one item. So the price grows with
// the +, up to where a weld saves the most.
static const struct {
    int plus, essence;
} weld_price[] = {
    {3, 1},
    {6, 2},
    {9, 3},
    {12, 5},
    {15, 8},
    {18, 12},
    {WELD_MAX_PLUS, 16},
};

int weld_essence(int plus) {
    int n;

    for (n = 0; n < (int)ARRAYSIZE(weld_price) - 1 && plus > weld_price[n].plus; n++);
    return weld_price[n].essence;
}

int unbind_essence(int plus) {
    return max(1, (plus + UNBIND_PLUS_PER_ESSENCE - 1) / UNBIND_PLUS_PER_ESSENCE);
}

int unbind_plus(int plus, int loss) {
    if (plus < 2) return plus;
    return plus - max(1, (plus * loss + 99) / 100);
}

int shrine_orb_strength(int depth) {
    return depth * ORB_SHRINE_PER_DEPTH;
}

int is_gear_stat(int v) {
    switch (v) {
    case V_WEAPON:
    case V_ARMOR:
    case V_SPEED:
    case V_DEMON:
    case V_LIGHT:
    case V_COLD:
        return 0;
    }
    return v >= 0 && v < V_MAX;
}

int gear_stats(const struct item *in, int stat[]) {
    int n, cnt = 0;

    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] > 0 && is_gear_stat(in->mod_index[n])) stat[cnt++] = in->mod_index[n];
    }
    return cnt;
}

int gear_highest(const struct item *in) {
    int n, high = 0;

    for (n = 0; n < MAXMOD; n++) {
        if (is_gear_stat(in->mod_index[n])) high = max(high, in->mod_value[n]);
    }
    return high;
}

int gear_plus(const struct item *in) {
    int n, high = gear_highest(in);

    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] > 0 && is_gear_stat(in->mod_index[n]) && in->mod_value[n] != high) return -1;
    }
    return high;
}

const char *gear_text(int code) {
    switch (code) {
    case GEAR_NO_ITEMS:
        return "Put the item you want to keep in the first place of your backpack and the one to use up in the second.";
    case GEAR_SPECIAL:
        return "Only normal gear can be worked on: no quest items, no tools and nothing bound to a single character.";
    case GEAR_LEFT_HAND:
        return "Shields and other things for the left hand can't be worked on, just as with orbs.";
    case GEAR_NOT_YOURS:
        return "One of these items is bound to another account.";
    case GEAR_SLOT:
        return "Both items must be worn in the same place.";
    case GEAR_NO_STATS:
        return "Both items need at least one stat an orb could raise.";
    case GEAR_UNEVEN:
        return "All stats of an item must have the same + for this.";
    case GEAR_PLUS:
        return "Both items must have the same +.";
    case GEAR_NOT_THERE:
        return "The second item doesn't have that stat.";
    case GEAR_HAS_IT:
        return "The first item has that stat already.";
    case GEAR_FULL:
        return "The first item can't hold another stat.";
    case GEAR_COMBINATION:
        return "No item can have those stats together.";
    case GEAR_NOT_BOUND:
        return "That item isn't bound to your account.";
    case GEAR_TOO_WEAK:
        return "There is no enhancement in that item to pay for it with.";
    case GEAR_GIFT:
        return "A gift of Ishtar is in that item, so it stays with your account for good.";
    case GEAR_TOO_STRONG:
        return "New stats can only be added while no stat is above +1.";
    }
    return "";
}

static int slots(const struct item *in) {
    int n, bits = 0;

    for (n = 0; n < 12; n++) {
        if (in->flags & (IF_WNHEAD << n)) bits |= 1 << n;
    }
    return bits;
}

// Normal gear, or why not. Shrines of welding always had the same rule for ID and driver.
int gear_normal(const struct item *in, unsigned int account) {
    if (!(in->flags & IF_USED) || !(in->flags & IF_WEAR) || in->driver) return GEAR_SPECIAL;
    if (in->ID && in->ID != IID_GENERIC_SPECIAL && in->ID != IID_HARDKILL && in->ID != IID_STARTER_GIFT) return GEAR_SPECIAL;
    if (in->flags & (IF_NOENHANCE | IF_QUEST | IF_LABITEM | IF_BONDTAKE | IF_BONDWEAR | IF_MONEY | IF_VOID)) return GEAR_SPECIAL;
    if (in->flags & IF_WNLHAND) return GEAR_LEFT_HAND;
    if (!bond_allows(in, account)) return GEAR_NOT_YOURS;
    return GEAR_OK;
}

static int allowed(const struct item *in, const int *stat, int cnt) {
    int n, m, k, found, need;

    for (n = 0; n < special_items; n++) {
        if (special_item[n].needflag && (in->flags & IF_WEAPON) && !(in->flags & special_item[n].needflag)) continue;
        for (m = need = found = 0; m < 3; m++) {
            if (special_item[n].mod_index[m] == -1) continue;
            need++;
            for (k = 0; k < cnt; k++) {
                if (stat[k] == special_item[n].mod_index[m]) found++;
            }
        }
        if (need == cnt && found == cnt) return 1;
    }
    return 0;
}

static int free_mod(const struct item *in) {
    int n;

    for (n = 0; n < MAXMOD; n++) {
        if (!in->mod_value[n]) return n;
    }
    return -1;
}

// Is there room for this stat, next to the ones it has?
static int one_more(const struct item *in, int stat) {
    int has[MAXMOD + 1], cnt = gear_stats(in, has), n;

    for (n = 0; n < cnt; n++) {
        if (has[n] == stat) return GEAR_HAS_IT;
    }
    if (cnt >= WELD_MAX_STATS || free_mod(in) == -1) return GEAR_FULL;
    has[cnt++] = stat;
    if (!allowed(in, has, cnt)) return GEAR_COMBINATION;

    return GEAR_OK;
}

int weld_check(const struct item *keep, const struct item *donor, int stat, int any_slot, int account) {
    int given[MAXMOD], n, code;

    if (!keep || !donor || keep == donor) return GEAR_NO_ITEMS;
    if ((code = gear_normal(keep, account)) || (code = gear_normal(donor, account))) return code;
    if (!any_slot && slots(keep) != slots(donor)) return GEAR_SLOT;
    if (!gear_plus(donor)) return GEAR_NO_STATS;
    if (!gear_plus(keep)) return GEAR_NO_STATS;
    if (gear_plus(keep) < 0 || gear_plus(donor) < 0) return GEAR_UNEVEN;
    if (gear_plus(keep) != gear_plus(donor)) return GEAR_PLUS;

    for (n = gear_stats(donor, given) - 1; n >= 0 && given[n] != stat; n--);
    if (n < 0) return GEAR_NOT_THERE;

    return one_more(keep, stat);
}

// Worth and repair costs are those of the enhancement that went in, not what
// an orb would have wanted for the result: else a weld would create money.
void weld_apply(struct item *keep, const struct item *donor, int stat) {
    int given[MAXMOD], cnt = gear_stats(donor, given), n = free_mod(keep);

    if (n < 0 || !cnt) return;
    keep->mod_index[n] = stat;
    keep->mod_value[n] = gear_highest(donor);
    keep->quality += donor->quality / cnt;
    keep->complexity += donor->complexity / cnt;
    keep->value = keep->quality * 10;
    keep->flags |= donor->flags & IF_GIFT;
    gift_worked_on(keep);
}

int orb_check(const struct item *in, int stat, int account) {
    int code = gear_normal(in, account);

    if (!code) code = one_more(in, stat);
    // All stats first, then enhancing: raised one after the other, three would
    // cost a quarter of what they cost together.
    if (!code && gear_highest(in) > 1) code = GEAR_TOO_STRONG;
    return code;
}

// Like a weld: worth and repair costs are those of a +1 alone, in the quality
// things are found with, not what an orb would have wanted beside other stats.
void orb_apply(struct item *in, int stat) {
    int n = free_mod(in);

    if (n < 0) return;
    in->mod_index[n] = stat;
    in->mod_value[n] = 1;
    in->quality += 275;
    in->complexity += 250;
    in->value = in->quality * 10;
    gift_worked_on(in);
}

int unbind_check(const struct item *in, int account) {
    int code;

    if (!in) return GEAR_NO_ITEMS;
    if ((code = gear_normal(in, account))) return code;
    if (!(in->flags & IF_BONDACCOUNT)) return GEAR_NOT_BOUND;
    if (in->flags & IF_GIFT) return GEAR_GIFT;
    if (gear_highest(in) < 2) return GEAR_TOO_WEAK;
    return GEAR_OK;
}

// what orbs spent on it, leaving out what several stats on one item cost extra
static long long effort(const struct item *in) {
    long long sum = 0;
    int n;

    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] > 0 && is_gear_stat(in->mod_index[n])) sum += in->mod_value[n] * (in->mod_value[n] + 1);
    }
    return sum;
}

void unbind_apply(struct item *in, int loss) {
    long long before = effort(in), after;
    int n;

    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] > 0 && is_gear_stat(in->mod_index[n])) in->mod_value[n] = unbind_plus(in->mod_value[n], loss);
    }
    after = effort(in);
    if (before > 0) {
        in->quality = max(1, (int)(in->quality * after / before));
        in->complexity = max(1, (int)(in->complexity * after / before));
        in->value = in->quality * 10;
    }
    if (gear_highest(in) < 10) in->needs_class &= ~8; // arches only from +10 on, see item_requirements()
    bond_clear(in);
}

// ---- gear caps ----

// The highest + a single-stat item can have for this level, the other way
// round of item_requirements() in tool.c.
int level2maxitem(int level) {

    if (level < 2) return 0;
    if (level < 3) return 1;
    if (level < 5) return 2;
    if (level < 10) return 3;
    if (level < 15) return 4;
    if (level < 17) return 5;
    if (level < 20) return 6;
    if (level < 23) return 7;
    if (level < 26) return 8;
    if (level < 30) return 9;
    if (level < 33) return 10;
    if (level < 36) return 11;
    if (level < 40) return 12;
    if (level < 43) return 13;
    if (level < 46) return 14;
    if (level < 50) return 15;
    if (level < 53) return 16;
    if (level < 56) return 17;
    if (level < 60) return 18;
    if (level < 63) return 19;

    return 20;
}

int cap_in_dungeon(int depth) {
    return max(1, level2maxitem(depth + CAP_DUNGEON_LEVELS));
}

int cap_in_lab(int level) {
    return max(1, level2maxitem(level + CAP_LAB_LEVELS));
}
