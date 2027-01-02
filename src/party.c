/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Parties, the server side. See party.h and docs/groups.md.
 *
 * Every area is its own process, so the shared database holds the truth
 * (tables party, party_member, party_invite). Every change is made by the
 * database thread of the area where the command was typed, under one named
 * database lock. It then announces the change over the chat server
 * (PARTY_CHAT_CHANGED), and each area with a character concerned reads the
 * party again. Areas keep only that copy, plus the hp and mana that members
 * elsewhere report (PARTY_CHAT_STATUS).
 *
 * The database thread never touches the game: it queues notes, and
 * party_tick() acts on them.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdarg.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <zlib.h>
#include <mysql/mysql.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "log.h"
#include "mem.h"
#include "talk.h"
#include "tool.h"
#include "drvlib.h"
#include "create.h"
#include "act.h"
#include "chat.h"
#include "tell.h"
#include "lookup.h"
#include "ignore.h"
#include "command.h"
#include "database.h"
#include "ext.h"
#include "killshare.h"
#include "party.h"

#define ACTIVE_TICKS 4 // how often arrivals are looked for
#define VIEW_TICKS 6 // clients hear about changes at most 4 times a second
#define STATUS_TICKS (2 * TICKS) // other areas hear about changes this often at most
#define STATUS_ALIVE (10 * TICKS) // and at least this often
#define STATUS_LOST (25 * TICKS) // no news for this long: offline
#define COMMAND_TICKS TICKS // one command that needs the database per second
#define LOAD_PATIENCE (5 * TICKS) // how long commands wait for a party to load after login

#define CLASS_FLAGS (CF_WARRIOR | CF_MAGE | CF_ARCH)

extern MYSQL mysql;
int mysql_query_con(MYSQL *my, const char *query);
MYSQL_RES *mysql_store_result_cnt(MYSQL *my);
void mysql_free_result_cnt(MYSQL_RES *result);

// ----- this area's copy -----

struct member_info { // what we know of p.m[n] besides the database
    int cn; // here, 0: elsewhere or offline
    int heard, tick; // tick: last news from another area
    int level, class, hp, mana, area, mirror;
    int out_tick; // last status we sent for a member here
};

struct local_party {
    struct party p; // ID 0: free slot
    struct member_info i[PARTY_MAX];
    int touch; // when to write its members down as seen
};

struct party_char { // by character number
    int serial; // ch[].serial this belongs to
    int party;
    int loaded; // 0: not asked yet, 1: waiting for the database, 2: known
    int since; // tick of arrival
    int helped; // tick of arrival, or when he last did something for the party
    int told; // that he gets no share
    int next_command;
    unsigned int turn; // party_last_turn()
};

static struct local_party lp[MAXPLAYER];
static struct party_char *pc = NULL;
static struct party_view sent[MAXPLAYER][PARTY_MAX]; // by player number
static int sent_ID[MAXPLAYER], sent_cnt[MAXPLAYER];

// the entry of a player who is in the game, NULL for anything else
static struct party_char *entry(int cn) {
    if (!pc || cn < 1 || cn >= MAXCHARS) return NULL;
    if (!(ch[cn].flags & CF_PLAYER) || pc[cn].serial != ch[cn].serial) return NULL;

    return pc + cn;
}

int party_id(int cn) {
    struct party_char *e = entry(cn);

    return e ? e->party : 0;
}

static struct local_party *find_party(int ID) {
    int n;

    if (!ID) return NULL;
    for (n = 0; n < MAXPLAYER; n++)
        if (lp[n].p.ID == ID) return lp + n;

    return NULL;
}

static int find_char(int cID) {
    int cn;

    for (cn = getfirst_char(); cn; cn = getnext_char(cn))
        if ((ch[cn].flags & CF_PLAYER) && ch[cn].ID == cID) return cn;

    return 0;
}

int party_members(int cn, int cID[PARTY_MAX]) {
    struct local_party *l = find_party(party_id(cn));
    int n;

    if (!l) return 0;
    for (n = 0; n < l->p.cnt; n++) cID[n] = l->p.m[n].cID;
    return l->p.cnt;
}

int party_near(int ID, int co, int who[PARTY_MAX]) {
    struct party_char *e;
    int cn, cnt = 0;

    if (!ID) return 0;

    for (cn = getfirst_char(); cn && cnt < PARTY_MAX; cn = getnext_char(cn)) {
        if (cn == co || !(e = entry(cn)) || e->party != ID) continue;
        if ((ch[cn].flags & CF_DEAD) || !ch[cn].player || ch[cn].driver == CDR_LOSTCON) continue;
        if (!killshare_party_near(co, cn)) continue;
        if (ticker - e->helped > PARTY_HELP_SECONDS * TICKS) {
            if (!e->told) log_char(cn, LOG_SYSTEM, 0, "You get no share of your party's kills, for you haven't helped for %d minutes. A blow, a spell against an enemy or a heal for a member will do.", PARTY_HELP_SECONDS / 60);
            e->told = 1;
            continue;
        }
        who[cnt++] = cn;
    }

    return cnt;
}

int party_fighting(int ID, int x, int y, int who[PARTY_MAX]) {
    struct party_char *e;
    int cn, cnt = 0;

    if (!ID) return 0;

    for (cn = getfirst_char(); cn && cnt < PARTY_MAX; cn = getnext_char(cn)) {
        if (!(e = entry(cn)) || e->party != ID || ticker - e->helped > PARTY_FIGHT_SECONDS * TICKS) continue;
        if ((ch[cn].flags & CF_DEAD) || !ch[cn].player || ch[cn].driver == CDR_LOSTCON) continue;
        if (killshare_place_near(x, y, cn)) who[cnt++] = cn;
    }

    return cnt;
}

