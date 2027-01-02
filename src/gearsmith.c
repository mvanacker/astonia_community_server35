/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Force weld, unbinding and the shrines of welding, see gearsmith.h.
 *
 * Nothing happens before the player has seen the result and confirmed it.
 * Then everything is checked again and done in one go: essence paid, item
 * changed, donor gone, shrine used up. All of it belongs to one character and
 * is saved in one piece, so whatever happens in between (logout, area change,
 * crash) leaves either all of it done or nothing.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "bond.h"
#include "client.h"
#include "craft.h"
#include "craftrule.h"
#include "create.h"
#include "database.h"
#include "date.h"
#include "drdata.h"
#include "drvlib.h"
#include "essence.h"
#include "gearrule.h"
#include "nolimit.h"
#include "gearsmith.h"
#include "log.h"
#include "map.h"
#include "player.h"
#include "shrine.h"
#include "party.h"
#include "skill.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "trade.h"

enum { NOTHING,
       WELD,
       UNBIND };

// What a player was shown. Items are remembered by serial and content.
struct offer {
    int cn, serial;
    int what; // NOTHING: only standing at a shrine
    int stat;
    int keep_serial, donor_serial;
    struct item keep, donor;
    int time;
    int cost, loss; // essences, and for unbinding the percent he loses
    int field; // neither: with the help of a master, by command
    int shrine, shrine_serial, shrine_nr; // the item, 0: at the smith
};

static struct offer offers[MAXPLAYER];

static struct offer *offer_of(int cn) {
    int nr = ch[cn].player;
    struct offer *o;

    if (!(ch[cn].flags & CF_PLAYER) || nr < 1 || nr >= MAXPLAYER) return NULL;
    o = offers + nr;
    if (o->cn != cn || o->serial != ch[cn].serial) {
        memset(o, 0, sizeof(*o));
        o->cn = cn;
        o->serial = ch[cn].serial;
    }
    return o;
}

// "Attack +10, Parry +10"
static const char *stats_text(const struct item *in) {
    static char buf[4][160];
    static int which;
    char *p = buf[which = (which + 1) % 4];
    int n, len = 0;

    p[0] = 0;
    for (n = 0; n < MAXMOD; n++) {
        if (in->mod_value[n] < 1 || !is_gear_stat(in->mod_index[n]) || len >= 120) continue;
        len += snprintf(p + len, 160 - len, "%s%s +%d", len ? ", " : "", skill[in->mod_index[n]].name, in->mod_value[n]);
    }
    return p;
}

static struct item *item_at(int cn, int slot) {
    int in = ch[cn].item[slot];

    return in ? it + in : NULL;
}

// The smith in Aston has his price, whoever stands beside him.
static int essence_price(const struct offer *o, int plus) {
    int n = weld_essence(plus);

    if (o->shrine) n = max(1, n * WELD_SHRINE_PERCENT / 100);
    if ((o->shrine || o->field) && craft_master(o->cn, CRAFT_SMITH)) n = max(1, (n * CRAFT_WELD_PERCENT + 99) / 100);
    return n;
}

static int unbind_loss(const struct offer *o) { return o->field ? CRAFT_UNBIND_LOSS : UNBIND_LOSS_PERCENT; }

// how to answer: to the smith by talking, at a shrine with a command
static const char *how(const struct offer *o, const char *words) {
    static char buf[4][100];
    static int which;
    char *p = buf[which = (which + 1) % 4];

    snprintf(p, sizeof(buf[0]), "%s\260c4%s\260c0", o->shrine || o->field ? "/" : "", words);
    return p;
}

