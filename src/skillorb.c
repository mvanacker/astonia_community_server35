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
#include "create.h"
#include "database.h"
#include "date.h"
#include "drvlib.h"
#include "gearrule.h"
#include "item_id.h"
#include "log.h"
#include "map.h"
#include "player.h"
#include "skill.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "skillorb.h"

// Every stat that special_item.c allows alone on an item, except the three no
// build wears: Hand to Hand, Bartering and Regenerate.
// docs/skillorbs.md has the numbers.
const short skillorb_stats[] = {
    V_HP, V_ENDURANCE, V_MANA,
    V_WIS, V_INT, V_AGI, V_STR,
    V_DAGGER, V_STAFF, V_SWORD, V_TWOHAND,
    V_ATTACK, V_PARRY, V_WARCRY, V_TACTICS, V_SURROUND, V_SPEEDSKILL,
    V_PERCEPT, V_STEALTH,
    V_BLESS, V_HEAL, V_FREEZE, V_MAGICSHIELD, V_FLASH, V_FIRE, V_PULSE,
    V_MEDITATE, V_IMMUNITY, V_DURATION, V_RAGE};
const int skillorb_cnt = ARRAYSIZE(skillorb_stats);

// What a player was shown. Items are remembered by serial and content.
struct offer {
    int cn, serial;
    int orb_serial, item_serial; // 0: nothing
    struct item item;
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

static void show(int cn, const struct item *in, int stat) {
    struct item result = *in;
    char stats[160];

    orb_apply(&result, stat);
    item_requirements(&result);
    stats_text(&result, stats, sizeof(stats));
    log_char(cn, LOG_SYSTEM, 0, "\260c3Your %s would have %s and be for level %d%s. The orb is used up%s. Use it again on the %s within %d seconds to go ahead.",
             in->name, stats, result.min_level, (result.needs_class & 8) ? " and arches only" : "",
             (in->flags & IF_BONDACCOUNT) ? "" : ", and the item is bound to your account: only your own characters can use it then, and you can't trade it any more",
             in->name, SKILLORB_TIME);
}

void skillorb_driver(int in, int cn) {
    int stat, in2, code, nr;
    struct offer *o;
    char stats[160];

    if (!cn || it[in].carried != cn) return;
    if ((stat = skillorb_stat(in)) == -1) return;
    nr = ch[cn].player;
    if (!(ch[cn].flags & CF_PLAYER) || nr < 1 || nr >= MAXPLAYER) return;

    o = offers + nr;
    if (!(in2 = ch[cn].citem)) {
        log_char(cn, LOG_SYSTEM, 0, "Take the item that is to get %s +1 and use it on the orb. You will see the result before anything happens.", skill[stat].name);
        return;
    }
    if ((code = orb_check(it + in2, stat, ch[cn].sID))) {
        o->orb_serial = 0;
        refuse(cn, it + in2, stat, code);
        return;
    }

    if (o->cn != cn || o->serial != ch[cn].serial || !o->orb_serial || o->orb_serial != it[in].serial || realtime - o->time > SKILLORB_TIME || !unchanged(it + in2, o)) {
        o->cn = cn;
        o->serial = ch[cn].serial;
        o->orb_serial = it[in].serial;
        o->item_serial = it[in2].serial;
        o->item = it[in2];
        o->time = realtime;
        o->tick = ticker;
        show(cn, it + in2, stat);
        return;
    }
    if (ticker - o->tick < TICKS) return; // a double click is no answer
    o->orb_serial = 0;

    // from here on nothing can fail
    dlog(cn, in, "used up on %s", it[in2].name);
    remove_item_char(in);
    destroy_item(in);
    orb_apply(it + in2, stat);
    set_item_requirements(in2);
    set_item_name(in2);
    it[in2].flags |= IF_FORCEUPDATE;
    ch[cn].flags |= CF_ITEMS;
    bond_to(cn, in2);
    stats_text(it + in2, stats, sizeof(stats));
    dlog(cn, in2, "got %s from an orb (%s)", skill[stat].name, stats);
    tel("skillorb", "what=used id=%d lvl=%d skill=%d plus=%d stats=%d", ch[cn].ID, ch[cn].level, stat, gear_highest(it + in2), gear_stats(it + in2, (int[MAXMOD]){0}));
    look_item(cn, it + in2, -1);
}
