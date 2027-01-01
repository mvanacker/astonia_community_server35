/*
 * Reference for tools/builds/character.py: random characters through the
 * server's own code, printed for tests/unit/builds_test.py to compare.
 *
 * builds_test.sh cuts update_char() out of src/create.c, bless_self()'s rule
 * is covered by casting with the old bless removed, and the item rules come
 * out of src/tool.c the same way. src/skill.c and src/balance.c are linked.
 */

#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "server.h"
#include "balance.h"
#include "skill.h"
#include "tool.h"
#include "spell.h"
#include "effect.h"
#include "drvlib.h"
#include "gearcap.h"
#include "create.h"
#include "weaponrule.h"

#undef calloc

// ----- stubs for the parts of the server the cut-out code uses -----

struct character *ch;
struct item *it;
struct effect *ef;
struct map *map;
int ticker = 1;
int showspell, areaID;
int maxchars = 2, maxitem = 40, maxeffect = 1;

void xlog(char *format, ...) {
}
int elog(const char *format, ...) {
    return 0;
}
void dlog(int cn, int in, char *format, ...) {
}
int check_levelup(int cn) {
    return 0;
}
int say(int cn, char *format, ...) {
    return 0;
}
void btrace(char *msg) {
}
void remove_char_light(int cn) {
}
void add_char_light(int cn) {
}
void reset_name(int cn) {
}
int classfight_bonus(int cn) { // no battle standard near
    return 0;
}
void set_sector(int x, int y) {
}
void player_reset_map_cache(int nr) {
}
int demonkind_of(int cn) { // nobody is a pentagram demon
    return 0;
}
int gearcap(int cn) { // builds are for outside the dungeons
    return 0;
}

#include "nolimit.h"
int item_full(const struct item *in) { return in->complexity; } // the test states the effectivity; economy_test.c has the real one

#include "builds_cut.inc" // made by builds_test.sh
#include "special_item.h"

// ----- the characters -----

#define R(n) (rand() % (n))

static const int warrior[] = {V_DAGGER, V_SWORD, V_TWOHAND, V_ATTACK, V_PARRY, V_WARCRY, V_TACTICS, V_SURROUND, V_SPEEDSKILL, V_BARTER, V_PERCEPT, V_STEALTH, V_REGENERATE, V_IMMUNITY, V_WHIRLWIND, V_CHARGE, V_BANNER, -1};
static const int mage[] = {V_DAGGER, V_STAFF, V_BARTER, V_PERCEPT, V_STEALTH, V_BLESS, V_HEAL, V_FREEZE, V_MAGICSHIELD, V_FLASH, V_FIRE, V_MEDITATE, V_IMMUNITY, V_PULSE, -1};
static const int extra[] = {V_HEAL, V_FREEZE, V_FLASH, V_FIRE, V_MEDITATE, V_PULSE, -1};
static const int weapon_skill[5] = {V_DAGGER, V_HAND, V_STAFF, V_SWORD, V_TWOHAND};
static const unsigned long long weapon_flag[5] = {IF_DAGGER, 0, IF_STAFF, IF_SWORD, IF_TWOHAND};

static void put(int cn, const int *list, int most) {
    for (; *list != -1; list++) ch[cn].value[1][*list] = 1 + R(most);
}