// the stats that can be moved now
static void list_welds(int cn, struct offer *o, char *reply, size_t size) {
    struct item *keep = item_at(cn, GEARSMITH_KEEP), *donor = item_at(cn, GEARSMITH_DONOR);
    int stat[MAXMOD], cnt, n, code = GEAR_NO_ITEMS, why;
    char words[80];
    size_t len = 0;

    cnt = donor ? gear_stats(donor, stat) : 0;
    if (keep && donor && !cnt) code = weld_check(keep, donor, -1, o->shrine, ch[cn].sID);
    for (n = 0; n < cnt; n++) {
        if ((why = weld_check(keep, donor, stat[n], o->shrine, ch[cn].sID))) {
            code = why;
            continue;
        }
        if (!len) len = snprintf(reply, size, "Your %s (%s) can get one stat of the %s (%s), which is used up:", keep->name, stats_text(keep), donor->name, stats_text(donor));
        snprintf(words, sizeof(words), "weld %s", skill[stat[n]].name);
        if (len < size) len += snprintf(reply + len, size - len, " %s", how(o, words));
    }
    if (len) {
        if (len < size) snprintf(reply + len, size - len, ". You will see the result before anything happens.");
    } else snprintf(reply, size, "%s", gear_text(code));
}

static int find_stat(const char *name) {
    int v;

    for (v = 0; v < V_MAX; v++) {
        if (is_gear_stat(v) && skill[v].name[0] && !strcasecmp(skill[v].name, name)) return v;
    }
    return -1;
}

static void remember(struct offer *o, int what, int stat, const struct item *keep, const struct item *donor) {
    o->what = what;
    o->stat = stat;
    o->keep = *keep;
    o->keep_serial = keep->serial;
    if (donor) {
        o->donor = *donor;
        o->donor_serial = donor->serial;
    }
    o->time = realtime;
}

// Is this still the item the player was shown?
static int unchanged(const struct item *now, const struct item *then, int serial) {
    return now && now->serial == serial && !((now->flags ^ then->flags) & ~IF_FORCEUPDATE) && now->quality == then->quality && now->complexity == then->complexity &&
        !memcmp(now->mod_index, then->mod_index, sizeof(now->mod_index)) && !memcmp(now->mod_value, then->mod_value, sizeof(now->mod_value));
}

static void offer_weld(int cn, struct offer *o, const char *name, char *reply, size_t size) {
    struct item *keep = item_at(cn, GEARSMITH_KEEP), *donor = item_at(cn, GEARSMITH_DONOR), result;
    int stat = find_stat(name), code;

    o->what = NOTHING;
    if (stat == -1) {
        snprintf(reply, size, "%s is no stat I know.", name);
        return;
    }
    if ((code = weld_check(keep, donor, stat, o->shrine, ch[cn].sID))) {
        snprintf(reply, size, "%s", gear_text(code));
        return;
    }
    result = *keep;
    weld_apply(&result, donor, stat);
    item_requirements(&result);
    remember(o, WELD, stat, keep, donor);
    o->cost = essence_price(o, gear_plus(donor));

    snprintf(reply, size, "Your %s would have %s, for level %d. The other item (%s, %s) is used up for good and the result is bound to your account%s. It takes %d Demon Essence%s, you have %d. %s to do it.",
             keep->name, stats_text(&result), result.min_level, donor->name, stats_text(donor), (result.flags & IF_GIFT) ? " and, with a gift of Ishtar in it, can never be unbound, lent or sold" : "",
             o->cost, o->cost == 1 ? "" : "s", essence_count(cn), how(o, o->shrine || o->field ? "weld confirm" : "confirm weld"));
}

static void offer_unbind(int cn, struct offer *o, char *reply, size_t size) {
    struct item *in = item_at(cn, GEARSMITH_KEEP), result;
    int code, cost;

    o->what = NOTHING;
    if (!in) {
        snprintf(reply, size, "Put the item to unbind in the first place of your backpack.");
        return;
    }
    if ((code = unbind_check(in, ch[cn].sID))) {
        snprintf(reply, size, "%s", gear_text(code));
        return;
    }
    result = *in;
    unbind_apply(&result, unbind_loss(o));
    item_requirements(&result);
    remember(o, UNBIND, 0, in, NULL);

    o->loss = unbind_loss(o);
    o->cost = cost = unbind_essence(gear_highest(in));
    snprintf(reply, size, "Your %s (%s) would be free to trade again, but only have %s, for level %d. It takes %d Demon Essence%s, you have %d. %s to do it.",
             in->name, stats_text(in), stats_text(&result), result.min_level, cost, cost == 1 ? "" : "s", essence_count(cn), how(o, o->field ? "unbind confirm" : "confirm unbind"));
}

