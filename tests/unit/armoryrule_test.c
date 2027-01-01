/*
 * Unit test for src/armoryrule.c: what a clan armory takes, and what the copy
 * a member borrows can and can't do. The database part is played through in
 * the smoke test (armory()).
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "armoryrule.h"
#include "bondrule.h"
#include "gearrule.h"

static int failures = 0, checks = 0;

static void expect(const char *what, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s: got %d, want %d\n", what, got, want);
    failures++;
}

// An entry as the client reads it
static void packing(void) {
    struct armory_entry e;
    unsigned char buf[ARMORY_ENTRY_MAX + 1];
    const unsigned char want[] = {0x04, 0x03, 0x02, 0x01, 0x39, 0x30, 0, 0, 20, ARMORY_LENT, 90, 0, 0, 0, 4, 'R', 'i', 'n', 'g', 9, 'A', 't', 't', 'a', 'c', 'k', ' ', '+', '3', 2, 'B', 'o'};

    memset(&e, 0, sizeof(e));
    e.nr = 0x01020304, e.sprite = 12345, e.level = 20, e.who = ARMORY_LENT, e.since = 90;
    strcpy(e.name, "Ring");
    strcpy(e.stats, "Attack +3");
    strcpy(e.borrower, "Bo");
    expect("length of an entry", armory_pack(buf, &e), sizeof(want));
    expect("an entry", memcmp(buf, want, sizeof(want)), 0);

    memset(e.name, 'x', sizeof(e.name));
    memset(e.stats, 'x', sizeof(e.stats));
    memset(e.borrower, 'x', sizeof(e.borrower));
    e.level = 300;
    buf[ARMORY_ENTRY_MAX] = 77;
    expect("the longest entry", armory_pack(buf, &e), ARMORY_ENTRY_MAX);
    expect("stays in its room", buf[ARMORY_ENTRY_MAX], 77);
    expect("highest level", buf[8], 255);

    expect("a recruit", armory_rights(0), ARMORY_MAY_BORROW);
    expect("rank 3", armory_rights(3), ARMORY_MAY_BORROW | ARMORY_MAY_RECALL);
    expect("the leader", armory_rights(4), ARMORY_MAY_BORROW | ARMORY_MAY_RECALL | ARMORY_MAY_DESTROY);
}

int main(void) {
    struct item ring, kept, copy, other;

    packing();

    memset(&ring, 0, sizeof(ring));
    ring.flags = IF_USED | IF_TAKE | IF_WNLRING | IF_WNRRING;
    ring.mod_index[0] = V_ATTACK, ring.mod_value[0] = 10;
    ring.complexity = 1000, ring.quality = 1100;
    ring.carried = 5;
    other = ring;
    other.mod_index[0] = V_PARRY;

    expect("a drop", armory_accepts(&ring, 7), GEAR_OK);
    bond_item(&ring, 7);
    expect("his own bound item", armory_accepts(&ring, 7), GEAR_OK);
    expect("not somebody else's", armory_accepts(&ring, 8), GEAR_NOT_YOURS);

    kept = ring;
    armory_keep(&kept);
    expect("the clan's: bound to nobody, nowhere", (kept.flags & IF_BONDACCOUNT) || kept.bond_account || kept.carried, 0);

    copy = kept;
    armory_lend(&copy, 12, 3, 9);
    expect("for the borrower's account only", bond_allows(&copy, 9) && !bond_allows(&copy, 7), 1);
    expect("which loan it is", copy.armory == 12 && copy.loan == 3, 1);
    expect("same stats", copy.mod_value[0], 10);
    expect("can't be given to an armory", armory_accepts(&copy, 9), GEAR_SPECIAL);
    expect("nor welded away", weld_check(&copy, &other, V_PARRY, 0, 9), GEAR_SPECIAL);
    expect("nor used up", weld_check(&other, &copy, V_ATTACK, 0, 9), GEAR_SPECIAL);
    expect("nor unbound", unbind_check(&copy, 9), GEAR_SPECIAL);
    expect("nor dropped, stored, junked or enhanced", (copy.flags & IF_NODROP) && (copy.flags & IF_NODEPOT) && (copy.flags & IF_NOJUNK) && (copy.flags & IF_NOENHANCE), 1);
    expect("the clan's isn't touched", kept.armory || (kept.flags & (IF_NODROP | IF_NODEPOT | IF_NOJUNK | IF_NOENHANCE)), 0);
    expect("cleared like any binding", (bond_clear(&copy), copy.armory || copy.loan), 0);

    expect("worn down", armory_quality(&kept, 900), 900);
    expect("repaired", armory_quality(&kept, 1200), 1200);
    expect("not beyond what gold can do", armory_quality(&kept, 99999), 1200);
    expect("never nothing", armory_quality(&kept, -5), 1);
    kept.complexity = 0, kept.quality = 0;
    expect("without condition", armory_quality(&kept, 50), 0);

    ring.flags |= IF_QUEST;
    expect("quest items", armory_accepts(&ring, 7), GEAR_SPECIAL);

    fprintf(stderr, "%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
