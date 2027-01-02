/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Orbs of a single skill, see skillorb.h.
 *
 * The first use shows the finished item, the second one on the same item
 * makes it. Whatever speaks against it, the orb stays.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "bond.h"
#include "clan.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "drvlib.h"
#include "gearrule.h"
#include "item_id.h"
#include "log.h"
#include "map.h"
#include "nolimit.h"
#include "player.h"
#include "prof.h"
#include "skill.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "trade.h"
#include "skillorb.h"

// Every stat that special_item.c allows alone on an item, except the two no
// build wears, Bartering and Regenerate, and Perception and Stealth (the
// user's list, 2027-01-02). Such orbs from before still work.
// docs/skillorbs.md has the numbers.
const short skillorb_stats[] = {
    V_HP, V_ENDURANCE, V_MANA,
    V_WIS, V_INT, V_AGI, V_STR,
    V_DAGGER, V_STAFF, V_SWORD, V_TWOHAND,
    V_ATTACK, V_PARRY, V_WARCRY, V_TACTICS, V_SURROUND, V_SPEEDSKILL,
    V_BLESS, V_HEAL, V_FREEZE, V_MAGICSHIELD, V_FLASH, V_FIRE, V_PULSE,
    V_MEDITATE, V_IMMUNITY, V_DURATION, V_RAGE};
const int skillorb_cnt = ARRAYSIZE(skillorb_stats);

// What a stat on enhanced gear takes out of his backpack
#define STONE_KINDS 4
static const unsigned char stone_kind[STONE_KINDS] = {0x17, 0x15, 0x16, 0x18}; // from the weakest to the strongest
static const char *const stone_name[STONE_KINDS] = {"Earth", "Fiery", "Icy", "Hell"};

struct payment {
    int need, have; // strength
    int stones[STONE_KINDS], orbs; // how many of each kind, and strength out of Orbs of Enhancement
};

// What a player was shown. Items are remembered by serial and content.
struct offer {
    int cn, serial;
    int orb_serial, item_serial; // 0: nothing
    struct item item;
    struct payment pay;
    int time, tick;
};

static struct offer offers[MAXPLAYER];

int skillorb_stat(int in) {
    if (in < 1 || in >= MAXITEM || it[in].ID != IID_SKILLORB || it[in].driver != IDR_SKILLORB) return -1;

    return is_gear_stat(it[in].drdata[0]) ? it[in].drdata[0] : -1;
}

int skillorb_create(int stat) {
    int in;

    if (!is_gear_stat(stat) || !(in = create_item("skillorb"))) return 0;
    it[in].drdata[0] = stat;
    it[in].value = SKILLORB_VALUE;
    snprintf(it[in].name, sizeof(it[in].name), "Orb of %s", skill[stat].name);
    snprintf(it[in].description, sizeof(it[in].description), "Adds +1 %s to an item without it.", skill[stat].name);

    return in;
}

int skillorb_drop(int cn, int co) {
    int in, slot;

    for (slot = 30; slot < INVENTORYSIZE && ch[cn].item[slot]; slot++);
    if (slot == INVENTORYSIZE || !(in = skillorb_create(skillorb_stats[RANDOM(skillorb_cnt)]))) {
        elog("skillorb_drop(): could not give an orb to %s", ch[cn].name);
        return 0;
    }
    ch[cn].item[slot] = in;
    it[in].carried = cn;
    tel("skillorb", "what=found id=%d lvl=%d lord=%d skill=%d", ch[co].ID, ch[co].level, ch[cn].level, it[in].drdata[0]);
    dlog(co, in, "left by a demon lord");

    return in;
}

// "Attack +10, Parry +1"
static void stats_text(const struct item *in, char *buf, size_t size) {
    size_t len = 0;
    int n;

    buf[0] = 0;
    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] < 1 || !is_gear_stat(in->mod_index[n]) || len >= size) continue;
        len += snprintf(buf + len, size - len, "%s%s +%d", len ? ", " : "", skill[in->mod_index[n]].name, in->mod_value[n]);
    }
}

