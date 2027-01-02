/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Exchanges (Astonia 4), see exchange.h and docs/saves.md.
 *
 * Everything that is saved on its own is a node: characters, the
 * stashes of accounts (stash.c), clans, clubs, players' bodies, and what an NPC holds for a player.
 * Nodes that shared something since their last save form a ring. Saving one
 * saves the ring and takes it apart. Runs in the game thread only.
 */

#include <string.h>

#include "server.h"
#include "log.h"
#include "mem.h"
#include "tool.h"
#include "clan.h"
#include "club.h"
#include "container.h"
#include "database.h"
#include "exchange.h"
#include "stash.h"

#define MAXDEAL 64
#define DEALSIZE 10

#define NODE_CLAN (MAXCHARS)
#define NODE_CLUB (NODE_CLAN + MAXCLAN)
#define NODE_BODY (NODE_CLUB + MAXCLUB)
#define NODE_DEAL (NODE_BODY + MAXCONTAINER)
#define NODE_STASH (NODE_DEAL + MAXDEAL)
#define NODES (NODE_STASH + MAXSTASH)

struct node {
    int next; // in the ring, 0: alone
    int save; // counts its saves
    int saved; // characters: when that was, 0: he has just come
    int stored; // bodies and deals: has rows in the database
    int bury; // and with the next save they go to the grave keeper
};

struct deal {
    int cID;
    int cnt;
    int item[DEALSIZE];
};

static struct node *node;
static int *players, players_cnt, *place; // characters of players in the game, and where in there by character number, 0: not
static struct deal deal[MAXDEAL];
static struct exchange_tag *left; // by item number

static int ready(void) {
    if (!node) {
        node = xcalloc(sizeof(struct node) * NODES, IM_BASE);
        left = xcalloc(sizeof(struct exchange_tag) * MAXITEM, IM_BASE);
        players = xcalloc(sizeof(int) * (MAXCHARS + 1), IM_BASE);
        place = xcalloc(sizeof(int) * MAXCHARS, IM_BASE);
    }
    return node && left && players && place;
}

static int is_player(int cn) {
    return cn > 0 && cn < MAXCHARS && (ch[cn].flags & CF_PLAYER) && ch[cn].ID;
}

static int is_body(int ct) {
    return ct > 0 && ct < MAXCONTAINER && con[ct].in && (it[con[ct].in].flags & IF_PLAYERBODY) && (con[ct].owner & 0x80000000);
}

// one ring out of two
static void join(int a, int b) {
    int n, tmp;

    if (a == b || !ready()) return;
    if (!node[a].next) node[a].next = a;
    if (!node[b].next) node[b].next = b;
    for (n = node[a].next; n != a; n = node[n].next)
        if (n == b) return;

    tmp = node[a].next;
    node[a].next = node[b].next;
    node[b].next = tmp;
}

static void leave_ring(int a) {
    int n;

    if (!node[a].next) return;
    for (n = a; node[n].next != a; n = node[n].next);
    node[n].next = node[a].next;
    if (node[n].next == n) node[n].next = 0;
    node[a].next = 0;
}

static struct exchange_tag tag_of(int a) {
    struct exchange_tag tag = {0, 0};

    if (!ready()) return tag;
    tag.node = a;
    tag.save = node[a].save;
    return tag;
}

struct exchange_tag exchange_tag(int cn) {
    struct exchange_tag none = {0, 0};

    return is_player(cn) ? tag_of(cn) : none;
}

void exchange_with(int cn, struct exchange_tag tag) {
    // saved since: what he left is not in his save any more
    if (!tag.node || !is_player(cn) || !ready() || node[tag.node].save != tag.save) return;
    join(cn, tag.node);
}

void exchange(int cn, int co) {
    if (is_player(cn) && is_player(co)) join(cn, co);
}

void exchange_left(int cn, int in) {
    if (in > 0 && in < MAXITEM && is_player(cn) && ready()) left[in] = tag_of(cn);
}

void exchange_left_body(int ct, int in) {
    if (in > 0 && in < MAXITEM && is_body(ct) && ready()) left[in] = tag_of(NODE_BODY + ct);
}