int main(void) {
    int cn = 1, k, n, m, in, cls, arch, most, w, b;
    const char *cname[3] = {"warrior", "mage", "seyan"};

    ch = calloc(2, sizeof(struct character));
    it = calloc(40, sizeof(struct item));
    ef = calloc(1, sizeof(struct effect));
    srand(1);
    nolimit_on = getenv("NOLIMIT") != NULL; // then the check wants SKILL_LIMIT=none

    for (n = 0; n < V_MAX; n++) {
        if (skill[n].name[0]) printf("S %d %d %d %d %d %d\n", n, skill[n].base1, skill[n].base2, skill[n].base3, skill[n].cost, skill[n].start);
        if (skill[n].cost)
            for (m = skill[n].start; m <= 600; m++) printf("X %d %d %d\n", n, m, raise_cost(n, m));
    }
    for (n = 0; n < special_items; n++) printf("C %d %d %d\n", special_item[n].mod_index[0], special_item[n].mod_index[1], special_item[n].mod_index[2]);
    for (n = 0; n < 3000; n++) {
        bzero(it + 1, sizeof(struct item));
        for (m = 0; m < 1 + R(3); m++) {
            it[1].mod_index[m] = R(7);
            it[1].mod_value[m] = 1 + R(nolimit_on ? 40 : 24);
        }
        set_item_requirements_sub(1);
        printf("I %d %d %d %d %d %d\n", it[1].mod_value[0], it[1].mod_value[1], it[1].mod_value[2], it[1].min_level, !!(it[1].needs_class & 8), _get_complexity_cost(it + 1));
    }

    for (n = 0; n < 300; n++) printf("H %d %d\n", n, weaponrule_fists(n));

    for (k = 0; k < 20000; k++) {
        bzero(ch + cn, sizeof(struct character));
        bzero(it, 40 * sizeof(struct item));
        cls = k % 3;
        arch = R(2);
        most = R(4) ? (arch ? (R(3) ? 100 : 450) : 50) : 12; // 450: without a skill limit
        ch[cn].flags = CF_USED | (cls != 1 ? CF_WARRIOR : 0) | (cls != 0 ? CF_MAGE : 0) | (arch ? CF_ARCH : 0);
        ch[cn].level = 1 + R(120);
        for (n = 0; n < 3; n++) ch[cn].value[1][n] = 25 + R(most > 25 ? most - 24 : 1);
        if (cls == 0) ch[cn].value[1][V_MANA] = 0;
        for (n = V_WIS; n <= V_STR; n++) ch[cn].value[1][n] = 10 + R(most - 9);
        put(cn, cls == 1 ? mage : warrior, most);
        if (cls == 2) put(cn, extra, most);
        ch[cn].value[1][V_PROFESSION] = 1 + R(most / 2);
        if (arch && cls == 0) ch[cn].value[1][V_RAGE] = 1 + R(most);
        if (arch && cls == 1) ch[cn].value[1][V_DURATION] = 1 + R(most);

        // up to twelve worn items, with every effectivity from worn out to gold
        for (n = 0; n < 12; n++) {
            in = n + 1;
            it[in].flags = IF_USED;
            if (n == WN_RHAND) {
                do w = R(5);
                while (w != 1 && !ch[cn].value[1][weapon_skill[w]]);
                it[in].flags |= weapon_flag[w];
                if (w == 1) ch[cn].flags |= CF_PLAYER; // without a weapon, as only a player can be
            }
            for (m = 0; m < R(4); m++) {
                do it[in].mod_index[m] = R(12) ? R(V_PROFESSION + 1) : V_PULSE;
                while (it[in].mod_index[m] == V_LIGHT || it[in].mod_index[m] == V_DEMON || it[in].mod_index[m] == V_COLD);
                it[in].mod_value[m] = R(12) ? 1 + R(20) : -R(5);
            }
            if (R(3)) {
                it[in].complexity = 1 + R(20000);
                it[in].quality = it[in].complexity * (R(130)) / 100;
            }
            ch[cn].item[n] = in;
        }

        printf("T %s %d %d %d R", cname[cls], arch, ch[cn].level, weapon_skill[w]);
        for (n = 0; n < V_MAX; n++) printf(" %d", ch[cn].value[1][n]);
        for (n = 1; n < 13; n++)
            for (m = 0; m < MAXMOD; m++)
                if (it[n].mod_value[m]) printf(" M %d %d %d %d", it[n].mod_index[m], it[n].mod_value[m], it[n].quality, it[n].complexity);
        update_char(cn);
        b = ch[cn].value[0][V_BLESS] / 4;
        if (cls != 1) b = R(2) ? R(30) : 0; // nobody can bless these today, but the shared cap is worth testing
        if (b) {
            in = 20;
            it[in].flags = IF_USED;
            it[in].driver = IDR_BLESS;
            for (m = 0; m < 4; m++) {
                it[in].mod_index[m] = V_WIS + m;
                it[in].mod_value[m] = b;
            }
            ch[cn].item[12] = in;
            update_char(cn);
        }
        printf(" B %d F", b);
        for (n = 0; n < V_MAX; n++) printf(" %d", ch[cn].value[0][n]);
        printf("\n");
    }

    return 0;
}
