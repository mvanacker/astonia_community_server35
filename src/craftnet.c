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
#include "ext.h"
#include "potionrule.h"
#include "craftrule.h"
#include "craft.h"

enum { SV_STATE,
       SV_RECIPES,
       SV_PREVIEW,
       SV_REPLY,
       SV_SIGN };
enum { CL_SUBSCRIBE,
       CL_COMMAND };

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

void craft_send(int cn) {
    struct craft_record none = {0}, *r = craft_of(cn);
    struct wire w = {0};
    int n;

    if (!listens(cn)) return;
    put(&w, SV_STATE, 1);
    put(&w, (crafts_on ? 1 : 0) | (r ? 2 : 0) | (CRAFT_ORBS ? 4 : 0), 1);
    if (!r) r = &none;
    put(&w, r->mastery, 1);
    put(&w, r->changes >= CRAFT_CHANGES ? 0 : CRAFT_CHANGES - r->changes, 1);
    put(&w, craft_mining(r->dug), 1);
    put(&w, r->dug, 4);
    for (n = 0; n < CRAFT_RECIPES / 32; n++) put(&w, r->recipe[n], 4);
    ext_send(ch[cn].player, EXT_SV_CRAFT, w.buf, w.len);
}

// every recipe there is, once
static void send_recipes(int cn) {
    struct wire w = {0};
    int n, k, cnt = 0;

    put(&w, SV_RECIPES, 1);
    put(&w, potion_recipes + craft_gears, 1);
    for (n = 0; n < CRAFT_RECIPES; n++) {
        if (!craft_recipe_ok(n)) continue;
        cnt++;
        put(&w, n, 1);
        put(&w, craft_recipe_craft(n), 1);
        if (n >= CRAFT_GEAR) {
            const struct craft_gear *g = craft_gear + n - CRAFT_GEAR;

            put(&w, g->tiers, 1);
            put(&w, g->silver, 2);
            put(&w, g->hide, 2);
            put(&w, g->part, 2);
            put(&w, g->part_tier, 2);
        } else {
            for (k = 0; k < POTION_FLOWERS; k++) put(&w, potion_recipe[n].flower[k], 1);
            put(&w, 0, 2);
        }
        put_text(&w, craft_recipe_name(n));
    }
    w.buf[1] = cnt;
    ext_send(ch[cn].player, EXT_SV_CRAFT, w.buf, w.len);
}

int craft_send_preview(int cn, int recipe, int tier, const struct potion *p, int skies) {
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
    struct craft_record *r;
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

void craft_receive(int nr, const unsigned char *data, int len) {
    char text[100];
    int cn, n;

    if (len < 1 || nr < 1 || nr >= MAXPLAYER || !player[nr]) return;
    cn = player[nr]->cn;
    if (cn < 1 || cn >= MAXCHARS || !(ch[cn].flags & CF_PLAYER)) return;

    switch (data[0]) {
    case CL_SUBSCRIBE:
        if (len < 2) return;
        player[nr]->craft_wants = data[1] != 0;
        bzero(player[nr]->craft_sign, sizeof(player[nr]->craft_sign));
        send_recipes(cn);
        if (player[nr]) craft_send(cn);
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
