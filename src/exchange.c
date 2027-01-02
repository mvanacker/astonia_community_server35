/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Exchanges (Astonia 4), see exchange.h and docs/saves.md.
 *
 * Everything that is saved on its own is a node: characters, the
 * stashes of accounts (stash.c), clans, clubs, players' bodies, and what an NPC holds for a player.
 * Nodes that shared something since their last save form a ring. Saving one
 * saves the ring and takes it apart. Runs in the game thread only.
 *
 * The database can refuse a save (somebody else has one of the rows by now).
 * Then it has nothing of it, and nothing that came after may reach it: every
 * save names the ones it builds on, and is refused with them (database.c). The
 * game takes back what it did since: everybody in such a save, everybody who
 * shared something with them since, and everybody who has something from them
 * goes back to his last good save, as after a crash, see exchange_tick().
 */

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "log.h"
#include "map.h"
#include "mem.h"
#include "tool.h"
#include "clan.h"
#include "client.h"
#include "club.h"
#include "container.h"
#include "create.h"
#include "database.h"
#include "drvlib.h"
#include "exchange.h"
#include "player.h"
#include "stash.h"
#include "store.h"
#include "telemetry.h"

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
    int born; // the first save of who or what it is now, the ones before were somebody else's
    int ends; // its next save is the last
    int saved; // characters: when that was, 0: he has just come
    int stored; // bodies and deals: has rows in the database
    int bury; // and with the next save they go to the grave keeper
    unsigned long long keep; // the number of those rows, 0: never had any
    int after; // clans and clubs: the save before they started anew, plus 1. 0: none
};

struct deal {
    int cID;
    int cnt;
    int item[DEALSIZE];
    int sID, tokens; // payment tokens that account gets with the end of the deal
    int held; // the database knows of tokens
    int lost; // taken back, exchange_deal_lost() tells whoever held it
};

static struct node *node;
static int *players, players_cnt, *place; // characters of players in the game, and where in there by character number, 0: not
static struct deal deal[MAXDEAL];
static struct exchange_tag *left; // by item number

// Saves that don't count, by node from one number to another. The latest ones.
#define MAXGONE 1024
static struct gone {
    int node, from, to;
} gone[MAXGONE];
static int gone_cnt;

// What a has comes from a save of somebody else that the database may not have yet
static struct need {
    int a;
    struct exchange_tag tag;
} *need;
static int need_cnt, need_max;

// What players put into the treasury of a clan or club, or took out
#define MAXMOVE 256
static struct move {
    struct exchange_tag tag;
    int cID, money, jewels;
    char name[40];
} move[MAXMOVE];
static int move_cnt;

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

static int is_gone(struct exchange_tag tag) {
    int n;

    if (!tag.node) return 0;
    for (n = 0; n < gone_cnt && n < MAXGONE; n++)
        if (gone[n].node == tag.node && tag.save >= gone[n].from && tag.save <= gone[n].to) return 1;
    return 0;
}

static void needs(int a, struct exchange_tag tag) {
    int n;

    for (n = 0; n < need_cnt; n++)
        if (need[n].a == a && need[n].tag.node == tag.node && need[n].tag.save == tag.save) return;
    if (need_cnt == need_max) {
        need_max = need_max * 2 + 64;
        need = xrealloc(need, sizeof(*need) * need_max, IM_BASE);
    }
    need[need_cnt].a = a;
    need[need_cnt++].tag = tag;
}

static void needs_nothing(int a) {
    int n;

    for (n = need_cnt - 1; n >= 0; n--)
        if (need[n].a == a) need[n] = need[--need_cnt];
}

// a is somebody else from now on, or nobody
static void starts_anew(int a) {
    leave_ring(a);
    needs_nothing(a);
    node[a].born = ++node[a].save;
    node[a].ends = 0;
}

struct exchange_tag exchange_tag(int cn) {
    struct exchange_tag none = {0, 0};

    return is_player(cn) ? tag_of(cn) : none;
}

