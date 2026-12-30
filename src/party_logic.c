/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Parties: the rules and the client messages, without the server around
 * them. See party.h.
 */

#include <string.h>

#include "server.h"
#include "party.h"

int party_find(const struct party *p, int cID) {
    int n;

    for (n = 0; n < p->cnt; n++)
        if (p->m[n].cID == cID) return n;

    return -1;
}

int party_add(struct party *p, const struct party_row *r) {
    if (p->cnt >= PARTY_MAX || party_find(p, r->cID) != -1) return 0;

    p->m[p->cnt++] = *r;
    if (p->cnt == 1) p->leader = r->cID;

    return 1;
}

static void drop(struct party *p, int n) {
    p->cnt--;
    memmove(p->m + n, p->m + n + 1, sizeof(p->m[0]) * (p->cnt - n));
}

// The lead goes to the longest member who is around, or to the longest
// member if nobody is.
static void pass_lead(struct party *p, int now) {
    int n;

    if (!p->cnt || party_find(p, p->leader) != -1) return;

    for (n = 0; n < p->cnt; n++)
        if (now - p->m[n].seen <= PARTY_SEEN_SECONDS * 2) break;
    p->leader = p->m[n < p->cnt ? n : 0].cID;
}

int party_remove(struct party *p, int cID, int now) {
    int n = party_find(p, cID);

    if (n == -1) return 0;
    drop(p, n);
    pass_lead(p, now);

    return 1;
}

int party_prune(struct party *p, int now, struct party_row gone[PARTY_MAX]) {
    int n, cnt = 0;

    for (n = 0; n < p->cnt;) {
        if (now - p->m[n].seen > PARTY_AWAY_SECONDS) {
            gone[cnt++] = p->m[n];
            drop(p, n);
        } else n++;
    }
    pass_lead(p, now);

    return cnt;
}

int party_over(const struct party *p) {
    return p->cnt < 2;
}

int party_may_invite(const struct party *p, int cID, int target, int target_has_party, const struct party_asked *asked) {
    if (cID == target) return PARTY_SELF;
    if (p->ID && p->leader != cID) return PARTY_NOT_LEADER;
    if (p->cnt >= PARTY_MAX) return PARTY_FULL;
    if (target_has_party) return PARTY_HAS_PARTY;
    if (asked->age >= 0) {
        if (asked->declined && asked->age < PARTY_DECLINE_SECONDS) return PARTY_DECLINED;
        if (!asked->declined && asked->age < PARTY_INVITE_SECONDS) return PARTY_ASKED;
    }
    if (asked->out >= PARTY_INVITES_OUT) return PARTY_OUTBOX;
    if (asked->in >= PARTY_INVITES_IN) return PARTY_INBOX;

    return PARTY_OK;
}

// p is the inviter's party now, ID 0 if there is none (yet)
int party_may_accept(const struct party *p, int inviter) {
    if (!p->ID) return PARTY_OK;
    if (p->leader != inviter) return PARTY_STALE;
    if (p->cnt >= PARTY_MAX) return PARTY_FULL;

    return PARTY_OK;
}

// ----- client messages (docs/protocol.md, EXT_SV_PARTY) -----

static unsigned char *put16(unsigned char *b, int v) {
    b[0] = v & 255;
    b[1] = (v >> 8) & 255;
    return b + 2;
}

static unsigned char *put32(unsigned char *b, unsigned int v) {
    return put16(put16(b, v & 65535), v >> 16);
}

static unsigned char *put_name(unsigned char *b, const char *name) {
    int len = strnlen(name, 39);

    *b++ = len;
    memcpy(b, name, len);
    return b + len;
}

static unsigned char *put_member(unsigned char *b, const struct party_view *v) {
    b = put32(b, v->cID);
    *b++ = v->flags;
    b = put16(b, v->cn);
    *b++ = v->level;
    *b++ = v->class;
    *b++ = v->hp;
    *b++ = v->mana;
    *b++ = v->area;
    *b++ = v->mirror;
    b = put16(b, v->x);
    b = put16(b, v->y);
    *b++ = 0; // spare
    return b;
}

int party_same_view(const struct party_view *a, const struct party_view *b) {
    return a->cID == b->cID && a->cn == b->cn && a->flags == b->flags && a->level == b->level && a->class == b->class &&
        a->hp == b->hp && a->mana == b->mana && a->area == b->area && a->mirror == b->mirror && a->x == b->x && a->y == b->y;
}

int party_encode_roster(unsigned char *buf, int ID, const struct party_view *v, int cnt) {
    unsigned char *b = buf;
    int n;

    *b++ = PARTY_KIND_ROSTER;
    b = put32(b, ID);
    *b++ = PARTY_MAX;
    *b++ = cnt;
    for (n = 0; n < cnt; n++) b = put_name(put_member(b, v + n), v[n].name);

    return b - buf;
}

int party_encode_update(unsigned char *buf, const struct party_view *now, const struct party_view *old, int cnt) {
    unsigned char *b = buf + 2;
    int n;

    buf[0] = PARTY_KIND_UPDATE;
    buf[1] = 0;
    for (n = 0; n < cnt; n++) {
        if (party_same_view(now + n, old + n)) continue;
        b = put_member(b, now + n);
        buf[1]++;
    }

    return buf[1] ? b - buf : 0;
}

int party_encode_invite(unsigned char *buf, int cID, int seconds, const char *name) {
    unsigned char *b = buf;

    *b++ = PARTY_KIND_INVITE;
    b = put32(b, cID);
    b = put16(b, seconds);

    return put_name(b, name) - buf;
}