#define SHRINE_USERS 4 // in drdata: IDs of those who have used it, as many as a group has

int gearsmith_shrine_used(int in, int cID) {
    const int *ID = (const int *)(it[in].drdata + SHRINE_USERS);
    int n;

    for (n = 0; n < PARTY_MAX; n++)
        if (ID[n] == cID) return 1;
    return 0;
}

static int shrine_used(const struct offer *o, const struct shrine_ppd *ppd, int cn) {
    if (o->shrine_nr == GEARSMITH_HERE) return gearsmith_shrine_used(o->shrine, ch[cn].ID);
    return ppd->used[o->shrine_nr / 32] >> (o->shrine_nr & 31) & 1;
}

static void use_shrine(const struct offer *o, struct shrine_ppd *ppd, int cn) {
    int *ID = (int *)(it[o->shrine].drdata + SHRINE_USERS), n;

    if (o->shrine_nr != GEARSMITH_HERE) {
        ppd->used[o->shrine_nr / 32] |= 1u << (o->shrine_nr & 31);
        return;
    }
    for (n = 0; n < PARTY_MAX - 1 && ID[n]; n++);
    ID[n] = ch[cn].ID;
}

static void changed(int cn, int in) {
    set_item_requirements(in);
    set_item_name(in);
    it[in].flags |= IF_FORCEUPDATE;
    ch[cn].flags |= CF_ITEMS;
}

// Everything can be different from when the offer was made, so all of it is checked again.
static void confirm(int cn, struct offer *o, int what, char *reply, size_t size) {
    struct item *keep = item_at(cn, GEARSMITH_KEEP), *donor = item_at(cn, GEARSMITH_DONOR);
    struct shrine_ppd *ppd = NULL;
    int in = ch[cn].item[GEARSMITH_KEEP], in2 = ch[cn].item[GEARSMITH_DONOR];
    int code, plus, cost;

    if (o->what != what || realtime - o->time > GEARSMITH_TIME) {
        o->what = NOTHING;
        snprintf(reply, size, "Tell me first what you want, then I will show you what comes of it.");
        return;
    }
    o->what = NOTHING;
    if (trade_refuses(cn, in) || (what == WELD && trade_refuses(cn, in2))) {
        snprintf(reply, size, "Nothing that is on offer in a trade.");
        return;
    }
    if (!unchanged(keep, &o->keep, o->keep_serial) || (what == WELD && !unchanged(donor, &o->donor, o->donor_serial))) {
        snprintf(reply, size, "These are not the items I looked at. Let us start over.");
        return;
    }
    if (what == WELD) code = weld_check(keep, donor, o->stat, o->shrine, ch[cn].sID);
    else code = unbind_check(keep, ch[cn].sID);
    if (code) {
        snprintf(reply, size, "%s", gear_text(code));
        return;
    }
    plus = gear_highest(what == WELD ? donor : keep);
    cost = what == WELD ? essence_price(o, plus) : unbind_essence(plus);
    if (cost != o->cost || (what == UNBIND && o->loss != unbind_loss(o))) { // a master came or went
        snprintf(reply, size, "The price is another one now. Let us start over.");
        return;
    }
    if (o->shrine) {
        ppd = set_data(cn, DRD_RANDOMSHRINE_PPD, sizeof(struct shrine_ppd));
        if (!ppd || o->shrine_nr < 0 || o->shrine_nr >= MAXSHRINE || shrine_used(o, ppd, cn)) {
            snprintf(reply, size, "The magic of this place will only work once.");
            return;
        }
    }

    if (!essence_pay(cn, cost)) {
        snprintf(reply, size, "That takes %d Demon Essence%s, and you have %d.", cost, cost == 1 ? "" : "s", essence_count(cn));
        return;
    }

    // paid: from here on nothing can fail
    if (what == WELD) {
        dlog(cn, in2, "used up for a weld (%s of %s into %s of %s)", skill[o->stat].name, donor->name, keep->name, stats_text(keep));
        weld_apply(keep, donor, o->stat);
        remove_item_char(in2);
        destroy_item(in2);
        if (ppd) {
            use_shrine(o, ppd, cn);
            sendquestlog(cn, ch[cn].player);
        }
        changed(cn, in);
        bond_to(cn, in);
        dlog(cn, in, "welded (%s), %d essences", stats_text(keep), cost);
        tel("weld", "id=%d lvl=%d plus=%d stats=%d n=%d shrine=%d", ch[cn].ID, ch[cn].level, plus, (int)gear_stats(keep, (int[MAXMOD]){0}), cost, o->shrine ? o->shrine_nr : 0);
        snprintf(reply, size, "It is done: %s, with %s.", keep->name, stats_text(keep));
        o->shrine = 0;
    } else {
        unbind_apply(keep, o->loss);
        changed(cn, in);
        dlog(cn, in, "unbound (%s), %d essences", stats_text(keep), cost);
        tel("unbind", "id=%d lvl=%d plus=%d n=%d", ch[cn].ID, ch[cn].level, plus, cost);
        snprintf(reply, size, "It is done: your %s has %s now, and you may give it to whom you like.", keep->name, stats_text(keep));
    }
}

