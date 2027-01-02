/*
 * Unit test for src/starter.c: who gets which gift and when, that it fits his
 * class and what he trained, stays below the best of his level, and is worth
 * nothing to anybody else. The templates are read from zones/generic.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "bondrule.h"
#include "drvlib.h"
#include "gearrule.h"
#include "item_id.h"
#include "starter.h"
#include "tool.h"

static int failures, checks;

static void expect(const char *what, int level, int got, int want) {
    checks++;
    if (got == want) return;
    printf("FAIL %s (%d): got %d, want %d\n", what, level, got, want);
    failures++;
}

static void expect_text(const char *what, const char *got, const char *want) {
    checks++;
    if (!strcmp(got, want)) return;
    printf("FAIL %s: got %s, want %s\n", what, got, want);
    failures++;
}

static char templates[2000000];

static void load(const char *file) {
    int len = strlen(templates);
    FILE *fp = fopen(file, "rb");

    if (!fp) {
        printf("FAIL can't read %s\n", file);
        exit(1);
    }
    templates[len++] = '\n';
    len += fread(templates + len, 1, sizeof(templates) - len - 1, fp);
    templates[len] = 0;
    fclose(fp);
}

// the text of a template, NULL: there is none
static char *find(const char *name) {
    static char text[4000];
    char key[60], *ptr, *end;

    snprintf(key, sizeof(key), "\n%s:", name);
    if (!(ptr = strstr(templates, key)) || !(end = strstr(ptr, "\n;"))) return NULL;
    snprintf(text, sizeof(text), "%.*s", (int)(end - ptr), ptr);
    return text;
}

static int number(const char *text, const char *key) {
    char *ptr = strstr(text, key);
    return ptr ? atoi(ptr + strlen(key)) : 0;
}

static void due(void) {
    static const int want[] = {0, 0, 0, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 5};
    int level, given, n, got, sum;

    for (level = 1; level <= 20; level++) expect("a character from before gets the gift of his level", level, starter_due(level, 0), want[level]);
    for (level = 21; level <= 200; level++) expect("none for who was past the last", level, starter_due(level, 0), -1);

    // a new character, level by level
    for (level = 1, given = 1, sum = 0; level <= 200; level++) {
        if ((got = starter_due(level, given)) != -1) {
            expect("at its own level", level, starter_tier[got].level, level);
            given = got + 1;
            sum++;
        }
        expect("and not again", level, starter_due(level, given), -1);
    }
    expect("five gifts after the start", 200, sum, starter_tiers - 1);

    // starting over as a Seyan'Du keeps the mark
    for (level = 1; level <= 200; level++) expect("nothing twice after starting over", level, starter_due(level, given), -1);
    for (level = 1; level <= 200; level++)
        for (n = 1; n <= starter_tiers; n++) expect("never one he had", level, (got = starter_due(level, n)) == -1 || got >= n, 1);
    expect("only the newest of those he skipped", 16, starter_due(16, 1), 4);
    expect("who began with us isn't past it at 21", 21, starter_due(21, 5), 5);
}

static int allowed_slot(const char *text, int slot) {
    static const char *flag[12] = {"IF_WNNECK", "IF_WNHEAD", "IF_WNEARRINGS", "IF_WNARMS", "IF_WNBODY", "IF_WNBELT", "IF_WNRHAND", "IF_WNLEGS", "IF_WNLHAND", "IF_WNRRING", "IF_WNFEET", "IF_WNLRING"};
    return strstr(text, flag[slot]) || (slot == WN_RHAND && strstr(text, "IF_WNTWOHANDED"));
}

// every class with many ways to train, all gifts
static void fits(void) {
    static const unsigned long long class[] = {CF_WARRIOR, CF_MAGE, CF_WARRIOR | CF_MAGE};
    static const int trained[] = {V_ATTACK, V_PARRY, V_SWORD, V_TWOHAND, V_DAGGER, V_STAFF, V_FLASH, V_FIRE, V_FREEZE, V_MAGICSHIELD};
    struct starter_piece piece[STARTER_PIECES];
    char thing[STARTER_THINGS][40], *text;
    short raised[V_MAX];
    struct starter_hero h;
    int c, run, tier, n, m, cnt, used, level, need;

    srand(1);
    for (c = 0; c < 3; c++) {
        for (run = 0; run < 400; run++) {
            for (n = 0; n < V_MAX; n++) raised[n] = 10;
            for (n = 0; n < ARRAYSIZE(trained); n++) raised[trained[n]] = rand() % 3 ? rand() % 60 : 0;
            if (c == 0) raised[V_FLASH] = raised[V_FIRE] = raised[V_FREEZE] = raised[V_MAGICSHIELD] = raised[V_STAFF] = 0;
            if (c == 1) raised[V_ATTACK] = raised[V_PARRY] = raised[V_SWORD] = raised[V_TWOHAND] = 0;
            h.flags = class[c];
            h.raised = raised;
            h.held = 0;

            for (tier = 1; tier < starter_tiers; tier++) {
                level = starter_tier[tier].level;
                cnt = starter_gear(&h, tier, piece);
                expect("not too many pieces", level, cnt <= STARTER_PIECES, 1);
                for (n = used = 0; n < cnt; n++) {
                    expect("one for each place", level, used & (1 << piece[n].slot), 0);
                    used |= 1 << piece[n].slot;
                    if (!(text = find(piece[n].base))) {
                        expect(piece[n].base, level, 0, 1);
                        continue;
                    }
                    expect("goes where it should", level, allowed_slot(text, piece[n].slot), 1);
                    if (strstr(text, "needs_class=1")) expect("for warriors", level, (h.flags & CF_WARRIOR) != 0, 1);
                    if (strstr(text, "needs_class=2")) expect("for mages only", level, h.flags & (CF_WARRIOR | CF_MAGE), CF_MAGE);
                    for (m = 0; m < 4; m++) {
                        static const struct {
                            const char *name;
                            int skill;
                        } weapon[] = {{"sword", V_SWORD}, {"twohanded", V_TWOHAND}, {"dagger", V_DAGGER}, {"staff", V_STAFF}};
                        if (strncmp(piece[n].base, weapon[m].name, strlen(weapon[m].name))) continue;
                        need = number(text, "req_value=");
                        expect("trained enough for the weapon", level, raised[weapon[m].skill] >= need, 1);
                    }
                    if (piece[n].bonus) {
                        expect("below the best of the level", level, piece[n].bonus < level2maxitem(level), 1);
                        expect("something he has", level, raised[piece[n].stat] > 0, 1);
                    }
                }
                cnt = starter_things(&h, tier, thing);
                expect("not too many things", level, cnt <= STARTER_THINGS, 1);
                for (n = 0; n < cnt; n++) {
                    expect(thing[n], level, find(thing[n]) != NULL, 1);
                    if (!(h.flags & CF_MAGE)) expect("no mana for warriors", level, !strncmp(thing[n], "mana", 4), 0);
                }
            }
        }
    }
}

static void chosen(void) {
    short raised[V_MAX];
    struct starter_hero h = {CF_WARRIOR, raised, V_SWORD};
    struct starter_piece piece[STARTER_PIECES];
    int n;

    for (n = 0; n < V_MAX; n++) raised[n] = 10;
    raised[V_SWORD] = raised[V_TWOHAND] = raised[V_ATTACK] = 12;
    expect("warrior at 10", 10, starter_gear(&h, 3, piece), 11);
    expect_text("keeps to the sword he holds", piece[6].base, "sword2q2");
    expect_text("steel armor", piece[7].base, "armor1q2");
    h.held = V_TWOHAND;
    starter_gear(&h, 3, piece);
    expect_text("or the two-hander", piece[6].base, "twohanded2q2");
    expect("which the earrings go with", 10, piece[3].stat, V_TWOHAND);

    h.flags = CF_MAGE;
    h.held = V_DAGGER;
    raised[V_FIRE] = 11;
    expect("mage at 10", 10, starter_gear(&h, 3, piece), 7);
    expect("the spell he trained", 10, piece[0].stat, V_FIRE);
    expect_text("and a dagger", piece[6].base, "dagger2q2");
    raised[V_MAGICSHIELD] = 0;
    starter_gear(&h, 3, piece);
    expect("nothing for a spell he doesn't have", 10, piece[1].stat, V_WIS);

    h.flags = CF_MAGE | CF_WARRIOR;
    expect("a Seyan'Du who fights", 10, starter_caster(&h), 0);
    raised[V_FIRE] = 13;
    expect("or casts", 10, starter_caster(&h), 1);
    expect("wears metal either way", 10, starter_gear(&h, 3, piece), 11);
}

static struct item plain(unsigned long long flags, int armor, int stat, int bonus) {
    struct item in;

    bzero(&in, sizeof(in));
    in.flags = IF_USED | IF_TAKE | flags;
    in.mod_index[0] = V_ARMOR;
    in.mod_value[0] = armor;
    in.mod_index[1] = stat;
    in.mod_value[1] = bonus;
    in.value = 500;
    in.quality = in.complexity = 250;
    return in;
}

static void gifts(void) {
    struct item boots = plain(IF_WNFEET, 30, V_STR, 2), worn, potion = plain(IF_USE, 0, 0, 0), torch = plain(IF_WNLHAND | IF_USE, 0, 0, 0);

    expect("normal gear can be enhanced", 0, gear_normal(&boots, 7), GEAR_OK);
    starter_mark(&boots, 7);
    expect("a gift is known as one", 0, starter_is_gift(&boots), 1);
    expect("worth nothing", 0, item_price(&boots), 0);
    expect("as strong as what orbs make", 0, boots.complexity, 750);
    expect("for his account", 0, bond_allows(&boots, 7), 1);
    expect("and nobody else", 0, bond_allows(&boots, 8), 0);
    expect("and it can be worked on", 0, gear_normal(&boots, 7), GEAR_OK);
    expect("which no silver in it means yet", 0, boots.quality == boots.complexity, 1);
    boots.ID = IID_STARTER_GIFT;
    boots.flags |= IF_NOENHANCE;
    boots.flags &= ~IF_GIFT;
    boots.quality = boots.complexity = 0;
    starter_convert(&boots);
    expect("one of the first gifts becomes the same", 0, !(boots.flags & IF_NOENHANCE) && (boots.flags & IF_GIFT) && boots.quality == 750 && boots.complexity == 750, 1);

    potion.driver = IDR_POTION;
    potion.drdata[0] = 1;
    potion.drdata[1] = 24;
    starter_mark(&potion, 7);
    expect("no flask to sell", 0, potion.drdata[0], 0);
    expect("but it heals", 0, potion.drdata[1], 24);
    torch.driver = 12;
    starter_mark(&torch, 7);
    expect("a torch is no gear to replace", 0, starter_is_gift(&torch), 0);

    worn = plain(IF_WNFEET, 30, V_AGI, 2);
    expect("as good: keeps his own", 0, starter_as_good(&worn, &boots), 1);
    expect("a find isn't a gift", 0, starter_is_gift(&worn), 0);
    worn = plain(IF_WNFEET, 30, V_AGI, 1);
    expect("weaker", 0, starter_as_good(&worn, &boots), 0);
    worn = plain(IF_WNFEET, 20, V_AGI, 5);
    expect("less armor: both may be of use", 0, starter_as_good(&worn, &boots), 0);
    worn = plain(IF_WNFEET, 30, V_LIGHT, 9);
    expect("light doesn't count", 0, starter_as_good(&worn, &boots), 0);

    worn = plain(IF_WNFEET, 30, 0, 0);
    expect("plain gear makes place", 0, starter_may_replace(&worn, &boots), 1);
    worn.ID = 5;
    expect("but not a quest's", 0, starter_may_replace(&worn, &boots), 0);
    worn = plain(IF_WNFEET, 60, 0, 0);
    expect("nor better armor", 0, starter_may_replace(&worn, &boots), 0);
    worn = plain(IF_WNFEET, 30, V_AGI, 1);
    expect("nor anything with a bonus", 0, starter_may_replace(&worn, &boots), 0);
    starter_mark(&worn, 7);
    expect("unless it was given too", 0, starter_may_replace(&worn, &boots), 1);
    worn = plain(IF_WNRHAND | IF_TWOHAND, 0, 0, 0);
    boots = plain(IF_WNRHAND | IF_SWORD, 0, 0, 0);
    expect("no sword for a two-hander", 0, starter_may_replace(&worn, &boots), 0);
}

// What somebody put into a gift is his, and never money or free for others.
static void worked_on(void) {
    struct item gift, own, next = plain(IF_WNFEET, 30, V_STR, 5);

    starter_mark(&next, 7);

    gift = plain(IF_WNFEET, 30, V_STR, 2);
    starter_mark(&gift, 7);
    expect("an untouched gift makes place", 0, starter_may_replace(&gift, &next), 1);
    gift_worked_on(&gift);
    gift.value = 7500; // what every orb, metal and blow sets anew
    expect("not one he enhanced", 0, starter_may_replace(&gift, &next), 0);
    expect("which is still worth nothing", 0, item_price(&gift), 0);
    expect("can be worked on again", 0, gear_normal(&gift, 7), GEAR_OK);
    expect("and never unbound", 0, unbind_check(&gift, 7), GEAR_GIFT);

    // the gift goes into his own
    gift = plain(IF_WNFEET, 30, V_ATTACK, 2);
    starter_mark(&gift, 7);
    own = plain(IF_WNFEET, 30, V_PARRY, 2);
    own.ID = IID_HARDKILL;
    expect("a weld with a gift", 0, weld_check(&own, &gift, V_ATTACK, 0, 7), GEAR_OK);
    weld_apply(&own, &gift, V_ATTACK);
    bond_item(&own, 7);
    expect("gives something worth nothing", 0, item_price(&own), 0);
    expect("bound for good", 0, unbind_check(&own, 7), GEAR_GIFT);
    expect("that is his own", 0, starter_may_replace(&own, &next), 0);
    expect("and stays what it was", 0, own.ID, IID_HARDKILL);

    // his own goes into the gift
    own = plain(IF_WNFEET, 30, V_PARRY, 2);
    expect("the other way round", 0, weld_check(&gift, &own, V_PARRY, 0, 7), GEAR_OK);
    weld_apply(&gift, &own, V_PARRY);
    expect("the same", 0, item_price(&gift), 0);
    expect("and no later gift replaces it", 0, starter_may_replace(&gift, &next), 0);

    // plain gear with an orb of one skill
    gift = plain(IF_WNFEET, 30, 0, 0);
    starter_mark(&gift, 7);
    expect("plain has no strength", 0, gift.quality + gift.complexity, 0);
    expect("an orb of one skill", 0, orb_check(&gift, V_PARRY, 7), GEAR_OK);
    orb_apply(&gift, V_PARRY);
    expect("makes it his", 0, starter_may_replace(&gift, &next), 0);

    own = plain(IF_WNFEET, 30, V_PARRY, 2);
    gift_worked_on(&own);
    expect("nothing happens to what is no gift", 0, own.ID == 0 && item_price(&own) == 500, 1);
}

int main(void) {
    load("zones/generic/cloth.itm");
    load("zones/generic/ring.itm");
    load("zones/generic/armor.itm");
    load("zones/generic/weapons.itm");
    load("zones/generic/potions.itm");
    load("zones/generic/recall.itm");

    due();
    fits();
    chosen();
    gifts();
    worked_on();

    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
