/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Crafts: the messages for the crafting window (docs/protocol.md). A client
 * asks for them first. What it wants done it sends as the text of /craft, so
 * there is one way in and the window can do nothing a player couldn't type.
 */

#include <stdio.h>
#include <string.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "create.h"
#include "essence.h"
#include "ext.h"
#include "item_id.h"
#include "log.h"
#include "potionrule.h"
#include "craftrule.h"
#include "craft.h"
#include "trade.h"

enum { SV_STATE,
       SV_RECIPES,
       SV_PREVIEW,
       SV_REPLY,
       SV_SIGN,
       SV_PACK };
enum { CL_SUBSCRIBE,
       CL_COMMAND };

#define WANTS_PACK 2
#define TIERED 16 // the state tells the tier of the first so many kinds of gear; the others have only one

struct wire {
    int len;
    unsigned char buf[4000];
};

static void put(struct wire *w, unsigned int val, int bytes) {
    for (; bytes > 0 && w->len < (int)sizeof(w->buf); bytes--, val >>= 8) w->buf[w->len++] = val & 255;
}

static void put_text(struct wire *w, const char *text) {
    int len = min((int)strlen(text), 255);

    put(w, len, 1);
    for (; len > 0; len--) put(w, (unsigned char)*text++, 1);
}

static int listens(int cn) {
    int nr = ch[cn].player;

    return (ch[cn].flags & CF_PLAYER) && nr > 0 && nr < MAXPLAYER && player[nr] && player[nr]->cn == cn && player[nr]->craft_wants;
}

// a bit for every recipe he knows whole
static void known_bits(const struct craft_record *r, unsigned int *bits) {
    int n;

    memset(bits, 0, CRAFT_RECIPES / 8);
    for (n = 0; n < CRAFT_RECIPES; n++)
        if (craft_knows_all(r, n)) bits[n / 32] |= 1u << (n & 31);
}

// Every recipe there is. Which flowers a potion takes is only told of the
// ones his account knows, so it comes again when he has learnt one.
static void send_recipes(int cn, const struct craft_record *r) {
    struct wire w = {0};
    int n, k, cnt = 0, nr = ch[cn].player;

    put(&w, SV_RECIPES, 1);
    put(&w, 0, 1); // their number, below
    for (n = 0; n < CRAFT_RECIPES; n++) {
        if (!craft_recipe_ok(n)) continue;
        cnt++;
        put(&w, n, 1);
        put(&w, craft_recipe_craft(n), 1);
        put(&w, craft_recipe_price(n), 2);
        if (n >= CRAFT_GEAR) {
            const struct craft_gear *g = craft_gear + n - CRAFT_GEAR;

            put(&w, g->tiers, 1);
            put(&w, g->silver, 2);
            put(&w, g->hide, 2);
            put(&w, g->part, 2);
            put(&w, g->part_tier, 2);
        } else {
            for (k = 0; k < POTION_FLOWERS; k++) put(&w, craft_knows(r, n) ? potion_recipe[n].flower[k] : 0, 1);
            put(&w, 0, 2);
        }
        put_text(&w, craft_recipe_name(n));
    }
    w.buf[1] = cnt;
    known_bits(r, player[nr]->craft_told);
    player[nr]->craft_told[CRAFT_RECIPES / 32] = 1;
    ext_send(nr, EXT_SV_CRAFT, w.buf, w.len);
}

void craft_send(int cn) {
    const struct craft_record none = {0}, *r = craft_of(cn);
    unsigned int bits[CRAFT_RECIPES / 32];
    struct wire w = {0};
    int n;

    if (!listens(cn)) return;
    n = ch[cn].player;
    known_bits(r ? r : &none, bits);
    if (!player[n]->craft_told[CRAFT_RECIPES / 32] || memcmp(player[n]->craft_told, bits, sizeof(bits))) {
        send_recipes(cn, r ? r : &none);
        if (!listens(cn)) return;
    }
    put(&w, SV_STATE, 1);
    put(&w, (crafts_on ? 1 : 0) | (r ? 2 : 0) | (CRAFT_ORBS ? 4 : 0), 1);
    if (!r) r = &none;
    put(&w, r->mastery, 1);
    put(&w, r->changes >= CRAFT_CHANGES ? 0 : CRAFT_CHANGES - r->changes, 1);
    put(&w, craft_mining(r->dug), 1);
    put(&w, r->dug, 4);
    for (n = 0; n < CRAFT_RECIPES / 32; n++) put(&w, bits[n], 4);
    for (n = 0; n < TIERED; n++) put(&w, craft_tier(r, n), 1);
    ext_send(ch[cn].player, EXT_SV_CRAFT, w.buf, w.len);
}