void exchange_got(int cn, int in) {
    if (in < 1 || in >= MAXITEM || !is_player(cn) || !ready()) return;
    exchange_with(cn, left[in]);
    exchange_forget_item(in);
}

void exchange_clan(int cn, int cnr) {
    if (areaID == 13 && cnr > 0 && cnr < MAXCLAN && is_player(cn)) join(cn, NODE_CLAN + cnr); // only area 13 saves clans
}

void exchange_club(int cn, int cnr) {
    if (cnr > 0 && cnr < MAXCLUB && is_player(cn)) join(cn, NODE_CLUB + cnr);
}

void exchange_body(int cn, int ct) {
    if (is_body(ct) && is_player(cn)) join(cn, NODE_BODY + ct);
}

void exchange_stash(int cn, int nr) {
    if (is_player(cn) && nr > 0 && nr < MAXSTASH) join(cn, NODE_STASH + nr);
}

// ----- saving -----

static void save_things(int a) {
    int n, cnt = 0, item[CONTAINERSIZE], cID;

    if (a >= NODE_DEAL) {
        struct deal *d = deal + a - NODE_DEAL;

        cID = d->cID;
        for (n = 0; n < d->cnt; n++) item[cnt++] = d->item[n];
    } else {
        int ct = a - NODE_BODY;

        cID = con[ct].owner & 0x7fffffff;
        for (n = 0; n < CONTAINERSIZE; n++)
            if (con[ct].item[n]) item[cnt++] = con[ct].item[n];
    }
    if (cnt || node[a].stored) node[a].stored = batch_things(a, cID, item, cnt, node[a].stored);
    if (node[a].bury) {
        if (node[a].stored) batch_bury(a);
        node[a].stored = node[a].bury = 0;
    }
}

static void save_node(int a, int area) {
    if (a < NODE_CLAN) {
        if (is_player(a)) batch_char(a, area);
        node[a].saved = ticker;
    } else if (a < NODE_CLUB) batch_clan(a - NODE_CLAN);
    else if (a < NODE_BODY) batch_club(a - NODE_CLUB);
    else if (a < NODE_STASH) save_things(a);
    else stash_save(a - NODE_STASH);
}

// Everybody in the ring of a. area is for a itself.
static int save_ring(int a, int area, const char *gift) {
    int n, next;

    if (!ready()) return 0;

    if (area && a < NODE_CLAN && (n = stash_leaves_with(a))) exchange_stash(a, n);

    batch_begin();
    if (gift) batch_gift(gift);
    save_node(a, area);
    for (n = node[a].next; n && n != a; n = next) {
        next = node[n].next;
        save_node(n, 0);
        node[n].next = 0;
        node[n].save++;
    }
    node[a].next = 0;
    node[a].save++;
    return batch_end();
}

int exchange_save(int cn, int area) {
    if (cn < 1 || cn >= MAXCHARS) return 0;
    return save_ring(cn, area, NULL);
}

void exchange_enter(int cn) {
    if (!is_player(cn) || !ready() || place[cn]) return;
    players[place[cn] = ++players_cnt] = cn;
    node[cn].saved = ticker;
}

int exchange_players(const int **list) {
    *list = players + 1;
    return players_cnt;
}

int exchange_saved(int cn, int *group) {
    int n = cn, first;

    *group = cn;
    if (cn < 1 || cn >= MAXCHARS || !ready()) return ticker;

    first = ticker;
    do {
        if (is_player(n)) {
            if (!node[n].saved) node[n].saved = ticker; // he was loaded a moment ago
            first = min(first, node[n].saved);
            *group = min(*group, n);
        }
        n = node[n].next;
    } while (n && n != cn);

    return first;
}

int exchange_save_gift(int cn, const char *gift) { return save_ring(cn, 0, gift); }

void exchange_save_clan(int cnr) {
    if (cnr > 0 && cnr < MAXCLAN) save_ring(NODE_CLAN + cnr, 0, NULL);
}

void exchange_save_club(int cnr) {
    if (cnr > 0 && cnr < MAXCLUB) save_ring(NODE_CLUB + cnr, 0, NULL);
}

void exchange_save_stash(int nr) {
    if (nr > 0 && nr < MAXSTASH) save_ring(NODE_STASH + nr, 0, NULL);
}