void exchange_with(int cn, struct exchange_tag tag) {
    if (!tag.node || !is_player(cn) || !ready() || is_gone(tag)) return;
    if (node[tag.node].save == tag.save) join(cn, tag.node);
    else needs(cn, tag); // saved since: what he left is not in his save any more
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

static void treasury(int cn, int a, int money, int jewels) {
    struct move *m;

    join(cn, a);
    m = move + move_cnt++ % MAXMOVE;
    m->tag = tag_of(a);
    m->money = money;
    m->jewels = jewels;
    m->cID = ch[cn].ID;
    snprintf(m->name, sizeof(m->name), "%s", ch[cn].name);
}

void exchange_clan(int cn, int cnr, int money, int jewels) {
    if (areaID == 13 && cnr > 0 && cnr < MAXCLAN && is_player(cn)) treasury(cn, NODE_CLAN + cnr, money, jewels); // only area 13 saves clans
}

void exchange_club(int cn, int cnr, int money) {
    if (cnr > 0 && cnr < MAXCLUB && is_player(cn)) treasury(cn, NODE_CLUB + cnr, money, 0);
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
        if (!node[a].stored && !d->held) node[a].keep = batch_number();
        for (n = 0; n < d->cnt; n++) item[cnt++] = d->item[n];
        if (d->held || d->tokens) batch_bury_held(node[a].keep);
        if (!node[a].bury) {
            if (d->held || d->tokens) batch_held(node[a].keep, d->sID, d->tokens);
            d->held |= d->tokens;
        } else {
            if (d->tokens) batch_tokens(d->sID, d->tokens);
            if (d->held) batch_held_done(node[a].keep);
        }
    } else {
        int ct = a - NODE_BODY;

        cID = con[ct].owner & 0x7fffffff;
        if (!node[a].stored) node[a].keep = batch_number();
        for (n = 0; n < CONTAINERSIZE; n++)
            if (con[ct].item[n]) item[cnt++] = con[ct].item[n];
    }
    if (cnt || node[a].stored) batch_bury(node[a].keep, 1); // if this is refused: what the database has of it, as after a crash
    if (cnt || node[a].stored) node[a].stored = batch_things(node[a].keep, cID, item, cnt, node[a].stored);
    if (node[a].bury) {
        if (node[a].stored) batch_bury(node[a].keep, 0);
        node[a].stored = node[a].bury = 0;
        node[a].ends = 1;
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
    int n, next, k, nothing;

    if (!ready()) return 0;

    if (area && a < NODE_CLAN && (n = stash_leaves_with(a))) exchange_stash(a, n);

    batch_begin();
    if (gift) batch_gift(gift);
    n = a;
    do {
        save_node(n, n == a ? area : 0);
        n = node[n].next;
    } while (n && n != a);

    nothing = batch_empty();
    n = a;
    do {
        next = node[n].next;
        node[n].next = 0;
        if (nothing) continue; // the numbers are only for saves there are
        batch_node(n, node[n].save);
        if (node[n].save != node[n].born) batch_needs(n, node[n].save - 1);
        else if (node[n].after) batch_needs(n, node[n].after - 1);
        node[n].after = 0;
        for (k = 0; k < need_cnt; k++)
            if (need[k].a == n) batch_needs(need[k].tag.node, need[k].tag.save);
        needs_nothing(n);
        node[n].save++;
        if (node[n].ends) starts_anew(n);
    } while ((n = next) && n != a);
    return nothing ? 1 : batch_end();
}

int exchange_save(int cn, int area) {
    if (cn < 1 || cn >= MAXCHARS) return 0;
    return save_ring(cn, area, NULL);
}

void exchange_enter(int cn) {
    if (!is_player(cn) || !ready() || place[cn]) return;
    players[place[cn] = ++players_cnt] = cn;
    node[cn].saved = ticker;
    node[cn].born = node[cn].save;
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

int exchange_hold(int nr, int cn, const int *item, int cnt, int tokens) {
    struct deal *d;

    if (!is_player(cn) || cnt > DEALSIZE || !ready()) return 0;
    if (!nr) {
        for (nr = 1; nr < MAXDEAL && deal[nr].cID; nr++);
        if (nr == MAXDEAL) return 0;
        deal[nr].cID = ch[cn].ID;
    }
    d = deal + nr;
    if (d->lost) return nr;
    d->cnt = cnt;
    memcpy(d->item, item, sizeof(int) * cnt);
    d->sID = ch[cn].sID;
    d->tokens = tokens;
    join(cn, NODE_DEAL + nr);
    save_ring(cn, 0, NULL); // at once: he may have been saved without the item already
    return nr;
}

void exchange_take(int nr, int cn, const int *item, int cnt) {
    if (nr < 1 || nr >= MAXDEAL || !deal[nr].cID || deal[nr].lost || cnt > DEALSIZE || !ready()) return;
    deal[nr].cnt = cnt;
    memmove(deal[nr].item, item, sizeof(int) * cnt);
    if (is_player(cn)) join(cn, NODE_DEAL + nr);
}

void exchange_tokens(int nr, int sID, int tokens) {
    if (nr < 1 || nr >= MAXDEAL || !deal[nr].cID) return;
    deal[nr].sID = sID;
    deal[nr].tokens = tokens;
}

void exchange_deal_stash(int nr, int stash) {
    if (nr > 0 && nr < MAXDEAL && deal[nr].cID && stash > 0 && stash < MAXSTASH) join(NODE_DEAL + nr, NODE_STASH + stash);
}

int exchange_deal_lost(int nr) {
    if (nr < 1 || nr >= MAXDEAL || !deal[nr].lost) return 0;
    memset(deal + nr, 0, sizeof(struct deal));
    return 1;
}

static int end_deal(int nr, int cID) {
    if (nr < 1 || nr >= MAXDEAL || !deal[nr].cID || deal[nr].lost) return 0;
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

            if (!tag.node || is_gone(tag)) continue;
            if (node[tag.node].save == tag.save) join(NODE_DEAL + nr, tag.node);
            else needs(NODE_DEAL + nr, tag);
        }
        exchange_end(nr, 0, 0, 0);
    }
}

