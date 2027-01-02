/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "error.h"
#include "create.h"
#include "tool.h"
#include "drdata.h"
#include "depot.h"
#include "database.h"
#include "stash.h"

// The depot of a single character. The account's is in stash.c.
static int swap_depot(int cn, int nr) {
    int in, in2;
    struct depot_ppd *ppd;

    ppd = set_data(cn, DRD_CHARDEPOT_PPD, sizeof(struct depot_ppd));
    if (!ppd) return 0;

    if (cn < 1 || cn >= MAXCHARS) {
        error = ERR_ILLEGAL_CHARNO;
        return 0;
    }
    if (nr < 0 || nr >= MAXDEPOT) {
        error = ERR_ACCESS_DENIED;
        return 0;
    }

    ppd->changes++;

    // remember citem
    in2 = ch[cn].citem;

    if (it[in2].flags & IF_NODEPOT) {
        error = ERR_ACCESS_DENIED;
        return 0;
    }

    // remember item from depot
    if (ppd->itm[nr].flags) {
        in = alloc_item();
        if (!in) {
            error = ERR_CONFUSED;
            return 0;
        }
        it[in] = ppd->itm[nr];
        update_fix_item(in, cn);
        dlog(cn, in, "Took %s from char depot slot %d", it[in].name, nr);
    } else in = 0;

    // set new citem
    ch[cn].citem = in;
    ch[cn].flags |= CF_ITEMS;
    if (in) it[in].carried = cn;

    if (in2) {
        ppd->itm[nr] = it[in2];
        dlog(cn, in2, "Put %s into char depot slot %d", it[in2].name, nr);
        free_item(in2);
    } else ppd->itm[nr].flags = 0;

    return 1;
}

// character (usually a player) cn is using store NR
// flag=1 take/drop, flag=0 look
void player_depot(int cn, int nr, int flag, int fast, int is_account_depot) {
    struct depot_ppd *ppd;

    if (is_account_depot) {
        stash_container(cn, nr, flag, fast);
        return;
    }
    ppd = set_data(cn, DRD_CHARDEPOT_PPD, sizeof(struct depot_ppd));
    if (!ppd) return;

    if (flag) {
        if (fast && ch[cn].citem) {
            for (nr = 0; nr < MAXDEPOT; nr++) {
                if (!(ppd->itm[nr].flags)) break;
            }
            if (nr == MAXDEPOT) return;
            swap_depot(cn, nr);
        } else {
            swap_depot(cn, nr);
            if (fast) store_citem(cn);
        }
    } else {
        if (!ppd->itm[nr].flags) return;
        look_item(cn, &ppd->itm[nr], 2000 + nr);
    }
}