int craft_send_preview(int cn, int recipe, int tier, const struct potion *p, int skies, const struct item *in) {
    struct wire w = {0};
    int n, k;

    if (!listens(cn)) return 0;
    put(&w, SV_PREVIEW, 1);
    put(&w, recipe, 1);
    put(&w, tier, 1);
    put(&w, skies, 1);
    for (n = 0; n < skies; n++) {
        put(&w, p[n].power, 2);
        put(&w, p[n].duration > 0 ? p[n].duration : 0, 1);
        for (k = 0; k < 3; k++) {
            put(&w, p[n].stat[k] < 0 || p[n].duration < 1 ? 255 : p[n].stat[k], 1);
            put(&w, p[n].val[k], 1);
        }
    }
    if (in) {
        put(&w, in->sprite, 4);
        put(&w, in->min_level, 1);
        put(&w, in->needs_class, 1);
        for (n = k = 0; n < MAXMOD; n++) k += in->mod_value[n] != 0;
        put(&w, k, 1);
        for (n = 0; n < MAXMOD; n++) {
            if (!in->mod_value[n]) continue;
            put(&w, in->mod_index[n], 1);
            put(&w, in->mod_value[n], 2);
        }
    }
    return ext_send(ch[cn].player, EXT_SV_CRAFT, w.buf, w.len);
}

void craft_send_reply(int cn, const char *text) {
    struct wire w = {0};

    if (!listens(cn)) return;
    put(&w, SV_REPLY, 1);
    put_text(&w, text);
    ext_send(ch[cn].player, EXT_SV_CRAFT, w.buf, w.len);
}

// The sign of his craft above the head of every master he sees.
void craft_send_signs(int nr) {
    const struct craft_record *r;
    struct wire w;
    int cn, co, x, y, sign;

    if (!player[nr] || !player[nr]->craft_wants || !(cn = player[nr]->cn)) return;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (!(ch[co].flags & CF_PLAYER)) continue;

        x = ch[co].x - ch[cn].x + DIST(nr);
        y = ch[co].y - ch[cn].y + DIST(nr);
        if (x < 0 || y < 0 || x > DIST(nr) * 2 || y > DIST(nr) * 2) continue;
        if (player[nr]->cmap[x + y * (DIST(nr) * 2 + 1)].cn != co) continue; // only who the map shows

        sign = (r = craft_of(co)) ? r->mastery : CRAFT_NONE;
        if (player[nr]->craft_sign[co] == sign) continue;

        w.len = 0;
        put(&w, SV_SIGN, 1);
        put(&w, co, 2);
        put(&w, sign, 1);
        if (!ext_send(nr, EXT_SV_CRAFT, w.buf, w.len) || !player[nr]) return;
        player[nr]->craft_sign[co] = sign;
    }
}

// What the open window shows of the backpack, so that nobody has to look at
// every stack. When something of it has changed.
void craft_send_pack(int nr) {
    struct wire w = {0};
    int cn, in, n, type, have[POTION_TYPES] = {0}, flasks[3] = {0}, room = 0, masters = 0, held = 255;

    if (!player[nr] || !(player[nr]->craft_wants & WANTS_PACK) || !(cn = player[nr]->cn)) return;

    for (n = 30; n < INVENTORYSIZE; n++) {
        if (!(in = ch[cn].item[n])) room++;
        else if (trade_locked(cn, in)) continue;
        else if (it[in].ID == IID_ALCHEMY_INGREDIENT && (type = it[in].drdata[0]) > 0 && type < POTION_TYPES) have[type]++;
        else if (craft_empty_flask(in)) flasks[it[in].drdata[0] - 1]++;
    }
    for (n = 1; n < CRAFTS; n++)
        if (craft_master(cn, n)) masters |= 1 << n;
    if ((in = ch[cn].citem) && (n = craft_gear_like(it + in)) != -1) held = CRAFT_GEAR + n;

    put(&w, SV_PACK, 1);
    for (n = 0; n < MATS; n++) put(&w, craft_has(cn, n), 4);
    put(&w, min(essence_count(cn), 65535), 2);
    put(&w, held, 1);
    put(&w, masters, 1);
    put(&w, room, 1);
    for (n = 0; n < 3; n++) put(&w, flasks[n], 1);
    for (n = 1; n < POTION_TYPES; n++) put(&w, have[n], 1);

    if (w.len != CRAFT_PACK) {
        elog("craft_send_pack: %d bytes", w.len);
        return;
    }
    if (!memcmp(player[nr]->craft_pack, w.buf, w.len)) return;
    memcpy(player[nr]->craft_pack, w.buf, w.len);
    ext_send(nr, EXT_SV_CRAFT, w.buf, w.len);
}

void craft_receive(int nr, const unsigned char *data, int len) {
    char text[100];
    int cn, n;

    if (len < 1 || nr < 1 || nr >= MAXPLAYER || !player[nr]) return;
    cn = player[nr]->cn;
    if (cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER)) return;

    switch (data[0]) {
    case CL_SUBSCRIBE:
        if (len < 2) return;
        if (!player[nr]->craft_wants || !data[1]) {
            bzero(player[nr]->craft_sign, sizeof(player[nr]->craft_sign));
            bzero(player[nr]->craft_told, sizeof(player[nr]->craft_told));
        }
        bzero(player[nr]->craft_pack, sizeof(player[nr]->craft_pack));
        player[nr]->craft_wants = data[1];
        craft_load(cn, TICKS * 5);
        craft_send(cn);
        if (player[nr]) craft_send_pack(nr);
        break;
    case CL_COMMAND: // the text after "/craft "
        for (n = 0; n < len - 1 && n < (int)sizeof(text) - 1; n++) text[n] = data[n + 1] < 32 || data[n + 1] > 126 ? ' ' : data[n + 1];
        text[n] = 0;
        craft_command(cn, text);
        break;
    default:
        break; // a newer client may know more than we do
    }
}
