/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Versioned character saves, see save.h.
 */

#include <stddef.h>
#include <string.h>

#include "server.h"
#include "save.h"
#include "drdata.h"
#include "military.h"
#include "depot.h"
#include "recoveryrule.h"
#include "weaponrule.h"
#include "bondrule.h"
#include "earrings.h"

_Static_assert(sizeof(struct character) == SAVE_CHAR_SIZE, "struct character changed: bump SAVE_VERSION and add a save migration (see save.h)");
_Static_assert(sizeof(struct item) == SAVE_ITEM_SIZE, "struct item changed: bump SAVE_VERSION and add a save migration (see save.h)");

// ---- version 1 to 2: the governor's missions without a daily limit ----

// DRD_MILITARY_PPD as versions 1 and 2 save it. Frozen: a later change of
// struct military_ppd gets its own migration.
struct military_v1 {
    int master_state, military_pts, normal_exp, mission_yday;
    struct {
        int type, left, level, pts, exp;
    } mis[7];
    int took_mission, took_yday, solved_mission, solved_yday;
};

struct military_v2 {
    int master_state, military_pts, normal_exp;
    int exp_rest, points_rest, pay_rest;
    int count, done, level, points, started, type, per;
    int pick_level, pick_depth, offered;
};

_Static_assert(sizeof(struct military_ppd) == sizeof(struct military_v2), "struct military_ppd changed: bump SAVE_VERSION and add a save migration (see save.h)");

// A mission to find silver, type 3: "left" is what is still to find, exp
// the whole amount, and any part of the Mine counted. How much there was to
// find grew with the level, 10 to 20, 50 to 100, 250 to 500, 1000 to 2000 or
// 2000 to 4000 units per 10 levels, so the amount tells the level.
static void migrate_silver(int amount, int left, int pts, struct military_v2 *new) {
    static const int per[8] = {2, 4, 6, 8, 12, 14, 16, 24}; // MISSION_SILVER of version 2
    int most, depth;

    if (left < 0) left = 0;
    if (amount < 1 || left > amount) return;

    if (pts <= 1) most = 20;
    else if (pts <= 2) most = 100;
    else if (pts <= 4) most = 500;
    else if (pts <= 10) most = 2000;
    else most = 4000;
    depth = min(8, (amount + most - 1) / most);

    new->type = 2; // MISSION_DIG_ANYWHERE
    new->count = amount;
    new->done = amount - left;
    new->level = depth * 10;
    new->per = per[depth - 1];
    new->points = ((long long)pts * 100 * new->per + amount - 1) / amount;
}

// Points stay as they are. A running mission goes on with the demons slain
// or silver found so far, and pays at least the points he was promised.
static void migrate_military(const struct military_v1 *old, struct military_v2 *new) {
    int nr = old->took_mission - 1, left;

    memset(new, 0, sizeof(*new));
    new->master_state = old->master_state;
    new->military_pts = old->military_pts;
    new->normal_exp = old->normal_exp;

    if (nr < 0 || nr > 6 || (old->mis[nr].type != 1 && old->mis[nr].type != 3)) return;

    left = old->solved_mission ? 0 : old->mis[nr].left;
    if (old->mis[nr].type == 3) {
        migrate_silver(old->mis[nr].exp, left, old->mis[nr].pts, new);
        return;
    }
    if (old->mis[nr].level < 1) return;

    new->count = old->mis[nr].exp / old->mis[nr].level; // exp was number * level
    if (new->count < 1 || left < 0 || left > new->count) {
        new->count = 0;
        return;
    }
    new->done = new->count - left;
    new->level = old->mis[nr].level;
    new->points = (old->mis[nr].pts * 100 + new->count - 1) / new->count;
    new->per = 1;
    new->pick_level = new->level;
}