void exchange_forget_char(int cn) {
    if (!node || !place) return;
    starts_anew(cn);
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
    starts_anew(a);
    node[a].keep = 0;
}

void exchange_forget_stash(int nr) {
    if (node) starts_anew(NODE_STASH + nr);
}

void exchange_last_save_stash(int nr) {
    if (ready()) node[NODE_STASH + nr].ends = 1;
}

void exchange_forget_item(int in) {
    if (left) left[in].node = 0;
}

// ----- a save was refused -----

struct letter {
    struct letter *next;
    char nodes[]; // "<node> <save>,"... of that save
};
static struct letter *first_letter, *last_letter;
static pthread_mutex_t letter_mutex = PTHREAD_MUTEX_INITIALIZER;

// The only function here for the database thread
void exchange_refused(const char *nodes) {
    struct letter *l = xmalloc(sizeof(*l) + strlen(nodes) + 1, IM_DATABASE);

    if (!l) return;
    l->next = NULL;
    strcpy(l->nodes, nodes);
    pthread_mutex_lock(&letter_mutex);
    if (last_letter) last_letter->next = l;
    else first_letter = l;
    last_letter = l;
    pthread_mutex_unlock(&letter_mutex);
}

static void add_gone(int a, int from, int to) {
    struct gone *g = gone + gone_cnt++ % MAXGONE;

    g->node = a;
    g->from = from;
    g->to = to;
}

static void send_out(int cn) {
    int nr = ch[cn].player;

    dlog(cn, 0, "sent out, back to the last save");
    if (ch[cn].x) remove_char(cn);
    batch_release_char(cn);
    tel_leave(cn);
    destroy_char(cn);
    if (nr) player_client_exit(nr, "The server could not save you or somebody you shared something with. So that nothing is lost or there twice, you go back to your last save: the last few minutes are gone. Please log in again.");
}

// The grave keeper gets what the database has of it, the rest never was
static void take_back_things(int a) {
    int n, ct, in;

    if (node[a].keep) batch_release_things(node[a].keep);
    node[a].stored = node[a].bury = node[a].keep = 0;
    if (a >= NODE_DEAL) {
        struct deal *d = deal + a - NODE_DEAL;

        if (!d->cID) return;
        for (n = 0; n < d->cnt; n++) destroy_item(d->item[n]);
        d->cnt = d->tokens = 0;
        d->lost = 1;
        return;
    }
    ct = a - NODE_BODY;
    if (!is_body(ct)) return;
    con[ct].owner = 0; // nobody's, so nothing of it is kept
    in = con[ct].in;
    if (it[in].x) remove_item(in);
    destroy_item_container(in);
    free_item(in);
}

// The treasury itself goes on, only without what these players did
static void correct_treasuries(void) {
    char wrong[MAXCLUB] = {0};
    int n, a;

    for (n = 0; n < MAXMOVE; n++) {
        if (!(a = move[n].tag.node) || !is_gone(move[n].tag)) continue;
        if (a < NODE_CLUB) {
            extern struct clan clan[];
            extern int this_clan_changed[];

            clan[a - NODE_CLAN].depot.money -= move[n].money;
            clan[a - NODE_CLAN].treasure.jewels -= move[n].jewels;
            this_clan_changed[a - NODE_CLAN] = 1;
            if (move[n].money) add_clanlog(a - NODE_CLAN, clan_serial(a - NODE_CLAN), move[n].cID, 15, "%s's %s of %dG is taken back: it could not be saved", move[n].name, move[n].money > 0 ? "deposit" : "withdrawal", abs(move[n].money));
            if (move[n].jewels) add_clanlog(a - NODE_CLAN, clan_serial(a - NODE_CLAN), move[n].cID, 25, "%s's %s of a jewel worth %d points is taken back: it could not be saved", move[n].name, move[n].jewels > 0 ? "gift" : "theft", abs(move[n].jewels));
        } else {
            club[a - NODE_CLUB].money -= move[n].money;
            wrong[a - NODE_CLUB] = 1;
        }
        move[n].tag.node = 0;
    }
    for (n = 1; n < MAXCLUB; n++) // not before all of it is right
        if (wrong[n]) save_ring(NODE_CLUB + n, 0, NULL);
}

