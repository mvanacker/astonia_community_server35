/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What an account knows of the crafts (docs/crafts.md, "Data"): the tables
 * craft_account and craft_recipe, one copy of it in memory for all characters
 * of the account in this area, and the changes that wait for a save.
 *
 * Nobody holds it. Everybody of the account can read and change it, in every
 * area at the same time, because only changes are written and they add up:
 * "one wall more", "this recipe up to tier 3 or what it was". A change is
 * written in the same transaction as the character who made it, so what he
 * paid for it is gone exactly if it is there. If that save is refused he goes
 * back to his last one (docs/saves.md), and his changes go with him.
 *
 * The copy is what the database has and what the characters here have changed
 * since their last save.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mysql/mysql.h>

#include "server.h"
#include "player.h"
#include "craftrule.h"
#include "database.h"
#include "drdata.h"
#include "exchange.h"
#include "log.h"
#include "tool.h"
#include "craft.h"

#define COPIES (MAXPLAYER * 2)
#define ASK_AGAIN (TICKS * 3)

static struct copy {
    int sID;
    int loaded;
    int asked, read, used; // ticker
    int saved; // somebody's changes were written after we asked: that answer may be without them
    int changes; // counts them, for craft_changes()
    struct craft_record r;
} copies[COPIES];

// What a character changed since he was saved last. In his data, not saved.
struct craft_new {
    struct craft_record r; // dug: only what a Miner brought along
    int dug; // walls
    int open; // there is something to write
};

static struct copy *copy_of(int sID) {
    struct copy *old = copies;
    int n;

    for (n = 0; n < COPIES; n++) {
        if (copies[n].sID == sID) return copies + n;
        if (!copies[n].sID) break;
        if (ticker - copies[n].used > ticker - old->used) old = copies + n;
    }
    if (n < COPIES) old = copies + n;
    memset(old, 0, sizeof(*old));
    old->sID = sID;
    old->used = ticker;
    old->asked = old->read = ticker - ASK_AGAIN;
    return old;
}

static struct copy *mine(int cn) {
    struct copy *c;

    if (!crafts_on || !(ch[cn].flags & CF_PLAYER) || !ch[cn].sID) return NULL;
    c = copy_of(ch[cn].sID);
    c->used = ticker;
    return c;
}

const struct craft_record *craft_of(int cn) {
    struct copy *c = mine(cn);

    return c && c->loaded ? &c->r : NULL;
}

int craft_changes(int cn) {
    struct copy *c = mine(cn);

    return c ? c->changes : 0;
}

int craft_load(int cn, int age) {
    struct copy *c = mine(cn);
    char buf[20];

    if (!c) return 0;
    if (c->loaded && ticker - c->read <= age) return 1;
    if (ticker - c->asked < ASK_AGAIN) return 0;
    c->asked = ticker;
    c->saved = 0;
    snprintf(buf, sizeof(buf), "%d", c->sID);
    db_craft(buf);
    return 0;
}

// ---- changes ----

static struct craft_new *news(int cn, int make) { return make ? set_data(cn, DRD_CRAFT_NEW, sizeof(struct craft_new)) : get_data(cn, DRD_CRAFT_NEW, sizeof(struct craft_new)); }

int craft_add_recipe(int cn, int recipe, int tier) {
    struct copy *c = mine(cn);
    struct craft_new *p;

    if (!c || !c->loaded || !craft_learn(&c->r, recipe, tier) || !(p = news(cn, 1))) return 0;
    craft_learn(&p->r, recipe, tier);
    p->open = 1;
    c->changes++;
    return 1;
}

void craft_add_wall(int cn) {
    struct copy *c = mine(cn);
    struct craft_new *p;

    if (!c || !(p = news(cn, 1))) return;
    c->r.dug++;
    c->changes++;
    p->dug++;
    p->open = 1;
}

void craft_add_master(int cn, int craft, int change) {
    struct copy *c = mine(cn);
    struct craft_new *p;

    if (!c || !(p = news(cn, 1))) return;
    c->r.mastery = p->r.mastery = craft;
    if (change) p->r.changes = ++c->r.changes;
    c->changes++;
    p->open = 1;
}

void craft_add_miner(int cn, int walls) {
    struct copy *c = mine(cn);
    struct craft_new *p;

    if (!c || c->r.miner || !(p = news(cn, 1))) return;
    c->r.miner = p->r.miner = 1;
    c->r.dug = max(c->r.dug, walls);
    p->r.dug = walls;
    c->changes++;
    p->open = 1;
}

