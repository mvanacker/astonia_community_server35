/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Gear for new characters in the game, see starter.h.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "client.h"
#include "create.h"
#include "database.h"
#include "drdata.h"
#include "drvlib.h"
#include "log.h"
#include "map.h"
#include "player.h"
#include "regen.h"
#include "special_item.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "weaponrule.h"
#include "starter.h"

// The first set is the one from zones/generic/player.chr.
void starter_new(int cn) {
    struct starter_ppd *p = set_data(cn, DRD_STARTER_PPD, sizeof(struct starter_ppd));
    int n;

    if (!p) return;
    p->given = 1;
    for (n = 0; n < INVENTORYSIZE; n++) {
        if (n >= 12 && n < 30) continue; // spells
        if (ch[cn].item[n]) starter_mark(it + ch[cn].item[n], ch[cn].sID);
    }
}

static const char *stat_name(int stat) {
    int n;

    for (n = 0; n < special_items; n++)
        if (special_item[n].mod_index[0] == stat && special_item[n].mod_index[1] == -1) return special_item[n].name;
    return "Ishtar";
}

static int make(int cn, const char *base, int stat, int bonus) {
    int in, n;

    if (!(in = create_item((char *)base))) return 0;
    if (bonus) {
        for (n = 0; n < MAXMOD && it[in].mod_index[n]; n++);
        if (n < MAXMOD) {
            it[in].mod_index[n] = stat;
            it[in].mod_value[n] = bonus;
        }
        snprintf(it[in].description, sizeof(it[in].description), "%s of %s, a gift of Ishtar.", it[in].name, stat_name(stat));
    }
    set_item_requirements(in);
    starter_mark(it + in, ch[cn].sID);
    return in;
}

static void name_it(char *buf, int size, int in, int stat, int bonus) {
    int len = strlen(buf);

    len += snprintf(buf + len, size - len, "%s%s", len ? ", " : "", it[in].name);
    if (bonus && len < size) snprintf(buf + len, size - len, " (%s +%d)", stat_name(stat), bonus);
}

// Put on what fits an empty place, replaces an older gift, or is better than
// plain gear of his own, which goes into his backpack. Anything with a bonus
// he chose himself stays on, and the gift goes into the backpack.
static int put_on(int cn, int in, int slot) {
    int old = ch[cn].item[slot];

    if (old && !starter_may_replace(it + old, it + in)) return 0;
    if (!can_wear(cn, in, slot)) return 0;
    if (old && !starter_is_gift(it + old)) {
        if (!store_item(cn, old)) return 0;
    } else if (old) {
        dlog(cn, old, "replaced by a better gift");
        remove_item_char(old);
        destroy_item(old);
    }
    ch[cn].item[slot] = in;
    it[in].carried = cn;
    return 1;
}

static int free_places(int cn) {
    int n, cnt = 0;

    for (n = 30; n < INVENTORYSIZE; n++)
        if (!ch[cn].item[n]) cnt++;
    return cnt;
}

static void give(int cn, int tier, int first) {
    struct starter_hero h;
    struct starter_piece piece[STARTER_PIECES];
    char thing[STARTER_THINGS][40], worn[400] = "", packed[400] = "";
    int n, in, cnt, old, on = 0, pack = 0, spare = 0;

    h.flags = ch[cn].flags;
    h.raised = ch[cn].value[1];
    h.held = (in = ch[cn].item[WN_RHAND]) ? weaponrule_skill(it + in) : 0;

    cnt = starter_gear(&h, tier, piece);
    for (n = 0; n < cnt; n++) {
        if (!(in = make(cn, piece[n].base, piece[n].stat, piece[n].bonus))) continue;
        if ((old = ch[cn].item[piece[n].slot]) && starter_as_good(it + old, it + in)) {
            destroy_item(in);
            spare++;
        } else if (put_on(cn, in, piece[n].slot)) {
            name_it(worn, sizeof(worn), in, piece[n].stat, piece[n].bonus);
            on++;
        } else if (store_item(cn, in)) {
            name_it(packed, sizeof(packed), in, piece[n].stat, piece[n].bonus);
            pack++;
        } else destroy_item(in);
    }

    cnt = starter_things(&h, tier, thing);
    for (n = 0; n < cnt; n++) {
        if (!(in = make(cn, thing[n], 0, 0))) continue;
        if (store_item(cn, in)) {
            name_it(packed, sizeof(packed), in, 0, 0);
            pack++;
        } else destroy_item(in);
    }
    ch[cn].flags |= CF_ITEMS;
    update_char(cn);

    if (on || pack) log_char(cn, LOG_SYSTEM, 0, "\260c3Ishtar sees how far thou hast come, and sends thee gifts.");
    if (on) log_char(cn, LOG_SYSTEM, 0, "Thou wearest now: %s.", worn);
    if (pack) log_char(cn, LOG_SYSTEM, 0, "In thy backpack: %s.", packed);
    if (first && (on || pack)) log_char(cn, LOG_SYSTEM, 0, "If you don't want such gifts, switch them off in the settings or with /gifts off.");
    tel("starter", "id=%d lvl=%d tier=%d worn=%d packed=%d spare=%d", ch[cn].ID, ch[cn].level, starter_tier[tier].level, on, pack, spare);
}

void starter_check(int cn) {
    static struct {
        int serial, tier;
    } told[MAXPLAYER]; // that his backpack is full
    struct starter_ppd *p;
    int tier, cnt, nr = ch[cn].player;

    if (!(ch[cn].flags & CF_PLAYER) || (ch[cn].flags & (CF_GOD | CF_DEAD))) return; // a god makes his own things
    if (!(p = set_data(cn, DRD_STARTER_PPD, sizeof(struct starter_ppd)))) return;
    if (p->off || p->given >= starter_tiers) return;

    if ((tier = starter_due(ch[cn].level, p->given)) == -1) {
        if (!p->given) p->given = starter_tiers; // from before, and past all of them
        return;
    }
    if (!regen_is_free(cn) || ch[cn].hp < POWERSCALE) return;

    if (free_places(cn) < STARTER_PIECES + STARTER_THINGS) {
        if (nr < 1 || nr >= MAXPLAYER || (told[nr].serial == ch[cn].serial && told[nr].tier == tier)) return;
        told[nr].serial = ch[cn].serial;
        told[nr].tier = tier;
        log_char(cn, LOG_SYSTEM, 0, "\260c3Ishtar has gifts for thee, but thy backpack is too full. Make %d places free.", STARTER_PIECES + STARTER_THINGS);
        return;
    }
    cnt = p->given;
    p->given = tier + 1;
    give(cn, tier, cnt <= 1);
}

void starter_cmd(int cn, const char *cmd) {
    struct starter_ppd *p = set_data(cn, DRD_STARTER_PPD, sizeof(struct starter_ppd));

    if (!p) return;
    while (isspace((unsigned char)*cmd)) cmd++;

    if (!strncasecmp(cmd, "on", 2)) p->off = 0;
    else if (!strncasecmp(cmd, "off", 3)) p->off = 1;
    else if (*cmd) {
        log_char(cn, LOG_SYSTEM, 0, "/gifts on or /gifts off.");
        return;
    }
    if (p->off) log_char(cn, LOG_SYSTEM, 0, "Gifts of Ishtar are off. /gifts on brings the newest one that is due.");
    else log_char(cn, LOG_SYSTEM, 0, "Gifts of Ishtar are on. The last one comes at level %d.", starter_tier[starter_tiers - 1].level);
}
