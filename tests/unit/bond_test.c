/*
 * Unit test for src/bondrule.c: who may use an item that is bound to an
 * account, and how looting and recovery treat it.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "bondrule.h"
#include "btrace.h"
#include "lootrule.h"
#include "recoveryrule.h"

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

int main(void) {
    struct item in, before;

    memset(&in, 0, sizeof(in));
    in.flags = IF_USED | IF_TAKE | IF_WNRHAND | IF_SWORD;
    strcpy(in.name, "Sword");
    strcpy(in.description, "A Sword made of iron.");
    before = in;

    expect("a drop is anybody's", bond_allows(&in, 7) && bond_allows(&in, 8) && bond_allows(&in, 0), 1);
    in.bond_account = 7; // the number alone means nothing
    expect("without the flag still anybody's", bond_allows(&in, 8), 1);
    in = before;

    bond_item(&in, 0);
    expect("no account, no binding", memcmp(&in, &before, sizeof(in)), 0);
    expect("iron is trash", loot_trash(&in) != 0, 1);

    bond_item(&in, 7);
    expect("bound: its account", bond_allows(&in, 7), 1);
    expect("bound: another", bond_allows(&in, 8), 0);
    expect("bound: an NPC", bond_allows(&in, 0), 0);
    expect("bound things are no trash", loot_trash(&in), 0);
    expect("and can be recovered", recovery_keeps(&in), 1);

    in.bond_account = 0; // damaged
    expect("bound to nobody: nobody, NPCs neither", bond_allows(&in, 0) || bond_allows(&in, 7), 0);

    bond_item(&in, 7);
    in.dummy[0] = 1;
    bond_clear(&in);
    expect("cleared: as it was", memcmp(&in, &before, sizeof(in)), 0);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