static const char *migrate_1_to_2(struct save_blobs *b) {
    struct military_v1 old;
    struct military_v2 new;
    int pos, size, id;

    for (pos = 0; pos + 8 <= b->ppd_len; pos += 8 + size) {
        memcpy(&id, b->ppd + pos, 4);
        memcpy(&size, b->ppd + pos + 4, 4);
        if (size < 0 || size > b->ppd_len - pos - 8) return "persistent data is cut off";
        if (id != (int)DRD_MILITARY_PPD || size != sizeof(old)) continue;

        memcpy(&old, b->ppd + pos + 8, sizeof(old));
        migrate_military(&old, &new);

        // the new record is smaller: write it and move the rest up
        memcpy(b->ppd + pos + 8, &new, sizeof(new));
        memmove(b->ppd + pos + 8 + sizeof(new), b->ppd + pos + 8 + size, b->ppd_len - pos - 8 - size);
        b->ppd_len -= size - sizeof(new);
        size = sizeof(new);
        memcpy(b->ppd + pos + 4, &size, 4);
    }
    return NULL;
}

// ---- version 2 to 3: weapon values and requirements of Astonia 3 ----

// Item blobs in ppd are not aligned, so work on a copy.
static void convert_weapon(unsigned char *p) {
    struct item tmp;

    memcpy(&tmp, p, sizeof(tmp));
    if (weaponrule_convert(&tmp)) memcpy(p, &tmp, sizeof(tmp));
}

// Items are in the inventory, the character's depot and the list of destroyed
// items. The account depot has its own table and is converted when it is read.
static const char *migrate_2_to_3(struct save_blobs *b) {
    int pos, size, id, n;
    unsigned char *data;

    for (n = 0; n + SAVE_ITEM_SIZE <= b->itm_len; n += SAVE_ITEM_SIZE) convert_weapon(b->itm + n);

    for (pos = 0; pos + 8 <= b->ppd_len; pos += 8 + size) {
        memcpy(&id, b->ppd + pos, 4);
        memcpy(&size, b->ppd + pos + 4, 4);
        if (size < 0 || size > b->ppd_len - pos - 8) return "persistent data is cut off";
        data = b->ppd + pos + 8;

        if (id == (int)DRD_CHARDEPOT_PPD) {
            for (n = offsetof(struct depot_ppd, itm); n + SAVE_ITEM_SIZE <= size; n += SAVE_ITEM_SIZE) convert_weapon(data + n);
        }
        if (id == (int)DRD_RECOVERY_PPD) {
            for (n = offsetof(struct recovery_ppd, slot); n + (int)sizeof(struct recovery_item) <= size; n += sizeof(struct recovery_item)) convert_weapon(data + n + offsetof(struct recovery_item, item));
        }
    }
    return NULL;
}

// ---- version 3 to 4: items can be bound to an account ----

// Item blobs in ppd are not aligned, so work on a copy.
static void unbound(unsigned char *p) {
    struct item tmp;

    memcpy(&tmp, p, sizeof(tmp));
    bond_clear(&tmp);
    memcpy(p, &tmp, sizeof(tmp));
}

// Nothing saved before is bound, however much it was enhanced: it stays free
// to trade until its owner enhances it again. Items are in the inventory, the
// character's depot and the list of destroyed items. The account depot and
// the graves have no such step: the flag that says "bound" was never set.
static const char *migrate_3_to_4(struct save_blobs *b) {
    int pos, size, id, n;
    unsigned char *data;

    for (n = 0; n + SAVE_ITEM_SIZE <= b->itm_len; n += SAVE_ITEM_SIZE) unbound(b->itm + n);

    for (pos = 0; pos + 8 <= b->ppd_len; pos += 8 + size) {
        memcpy(&id, b->ppd + pos, 4);
        memcpy(&size, b->ppd + pos + 4, 4);
        if (size < 0 || size > b->ppd_len - pos - 8) return "persistent data is cut off";
        data = b->ppd + pos + 8;

        if (id == (int)DRD_CHARDEPOT_PPD) {
            for (n = offsetof(struct depot_ppd, itm); n + SAVE_ITEM_SIZE <= size; n += SAVE_ITEM_SIZE) unbound(data + n);
        }
        if (id == (int)DRD_RECOVERY_PPD) {
            for (n = offsetof(struct recovery_ppd, slot); n + (int)sizeof(struct recovery_item) <= size; n += sizeof(struct recovery_item)) unbound(data + n + offsetof(struct recovery_item, item));
        }
    }
    return NULL;
}

// ---- version 4 to 5: earrings take the place of capes ----