static void refuse(int cn, const struct item *in, int stat, int code) {
    char stats[160];

    stats_text(in, stats, sizeof(stats));
    switch (code) {
    case GEAR_LEFT_HAND:
        log_char(cn, LOG_SYSTEM, 0, "Shields and other things for the left hand can't be enhanced.");
        break;
    case GEAR_NOT_YOURS:
        log_char(cn, LOG_SYSTEM, 0, "The %s is bound to another account.", in->name);
        break;
    case GEAR_HAS_IT:
        log_char(cn, LOG_SYSTEM, 0, "Your %s has %s already. This orb only adds what is missing, an Orb of Enhancement makes it stronger.", in->name, skill[stat].name);
        break;
    case GEAR_FULL:
        log_char(cn, LOG_SYSTEM, 0, "Your %s can't hold another stat (%s). Three are the most.", in->name, stats);
        break;
    case GEAR_COMBINATION:
        if (stats[0]) log_char(cn, LOG_SYSTEM, 0, "No item like this can have %s together with what your %s has (%s).", skill[stat].name, in->name, stats);
        else log_char(cn, LOG_SYSTEM, 0, "%s can't be put on a weapon of this kind.", skill[stat].name);
        break;
    case GEAR_TOO_STRONG:
        log_char(cn, LOG_SYSTEM, 0, "Your %s has been enhanced too far (%s). This orb only works while no stat is above +1.", in->name, stats);
        break;
    default:
        if (!(in->flags & IF_WEAR)) log_char(cn, LOG_SYSTEM, 0, "You can only enhance equipment (items you can wear).");
        else if (in->flags & IF_NOENHANCE) log_char(cn, LOG_SYSTEM, 0, "The %s resists the magic of the orb.", in->name);
        else log_char(cn, LOG_SYSTEM, 0, "Only normal gear can be enhanced: no quest items, no tools and nothing bound to a single character.");
        break;
    }
    log_char(cn, LOG_SYSTEM, 0, "You still have the orb.");
}

// Is this still the item the player was shown?
static int unchanged(const struct item *now, const struct offer *o) {
    return now->serial == o->item_serial && !((now->flags ^ o->item.flags) & ~IF_FORCEUPDATE) &&
        !memcmp(now->mod_index, o->item.mod_index, sizeof(now->mod_index)) && !memcmp(now->mod_value, o->item.mod_value, sizeof(now->mod_value));
}

static double stone_gain(int cn) { // as in an Orb of Enhancement, base.c enchant_item()
    return (1.0 + get_support_prof(cn, P_ENHANCER) / 100.0) * (1.0 + clan_enhance_bonus(cn) / 100.0);
}

static int stone_nr(int in) {
    int n;

    if (it[in].ID != IID_ALCHEMY_INGREDIENT) return -1;
    for (n = STONE_KINDS - 1; n >= 0 && it[in].drdata[0] != stone_kind[n]; n--);
    return n;
}

// Magic stones and Orbs of Enhancement in the backpack pay. Stones go first,
// the weakest before the others, as far as they fit into the price; then the
// orbs, to the point; and only if that is not enough one stone more than fits.
// take 0: only counts. Returns whether it is enough.
static int pay(int cn, int need, struct payment *p, int take) {
    double more = stone_gain(cn);
    int slot[INVENTORYSIZE], worth[INVENTORYSIZE], cnt = 0, n, m, in, part, pass, rest = need;

    memset(p, 0, sizeof(*p));
    if (!need) return 1;
    p->need = need;
    for (n = 30; n < INVENTORYSIZE; n++) {
        if (!(in = ch[cn].item[n]) || trade_locked(cn, in)) continue;
        if (it[in].driver == IDR_ENCHANTITEM && it[in].quality > 1) p->have += it[in].quality - 1;
        if (stone_nr(in) == -1) continue;
        part = it[in].quality * more;
        p->have += part;
        for (m = cnt++; m > 0 && worth[m - 1] > part; m--) slot[m] = slot[m - 1], worth[m] = worth[m - 1];
        slot[m] = n, worth[m] = part;
    }
    if (p->have < need) return 0;

    for (pass = 0; pass < 2; pass++) {
        for (n = 0; n < cnt && rest > 0; n++) {
            if (slot[n] == -1 || (!pass && worth[n] > rest)) continue;
            in = ch[cn].item[slot[n]];
            p->stones[stone_nr(in)]++;
            rest -= worth[n];
            if (take) {
                ch[cn].item[slot[n]] = 0;
                destroy_item(in);
            }
            slot[n] = -1;
        }
        for (n = 30; !pass && n < INVENTORYSIZE && rest > 0; n++) {
            if (!(in = ch[cn].item[n]) || it[in].driver != IDR_ENCHANTITEM || it[in].quality < 2 || trade_locked(cn, in)) continue;
            part = min(rest, it[in].quality - 1);
            p->orbs += part;
            rest -= part;
            if (!take) continue;
            it[in].quality -= part;
            it[in].complexity = max(1, it[in].complexity - part);
            set_worth(it + in);
            it[in].flags |= IF_FORCEUPDATE;
        }
    }
    return 1;
}

static void pay_text(const struct payment *p, char *buf, size_t size) {
    size_t len = 0;
    int n;

    buf[0] = 0;
    for (n = 0; n < STONE_KINDS; n++) {
        if (p->stones[n] && len < size) len += snprintf(buf + len, size - len, "%s%d %s Stone%s", len ? ", " : "", p->stones[n], stone_name[n], p->stones[n] == 1 ? "" : "s");
    }
    if (p->orbs && len < size) snprintf(buf + len, size - len, "%s%s strength of your Orbs of Enhancement", len ? " and " : "", bignumber(p->orbs));
}