// ----- bodies and deals -----

void exchange_bury(int ct) {
    int a = NODE_BODY + ct;

    if (!is_body(ct) || !ready()) return;
    // empty, and never in the database: nothing to write, those who shared it stay together
    if (!node[a].stored && !container_itemcnt(con[ct].in)) leave_ring(a);
    else {
        node[a].bury = 1;
        save_ring(a, 0, NULL);
    }
}

int exchange_hold(int nr, int cn, const int *item, int cnt) {
    struct deal *d;

    if (!is_player(cn) || cnt > DEALSIZE || !ready()) return 0;
    if (!nr) {
        for (nr = 1; nr < MAXDEAL && deal[nr].cID; nr++);
        if (nr == MAXDEAL) return 0;
        deal[nr].cID = ch[cn].ID;
    }
    d = deal + nr;
    d->cnt = cnt;
    memcpy(d->item, item, sizeof(int) * cnt);
    join(cn, NODE_DEAL + nr);
    save_ring(cn, 0, NULL); // at once: he may have been saved without the item already
    return nr;
}

void exchange_take(int nr, int cn, const int *item, int cnt) {
    if (nr < 1 || nr >= MAXDEAL || !deal[nr].cID || cnt > DEALSIZE || !ready()) return;
    deal[nr].cnt = cnt;
    memmove(deal[nr].item, item, sizeof(int) * cnt);
    if (is_player(cn)) join(cn, NODE_DEAL + nr);
}

static int end_deal(int nr, int cID) {
    if (nr < 1 || nr >= MAXDEAL || !deal[nr].cID) return 0;
    if (cID) deal[nr].cID = cID;
    return node[NODE_DEAL + nr].bury = 1;
}

void exchange_end(int nr1, int cID1, int nr2, int cID2) {
    if (!ready()) return;
    if (!end_deal(nr1, cID1)) nr1 = 0;
    if (!end_deal(nr2, cID2)) nr2 = 0;
    if (nr1 && nr2) join(NODE_DEAL + nr1, NODE_DEAL + nr2);
    if (!nr1) nr1 = nr2;
    if (!nr1) return;
    save_ring(NODE_DEAL + nr1, 0, NULL);
    memset(deal + nr1, 0, sizeof(struct deal));
    memset(deal + nr2, 0, sizeof(struct deal));
}

void exchange_grave(int cID, const int *item, int cnt) {
    int nr, n, k;

    if (!cID || !ready()) return;
    for (; cnt > 0; item += n, cnt -= n) {
        n = min(cnt, DEALSIZE);
        for (nr = 1; nr < MAXDEAL && deal[nr].cID; nr++);
        if (nr == MAXDEAL) {
            elog("exchange_grave(): no room for %d things of character %d", cnt, cID);
            return;
        }
        deal[nr].cID = cID;
        deal[nr].cnt = n;
        memcpy(deal[nr].item, item, sizeof(int) * n);
        for (k = 0; k < n; k++) { // not saved since he put it down: in the database he still has it
            struct exchange_tag tag = left[item[k]];

            if (tag.node && node[tag.node].save == tag.save) join(NODE_DEAL + nr, tag.node);
        }
        exchange_end(nr, 0, 0, 0);
    }
}

void exchange_forget_char(int cn) {
    if (!node || !place) return;
    leave_ring(cn);
    node[cn].save++;
    node[cn].saved = 0;
    if (!place[cn]) return;
    // the last one takes his place
    players[place[cn]] = players[players_cnt];
    place[players[players_cnt--]] = place[cn];
    place[cn] = 0;
}

void exchange_forget_body(int ct) {
    int a = NODE_BODY + ct;

    if (!node) return;
    leave_ring(a);
    node[a].save++;
}

void exchange_forget_stash(int nr) {
    if (node) leave_ring(NODE_STASH + nr);
}

void exchange_forget_item(int in) {
    if (left) left[in].node = 0;
}

void exchange_shutdown(void) {
    int n;

    for (n = 1; n < MAXCONTAINER; n++) exchange_bury(n);
    for (n = 1; n < MAXDEAL; n++) exchange_end(n, 0, 0, 0);
}