// Item blobs in ppd are not aligned, so work on a copy.
static void to_earrings(unsigned char *p) {
    struct item tmp;

    memcpy(&tmp, p, sizeof(tmp));
    if (earrings_convert(&tmp)) memcpy(p, &tmp, sizeof(tmp));
}

// Each item stays where it is. The account depot, the graves and the clan
// armory are converted when they are read.
static const char *migrate_4_to_5(struct save_blobs *b) {
    int pos, size, id, n;
    unsigned char *data;

    for (n = 0; n + SAVE_ITEM_SIZE <= b->itm_len; n += SAVE_ITEM_SIZE) to_earrings(b->itm + n);

    for (pos = 0; pos + 8 <= b->ppd_len; pos += 8 + size) {
        memcpy(&id, b->ppd + pos, 4);
        memcpy(&size, b->ppd + pos + 4, 4);
        if (size < 0 || size > b->ppd_len - pos - 8) return "persistent data is cut off";
        data = b->ppd + pos + 8;

        if (id == (int)DRD_CHARDEPOT_PPD) {
            for (n = offsetof(struct depot_ppd, itm); n + SAVE_ITEM_SIZE <= size; n += SAVE_ITEM_SIZE) to_earrings(data + n);
        }
        if (id == (int)DRD_RECOVERY_PPD) {
            for (n = offsetof(struct recovery_ppd, slot); n + (int)sizeof(struct recovery_item) <= size; n += sizeof(struct recovery_item)) to_earrings(data + n + offsetof(struct recovery_item, item));
        }
    }
    return NULL;
}

// A migration turns blobs written at version n into blobs of version n + 1,
// in place (reallocate the blob if the layout grows). It returns
// NULL on success or a short reason. Only played characters are migrated;
// a new character's blob holds nothing but its flags.
typedef const char *(*save_migration)(struct save_blobs *b);

static const save_migration migrations[SAVE_VERSION] = {
    NULL, // version 0 never existed; 1 is the original 3.5 layout
    migrate_1_to_2,
    migrate_2_to_3,
    migrate_3_to_4,
    migrate_4_to_5,
};

// Number of items a character's blob says it carries.
static int carried_items(const struct character *c) {
    int n, cnt = 0;

    for (n = 0; n < INVENTORYSIZE; n++)
        if (c->item[n]) cnt++;
    if (c->citem) cnt++;

    return cnt;
}

// Check a character row read from the database and upgrade it to
// SAVE_VERSION. Returns NULL if the blobs can be loaded, else the reason
// they cannot.
const char *save_load_check(int version, struct save_blobs *b) {
    const char *err;
    unsigned long long flags;

    if (version > SAVE_VERSION) return "saved by a newer server version";
    if (version < 1) return "unknown save version";

    if (b->chr_len < (int)sizeof(flags)) return NULL; // empty row: a new character
    memcpy(&flags, b->chr, sizeof(flags));
    if (!(flags & CF_USED)) return NULL; // new character, nothing to migrate or check

    for (; version < SAVE_VERSION; version++) {
        if (!migrations[version]) return "no migration for this save version";
        if ((err = migrations[version](b))) return err;
    }

    if (b->chr_len != SAVE_CHAR_SIZE) return "character data has the wrong size";
    if (b->itm_len < carried_items((const struct character *)b->chr) * SAVE_ITEM_SIZE) return "item data is shorter than the inventory";

    return NULL;
}

int save_open_area(int area) {
    return area == CLOSED_AREA ? CLOSED_AREA_TO : area;
}

// Put a loaded character where he can stand. Nothing else of him changes, so
// this needs no save version.
void save_leave_closed(struct character *c, int was_in) {
    if (was_in == CLOSED_AREA || c->tmpa == CLOSED_AREA) {
        c->tmpa = CLOSED_AREA_TO;
        c->tmpx = CLOSED_AREA_X;
        c->tmpy = CLOSED_AREA_Y;
    }
    if (c->resta == CLOSED_AREA) {
        c->resta = CLOSED_AREA_TO;
        c->restx = CLOSED_AREA_X;
        c->resty = CLOSED_AREA_Y;
    }
}