void party_help(int cn, int co) {
    struct party_char *e = entry(cn);

    if (!e || cn == co) return;
    if ((ch[co].flags & CF_PLAYER) && (!e->party || party_id(co) != e->party)) return;
    e->helped = ticker;
    e->told = 0;
}

int party_fights(int cn) {
    struct party_char *e = entry(cn);

    return e && ticker - e->helped <= PARTY_FIGHT_SECONDS * TICKS;
}

unsigned int party_last_turn(int cn) {
    struct party_char *e = entry(cn);

    return e ? e->turn : 0;
}

void party_take_turn(int cn) {
    static unsigned int turns = 0;
    struct party_char *e = entry(cn);

    if (e) e->turn = ++turns;
}

int party_spares(int cn, int co) {
    unsigned long long mf;
    int ID, c;

    if (!(ID = party_id(cn)) || party_id(co) != ID) return 0;

    // in an arena members may duel: they are only on the same side while
    // there is somebody else in it to fight
    mf = map[ch[cn].x + ch[cn].y * MAXMAP].flags & map[ch[co].x + ch[co].y * MAXMAP].flags;
    if (!(mf & MF_ARENA) || (mf & MF_CLAN)) return 1;

    for (c = getfirst_char(); c; c = getnext_char(c)) {
        if (!(ch[c].flags & CF_PLAYER) || (ch[c].flags & CF_INVISIBLE) || party_id(c) == ID) continue;
        if (!(map[ch[c].x + ch[c].y * MAXMAP].flags & MF_ARENA)) continue;
        if (can_attack(cn, c)) return 1;
    }

    return 0;
}

// ----- notes from the database thread -----

enum { NOTE_TEXT,
       NOTE_CHANGED,
       NOTE_PARTY,
       NOTE_NONE,
       NOTE_RETRY,
       NOTE_INVITE,
       NOTE_REMIND };

struct note {
    int type;
    int cID, from, seconds;
    char text[180]; // text, IDs or a name
    struct party p;
};

#define MAXNOTE 128

static struct note note[MAXNOTE];
static int notes = 0;
static pthread_mutex_t note_mutex = PTHREAD_MUTEX_INITIALIZER;

static void post(const struct note *nt) {
    int tries;

    for (tries = 0; tries < 200; tries++) {
        pthread_mutex_lock(&note_mutex);
        if (notes < MAXNOTE) {
            note[notes++] = *nt;
            pthread_mutex_unlock(&note_mutex);
            return;
        }
        pthread_mutex_unlock(&note_mutex);
        if (!multi) break; // we are the game thread, waiting doesn't help
        usleep(10000);
    }
    elog("party: note %d for %d lost", nt->type, nt->cID);
}

