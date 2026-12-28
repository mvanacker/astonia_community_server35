/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Versioned character saves, see save.h.
 */

#include <stddef.h>
#include <string.h>

#include "server.h"
#include "save.h"

_Static_assert(sizeof(struct character) == SAVE_CHAR_SIZE, "struct character changed: bump SAVE_VERSION and add a save migration (see save.h)");
_Static_assert(sizeof(struct item) == SAVE_ITEM_SIZE, "struct item changed: bump SAVE_VERSION and add a save migration (see save.h)");

// A migration turns blobs written at version n into blobs of version n + 1,
// in place (reallocate b->chr or b->itm if the layout grows). It returns
// NULL on success or a short reason. Only played characters are migrated;
// a new character's blob holds nothing but its flags.
typedef const char *(*save_migration)(struct save_blobs *b);

static const save_migration migrations[SAVE_VERSION] = {
    NULL, // version 0 never existed; 1 is the original 3.5 layout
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