int gearsmith_hears(int cn, const char *line, char *reply, size_t size) {
    struct offer *o;
    const char *p;
    char said[80];
    int n = 0;

    // what is between the quotes
    if (!(p = strchr(line, '"'))) return 0;
    for (p++; isspace((unsigned char)*p); p++);
    while (*p && *p != '"' && n < (int)sizeof(said) - 1) said[n++] = *p++;
    while (n > 0 && (isspace((unsigned char)said[n - 1]) || said[n - 1] == '.' || said[n - 1] == '!')) n--;
    said[n] = 0;

    if (!(o = offer_of(cn))) return 0;

    if (!strcasecmp(said, "repeat")) {
        snprintf(reply, size, "I can \260c4weld\260c0 a stat from one item to another of the same kind, which uses up the other item, or \260c4unbind\260c0 what is bound to your account, which costs a part of its strength. Both are paid with Demon Essence, which only demon lords have.");
        return 1;
    }
    if (strncasecmp(said, "weld", 4) && strcasecmp(said, "unbind") && strcasecmp(said, "confirm weld") && strcasecmp(said, "confirm unbind")) return 0;

    if (o->shrine || o->field) { // that is far away
        o->shrine = o->field = 0;
        o->what = NOTHING;
    }
    if (!strcasecmp(said, "weld")) {
        o->what = NOTHING;
        list_welds(cn, o, reply, size);
    } else if (!strncasecmp(said, "weld ", 5)) offer_weld(cn, o, said + 5, reply, size);
    else if (!strcasecmp(said, "unbind")) offer_unbind(cn, o, reply, size);
    else if (!strcasecmp(said, "confirm weld")) confirm(cn, o, WELD, reply, size);
    else if (!strcasecmp(said, "confirm unbind")) confirm(cn, o, UNBIND, reply, size);
    else return 0;

    return 1;
}

void gearsmith_shrine(int cn, int in, int nr) {
    struct offer *o = offer_of(cn);
    char reply[600];

    if (!o) return;
    o->field = 0;
    o->shrine = in;
    o->shrine_serial = it[in].serial;
    o->shrine_nr = nr;
    o->what = NOTHING;
    log_char(cn, LOG_SYSTEM, 0, "Here you can weld one stat from any item to any other, once. The item you want to keep goes in the first place of your backpack and the one to use up in the second.");
    list_welds(cn, o, reply, sizeof(reply));
    log_char(cn, LOG_SYSTEM, 0, "%s", reply);
}