static void too_little(int cn, const struct item *in, int stat, const struct payment *p) {
    double more = stone_gain(cn);
    char buf[160];
    size_t len = 0;
    int n, each;

    for (n = 0; n < STONE_KINDS && len < sizeof(buf); n++) {
        each = max(1, (int)(stone_strength(stone_kind[n], 0) * more));
        len += snprintf(buf + len, sizeof(buf) - len, "%s%d %s", !n ? "" : n == STONE_KINDS - 1 ? " or "
                                                                                                : ", ",
                        (p->need - p->have + each - 1) / each, stone_name[n]);
    }
    log_char(cn, LOG_SYSTEM, 0, "\260c3%s +%d on your %s takes %s strength, as it is enhanced already. Magic stones and Orbs of Enhancement in your backpack pay for it, they have %s.",
             skill[stat].name, orb_plus(in), in->name, bignumber(p->need), bignumber(p->have));
    log_char(cn, LOG_SYSTEM, 0, "Still missing: about %s Stones. You still have the orb, and nothing was used.", buf);
}

static void show(int cn, const struct item *in, int stat, const struct payment *p) {
    struct item result = *in;
    char stats[160], cost[200];

    orb_apply(&result, stat);
    item_requirements(&result);
    stats_text(&result, stats, sizeof(stats));
    log_char(cn, LOG_SYSTEM, 0, "\260c3Your %s would have %s and be for level %d%s. The orb is used up%s. Use it again on the %s within %d seconds to go ahead.",
             in->name, stats, result.min_level, (result.needs_class & 8) ? " and arches only" : "",
             (in->flags & IF_BONDACCOUNT) ? "" : ", and the item is bound to your account: only your own characters can use it then, and you can't trade it any more",
             in->name, SKILLORB_TIME);
    if (!p->need) return;
    pay_text(p, cost, sizeof(cost));
    log_char(cn, LOG_SYSTEM, 0, "\260c3As it is enhanced already, that also takes %s strength from your backpack: %s.", bignumber(p->need), cost);
}

void skillorb_driver(int in, int cn) {
    int stat, in2, code, nr;
    struct payment p;
    struct item result;
    struct offer *o;
    char stats[160];

    if (!cn || it[in].carried != cn) return;
    if ((stat = skillorb_stat(in)) == -1) return;
    nr = ch[cn].player;
    if (!(ch[cn].flags & CF_PLAYER) || nr < 1 || nr >= MAXPLAYER) return;

    o = offers + nr;
    if (!(in2 = ch[cn].citem)) {
        log_char(cn, LOG_SYSTEM, 0, "Take the item that is to get %s%s and use it on the orb. You will see the result before anything happens.", skill[stat].name, nolimit_on ? "" : " +1");
        return;
    }
    if ((code = orb_check(it + in2, stat, ch[cn].sID))) {
        o->orb_serial = 0;
        refuse(cn, it + in2, stat, code);
        return;
    }
    if (orb_price(it + in2, stat)) {
        result = it[in2];
        orb_apply(&result, stat);
        item_requirements(&result);
        if (result.min_level > ITEM_LEVEL_MAX) {
            o->orb_serial = 0;
            log_char(cn, LOG_SYSTEM, 0, "No one could ever wear %s if it were any stronger. You still have the orb.", it[in2].name);
            return;
        }
    }
    if (!pay(cn, orb_price(it + in2, stat), &p, 0)) {
        o->orb_serial = 0;
        too_little(cn, it + in2, stat, &p);
        return;
    }

    if (o->cn != cn || o->serial != ch[cn].serial || !o->orb_serial || o->orb_serial != it[in].serial || realtime - o->time > SKILLORB_TIME || !unchanged(it + in2, o) || memcmp(&p, &o->pay, sizeof(p))) {
        o->cn = cn;
        o->serial = ch[cn].serial;
        o->orb_serial = it[in].serial;
        o->item_serial = it[in2].serial;
        o->item = it[in2];
        o->pay = p;
        o->time = realtime;
        o->tick = ticker;
        show(cn, it + in2, stat, &p);
        return;
    }
    if (ticker - o->tick < TICKS) return; // a double click is no answer
    o->orb_serial = 0;

    // from here on nothing can fail
    dlog(cn, in, "used up on %s", it[in2].name);
    remove_item_char(in);
    destroy_item(in);
    pay(cn, p.need, &p, 1);
    orb_apply(it + in2, stat);
    set_item_requirements(in2);
    set_item_name(in2);
    it[in2].flags |= IF_FORCEUPDATE;
    ch[cn].flags |= CF_ITEMS;
    bond_to(cn, in2);
    stats_text(it + in2, stats, sizeof(stats));
    dlog(cn, in2, "got %s from an orb (%s)", skill[stat].name, stats);
    tel("skillorb", "what=used id=%d lvl=%d skill=%d plus=%d stats=%d price=%d", ch[cn].ID, ch[cn].level, stat, gear_highest(it + in2), gear_stats(it + in2, (int[MAXMOD]){0}), p.need);
    look_item(cn, it + in2, -1);
}