static void post_text(int cID, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void post_text(int cID, const char *format, ...) {
    struct note nt;
    va_list args;

    bzero(&nt, sizeof(nt));
    nt.type = NOTE_TEXT;
    nt.cID = cID;
    va_start(args, format);
    vsnprintf(nt.text, sizeof(nt.text), format, args);
    va_end(args);
    post(&nt);
}

// ----- database thread -----

struct work { // a party being changed
    struct party p;
    int old_leader;
    int ids[PARTY_MAX * 2], nids; // everybody the change concerns
    int dirty;
};

static int db_exec(const char *format, ...) __attribute__((format(printf, 1, 2)));
static int db_exec(const char *format, ...) {
    char buf[1024];
    va_list args;

    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    if (mysql_query_con(&mysql, buf)) {
        elog("party: %.80s: %s (%d)", buf, mysql_error(&mysql), mysql_errno(&mysql));
        return 0;
    }

    return 1;
}

// first column of the first row, def if there is none
static int db_int(int def, const char *format, ...) __attribute__((format(printf, 2, 3)));
static int db_int(int def, const char *format, ...) {
    char buf[1024];
    va_list args;
    MYSQL_RES *res;
    MYSQL_ROW row;

    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    if (!db_exec("%s", buf) || !(res = mysql_store_result_cnt(&mysql))) return def;
    if ((row = mysql_fetch_row(res)) && row[0]) def = atoi(row[0]);
    mysql_free_result_cnt(res);

    return def;
}

static void read_row(struct party_row *r, MYSQL_ROW row) {
    r->cID = atoi(row[0]);
    r->joined = atoi(row[1]);
    r->seen = atoi(row[2]);
    r->class = atoi(row[3]) & (int)CLASS_FLAGS;
    r->exp = atoi(row[4]);
    snprintf(r->name, sizeof(r->name), "%s", row[5]);
}

static int load_party(struct party *p, int ID) {
    char buf[320];
    MYSQL_RES *res;
    MYSQL_ROW row;

    bzero(p, sizeof(*p));
    if (!ID) return 1;

    snprintf(buf, sizeof(buf), "select m.cID,m.joined,m.seen,c.class,c.experience,c.name,p.leader from party_member m join party p on p.ID=m.party join chars c on c.ID=m.cID where m.party=%d order by m.joined,m.cID limit %d", ID, PARTY_MAX);
    if (!db_exec("%s", buf) || !(res = mysql_store_result_cnt(&mysql))) return 0;
    while ((row = mysql_fetch_row(res)) && p->cnt < PARTY_MAX) {
        read_row(p->m + p->cnt++, row);
        p->leader = atoi(row[6]);
        p->ID = ID;
    }
    mysql_free_result_cnt(res);

    return 1;
}

// a character as a new member; returns its current area, 0: offline, -1: no such character
static int load_member(struct party_row *r, int cID, int now) {
    char buf[160];
    MYSQL_RES *res;
    MYSQL_ROW row;
    int area = -1;

    bzero(r, sizeof(*r));
    snprintf(buf, sizeof(buf), "select ID,%d,%d,class,experience,name,current_area from chars where ID=%d", now, now, cID);
    if (!db_exec("%s", buf) || !(res = mysql_store_result_cnt(&mysql))) return -1;
    if ((row = mysql_fetch_row(res)) && row[5]) {
        read_row(r, row);
        area = atoi(row[6]);
    }
    mysql_free_result_cnt(res);

    return area;
}

static void concern(struct work *w, int cID) {
    int n;

    for (n = 0; n < w->nids; n++)
        if (w->ids[n] == cID) return;
    if (n < PARTY_MAX * 2) w->ids[w->nids++] = cID;
}

static void tell_all(struct work *w, const char *format, const char *name) {
    int n;

    for (n = 0; n < w->nids; n++) post_text(w->ids[n], format, name);
}

// Load a party to change it: members who were away too long are gone.
static int open_party(struct work *w, int ID, int now) {
    struct party_row gone[PARTY_MAX];
    int n, cnt;

    bzero(w, sizeof(*w));
    if (!load_party(&w->p, ID)) return 0;
    w->old_leader = w->p.leader;
    for (n = 0; n < w->p.cnt; n++) concern(w, w->p.m[n].cID);

    cnt = party_prune(&w->p, now, gone);
    for (n = 0; n < cnt; n++) {
        w->dirty = 1;
        tell_all(w, "%s was away too long and is no longer in the party.", gone[n].name);
    }

    return 1;
}

// Write a changed party back and announce it.
static int close_party(struct work *w) {
    struct note nt;
    int n, len, ok;

    if (!w->dirty) return 1;

    if (!db_exec("start transaction")) return 0;
    ok = db_exec("delete from party_member where party=%d", w->p.ID);
    if (party_over(&w->p)) {
        ok = ok && db_exec("delete from party where ID=%d", w->p.ID);
    } else {
        ok = ok && db_exec("update party set leader=%d where ID=%d", w->p.leader, w->p.ID);
        for (n = 0; ok && n < w->p.cnt; n++)
            ok = db_exec("insert into party_member (cID,party,joined,seen) values (%d,%d,%d,%d)", w->p.m[n].cID, w->p.ID, w->p.m[n].joined, w->p.m[n].seen);
    }
    if (!ok) {
        db_exec("rollback");
        return 0;
    }
    if (!db_exec("commit")) return 0;

    if (party_over(&w->p)) {
        if (w->p.cnt) post_text(w->p.m[0].cID, "Nobody else is left, so the party is over.");
    } else if (w->old_leader && w->p.leader != w->old_leader) {
        for (n = 0; n < w->p.cnt; n++) post_text(w->p.m[n].cID, "%s leads the party now.", w->p.m[party_find(&w->p, w->p.leader)].name);
    }

    bzero(&nt, sizeof(nt));
    nt.type = NOTE_CHANGED;
    nt.cID = w->p.ID;
    for (n = len = 0; n < w->nids; n++) len += snprintf(nt.text + len, sizeof(nt.text) - len, "%s%d", n ? "," : "", w->ids[n]);
    post(&nt);

    return 1;
}

static int party_of(int cID) {
    return db_int(0, "select party from party_member where cID=%d", cID);
}

static int failed(int cID) {
    post_text(cID, "That didn't work, please try again in a moment.");
    return 0;
}

static void post_invite(int type, int cID, int from, int seconds, const char *name) {
    struct note nt;

    bzero(&nt, sizeof(nt));
    nt.type = type;
    nt.cID = cID;
    nt.from = from;
    nt.seconds = seconds;
    snprintf(nt.text, sizeof(nt.text), "%s", name);
    post(&nt);
}

static void db_invite(int cID, int target, int now) {
    struct work w;
    struct party_asked asked;
    struct party_row me, you;
    struct work other;
    int area, open = now - PARTY_INVITE_SECONDS, created;

    if (!open_party(&w, party_of(cID), now) || !open_party(&other, party_of(target), now) || !close_party(&other)) {
        failed(cID);
        return;
    }
    load_member(&me, cID, now);
    area = load_member(&you, target, now);

    db_exec("delete from party_invite where created<%d", now - PARTY_DECLINE_SECONDS);
    created = db_int(-1, "select created from party_invite where cID=%d and from_cID=%d", target, cID);
    asked.age = created == -1 ? -1 : now - created;
    asked.declined = db_int(0, "select declined from party_invite where cID=%d and from_cID=%d", target, cID);
    asked.out = db_int(0, "select count(*) from party_invite where from_cID=%d and declined=0 and created>%d", cID, open);
    asked.in = db_int(0, "select count(*) from party_invite where cID=%d and declined=0 and created>%d", target, open);

    switch (party_may_invite(&w.p, cID, target, !party_over(&other.p), &asked)) {
    case PARTY_OK:
        if (area <= 0) {
            post_text(cID, "%s is not online.", area ? "That player" : you.name);
            break;
        }
        if (!db_exec("replace into party_invite (cID,from_cID,created,declined) values (%d,%d,%d,0)", target, cID, now)) {
            failed(cID);
            break;
        }
        post_text(cID, "You invited %s to your party.", you.name);
        post_invite(NOTE_INVITE, target, cID, PARTY_INVITE_SECONDS, me.name);
        break;
    case PARTY_SELF:
        post_text(cID, "You can't invite yourself.");
        break;
    case PARTY_NOT_LEADER:
        post_text(cID, "Only the party's leader can invite.");
        break;
    case PARTY_FULL:
        post_text(cID, "Your party is full (%d members).", PARTY_MAX);
        break;
    case PARTY_HAS_PARTY:
        post_text(cID, "%s is in a party already.", you.name);
        break;
    case PARTY_ASKED:
        post_text(cID, "%s has not answered your invitation yet.", you.name);
        break;
    case PARTY_DECLINED:
        post_text(cID, "%s declined a moment ago. Wait a few minutes before you ask again.", you.name);
        break;
    case PARTY_OUTBOX:
        post_text(cID, "You have %d open invitations. Wait for an answer first.", asked.out);
        break;
    case PARTY_INBOX:
        post_text(cID, "%s has too many invitations already.", you.name);
        break;
    }
    if (!close_party(&w)) failed(cID);
}

// the open invitation to answer: from this player, or the newest; 0: none
static int find_invite(int cID, int from, int now) {
    if (from) return db_int(0, "select from_cID from party_invite where cID=%d and from_cID=%d and declined=0 and created>%d", cID, from, now - PARTY_INVITE_SECONDS);
    return db_int(0, "select from_cID from party_invite where cID=%d and declined=0 and created>%d order by created desc limit 1", cID, now - PARTY_INVITE_SECONDS);
}

static void db_accept(int cID, int from, int now) {
    struct work w, mine;
    struct party_row me, you;
    int area;

    if (!open_party(&mine, party_of(cID), now) || !close_party(&mine)) {
        failed(cID);
        return;
    }
    if (!party_over(&mine.p)) {
        post_text(cID, "Leave your party first (/party leave).");
        return;
    }
    if (!(from = find_invite(cID, from, now))) {
        post_text(cID, "There is no invitation to accept.");
        return;
    }
    if (!open_party(&w, party_of(from), now)) {
        failed(cID);
        return;
    }
    load_member(&me, cID, now);
    area = load_member(&you, from, now);

    // a party that only shrank to nobody is over
    if (w.p.ID && party_over(&w.p)) {
        if (!close_party(&w)) {
            failed(cID);
            return;
        }
        bzero(&w, sizeof(w));
    }

    switch (party_may_accept(&w.p, from)) {
    case PARTY_STALE:
        post_text(cID, "%s can't take you into a party any more.", you.name);
        break;
    case PARTY_FULL:
        post_text(cID, "The party of %s is full.", you.name);
        break;
    default:
        if (!w.p.ID) {
            if (area <= 0) {
                post_text(cID, "%s is not online any more.", you.name);
                break;
            }
            if (!db_exec("insert into party (leader,created) values (%d,%d)", from, now)) {
                failed(cID);
                return;
            }
            w.p.ID = mysql_insert_id(&mysql);
            you.joined = now - 1; // before the new member
            party_add(&w.p, &you);
            concern(&w, from);
        }
        party_add(&w.p, &me);
        tell_all(&w, "%s has joined the party.", me.name);
        concern(&w, cID);
        w.dirty = 1;
        if (!close_party(&w)) {
            failed(cID);
            return;
        }
        post_text(cID, "You have joined the party of %s. Use /p <text> to talk to it, /party help for more.", you.name);
        db_exec("delete from party_invite where cID=%d or from_cID=%d", cID, cID);
        return;
    }
    db_exec("delete from party_invite where cID=%d and from_cID=%d", cID, from);
    if (!close_party(&w)) failed(cID);
}

static void db_decline(int cID, int from, int now) {
    struct party_row me, you;

    if (!(from = find_invite(cID, from, now))) {
        post_text(cID, "There is no invitation to decline.");
        return;
    }
    load_member(&me, cID, now);
    load_member(&you, from, now);
    db_exec("update party_invite set declined=1,created=%d where cID=%d and from_cID=%d", now, cID, from);
    post_text(cID, "You declined the invitation from %s.", you.name);
    post_text(from, "%s declined your invitation.", me.name);
}

static void db_leave(int cID, int now) {
    struct work w;
    int n;

    if (!open_party(&w, party_of(cID), now)) {
        failed(cID);
        return;
    }
    if ((n = party_find(&w.p, cID)) == -1) {
        post_text(cID, "You are not in a party.");
    } else {
        struct party_row me = w.p.m[n];

        party_remove(&w.p, cID, now);
        w.dirty = 1;
        for (n = 0; n < w.p.cnt; n++) post_text(w.p.m[n].cID, "%s has left the party.", me.name);
        post_text(cID, "You have left the party.");
        db_exec("delete from party_invite where from_cID=%d and declined=0", cID);
    }
    if (!close_party(&w)) failed(cID);
}

// remove a member, or make him the leader
static void db_lead(int cID, int target, int kick, int now) {
    struct work w;
    struct party_row you;
    int n;

    if (!open_party(&w, party_of(cID), now)) {
        failed(cID);
        return;
    }
    if (!w.p.ID || party_find(&w.p, cID) == -1) {
        post_text(cID, "You are not in a party.");
    } else if (w.p.leader != cID) {
        post_text(cID, "Only the party's leader can do that.");
    } else if (target == cID) {
        post_text(cID, kick ? "Use /party leave to leave the party." : "You are the leader already.");
    } else if ((n = party_find(&w.p, target)) == -1) {
        post_text(cID, "There is no such member in your party.");
    } else {
        you = w.p.m[n];
        w.dirty = 1;
        if (kick) {
            party_remove(&w.p, target, now);
            for (n = 0; n < w.p.cnt; n++) post_text(w.p.m[n].cID, "%s was removed from the party.", you.name);
            post_text(target, "You were removed from the party.");
        } else {
            w.p.leader = target;
            db_exec("delete from party_invite where from_cID=%d and declined=0", cID); // only a leader's invitations count
        }
    }
    if (!close_party(&w)) failed(cID);
}

static void post_party(int cID, const struct party *p) {
    struct note nt;

    bzero(&nt, sizeof(nt));
    nt.type = p->ID ? NOTE_PARTY : NOTE_NONE;
    nt.cID = cID;
    nt.p = *p;
    post(&nt);
}

// the party of a character who arrived could not be read: ask again
static void post_retry(int cID) {
    struct note nt;

    bzero(&nt, sizeof(nt));
    nt.type = NOTE_RETRY;
    nt.cID = cID;
    post(&nt);
}

// a character has arrived in this area
static void db_arrive(int cID, int now) {
    struct work w;
    char buf[256];
    MYSQL_RES *res;
    MYSQL_ROW row;

    if (!open_party(&w, party_of(cID), now) || !close_party(&w)) {
        post_retry(cID);
        return;
    }
    if (party_over(&w.p) || party_find(&w.p, cID) == -1) bzero(&w, sizeof(w));
    else db_exec("update party_member set seen=%d where cID=%d", now, cID);
    post_party(cID, &w.p);
    if (w.p.ID) return;

    snprintf(buf, sizeof(buf), "select i.from_cID,i.created,c.name from party_invite i join chars c on c.ID=i.from_cID where i.cID=%d and i.declined=0 and i.created>%d", cID, now - PARTY_INVITE_SECONDS);
    if (!db_exec("%s", buf) || !(res = mysql_store_result_cnt(&mysql))) return;
    while ((row = mysql_fetch_row(res))) post_invite(NOTE_REMIND, cID, atoi(row[0]), atoi(row[1]) + PARTY_INVITE_SECONDS - now, row[2]);
    mysql_free_result_cnt(res);
}

// the members in list are online here
static void db_touch(int ID, const char *list, int now) {
    struct work w;

    db_exec("update party_member set seen=%d where party=%d and cID in (%s)", now, ID, list);
    if (!open_party(&w, ID, now) || !close_party(&w)) return;
    if (party_over(&w.p)) bzero(&w.p, sizeof(w.p));
    w.p.ID = ID; // cnt 0: gone
    post_party(0, &w.p);
}

// "<command> <a> <b>", see the db_party() calls below
void party_db(char *opt1, char *opt2) {
    struct party p;
    int a = 0, b = 0, now = time(NULL);

    if (!opt1 || !*opt1) return;
    sscanf(opt1 + 1, "%d %d", &a, &b);

    if (opt1[0] == 'R') { // read again, changes nothing
        if (!load_party(&p, a)) return;
        p.ID = a;
        post_party(0, &p);
        return;
    }

    if (db_int(0, "select get_lock('astonia_party',5)") != 1) {
        elog("party: could not get the lock for '%s'", opt1);
        if (opt1[0] == 'L') post_retry(a);
        else if (opt1[0] != 'T' && opt1[0] != 'X') failed(a);
        return;
    }
    switch (opt1[0]) {
    case 'L':
        db_arrive(a, now);
        break;
    case 'T':
        db_touch(a, opt2, now);
        break;
    case 'I':
        db_invite(a, b, now);
        break;
    case 'A':
        db_accept(a, b, now);
        break;
    case 'D':
        db_decline(a, b, now);
        break;
    case 'X': // the target ignores the sender: counts as a no, but nobody is told
        db_exec("update party_invite set declined=1 where cID=%d and from_cID=%d", a, b);
        break;
    case 'V':
        db_leave(a, now);
        break;
    case 'K':
        db_lead(a, b, 1, now);
        break;
    case 'P':
        db_lead(a, b, 0, now);
        break;
    }
    db_int(0, "select release_lock('astonia_party')");
}

// ----- game thread: keeping the copy -----

static void queue(char what, int a, int b, char *list) {
    char buf[40];

    snprintf(buf, sizeof(buf), "%c%d %d", what, a, b);
    db_party(buf, list);
}

static int percent(int val, int max) {
    if (val <= 0 || max <= 0) return 0;
    return min(100, max(1, val / (max * POWERSCALE / 100)));
}

static int class_bits(unsigned long long flags) {
    return ((flags & CF_WARRIOR) ? 1 : 0) | ((flags & CF_MAGE) ? 2 : 0) | ((flags & CF_ARCH) ? 4 : 0);
}

static void look_at(struct member_info *i, int cn) {
    i->level = ch[cn].level;
    i->class = class_bits(ch[cn].flags);
    i->hp = percent(ch[cn].hp, ch[cn].value[0][V_HP]);
    i->mana = percent(ch[cn].mana, ch[cn].value[0][V_MANA]);
    i->area = areaID;
    i->mirror = areaM;
}

static void send_status(struct local_party *l, int n, int hello) {
    struct member_info *i = l->i + n;
    char buf[120];

    snprintf(buf, sizeof(buf), "%d:%d:%d:%d:%d:%d:%d:%d:%d", l->p.ID, l->p.m[n].cID, hello, i->level, i->class, i->hp, i->mana, i->area, i->mirror);
    i->out_tick = ticker;
    server_chat(PARTY_CHAT_STATUS, buf);
}

// Which members are here? Someone who just went may have changed area, so
// he is not called offline right away.
static void locate(void) {
    struct local_party *l;
    int cn, n, m, was[PARTY_MAX];

    for (m = 0; m < MAXPLAYER; m++) {
        l = lp + m;
        if (!l->p.ID) continue;
        for (n = 0; n < l->p.cnt; n++) {
            was[n] = l->i[n].cn;
            l->i[n].cn = 0;
        }
        for (cn = getfirst_char(); cn; cn = getnext_char(cn))
            if (party_id(cn) == l->p.ID && (n = party_find(&l->p, ch[cn].ID)) != -1) l->i[n].cn = cn;
        for (n = 0; n < l->p.cnt; n++) {
            if (!was[n] || l->i[n].cn) continue;
            l->i[n].heard = 1;
            l->i[n].tick = ticker - STATUS_LOST + 6 * TICKS;
        }
    }
}

// The database's word on a party: cnt 0 if it is over.
static void apply(const struct party *p) {
    struct local_party *l = find_party(p->ID), old;
    struct party_char *e;
    int cn, n, m, here = 0, hello = 0;

    for (cn = getfirst_char(); cn; cn = getnext_char(cn)) {
        if (!(e = entry(cn))) continue;
        if (party_find(p, ch[cn].ID) != -1) {
            here++;
            if (e->party == p->ID) continue;
            hello = 1;
            if (e->loaded == 2) ch[cn].channel |= 1u << (PARTY_CHANNEL - 1); // joined just now: hears the channel until he leaves it
            e->party = p->ID;
            e->loaded = 2;
        } else if (e->party == p->ID) e->party = 0;
    }
    if (!here) {
        if (l) l->p.ID = 0;
        return;
    }

    if (!l) {
        for (n = 0; n < MAXPLAYER; n++)
            if (!lp[n].p.ID) break;
        if (n == MAXPLAYER) return; // more parties than players: can't happen
        l = lp + n;
        bzero(l, sizeof(*l));
        l->touch = ticker + PARTY_SEEN_SECONDS * TICKS;
    }
    old = *l;
    l->p = *p;
    bzero(l->i, sizeof(l->i));
    for (n = 0; n < p->cnt; n++) {
        l->i[n].level = exp2level(p->m[n].exp);
        l->i[n].class = class_bits(p->m[n].class);
        if ((m = party_find(&old.p, p->m[n].cID)) != -1) l->i[n] = old.i[m];
    }

    locate();
    for (n = 0; n < p->cnt; n++) {
        if (!(cn = l->i[n].cn)) continue;
        look_at(l->i + n, cn);
        if (hello && here < p->cnt) send_status(l, n, 1);
    }
}

// Show an invitation. Returns 0 if the target doesn't want to hear from him.
static int show_invite(int cn, int from, int seconds, const char *name) {
    unsigned char buf[PARTY_WIRE_MAX];

    if ((ch[cn].flags & CF_NOTELL) || ignoring(cn, from)) return 0;

    log_char(cn, LOG_SYSTEM, 0, "\260c17%s\260c18 invites you to a party. Type /accept or /decline within %d seconds.", name, seconds);
    ext_send(ch[cn].player, EXT_SV_PARTY, buf, party_encode_invite(buf, from, seconds, name));

    return 1;
}

static void act_on(struct note *nt) {
    char buf[200];
    int cn;

    switch (nt->type) {
    case NOTE_TEXT:
        tell_chat(0, nt->cID, 1, "%s", nt->text);
        break;
    case NOTE_CHANGED:
        snprintf(buf, sizeof(buf), "%d:%s", nt->cID, nt->text);
        server_chat(PARTY_CHAT_CHANGED, buf);
        break;
    case NOTE_PARTY:
        apply(&nt->p);
        break;
    case NOTE_NONE:
        if ((cn = find_char(nt->cID)) && entry(cn)) pc[cn].loaded = 2;
        break;
    case NOTE_RETRY:
        if ((cn = find_char(nt->cID)) && entry(cn)) pc[cn].loaded = 0;
        break;
    case NOTE_INVITE:
        if ((cn = find_char(nt->from))) register_sent_tell(cn, nt->cID); // says "not listening" if nobody answers for him
        snprintf(buf, sizeof(buf), "%d:%d:%d:%s", nt->cID, nt->from, nt->seconds, nt->text);
        server_chat(PARTY_CHAT_INVITE, buf);
        break;
    case NOTE_REMIND:
        if ((cn = find_char(nt->cID))) show_invite(cn, nt->from, nt->seconds, nt->text);
        break;
    }
}

// ----- messages from other areas (and our own, which come back too) -----

static void chat_changed(char *text) {
    int ID = atoi(text), cn, here = 0;
    char *ptr = strchr(text, ':');

    while (ptr && *ptr) {
        if ((cn = find_char(atoi(ptr + 1))) && entry(cn)) here = 1;
        ptr = strchr(ptr + 1, ',');
    }
    if (here) queue('R', ID, 0, "");
}

static void chat_invite(char *text) {
    int cID, from, seconds, cn;
    char name[40], buf[40];

    if (sscanf(text, "%d:%d:%d:%39s", &cID, &from, &seconds, name) != 4 || !(cn = find_char(cID))) return;

    if (show_invite(cn, from, seconds, name)) {
        snprintf(buf, sizeof(buf), "%010u:%010u", from, cID);
        server_chat(1029, buf); // like a tell that was heard
    } else queue('X', cID, from, "");
}

static void chat_status(char *text) {
    struct member_info s;
    struct local_party *l;
    int ID, cID, hello, n;

    bzero(&s, sizeof(s));
    if (sscanf(text, "%d:%d:%d:%d:%d:%d:%d:%d:%d", &ID, &cID, &hello, &s.level, &s.class, &s.hp, &s.mana, &s.area, &s.mirror) != 9) return;
    if (!(l = find_party(ID)) || (n = party_find(&l->p, cID)) == -1 || l->i[n].cn) return;

    s.heard = 1;
    s.tick = ticker;
    l->i[n] = s;

    if (!hello) return;
    for (n = 0; n < l->p.cnt; n++)
        if (l->i[n].cn && ch[l->i[n].cn].player) send_status(l, n, 0);
}

void party_chat(int channel, char *text) {
    if (!pc) return;

    if (channel == PARTY_CHAT_CHANGED) chat_changed(text);
    else if (channel == PARTY_CHAT_INVITE) chat_invite(text);
    else if (channel == PARTY_CHAT_STATUS) chat_status(text);
}

// ----- clients -----

static int make_views(const struct local_party *l, int cn, struct party_view v[PARTY_MAX]) {
    const struct member_info *i;
    int n, co;

    bzero(v, sizeof(v[0]) * PARTY_MAX);
    for (n = 0; n < l->p.cnt; n++) {
        i = l->i + n;
        co = i->cn;
        v[n].cID = l->p.m[n].cID;
        snprintf(v[n].name, sizeof(v[n].name), "%s", l->p.m[n].name);
        if (l->p.leader == v[n].cID) v[n].flags |= PVF_LEADER;
        if (co == cn) v[n].flags |= PVF_YOU;
        v[n].level = i->level;
        v[n].class = i->class;
        if (co ? !ch[co].player : !i->heard || ticker - i->tick > STATUS_LOST) continue; // offline

        v[n].flags |= PVF_ONLINE;
        v[n].hp = i->hp;
        v[n].mana = i->mana;
        v[n].area = i->area;
        v[n].mirror = i->mirror;
        if (!co || (co != cn && (ch[co].flags & CF_INVISIBLE))) continue;
        if (abs(ch[co].x - ch[cn].x) > PARTY_VIEW_TILES || abs(ch[co].y - ch[cn].y) > PARTY_VIEW_TILES) continue;
        v[n].cn = co;
        v[n].x = ch[co].x;
        v[n].y = ch[co].y;
    }

    return l->p.cnt;
}

static void send_views(int nr) {
    unsigned char buf[PARTY_WIRE_MAX];
    struct party_view v[PARTY_MAX];
    struct party_char *e;
    struct local_party *l;
    int n, cnt = 0, ID = 0, len, roster;

    if (!player[nr] || player[nr]->state != ST_NORMAL || player[nr]->client_version < EXT_PROTOCOL) return;
    if (!(e = entry(player[nr]->cn)) || e->loaded != 2) return;

    if ((l = find_party(e->party))) {
        cnt = make_views(l, player[nr]->cn, v);
        ID = l->p.ID;
    }

    roster = !player[nr]->party_sent || sent_ID[nr] != ID || sent_cnt[nr] != cnt;
    for (n = 0; n < cnt && !roster; n++)
        if (sent[nr][n].cID != v[n].cID || strcmp(sent[nr][n].name, v[n].name)) roster = 1;

    if (roster) len = party_encode_roster(buf, ID, v, cnt);
    else len = party_encode_update(buf, v, sent[nr], cnt);
    if (!len) return;

    player[nr]->party_sent = 1;
    sent_ID[nr] = ID;
    sent_cnt[nr] = cnt;
    memcpy(sent[nr], v, sizeof(v[0]) * cnt);
    ext_send(nr, EXT_SV_PARTY, buf, len);
}

// ----- main loop -----

static void look_after(void) {
    struct party_char *e;
    int cn;

    for (cn = getfirst_char(); cn; cn = getnext_char(cn)) {
        if (!(ch[cn].flags & CF_PLAYER)) continue;
        e = pc + cn;
        if (e->serial != ch[cn].serial) { // just arrived
            bzero(e, sizeof(*e));
            e->serial = ch[cn].serial;
            e->since = e->helped = ticker;
        }
        if (!e->loaded) {
            e->loaded = 1;
            queue('L', ch[cn].ID, 0, "");
        }
    }
}

static void refresh(struct local_party *l) {
    struct member_info now;
    char list[PARTY_MAX * 12 + 1];
    int n, len = 0, here = 0;

    for (n = 0; n < l->p.cnt; n++)
        if (l->i[n].cn) here++;
    if (!here) {
        l->p.ID = 0;
        return;
    }

    for (n = 0; n < l->p.cnt; n++) {
        if (!l->i[n].cn) continue;
        now = l->i[n];
        look_at(l->i + n, l->i[n].cn);
        if (here == l->p.cnt || !ch[l->i[n].cn].player) continue; // nobody elsewhere to tell, or not really here
        if (ticker - now.out_tick < STATUS_TICKS) {
            l->i[n] = now; // keep the old values, so the change is seen next time
            continue;
        }
        if (memcmp(&now, l->i + n, sizeof(now)) || ticker - now.out_tick >= STATUS_ALIVE) send_status(l, n, 0);
    }

    if (ticker < l->touch) return;
    l->touch = ticker + PARTY_SEEN_SECONDS * TICKS;
    for (n = 0; n < l->p.cnt; n++)
        if (l->i[n].cn) len += snprintf(list + len, sizeof(list) - len, "%s%d", len ? "," : "", l->p.m[n].cID);
    queue('T', l->p.ID, 0, list);
}

void party_tick(void) {
    static struct note todo[MAXNOTE];
    int n, cnt;

    if (!pc) pc = xcalloc(sizeof(struct party_char) * MAXCHARS, IM_BASE);

    pthread_mutex_lock(&note_mutex);
    cnt = notes;
    memcpy(todo, note, sizeof(struct note) * cnt);
    notes = 0;
    pthread_mutex_unlock(&note_mutex);
    for (n = 0; n < cnt; n++) act_on(todo + n);

    if (ticker % ACTIVE_TICKS == 0) look_after();
    if (ticker % VIEW_TICKS == 0) {
        locate();
        for (n = 0; n < MAXPLAYER; n++)
            if (lp[n].p.ID) refresh(lp + n);
        for (n = 1; n < MAXPLAYER; n++) send_views(n);
    }
}

// ----- commands -----

static void show_help(int cn) {
    log_char(cn, LOG_SYSTEM, 0, "/party - who is in your party");
    log_char(cn, LOG_SYSTEM, 0, "/invite <name> - invite a player (up to %d members)", PARTY_MAX);
    log_char(cn, LOG_SYSTEM, 0, "/accept [name], /decline [name] - answer an invitation");
    log_char(cn, LOG_SYSTEM, 0, "/p <text> - talk to your party");
    log_char(cn, LOG_SYSTEM, 0, "/party leave - leave the party");
    log_char(cn, LOG_SYSTEM, 0, "/party kick <name>, /party leader <name> - for the leader");
    log_char(cn, LOG_SYSTEM, 0, "Members near a kill share its experience.");
}

static void show_party(int cn) {
    static const char *class_name[4] = {"", "Warrior", "Mage", "Seyan'Du"};
    struct party_view v[PARTY_MAX];
    struct local_party *l = find_party(party_id(cn));
    int n, cnt;

    if (!l) {
        log_char(cn, LOG_SYSTEM, 0, "You are not in a party. /invite <name> starts one, /party help tells more.");
        return;
    }
    cnt = make_views(l, cn, v);
    log_char(cn, LOG_SYSTEM, 0, "Your party (%d of %d):", cnt, PARTY_MAX);
    for (n = 0; n < cnt; n++) {
        log_char(cn, LOG_SYSTEM, 0, "%s, level %d %s%s, %s%s",
                 v[n].name, v[n].level, (v[n].class & 4) ? "Arch " : "", class_name[v[n].class & 3],
                 !(v[n].flags & PVF_ONLINE) ? "offline" : v[n].area != areaID ? "in another area"
                     : v[n].mirror != areaM                                   ? "on another mirror"
                     : v[n].cn                                                ? "near"
                                                                              : "in this area",
                 (v[n].flags & PVF_LEADER) ? ", leader" : "");
    }
}

int party_command(int cn, char *ptr) {
    struct party_char *e;
    struct local_party *l;
    char what, name[40];
    int len, n, target = 0;

    if ((len = cmdcmp(ptr, "invite", 6))) what = 'I';
    else if ((len = cmdcmp(ptr, "accept", 6))) what = 'A';
    else if ((len = cmdcmp(ptr, "decline", 7))) what = 'D';
    else if ((len = cmdcmp(ptr, "party", 5))) {
        ptr += len;
        while (isspace(*ptr)) ptr++;
        if (!*ptr) {
            show_party(cn);
            return 1;
        }
        if ((len = cmdcmp(ptr, "invite", 1))) what = 'I';
        else if ((len = cmdcmp(ptr, "accept", 1))) what = 'A';
        else if ((len = cmdcmp(ptr, "decline", 1))) what = 'D';
        else if ((len = cmdcmp(ptr, "leave", 5))) what = 'V';
        else if ((len = cmdcmp(ptr, "kick", 4))) what = 'K';
        else if ((len = cmdcmp(ptr, "leader", 6))) what = 'P';
        else {
            if (!cmdcmp(ptr, "help", 1)) log_char(cn, LOG_SYSTEM, 0, "Unknown party command. To talk to your party, use /p <text>.");
            show_help(cn);
            return 1;
        }
    } else return -1;

    if (!(e = entry(cn)) || e->loaded != 2) {
        if (e && ticker - e->since < LOAD_PATIENCE) return 0; // still loading
        log_char(cn, LOG_SYSTEM, 0, "That didn't work, please try again in a moment.");
        return 1;
    }
    if (ticker < e->next_command) return 0; // one per second

    ptr += len;
    while (isspace(*ptr)) ptr++;
    for (n = 0; n < sizeof(name) - 1 && isalpha(*ptr); n++) name[n] = *ptr++;
    name[n] = 0;

    if (!*name && (what == 'I' || what == 'K' || what == 'P')) {
        log_char(cn, LOG_SYSTEM, 0, "Who? Add the player's name.");
        return 1;
    }

    if ((what == 'V' || what == 'K' || what == 'P') && !(l = find_party(e->party))) {
        log_char(cn, LOG_SYSTEM, 0, "You are not in a party.");
        return 1;
    }
    if (what == 'K' || what == 'P') {
        for (n = 0; n < l->p.cnt; n++)
            if (!strcasecmp(l->p.m[n].name, name)) target = l->p.m[n].cID;
        if (!target) {
            log_char(cn, LOG_SYSTEM, 0, "%s is not in your party.", name);
            return 1;
        }
    } else if (what != 'V' && *name) {
        if (!(target = lookup_name(name, NULL))) return 0; // the database is looking it up
        if (target == -1) {
            log_char(cn, LOG_SYSTEM, 0, "Sorry, no player by the name %s.", name);
            return 1;
        }
    }

    e->next_command = ticker + COMMAND_TICKS;
    dlog(cn, 0, "party command %c %s", what, name);
    queue(what, ch[cn].ID, target, "");

    return 1;
}
