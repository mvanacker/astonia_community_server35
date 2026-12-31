/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include <string.h>

#include "server.h"
#include "log.h"
#include "create.h"
#include "mem.h"
#include "container.h"
#include "exchange.h"
#include "tool.h"

struct container *con;

static struct container *fcontainer;

int used_containers;

// get new container from free list
int alloc_container(int cn, int in) {
    int ct;
    struct container *tmp;

    tmp = fcontainer;
    if (!tmp) {
        elog("alloc_item: MAXITEM reached!");
        return 0;
    }

    fcontainer = tmp->next;

    ct = tmp - con;

    con[ct].cn = cn;
    con[ct].in = in;
    con[ct].owner = con[ct].owner_not_seyan = con[ct].killer = 0;
    con[ct].shared = con[ct].next_share = 0;

    used_containers++;

    return ct;
}

// release (delete) container to free list
void free_container(int ct) {
    if (!con[ct].cn && !con[ct].in) {
        elog("trying to free already free container %d", ct);
        return;
    }

    exchange_forget_body(ct);
    con[ct].cn = 0;
    con[ct].in = 0;

    con[ct].next = fcontainer;
    fcontainer = con + ct;

    used_containers--;
}

// create a container and attach it to item in
int create_item_container(int in) {
    int ct;

    if (in < 1 || in >= MAXITEM) {
        elog("create_item_container(): trying to create container for illegal item %d", in);
        return 0;
    }

    ct = alloc_container(0, in);
    if (!ct) return 0;

    bzero(con[ct].item, sizeof(con[ct].item));
    it[in].content = ct;

    return ct;
}

// Give the body in one more container, which only the player with charID
// member may open. The body has its first container already. 0: no more.
int add_item_share(int in, int member) {
    int ct, last;

    if (in < 1 || in >= MAXITEM || !(last = it[in].content)) return 0;
    if (!(ct = alloc_container(0, in))) return 0;

    bzero(con[ct].item, sizeof(con[ct].item));
    con[ct].owner = con[last].owner;
    con[ct].killer = member;
    con[ct].shared = con[last].shared = 1;

    while (con[last].next_share) last = con[last].next_share;
    con[last].next_share = ct;

    return ct;
}

// The container that character cn finds in item in, 0: none, or not for him.
// The one place that decides who may open a body: everybody if it has no
// owner, else its owner or its killer. The body of a monster slain by a party
// has one container for each member with a share (lootshare.h).
int container_for(int cn, int in) {
    int ct;

    if (in < 1 || in >= MAXITEM) return 0;

    for (ct = it[in].content; ct > 0 && ct < MAXCONTAINER; ct = con[ct].next_share)
        if (!con[ct].owner || charID(cn) == con[ct].owner || charID(cn) == con[ct].killer) return ct;

    return 0;
}

// Has cn taken his share of a party's kill, or got none? Never true for
// other bodies: those stay open until they are gone.
int container_spent(int cn, int in) {
    int ct = container_for(cn, in);

    return ct && con[ct].shared && !container_count(ct);
}

// remove and free the containers attached to in
int destroy_item_container(int in) {
    int n, ct, in2, next;

    if (in < 1 || in >= MAXITEM) {
        elog("destroy_item_container(): trying to destroy container for illegal item %d", in);
        return 0;
    }

    ct = it[in].content;
    if (!ct) return 0;

    if (ct < 1 || ct >= MAXCONTAINER) {
        elog("destroy_item_container(): trying to destroy illegal container %d", ct);
        return 0;
    }

    if (!con[ct].cn && !con[ct].in) {
        elog("destroy_item_container(): trying to destroy already erased container %d", ct);
        return 0;
    }

    exchange_bury(ct); // a player's things are kept for him, not destroyed

    for (; ct; ct = next) {
        next = con[ct].next_share;
        for (n = 0; n < CONTAINERSIZE; n++) {
            if ((in2 = con[ct].item[n])) {
                if (in2 < 1 || in2 >= MAXITEM) {
                    elog("destroy_item_container(): found illegal item %d in container %d (item %d)", in2, ct, in);
                } else {
                    free_item(in2);
                }
            }
        }
        free_container(ct);
    }

    it[in].content = 0;

    return 1;
}

// add item in to container ct at position pos.
int add_item_container(int ct, int in, int pos) {
    int n;

    if (ct < 1 || ct >= MAXCONTAINER) {
        elog("add_item_container: illegal container %d", ct);
        return 0;
    }
    if (in < 1 || in >= MAXITEM) {
        elog("add_item_container: illegal item %d", in);
        return 0;
    }
    if (pos == -1) {
        for (n = 0; n < CONTAINERSIZE; n++)
            if (!con[ct].item[n]) break;
        if (n == CONTAINERSIZE) return 0;

        pos = n;
    }
    if (pos < 0 || pos >= CONTAINERSIZE) {
        elog("add_item_container: illegal pos %d", pos);
        return 0;
    }

    if (con[ct].item[pos]) return 0;

    con[ct].item[pos] = in;

    it[in].contained = ct;
    it[in].carried = 0;
    it[in].x = it[in].y = 0;

    return 1;
}

// remove item in from its container.
int remove_item_container(int in) {
    int n, ct;

    if (in < 1 || in >= MAXITEM) {
        elog("remove_item_container: illegal item %d", in);
        return 0;
    }

    ct = it[in].contained;

    if (ct < 1 || ct >= MAXCONTAINER) {
        elog("remove_item_container: illegal container %d", ct);
        return 0;
    }

    for (n = 0; n < CONTAINERSIZE; n++)
        if (con[ct].item[n] == in) break;
    if (n == CONTAINERSIZE) return 0;

    con[ct].item[n] = 0;
    exchange_left_body(ct, in);
    it[in].contained = 0;

    return 1;
}

// count the number of items in container ct
int container_count(int ct) {
    int n, cnt = 0;

    for (n = 0; n < CONTAINERSIZE; n++)
        if (con[ct].item[n]) cnt++;

    return cnt;
}

// count the number of items in item in, all shares together
int container_itemcnt(int in) {
    int ct, cnt = 0;

    if (in < 1 || in >= MAXITEM) {
        elog("container_itemcnt: illegal item %d", in);
        return 0;
    }

    ct = it[in].content;

    if (ct < 1 || ct >= MAXCONTAINER) {
        elog("container_itemcnt: illegal container %d", ct);
        return 0;
    }

    for (; ct; ct = con[ct].next_share) cnt += container_count(ct);

    return cnt;
}

// called at startup
int init_container(void) {
    int n;

    con = xcalloc(sizeof(struct container) * MAXCONTAINER, IM_BASE);
    if (!con) return 0;
    xlog("Allocated containers: %.2fM (%d*%d)", sizeof(struct container) * MAXCONTAINER / 1024.0 / 1024.0, sizeof(struct container), MAXCONTAINER);
    mem_usage += sizeof(struct container) * MAXCONTAINER;

    // add containers to free list
    for (n = 1; n < MAXCONTAINER; n++) {
        con[n].cn = 42;
        free_container(n);
    }

    used_containers = 0;

    return 1;
}