// In the transaction that saves him (batch_char()).
void craft_save(int cn) {
    struct craft_new *p = news(cn, 0);
    struct copy *c = mine(cn);
    char buf[200 + CRAFT_RECIPES * 24];
    int n, len, cnt, ID = ch[cn].sID;

    if (!p || !p->open) return;
    if (c) c->saved = 1;

    if (p->r.mastery) { // the first one, or a change if the account has one left
        snprintf(buf, sizeof(buf), "insert into craft_account (ID,mastery,changes) values (%d,%d,%d) on duplicate key update mastery=if(mastery=0 or changes<%d,%d,mastery),changes=greatest(changes,%d)", ID, p->r.mastery, p->r.changes, p->r.changes, p->r.mastery, p->r.changes);
        batch_query(buf);
    }
    if (p->r.miner) {
        snprintf(buf, sizeof(buf), "insert into craft_account (ID,miner,dug) values (%d,1,%d) on duplicate key update dug=if(miner,dug,greatest(dug,%d)),miner=1", ID, p->r.dug, p->r.dug);
        batch_query(buf);
    }
    if (p->dug) {
        snprintf(buf, sizeof(buf), "insert into craft_account (ID,dug) values (%d,%d) on duplicate key update dug=dug+%d", ID, p->dug, p->dug);
        batch_query(buf);
    }
    len = snprintf(buf, sizeof(buf), "insert into craft_recipe (ID,recipe,tier) values ");
    for (n = cnt = 0; n < CRAFT_RECIPES; n++)
        if (p->r.tier[n]) len += snprintf(buf + len, sizeof(buf) - len, "%s(%d,%d,%d)", cnt++ ? "," : "", ID, n, p->r.tier[n]);
    snprintf(buf + len, sizeof(buf) - len, " on duplicate key update tier=greatest(tier,values(tier))");
    if (cnt) batch_query(buf);
    memset(p, 0, sizeof(*p));
}

// what the characters here changed and the database doesn't have yet
static void add_news(struct craft_record *r, int sID) {
    const struct craft_new *p;
    const int *list;
    int n, k, cnt = exchange_players(&list);

    for (k = 0; k < cnt; k++) {
        if (ch[list[k]].sID != sID || !(p = get_data(list[k], DRD_CRAFT_NEW, sizeof(struct craft_new))) || !p->open) continue;
        if (p->r.mastery && (!r->mastery || r->changes < p->r.changes)) {
            r->mastery = p->r.mastery;
            r->changes = p->r.changes;
        }
        if (p->r.miner && !r->miner) {
            r->miner = 1;
            r->dug = max(r->dug, p->r.dug);
        }
        r->dug += p->dug;
        for (n = 0; n < CRAFT_RECIPES; n++) r->tier[n] = max(r->tier[n], p->r.tier[n]);
    }
}

// ---- the database thread ----

extern MYSQL mysql;
int mysql_query_con(MYSQL *my, const char *query);
MYSQL_RES *mysql_store_result_cnt(MYSQL *my);
void mysql_free_result_cnt(MYSQL_RES *result);

static MYSQL_RES *ask(const char *query, int ID) {
    char buf[160];
    MYSQL_RES *result;

    snprintf(buf, sizeof(buf), query, ID);
    if (mysql_query_con(&mysql, buf) || !(result = mysql_store_result_cnt(&mysql))) {
        elog("crafts: could not read account %d: Error: %s (%d)", ID, mysql_error(&mysql), mysql_errno(&mysql));
        return NULL;
    }
    return result;
}

void craft_db(const char *account) {
    struct craft_record r;
    MYSQL_RES *result;
    MYSQL_ROW row;
    int n, ID = atoi(account);

    memset(&r, 0, sizeof(r));
    if (!(result = ask("select mastery,changes,miner,dug from craft_account where ID=%d", ID))) return;
    if ((row = mysql_fetch_row(result)) && row[0] && row[1] && row[2] && row[3]) {
        n = atoi(row[0]);
        r.mastery = n > CRAFT_NONE && n < CRAFTS ? n : CRAFT_NONE;
        r.changes = atoi(row[1]);
        r.miner = atoi(row[2]) != 0;
        r.dug = atoi(row[3]);
    }
    mysql_free_result_cnt(result);

    if (!(result = ask("select recipe,tier from craft_recipe where ID=%d", ID))) return;
    while ((row = mysql_fetch_row(result))) {
        if (!row[0] || !row[1]) continue;
        n = atoi(row[0]);
        if (n >= 0 && n < CRAFT_RECIPES) r.tier[n] = atoi(row[1]); // one of a newer server is left alone
    }
    mysql_free_result_cnt(result);

    lock_server();
    for (n = 0; n < COPIES && copies[n].sID != ID; n++);
    if (n < COPIES && copies[n].saved) copies[n].asked = ticker - ASK_AGAIN;
    else if (n < COPIES && copies[n].loaded && db_any_late()) copies[n].read = ticker; // what waits for the database may be ours: the copy knows more
    else if (n < COPIES) {
        add_news(&r, ID);
        if (!copies[n].loaded || memcmp(&copies[n].r, &r, sizeof(r))) copies[n].changes++;
        copies[n].r = r;
        copies[n].loaded = 1;
        copies[n].read = ticker;
    }
    unlock_server();
}