// Nobody has it any more
static void take_item(int in) {
    dlog(0, in, "taken back, whoever left it has it in his last save");
    if (it[in].contained) remove_item_container(in);
    else if (it[in].carried) remove_item_char(in);
    else remove_item(in);
    destroy_item(in);
}

static void take_back(const char *nodes) {
    static unsigned char *victim;
    static int *last; // the latest save of each
    const char *p;
    int a, save, len, n, in, cnt = 0;

    if (!victim && !(victim = xcalloc(NODES, IM_BASE))) return;
    if (!last && !(last = xcalloc(sizeof(int) * NODES, IM_BASE))) return;
    memset(victim, 0, NODES);
    for (p = nodes; sscanf(p, "%d %d,%n", &a, &save, &len) == 2; p += len) {
        if (a < 1 || a >= NODES) continue;
        // who is still there: all he did since is gone as well. Else only that save, and those after it say so themselves
        if (save >= node[a].born) victim[a] = 1;
        add_gone(a, save, save >= node[a].born ? node[a].save : save);
    }
    for (n = 0; n < need_cnt; n++)
        if (is_gone(need[n].tag)) victim[need[n].a] = 1;
    for (a = 1; a < NODES; a++)
        for (n = victim[a] ? node[a].next : 0; n && n != a; n = node[n].next) victim[n] = 1;
    for (a = 1; a < NODES; a++)
        if (victim[a]) add_gone(a, node[a].save, node[a].save);
    for (a = 1; a < NODES; a++)
        if (victim[a]) {
            last[a] = node[a].save > node[a].born ? node[a].save - 1 : -1;
            starts_anew(a);
            // a treasury goes on: its next save may not overtake one of its own that waits
            if (a >= NODE_CLAN && a < NODE_BODY && last[a] >= 0) node[a].after = last[a] + 1;
        }
    for (a = NODE_CLAN; a < NODE_BODY; a++)
        if (node[a].after && is_gone((struct exchange_tag){a, node[a].after - 1})) node[a].after = 0;

    for (a = 1; a < NODES; a++) {
        if (!victim[a]) continue;
        cnt++;
        // his rows are free when his last save is through or refused, not while it waits
        batch_begin();
        if (last[a] >= 0) batch_needs(a, last[a]);
        if (a < NODE_CLAN) {
            if (is_player(a)) send_out(a);
        } else if (a >= NODE_STASH) stash_undo(a - NODE_STASH);
        else if (a >= NODE_BODY) take_back_things(a);
        batch_end();
    }
    correct_treasuries();
    store_take_back(is_gone);
    for (in = 1; in < MAXITEM; in++) {
        if (!left[in].node || !it[in].flags || !is_gone(left[in])) continue;
        if (it[in].contained || (it[in].carried ? !is_player(it[in].carried) : it[in].x)) take_item(in);
    }
    elog("a save was refused, %d go back to the last one: %.200s", cnt, nodes);
}

static volatile int *late; // by node: its latest save that waits, plus 1. Written by the database thread

void exchange_late(const int *pairs, int cnt, int is_late) {
    if (!late && !(late = xcalloc(sizeof(int) * NODES, IM_DATABASE))) return;
    for (; cnt > 0; cnt--, pairs += 2) {
        if (pairs[0] < 1 || pairs[0] >= NODES) continue;
        if (is_late) late[pairs[0]] = pairs[1] + 1;
        else if (late[pairs[0]] == pairs[1] + 1) late[pairs[0]] = 0;
    }
}

int exchange_put_off(int cn) {
    int n = cn, waits = 0;

    if (!late || !ready()) return 0;
    do waits |= late[n] > node[n].born; // not one of whoever had the number before
    while ((n = node[n].next) && n != cn);
    if (!waits) return 0;
    do node[n].saved = ticker;
    while ((n = node[n].next) && n != cn);
    return 1;
}

void exchange_tick(void) {
    struct letter *l, *next;

    pthread_mutex_lock(&letter_mutex);
    l = first_letter;
    first_letter = last_letter = NULL;
    pthread_mutex_unlock(&letter_mutex);
    for (; l; l = next) {
        next = l->next;
        if (ready()) take_back(l->nodes);
        xfree(l);
    }
}

void exchange_shutdown(void) {
    int n;

    for (n = 1; n < MAXCONTAINER; n++) exchange_bury(n);
    for (n = 1; n < MAXDEAL; n++) exchange_end(n, 0, 0, 0);
}
