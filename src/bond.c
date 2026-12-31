/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Items bound to an account (Astonia 4), see bond.h.
 */

#include "server.h"
#include "client.h"
#include "database.h"
#include "date.h"
#include "log.h"
#include "player.h"
#include "talk.h"
#include "tool.h"
#include "bond.h"

struct bond_asked {
    int cn, serial; // who was asked
    int in, item_serial; // about what
    int time;
};

static struct bond_asked asked[MAXPLAYER];

int bond_mine(int cn, int in) {
    return bond_allows(it + in, ch[cn].sID);
}

int bond_confirm(int cn, int in, const char *how) {
    int nr = ch[cn].player;
    struct bond_asked *a;

    if (!(ch[cn].flags & CF_PLAYER) || !ch[cn].sID || (it[in].flags & IF_BONDACCOUNT)) return 1;
    if (nr < 1 || nr >= MAXPLAYER) return 0;

    a = asked + nr;
    if (a->cn == cn && a->serial == ch[cn].serial && a->in == in && a->item_serial == it[in].serial && realtime - a->time <= BOND_CONFIRM) {
        a->cn = 0;
        return 1;
    }
    a->cn = cn;
    a->serial = ch[cn].serial;
    a->in = in;
    a->item_serial = it[in].serial;
    a->time = realtime;
    log_char(cn, LOG_SYSTEM, 0, "\260c3This will bind the %s to your account: only your own characters can use it then, and you can't trade it any more. %s again within %d seconds to go ahead.", it[in].name, how, BOND_CONFIRM);

    return 0;
}

void bond_to(int cn, int in) {
    if (!(ch[cn].flags & CF_PLAYER) || !ch[cn].sID || (it[in].flags & IF_BONDACCOUNT)) return;

    bond_item(it + in, ch[cn].sID);
    it[in].flags |= IF_FORCEUPDATE;
    ch[cn].flags |= CF_ITEMS;
    log_char(cn, LOG_SYSTEM, 0, "The %s is bound to your account now.", it[in].name);
    dlog(cn, in, "bound to account %d", ch[cn].sID);
}
