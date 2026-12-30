/*
 * Unit test for src/party_logic.c: who may invite and join, who leads,
 * when a party is over, and the client messages.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "party.h"
#include "btrace.h"

void btrace(char *msg) {
    printf("btrace: %s\n", msg);
}

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

#define NOW 1000000

// a party of characters 1 to cnt, 1 leads, all seen just now
static struct party make(int cnt) {
    struct party p;
    struct party_row r;
    int n;

    memset(&p, 0, sizeof(p));
    p.ID = 9;
    for (n = 1; n <= cnt; n++) {
        memset(&r, 0, sizeof(r));
        r.cID = n;
        r.joined = NOW - 100 + n;
        r.seen = NOW;
        snprintf(r.name, sizeof(r.name), "Player%c", 'A' + n);
        party_add(&p, &r);
    }
    return p;
}

static void members(void) {
    struct party p = make(3);
    struct party_row r = p.m[0], gone[PARTY_MAX];

    expect("first member leads", p.leader, 1);
    expect("nobody joins twice", party_add(&p, &r), 0);
    p = make(PARTY_MAX);
    r.cID = 99;
    expect("a full party takes nobody", party_add(&p, &r), 0);
    expect("still full", p.cnt, PARTY_MAX);

    p = make(3);
    expect("a member leaves", party_remove(&p, 2, NOW), 1);
    expect("the leader stays", p.leader, 1);
    expect("the others stay", party_find(&p, 3), 1);
    expect("a stranger can't leave", party_remove(&p, 2, NOW), 0);

    p = make(3);
    party_remove(&p, 1, NOW);
    expect("the longest member leads next", p.leader, 2);
    p = make(3);
    p.m[1].seen = NOW - 300;
    party_remove(&p, 1, NOW);
    expect("but only one who is around", p.leader, 3);
    p = make(3);
    p.m[1].seen = p.m[2].seen = NOW - 300;
    party_remove(&p, 1, NOW);
    expect("or the longest if nobody is", p.leader, 2);

    p = make(2);
    expect("two are a party", party_over(&p), 0);
    party_remove(&p, 1, NOW);
    expect("one is not", party_over(&p), 1);

    p = make(4);
    p.m[0].seen = NOW - PARTY_AWAY_SECONDS - 1; // the leader
    p.m[2].seen = NOW - PARTY_AWAY_SECONDS; // just in time
    expect("away too long is out", party_prune(&p, NOW, gone), 1);
    expect("the right one", gone[0].cID, 1);
    expect("back in time stays", party_find(&p, 3) != -1, 1);
    expect("the lead passes on", p.leader, 2);
    p = make(3);
    p.m[0].seen = p.m[1].seen = p.m[2].seen = 0;
    expect("everybody away", party_prune(&p, NOW, gone), 3);
    expect("ends the party", party_over(&p), 1);
}

static void invitations(void) {
    struct party none, p = make(3), full = make(PARTY_MAX);
    struct party_asked fresh = {-1, 0, 0, 0}, a;

    memset(&none, 0, sizeof(none));
    expect("a loner may invite", party_may_invite(&none, 50, 60, 0, &fresh), PARTY_OK);
    expect("the leader may", party_may_invite(&p, 1, 60, 0, &fresh), PARTY_OK);
    expect("a member may not", party_may_invite(&p, 2, 60, 0, &fresh), PARTY_NOT_LEADER);
    expect("not oneself", party_may_invite(&none, 50, 50, 0, &fresh), PARTY_SELF);
    expect("not into a full party", party_may_invite(&full, 1, 60, 0, &fresh), PARTY_FULL);
    expect("not from another party", party_may_invite(&p, 1, 60, 1, &fresh), PARTY_HAS_PARTY);

    a = fresh, a.age = PARTY_INVITE_SECONDS - 1;
    expect("not twice at once", party_may_invite(&p, 1, 60, 0, &a), PARTY_ASKED);
    a.age = PARTY_INVITE_SECONDS;
    expect("again once it expired", party_may_invite(&p, 1, 60, 0, &a), PARTY_OK);
    a.declined = 1;
    expect("not soon after a no", party_may_invite(&p, 1, 60, 0, &a), PARTY_DECLINED);
    a.age = PARTY_DECLINE_SECONDS;
    expect("later is fine", party_may_invite(&p, 1, 60, 0, &a), PARTY_OK);
    a = fresh, a.out = PARTY_INVITES_OUT;
    expect("too many sent", party_may_invite(&p, 1, 60, 0, &a), PARTY_OUTBOX);
    a = fresh, a.in = PARTY_INVITES_IN;
    expect("too many received", party_may_invite(&p, 1, 60, 0, &a), PARTY_INBOX);

    expect("accept starts a party", party_may_accept(&none, 50), PARTY_OK);
    expect("accept joins one", party_may_accept(&p, 1), PARTY_OK);
    expect("not if the inviter doesn't lead", party_may_accept(&p, 2), PARTY_STALE);
    expect("not if it filled up", party_may_accept(&full, 1), PARTY_FULL);
}

static void messages(void) {
    static unsigned char buf[PARTY_WIRE_MAX];
    struct party_view v[PARTY_MAX], old[PARTY_MAX];
    int n;

    memset(v, 0, sizeof(v));
    for (n = 0; n < PARTY_MAX; n++) {
        v[n].cID = 70000 + n;
        memset(v[n].name, 'x', sizeof(v[n].name) - 1);
    }
    expect("the longest roster fits", party_encode_roster(buf, 9, v, PARTY_MAX) <= PARTY_WIRE_MAX, 1);
    expect("no party", party_encode_roster(buf, 0, v, 0), 7);
    expect("count 0", buf[6], 0);

    v[0].cn = 300, v[0].flags = PVF_LEADER | PVF_ONLINE, v[0].level = 35, v[0].hp = 80, v[0].x = 257, v[0].y = 12;
    strcpy(v[0].name, "Bob");
    expect("one member", party_encode_roster(buf, 9, v, 1), 7 + PARTY_REC_LEN + 4);
    expect("ID", buf[7] | buf[8] << 8 | buf[9] << 16, 70000);
    expect("flags", buf[11], PVF_LEADER | PVF_ONLINE);
    expect("cn", buf[12] | buf[13] << 8, 300);
    expect("level", buf[14], 35);
    expect("hp", buf[16], 80);
    expect("x", buf[20] | buf[21] << 8, 257);
    expect("name", memcmp(buf + 7 + PARTY_REC_LEN, "\003Bob", 4), 0);

    memcpy(old, v, sizeof(v));
    expect("nothing changed, nothing sent", party_encode_update(buf, v, old, PARTY_MAX), 0);
    v[3].hp = 50;
    expect("only who changed", party_encode_update(buf, v, old, PARTY_MAX), 2 + PARTY_REC_LEN);
    expect("that one", buf[2] | buf[3] << 8 | buf[4] << 16, 70003);

    expect("invitation", party_encode_invite(buf, 5, 60, "Bob"), 11);
}

int main(void) {
    members();
    invitations();
    messages();

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