void gearsmith_command(int cn, const char *args) {
    struct offer *o = offer_of(cn);
    char reply[600], name[80];
    int n;

    if (!o) return;
    if (!o->shrine || it[o->shrine].serial != o->shrine_serial || !it[o->shrine].x || map_dist(ch[cn].x, ch[cn].y, it[o->shrine].x, it[o->shrine].y) > 3) {
        if (o->shrine || !o->field) o->what = NOTHING;
        o->shrine = 0;
        if (!(o->field = craft_master(cn, CRAFT_SMITH) != 0)) {
            o->what = NOTHING;
            log_char(cn, LOG_SYSTEM, 0, "Touch a shrine of welding first, deep in the random dungeons%s. The smith in Aston only needs to be told what to do.", crafts_on ? ", or stand beside a master smith" : "");
            return;
        }
    }
    while (isspace((unsigned char)*args)) args++;
    snprintf(name, sizeof(name), "%s", args);
    for (n = strlen(name); n > 0 && isspace((unsigned char)name[n - 1]); n--) name[n - 1] = 0;

    if (!name[0]) {
        o->what = NOTHING;
        list_welds(cn, o, reply, sizeof(reply));
    } else if (!strcasecmp(name, "confirm")) confirm(cn, o, WELD, reply, sizeof(reply));
    else offer_weld(cn, o, name, reply, sizeof(reply));
    log_char(cn, LOG_SYSTEM, 0, "%s", reply);
}

// /unbind: with the help of a master enhancer, anywhere. 0: no such command
int gearsmith_unbind(int cn, const char *args) {
    struct offer *o = offer_of(cn);
    char reply[600];

    if (!o || !crafts_on) return 0;
    while (isspace((unsigned char)*args)) args++;
    if (o->shrine || !o->field) o->what = NOTHING;
    o->shrine = 0;
    if (!(o->field = craft_master(cn, CRAFT_ENHANCER) != 0)) {
        o->what = NOTHING;
        log_char(cn, LOG_SYSTEM, 0, "Stand beside a master enhancer first. The smith in Aston can unbind too, at a greater loss.");
        return 1;
    }
    if (!strcasecmp(args, "confirm")) confirm(cn, o, UNBIND, reply, sizeof(reply));
    else offer_unbind(cn, o, reply, sizeof(reply));
    log_char(cn, LOG_SYSTEM, 0, "%s", reply);

    return 1;
}

int gearsmith_orb_shrine(int cn, int depth) { return gearsmith_orb_add(cn, depth, shrine_orb_strength(depth)); }

int gearsmith_orb_add(int cn, int depth, int add) {
    int n, in = ch[cn].citem;

    if (!in || it[in].driver != IDR_ENCHANTITEM) {
        for (n = 30; n < INVENTORYSIZE && (!(in = ch[cn].item[n]) || it[in].driver != IDR_ENCHANTITEM || trade_locked(cn, in)); n++);
        if (n == INVENTORYSIZE) return 0;
    }
    if (add < 1 || it[in].quality > 100000000 || it[in].complexity > 100000000) return 0;

    it[in].quality += add;
    it[in].complexity += add;
    set_worth(it + in);
    it[in].flags |= IF_FORCEUPDATE;
    ch[cn].flags |= CF_ITEMS;
    dlog(cn, in, "shrine of enhancement (lvl %d): %d more strength", depth, add);
    tel("orbshrine", "id=%d lvl=%d depth=%d n=%d", ch[cn].ID, ch[cn].level, depth, add);
    if (nolimit_on) log_char(cn, LOG_SYSTEM, 0, "A warm hand closes around your orb. New Strength: %s.", bignumber(it[in].quality));
    else log_char(cn, LOG_SYSTEM, 0, "A warm hand closes around your orb. New Strength: %s, new Complexity: %s.", bignumber(it[in].quality), bignumber(it[in].complexity));

    return 1;
}
