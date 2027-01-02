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
 * paid for it is gone exactly if it is there. What the others changed comes
 * with the next reading. Nothing here ever gets less, so copies are merged
 * by taking the higher value.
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
#include "log.h"
#include "tool.h"
#include "craft.h"

#define COPIES (MAXPLAYER * 2)
#define ASK_AGAIN (TICKS * 3)

static struct copy {
    int sID;
    int loaded;
    int asked, read, used; // ticker
    int changes; // counts them, for craft_changes()
    struct craft_record r;
} copies[COPIES];

// What a character added and the database may not have yet. In his data, not saved.
struct craft_new {
    struct craft_record r; // all of it since he came: writing it twice does no harm
    int dug; // but walls are only counted once
    int open; // there is something to write
    int refused; // batch_refused() when it was written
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
    char buf[200 + CRAFT_RECIPES * 24];
    int n, len, cnt, ID = ch[cn].sID;

    if (!p || (!p->open && p->refused == batch_refused())) return;
    p->refused = batch_refused();
    p->open = 0;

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
        p->dug = 0;
    }
    len = snprintf(buf, sizeof(buf), "insert into craft_recipe (ID,recipe,tier) values ");
    for (n = cnt = 0; n < CRAFT_RECIPES; n++)
        if (p->r.tier[n]) len += snprintf(buf + len, sizeof(buf) - len, "%s(%d,%d,%d)", cnt++ ? "," : "", ID, n, p->r.tier[n]);
    snprintf(buf + len, sizeof(buf) - len, " on duplicate key update tier=greatest(tier,values(tier))");
    if (cnt) batch_query(buf);
}

// The same number of changes but another mastery: two characters chose at once. What the database took is right.
static void merge(struct craft_record *to, const struct craft_record *from, int is_saved) {
    int n, more = (from->mastery != CRAFT_NONE) + from->changes - (to->mastery != CRAFT_NONE) - to->changes;

    if (more > 0 || (!more && is_saved)) {
        to->mastery = from->mastery;
        to->changes = from->changes;
    }
    to->miner |= from->miner;
    to->dug = max(to->dug, from->dug);
    for (n = 0; n < CRAFT_RECIPES; n++) to->tier[n] = max(to->tier[n], from->tier[n]);
}

// A save was refused: what it had is not in the database, whoever still has
// it in memory would know too much. Everybody's copy is read again, and those
// who are still here add what they did (craft_save() writes it again).
void craft_check(int cn) {
    static int seen;
    struct craft_new *p;
    struct copy *c;
    struct craft_record old;
    int n;

    if (seen != batch_refused()) {
        seen = batch_refused();
        for (n = 0; n < COPIES; n++) {
            memset(&copies[n].r, 0, sizeof(copies[n].r));
            copies[n].loaded = 0;
            copies[n].asked = ticker - ASK_AGAIN;
        }
    }
    if (!(c = mine(cn)) || !c->loaded || !(p = news(cn, 0))) return;
    old = c->r;
    merge(&c->r, &p->r, 0);
    if (memcmp(&old, &c->r, sizeof(old))) c->changes++;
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
    struct craft_record r = {0}, old;
    MYSQL_RES *result;
    MYSQL_ROW row;
    int n, ID = atoi(account);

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
    if (n < COPIES) {
        old = copies[n].r;
        merge(&copies[n].r, &r, 1);
        if (!copies[n].loaded || memcmp(&old, &copies[n].r, sizeof(old))) copies[n].changes++;
        copies[n].loaded = 1;
        copies[n].read = ticker;
    }
    unlock_server();
}
