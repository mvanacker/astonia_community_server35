/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <math.h>

#include "server.h"
#include "classpick.h"
#include "classfight.h"
#include "party.h"
#include "combat.h"
#include "demonkind.h"
#include "pulse.h"
#include "lordbody.h"
#include "see.h"
#include "log.h"
#include "telemetry.h"
#include "talk.h"
#include "direction.h"
#include "create.h"
#include "skill.h"
#include "player.h"
#include "drdata.h"
#include "drvlib.h"
#include "item_id.h"
#include "effect.h"
#include "timer.h"
#include "date.h"
#include "clan.h"
#include "do.h"
#include "chat.h"
#include "path.h"
#include "map.h"
#include "notify.h"
#include "nolimit.h"
#include "craftrule.h"
#include "tool.h"
#include "trade.h"
#include "weaponrule.h"
#include "bondrule.h"
#include "earrings.h"
#include "starter.h"
#include "shrine.h"
#include "military.h"
#include "prof.h"
#include "poison.h"
#include "statistics.h"
#include "area.h"
#include "balance.h"
#include "stash.h"
#include "lab.h"
#include "database.h"
#include "sector.h"
#include "lostcon.h"
#include "death.h"
#include "club.h"
#include "btrace.h"
#include "spell.h"
#include "bond.h"
#include "special_item.h"
#include "hardcore.h"

int _get_complexity_cost(const struct item *in);

// compare the ending of two strings
int endcmp(char *a, char *b) {
    char *starta = a, *startb = b;
    int lena, lenb;

    while (*a) a++;
    while (*b) b++;

    lena = a - starta;
    lenb = b - startb;

    if (lenb > lena) return 0;

    a -= lenb;
    b -= lenb;

    return !strcmp(a, b);
}

// translate direction into map offset. sets diag if the
// direction is diagonal.
int dx2offset(int dir, int *x, int *y, int *diag) {
    switch (dir) {
    case DX_UP:
        if (x) *x = 0;
        if (y) *y = -1;
        if (diag) *diag = 0;
        break;
    case DX_DOWN:
        if (x) *x = 0;
        if (y) *y = 1;
        if (diag) *diag = 0;
        break;
    case DX_LEFT:
        if (x) *x = -1;
        if (y) *y = 0;
        if (diag) *diag = 0;
        break;
    case DX_RIGHT:
        if (x) *x = 1;
        if (y) *y = 0;
        if (diag) *diag = 0;
        break;
    case DX_LEFTUP:
        if (x) *x = -1;
        if (y) *y = -1;
        if (diag) *diag = 1;
        break;
    case DX_RIGHTUP:
        if (x) *x = 1;
        if (y) *y = -1;
        if (diag) *diag = 1;
        break;
    case DX_LEFTDOWN:
        if (x) *x = -1;
        if (y) *y = 1;
        if (diag) *diag = 1;
        break;
    case DX_RIGHTDOWN:
        if (x) *x = 1;
        if (y) *y = 1;
        if (diag) *diag = 1;
        break;
    default:
        return 0;
    }
    return 1;
}

// returns the direction pointing from frx,fry to tox,toy
int offset2dx(int frx, int fry, int tox, int toy) {
    int dx, dy;

    dx = tox - frx;
    dy = toy - fry;

    if (abs(dx) / 2 > abs(dy)) dy = 0;
    if (abs(dy) / 2 > abs(dx)) dx = 0;

    if (dx > 0) {
        if (dy > 0) return DX_RIGHTDOWN;
        if (dy < 0) return DX_RIGHTUP;
        return DX_RIGHT;
    }

    if (dx < 0) {
        if (dy > 0) return DX_LEFTDOWN;
        if (dy < 0) return DX_LEFTUP;
        return DX_LEFT;
    }
    if (dy > 0) return DX_DOWN;
    if (dy < 0) return DX_UP;

    return 0;
}

static int arena_check_target(int m) {
    if (!(map[m].flags & MF_ARENA)) return 0;

    return 1;
}

int can_help(int cn, int co) {
    int m;
    unsigned long long mf1, mf2;

    if (cn < 0 || cn >= MAXCHARS) {
        elog("can_help(): called with illegal character cn=%d", cn);
        return 0;
    }

    if (co < 1 || co >= MAXCHARS) {
        elog("can_help(): called with illegal character co=%d (cn=%s,%d)", co, ch[cn].name, cn);
        return 0;
    }

    if (ch[co].flags & CF_DEAD) return 0;

    if (cn == co) return 1;
    if (!cn) return 1;

    m = ch[cn].x + ch[cn].y * MAXMAP;
    mf1 = map[m].flags;

    m = ch[co].x + ch[co].y * MAXMAP;
    mf2 = map[m].flags;

    // no help unless neither is in an arena or both are in the same arena
    if ((mf1 & MF_ARENA) && (mf2 & MF_ARENA) && pathfinder(ch[cn].x, ch[cn].y, ch[co].x, ch[co].y, 0, arena_check_target, 0) != -1) return 1; // both in same
    if ((mf1 & MF_ARENA) || (mf2 & MF_ARENA)) return 0; // one in arena or both in different arenas

    // everything else is fair game
    return 1;
}

// check if cn may attack co. cn may be zero, in that case, almost all
// attacks are legal.
int can_attack(int cn, int co) {
    int c1, c2, m;
    unsigned long long mf1, mf2;

    if (cn < 0 || cn >= MAXCHARS) {
        elog("can_attack(): called with illegal character cn=%d", cn);
        return 0;
    }

    if (co < 1 || co >= MAXCHARS) {
        elog("can_attack(): called with illegal character co=%d (cn=%s,%d)", co, ch[cn].name, cn);
        {
            char *ptr = NULL;
            *ptr = 0;
        }
        return 0;
    }

    if (!(ch[co].flags)) return 0;

    if (ch[co].flags & (CF_DEAD | CF_NOATTACK)) return 0;

    if (cn == co) return 0;

    if (!cn) return 1;

    // a battle standard is attacked by whoever may attack its owner
    if (ch[cn].driver == CDR_BANNER) return 0;
    if (ch[co].driver == CDR_BANNER) {
        if (!(co = classfight_banner_owner(co)) || co == cn || party_spares(cn, co)) return 0;
    }

    // players may not attack characters with CF_NOPLRATT set
    if ((ch[cn].flags & (CF_PLAYER | CF_PLAYERLIKE)) && (ch[co].flags & CF_NOPLRATT)) return 0;
    if ((ch[co].flags & (CF_PLAYER | CF_PLAYERLIKE)) && (ch[cn].flags & CF_NOPLRATT)) return 0;

    m = ch[cn].x + ch[cn].y * MAXMAP;
    mf1 = map[m].flags;

    m = ch[co].x + ch[co].y * MAXMAP;
    mf2 = map[m].flags;

    // check if one of them is in a peace-zone
    if ((mf1 & MF_PEACE) || (mf2 & MF_PEACE)) return 0;

    // everything's fair in the arena
    if ((mf1 & MF_ARENA) && (mf2 & MF_ARENA) && pathfinder(ch[cn].x, ch[cn].y, ch[co].x, ch[co].y, 0, arena_check_target, 0) != -1) {
        // unless its a clan-area too, then no attacking of same clan or allied clan
        if ((mf1 & MF_CLAN) && (mf2 & MF_CLAN) && (c1 = get_char_clan(cn)) && (c2 = get_char_clan(co)) && (c1 == c2 || clan_alliance(c1, c2))) return 0;
        return 1;
    }

    // clans may attack under special circumstances
    if ((c1 = get_char_clan(cn)) && (c2 = get_char_clan(co)) && areaID != 1) {
        if ((mf1 & MF_CLAN) && (mf2 & MF_CLAN) && clan_can_attack_inside(c1, c2)) return 1;
        if (clan_can_attack_outside(c1, c2) && abs((int)ch[cn].level - (int)ch[co].level) <= 3) return 1;
    }

    // one of them is 'player-like', dont allow attacks between him and players/player-likes
    if ((ch[cn].flags & (CF_PLAYER | CF_PLAYERLIKE)) && (ch[co].flags & CF_PLAYERLIKE)) return 0;
    if ((ch[co].flags & (CF_PLAYER | CF_PLAYERLIKE)) && (ch[cn].flags & CF_PLAYERLIKE)) return 0;

    // player against player. nope.
    if ((ch[cn].flags & CF_PLAYER) && (ch[co].flags & CF_PLAYER)) return 0;

    // at least one NPC is fighting, unless they're of the same group...
    if (ch[cn].group == ch[co].group) return 0;

    // ... clans members may not attack each other if they're of the same clan or of an alliance...
    if ((c1 = get_char_clan(cn)) && (c2 = get_char_clan(co))) {
        if (c1 == c2) return 0;
        if (clan_alliance(c1, c2)) return 0;
    }

    // ... everything else is fair game
    return 1;
}

int check_requirements(int cn, int in) {
    int v1, v2, m;

    // check requirements
    for (m = 0; m < MAXMOD; m++) {
        if (!(v2 = it[in].mod_value[m])) continue; // ignore empty ones
        v1 = it[in].mod_index[m];
        if (v1 <= -V_MAX || v1 >= V_MAX) {
            elog("can_wear(): item %s (%d) has illegal modifier (index %d out of bounds). Removing modifier.", it[in].name, in, v1);
            it[in].mod_value[m] = 0;
            it[in].mod_index[m] = 0;
            continue;
        }
        if (v1 < 0) { // negative indizes are requirements
            if (ch[cn].value[1][-v1] < v2) return 0;
        }
    }

    if (it[in].min_level && ch[cn].level < it[in].min_level) return 0;
    if (it[in].max_level && ch[cn].level > it[in].max_level) return 0;

    if ((it[in].needs_class & 1) && !(ch[cn].flags & CF_WARRIOR)) return 0;
    if ((it[in].needs_class & 2) && (!(ch[cn].flags & CF_MAGE) || (ch[cn].flags & CF_WARRIOR))) return 0;
    if ((it[in].needs_class & 4) && (ch[cn].flags & (CF_MAGE | CF_WARRIOR)) != (CF_MAGE | CF_WARRIOR)) return 0;
    if ((it[in].needs_class & 8) && !(ch[cn].flags & CF_ARCH)) return 0;

    if ((it[in].flags & IF_BONDWEAR) && it[in].ownerID != ch[cn].ID) return 0;
    if (!bond_mine(cn, in)) return 0;

    return 1;
}

// check if the character can wear the item at the given position
int can_wear(int cn, int in, int pos) {
    int inr, inl;

    if (cn < 1 || cn >= MAXCHARS) {
        elog("can_wear(): called with illegal character cn=%d", cn);
        return 0;
    }

    if (in < 1 || in >= MAXITEM) {
        elog("can_wear(): called with illegal item in=%d", in);
        return 0;
    }

    if (pos < 0 || pos > 11) {
        elog("can_wear(): called with illegal pos pos=%d", pos);
        return 0;
    }

    // check position
    inl = ch[cn].item[WN_LHAND];
    if (inl < 0 || inl >= MAXITEM) {
        elog("can_wear(): illegal item %d in WN_LHAND of character %s (%d) found. Removing.", in, ch[cn].name, cn);
        inl = ch[cn].item[WN_LHAND] = 0;
    }

    inr = ch[cn].item[WN_RHAND];
    if (inr < 0 || inr >= MAXITEM) {
        elog("can_wear(): illegal item %d in WN_RHAND of character %s (%d) found. Removing.", in, ch[cn].name, cn);
        inl = ch[cn].item[WN_RHAND] = 0;
    }

    switch (pos) {
    case WN_HEAD:
        if (!(it[in].flags & IF_WNHEAD)) return 0;
        break;
    case WN_NECK:
        if (!(it[in].flags & IF_WNNECK)) return 0;
        break;
    case WN_BODY:
        if (!(it[in].flags & IF_WNBODY)) return 0;
        break;
    case WN_ARMS:
        if (!(it[in].flags & IF_WNARMS)) return 0;
        break;
    case WN_BELT:
        if (!(it[in].flags & IF_WNBELT)) return 0;
        break;
    case WN_LEGS:
        if (!(it[in].flags & IF_WNLEGS)) return 0;
        break;
    case WN_FEET:
        if (!(it[in].flags & IF_WNFEET)) return 0;
        break;
    case WN_EARRINGS:
        if (!(it[in].flags & IF_WNEARRINGS)) return 0;
        break;
    case WN_LRING:
        if (!(it[in].flags & IF_WNLRING)) return 0;
        break;
    case WN_RRING:
        if (!(it[in].flags & IF_WNRRING)) return 0;
        break;

    case WN_LHAND:
        if (inr && (it[inr].flags & IF_WNTWOHANDED)) return 0; // left hand is blocked by two-handed weapon
        if (!(it[in].flags & IF_WNLHAND)) return 0;
        break;

    case WN_RHAND:
        if (it[in].flags & IF_WNTWOHANDED) { // is it a two-handed weapon?
            if (inl) return 0; // yes, but if left hand is full, its still illegal
        } else if (!(it[in].flags & IF_WNRHAND)) return 0; // no, but can it be worn on right hand?
        break;
    }

    return check_requirements(cn, in);
}

// check if the character can carry the item
int can_carry(int cn, int in, int quiet) {
    int n, in2;

    if (cn < 1 || cn >= MAXCHARS) {
        elog("can_carry(): called with illegal character cn=%d", cn);
        return 0;
    }

    if (in < 1 || in >= MAXITEM) {
        elog("can_carry(): called with illegal item in=%d", in);
        return 0;
    }

    if (IDR_ONECARRY(it[in].driver)) {
        for (n = 0; n < INVENTORYSIZE; n++) {
            if (n >= 12 && n < 30) continue;
            if ((in2 = ch[cn].item[n]) && it[in2].driver == it[in].driver) break;
        }
        if (n < INVENTORYSIZE || ((in2 = ch[cn].citem) && it[in2].driver == it[in].driver)) {
            if (!quiet) log_char(cn, LOG_SYSTEM, 0, "You can only carry one %s at a time!", it[in].name);
            return 0;
        }
    }

    if ((it[in].flags & IF_BONDTAKE) && it[in].ownerID != ch[cn].ID) return 0;
    if (!bond_mine(cn, in)) {
        if (!quiet) log_char(cn, LOG_SYSTEM, 0, "The %s is bound to another account.", it[in].name);
        return 0;
    }

    return 1;
}

int die(int cnt, int sides) {
    int val = 0, n;

    if (sides < 1) return 0;

    for (n = 0; n < cnt; n++) {
        val += RANDOM(sides) + 1;
    }

    return val;
}

// X exp yield level Y
int exp2level(int val) {
    return max(1, (int)(sqrt(sqrt(val))));
}

// to reach level X you need Y exp
int level2exp(int level) {
    return pow(level, 4);
}

// to reach level X you need Y exp
int level_value(int level) {
    return pow(level + 1, 4) - pow(level, 4);
}

char *save_number(int nr) {
    static char buf[80];

    switch (nr) {
    case 0:
        return "no";
    case 1:
        return "one";
    case 2:
        return "two";
    case 3:
        return "three";
    case 4:
        return "four";
    case 5:
        return "five";
    case 6:
        return "six";
    case 7:
        return "seven";
    case 8:
        return "eight";
    case 9:
        return "nine";
    case 10:
        return "ten";
    default:
        snprintf(buf, sizeof(buf), "%d", nr);
        return buf;
    }
}

int check_levelup(int cn) {
    char buf[256];
    int experience, flag = 0;

    experience = max(ch[cn].exp, ch[cn].exp_used);

    while (exp2level(experience) > ch[cn].level) {
        ch[cn].level++;
        set_sector(ch[cn].x, ch[cn].y);
        log_char(cn, LOG_SYSTEM, 0, "Thou gained a level! Thou art level %d now.", ch[cn].level);
        if (ch[cn].flags & CF_PLAYER) tel_levelup(cn);

        if (ch[cn].saves < 3 && !is_hardcore(cn)) {
            ch[cn].saves++;

            log_char(cn, LOG_SYSTEM, 0, "Thy persistence has pleased Ishtar. He will save thee when thou art in need.");
            log_char(cn, LOG_SYSTEM, 0, "Thou hast %s saves now.", save_number(ch[cn].saves));
        } else if (!hardcore_no_save(cn)) log_char(cn, LOG_SYSTEM, 0, "Thou already hast 3 saves. Thou cannot get any more.");

        if (ch[cn].level >= 20 && !ch[cn].value[1][V_PROFESSION]) {
            ch[cn].value[1][V_PROFESSION] = 1;
            log_char(cn, LOG_SYSTEM, 0, "Thou mayest now choose to learn a profession.");
        }

        if (ch[cn].level % 10 == 0) {
            snprintf(buf, sizeof(buf), "0000000000\260c10Grats: %s is level %d now!", ch[cn].name, ch[cn].level);
            server_chat(6, buf);
        }

        reset_name(cn);
        if (ch[cn].flags & CF_PLAYER) classchoice_levelup(cn);

        dlog(cn, 0, "gained a level");
        flag = 1;
    }
    if (flag) {
        snprintf(buf, sizeof(buf), "accounts_level_%d", (ch[cn].level / 10) * 10);
        summary(buf, ch[cn].sID);
    }
    return flag;
}

// low level routine to give exp to a character
// MUST USE
static void add_exp(int cn, int val) {
    if (ch[cn].exp < 200 * 200 * 200 * 200) ch[cn].exp += val;

    check_levelup(cn);
}

// Everything somebody earns comes through here, and only here hardcore
// characters get their bonus.
void give_exp(int cn, int val) {
    add_exp(cn, player_exp(cn, val));
}

// Exp he had before, or that is spent already: no bonus on it.
void give_exp_back(int cn, int val) {
    add_exp(cn, val);
}

void give_exp_bonus(int cn, int val) {
    give_exp(cn, val);
}

void give_money_from(int cn, int val, char *reason, enum econ_source src) {
    ch[cn].gold += val;
    econ_gold(cn, src, val);
    stats_update(cn, 0, val);
    ch[cn].flags |= CF_ITEMS;
    if (val % 100) log_char(cn, LOG_SYSTEM, 0, "You received %dG %dS.", val / 100, val % 100);
    else log_char(cn, LOG_SYSTEM, 0, "You received %dG.", val / 100);
    dlog(cn, 0, "received %dG, %dS for %s.", val / 100, val % 100, reason);
}

void give_money(int cn, int val, char *reason) { give_money_from(cn, val, reason, ECON_QUEST); }

const char *hisname(int cn) {
    if (ch[cn].flags & CF_MALE) return "his";
    if (ch[cn].flags & CF_FEMALE) return "her";
    return "its";
}

const char *Hisname(int cn) {
    if (ch[cn].flags & CF_MALE) return "His";
    if (ch[cn].flags & CF_FEMALE) return "Her";
    return "Its";
}

const char *hename(int cn) {
    if (ch[cn].flags & CF_MALE) return "he";
    if (ch[cn].flags & CF_FEMALE) return "she";
    return "it";
}

const char *Hename(int cn) {
    if (ch[cn].flags & CF_MALE) return "He";
    if (ch[cn].flags & CF_FEMALE) return "She";
    return "It";
}

const char *himname(int cn) {
    if (ch[cn].flags & CF_MALE) return "him";
    if (ch[cn].flags & CF_FEMALE) return "her";
    return "it";
}

const char *Sirname(int cn) {
    if (ch[cn].flags & CF_MALE) return "Sir";
    if (ch[cn].flags & CF_FEMALE) return "Lady";
    return "Neuter";
}

void remove_spell(int cn, int in, int pos, int cserial, int iserial) {
    int old_speed;

    // char alive and the right one?
    if (!(ch[cn].flags) || ch[cn].serial != cserial) {
        return;
    }

    // item existant and the right one?
    if (!(it[in].flags) || it[in].serial != iserial) {
        return;
    }

    // item where we expect it to be?
    if (ch[cn].item[pos] != in) {
        return;
    }

    if (ticker < *(int *)(it[in].drdata)) {
        return;
    }

    old_speed = ch[cn].value[0][V_SPEED];

    ch[cn].item[pos] = 0;
    free_item(in);

    update_char(cn);

    if ((it[in].driver == IDR_FREEZE || it[in].driver == IDR_FROSTBOLT) && ch[cn].duration) { // adjust duration and step to remove effect of freeze
        int old_dur, new_dur, real_dur;

        old_dur = ch[cn].duration;
        real_dur = speed2(old_speed, ch[cn].speed_mode, ch[cn].duration);
        new_dur = speed(ch[cn].value[0][V_SPEED], ch[cn].speed_mode, real_dur);

        ch[cn].duration = new_dur;
        ch[cn].step = ch[cn].step * new_dur / old_dur;
    }
}

void heal_tick(int cn, int in, int pos, int cserial, int iserial) {
    int val;

    // char alive and the right one?
    if (!(ch[cn].flags) || ch[cn].serial != cserial) {
        return;
    }

    // item existant and the right one?
    if (!(it[in].flags) || it[in].serial != iserial) {
        return;
    }

    // item where we expect it to be?
    if (ch[cn].item[pos] != in) {
        return;
    }

    val = *(int *)(it[in].drdata + 8) * HEALTICK / HEALDURATION;
    ch[cn].hp = min(ch[cn].hp + val, ch[cn].value[0][V_HP] * POWERSCALE);

    val = *(int *)(it[in].drdata + 12) * HEALTICK / HEALDURATION;
    ch[cn].endurance = min(ch[cn].endurance + val, ch[cn].value[0][V_ENDURANCE] * POWERSCALE);

    val = *(int *)(it[in].drdata + 16) * HEALTICK / HEALDURATION;
    ch[cn].mana = min(ch[cn].mana + val, ch[cn].value[0][V_MANA] * POWERSCALE);

    if (ticker + HEALTICK < *(int *)(it[in].drdata))
        set_timer(ticker + HEALTICK, heal_tick, cn, in, pos, cserial, iserial);

    set_sector(ch[cn].x, ch[cn].y); // display new health bar right away
}

// checks if a spell with the same driver is already working
// returns 0 if that is the case, or if the character does not
// have a free spell slot
// returns the number of the spell slot otherwise
int may_add_spell(int cn, int driver) {
    int n, fre = 0, in;

    for (n = 12; n < 30; n++) {
        if ((in = ch[cn].item[n])) {
            if (it[in].driver == driver) { // another spell with the same driver is already active
                if (driver == IDR_BLESS && *(unsigned *)(it[in].drdata) - ticker < TICKS * 30) return n;
                return 0;
            }
        } else fre = n;
    }
    if (fre == 0) return 0;

    return fre;
}

int has_spell(int cn, int driver) {
    int n, in;

    for (n = 12; n < 30; n++)
        if ((in = ch[cn].item[n]) && it[in].driver == driver) return n;

    return 0;
}

int add_same_spell(int cn, int driver) {
    int n, fre = 0, in;

    for (n = 12; n < 30; n++) {
        if ((in = ch[cn].item[n])) {
            if (it[in].driver == driver) return n; // such a spell is already active, return its number
        } else fre = n;
    }
    if (fre == 0) return 0;

    return fre;
}

int add_spell(int cn, int driver, int duration, char *name) {
    int in, fre = -1;

    if (!(fre = may_add_spell(cn, driver))) return 0;

    in = create_item(name);
    if (!in) return 0;

    it[in].driver = driver;

    *(int *)(it[in].drdata) = ticker + duration;
    *(int *)(it[in].drdata + 4) = ticker;

    it[in].carried = cn;

    ch[cn].item[fre] = in;

    create_spell_timer(cn, in, fre);

    update_char(cn);

    return in;
}

char *bignumber(int val) {
    static char num[10][40];
    static int cur = 0;

    cur = (cur + 1) % 10;

    if (val >= 1000000000) snprintf(num[cur], sizeof(num[cur]), "%d,%03d,%03d,%03d", val / 1000000000, (val % 1000000000) / 1000000, (val % 1000000) / 1000, (val % 1000));
    else if (val >= 1000000) snprintf(num[cur], sizeof(num[cur]), "%d,%03d,%03d", val / 1000000, (val % 1000000) / 1000, (val % 1000));
    else if (val >= 1000) snprintf(num[cur], sizeof(num[cur]), "%d,%03d", val / 1000, (val % 1000));
    else snprintf(num[cur], sizeof(num[cur]), "%d", val);

    return num[cur];
}

// What modifier n of the item really gives: less if its magic is worn out
int item_effect(const struct item *in, int n) {
    int v = in->mod_value[n], s = in->mod_index[n];

    if (in->complexity < 1 || s == V_ARMOR || s == V_WEAPON || s == V_LIGHT || s == V_SPEED || s == V_DEMON || s == V_COLD) return v;
    return (int)round(v * ((double)in->quality / in->complexity));
}

int look_item(int cn, struct item *in, int slot) {
    int n, v, m = 0, r = 0, s, ve, cnt = 0;
    double effectivity;
    char made[80];

    if (!in->name[0]) return 1; // no name means we dont display anything

    // send slot number for client version > 0
    if (get_char_version(cn) > 0) log_char(cn, LOG_SYSTEM, 0, "\260\260\260ITEMDESC%04d\260\260\260", slot);

    log_char(cn, LOG_SYSTEM, 0, "\260c5%s:", in->name);
    if (in->description[0]) log_char(cn, LOG_SYSTEM, 0, "%s", in->description);
    if (craft_signature(in, made, sizeof(made))) log_char(cn, LOG_SYSTEM, 0, "%s It wears half as fast.", made);
    if (in->ID == IID_HARDKILL) log_char(cn, LOG_SYSTEM, 0, "This is a level %d holy weapon.", in->drdata[37]);

    if (in->complexity > 0) effectivity = (double)in->quality / item_full(in);
    else effectivity = 1.0;

    for (n = 0; n < MAXMOD; n++) {
        if ((v = in->mod_value[n]) && (s = in->mod_index[n]) > -1) {
            ve = item_effect(in, n);

            if (!m) {
                log_char(cn, LOG_SYSTEM, 0, "\260c5Modifiers:");
                m = 1;
            }
            if (in->driver == IDR_DECAYITEM) {
                log_char(cn, LOG_SYSTEM, 0, "%s +%d (active: %+d)", skill[s].name, v, in->drdata[2]);
            } else {
                if (ch[cn].flags & CF_GOD) {
                    if (s == V_ARMOR || s == V_WEAPON) log_char(cn, LOG_SYSTEM, 0, "%s %+.2f \260c1(%d: %d+%d)", skill[s].name, v / 20.0, n, s, v);
                    else if (ve != v && s != V_DEFENSE && s != V_OFFENSE && s != V_SPEED) {
                        cnt++;
                        log_char(cn, LOG_SYSTEM, 0, "%s %+d (base: %+d) \260c1(%d: %d+%d)", skill[s].name, ve, v, n, s, v);
                    } else log_char(cn, LOG_SYSTEM, 0, "%s %+d \260c1(%d: %d+%d)", skill[s].name, v, n, s, v);
                } else {
                    if (s == V_ARMOR || s == V_WEAPON) log_char(cn, LOG_SYSTEM, 0, "%s %+.2f", skill[s].name, v / 20.0);
                    else if (ve != v && s != V_DEFENSE && s != V_OFFENSE && s != V_SPEED) {
                        cnt++;
                        log_char(cn, LOG_SYSTEM, 0, "%s %+d (base: %+d)", skill[s].name, ve, v);
                    } else log_char(cn, LOG_SYSTEM, 0, "%s %+d", skill[s].name, v);
                }
            }
        }
    }

    for (n = 0; n < MAXMOD; n++) {
        if ((v = in->mod_value[n]) && (s = in->mod_index[n]) < 0) {
            if (!r) {
                log_char(cn, LOG_SYSTEM, 0, "\260c5Requirements:");
                r = 1;
            }
            log_char(cn, LOG_SYSTEM, 0, "%s %d (you have %d)", skill[-s].name, v, ch[cn].value[1][-s]);
        }
    }
    if (!r && (in->min_level || in->max_level || in->needs_class)) {
        log_char(cn, LOG_SYSTEM, 0, "\260c5Requirements:");
        r = 1;
    }
    if (in->min_level) log_char(cn, LOG_SYSTEM, 0, "Minimum Level: %d", in->min_level);
    if (in->max_level) log_char(cn, LOG_SYSTEM, 0, "Maximum Level: %d", in->max_level);

    if (in->needs_class & 1) log_char(cn, LOG_SYSTEM, 0, "Only usable by a Warrior.");
    if (in->needs_class & 2) log_char(cn, LOG_SYSTEM, 0, "Only usable by a Mage.");
    if (in->needs_class & 4) log_char(cn, LOG_SYSTEM, 0, "Only usable by a Seyan'Du.");
    if (in->needs_class & 8) log_char(cn, LOG_SYSTEM, 0, "Only usable by an Arch.");

    if (in->flags & IF_BONDTAKE) log_char(cn, LOG_SYSTEM, 0, "This item is bonded to %s. Only %s can take it.", in->ownerID == ch[cn].ID ? "you" : "somebody else", in->ownerID == ch[cn].ID ? "you" : "he");
    if (in->flags & IF_BONDWEAR) log_char(cn, LOG_SYSTEM, 0, "This item is bonded to %s. Only %s can wear it.", in->ownerID == ch[cn].ID ? "you" : "somebody else", in->ownerID == ch[cn].ID ? "you" : "he");

    if (in->armory) log_char(cn, LOG_SYSTEM, 0, "Borrowed from your clan's armory (#%u).", in->armory);
    else if (in->flags & IF_BONDACCOUNT) {
        if (bond_allows(in, ch[cn].sID)) log_char(cn, LOG_SYSTEM, 0, "Bound to your account: only your own characters can use it.");
        else log_char(cn, LOG_SYSTEM, 0, "Bound to another account.");
    }
    if (in->flags & IF_GIFT) log_char(cn, LOG_SYSTEM, 0, "From Ishtar: it can't be unbound or lent, and no merchant pays for it.");

    if (in->flags & IF_QUEST) log_char(cn, LOG_SYSTEM, 0, "This is a quest item. You cannot drop it or give it away.");
    if (in->flags & IF_NOENHANCE) log_char(cn, LOG_SYSTEM, 0, "This item resists magic, so you cannot enhance it using orbs or shrines.");

    if (in->driver == IDR_FLASK && in->drdata[2]) {
        log_char(cn, LOG_SYSTEM, 0, "Duration: %d minutes.", in->drdata[3]);
    }
    if (in->driver == IDR_DECAYITEM) {
        log_char(cn, LOG_SYSTEM, 0, "Duration: %d:%02d:%02d of %d:%02d:%02d active time used up.",
                 ((*(unsigned short *)(in->drdata + 3)) * 2) / 60 / 60, (((*(unsigned short *)(in->drdata + 3)) * 2) / 60) % 60, ((*(unsigned short *)(in->drdata + 3)) * 2) % 60,
                 ((*(unsigned short *)(in->drdata + 5)) * 2) / 60 / 60, (((*(unsigned short *)(in->drdata + 5)) * 2) / 60) % 60, ((*(unsigned short *)(in->drdata + 5)) * 2) % 60);
    }

    if (in->complexity && nolimit_on) {
        if (in->driver == IDR_ENCHANTITEM || in->ID == IID_ALCHEMY_INGREDIENT) log_char(cn, LOG_SYSTEM, 0, "\260c5Strength: %s", bignumber(in->quality));
        else log_char(cn, LOG_SYSTEM, 0, "\260c5Condition: %.0f%%", min(120.0, effectivity * 100.0));
    } else if (in->complexity) {
        if (in->driver == IDR_ENCHANTITEM || in->ID == IID_ALCHEMY_INGREDIENT) {
            log_char(cn, LOG_SYSTEM, 0, "\260c5Magical Structure:");
            log_char(cn, LOG_SYSTEM, 0, "Strength: %s, Complexity: %s, (Quality: %.0f%%)", bignumber(in->quality), bignumber(in->complexity), in->quality * 100.0 / in->complexity);
        } else {
            log_char(cn, LOG_SYSTEM, 0, "\260c5Magical Structure:");
            log_char(cn, LOG_SYSTEM, 0, "Strength: %s, Complexity: %s, (Quality %.0f%%, Effectivity: %.0f%%)", bignumber(in->quality), bignumber(in->complexity), 200.0 - 100.0 / _get_complexity_cost(in) * in->complexity, effectivity * 100.0);
        }
    }

    if (item_price(in)) {
        if (item_price(in) > 1000 * 100) log_char(cn, LOG_SYSTEM, 0, "Base Value: %sG", bignumber(item_price(in) / 100));
        else if (item_price(in) % 100) log_char(cn, LOG_SYSTEM, 0, "Base Value: %.2fG", item_price(in) / 100.0);
        else log_char(cn, LOG_SYSTEM, 0, "Base Value: %dG", item_price(in) / 100);
    }

    if (get_char_version(cn) > 0 && slot != -1) log_char(cn, LOG_SYSTEM, 0, "\260c5.");

    return 1;
}

struct rank_ppd {
    int army_rank;
};

char *get_title(int co) {
    if (!(ch[co].flags & CF_WON)) return "";

    if (ch[co].flags & CF_FEMALE) return "Lady ";
    else return "Sir ";
}

int look_char(int cn, int co) {
    struct rank_ppd *ppd;
    struct shrine_ppd *shrine;
    char buf[1024];
    int len, cnt;

    if (ch[cn].flags & CF_PLAYER) {
        shrine = set_data(co, DRD_RANDOMSHRINE_PPD, sizeof(struct shrine_ppd));
        if (shrine && shrine->used[DEATH_SHRINE_INDEX] & DEATH_SHRINE_BIT) {
            log_char(cn, LOG_SYSTEM, 0, "#1%s%s the Brave (%d):", get_title(co), ch[co].name, ch[co].level);
        } else {
            log_char(cn, LOG_SYSTEM, 0, "#1%s%s (%d):", get_title(co), ch[co].name, ch[co].level);
        }

        len = 0;
        len = sapp(buf, ASIZE(buf), len, "#2%s ", ch[co].description);
        if (ch[co].flags & CF_PLAYER) {
            if (is_hardcore(co)) len = sapp(buf, ASIZE(buf), len, "%s is a hardcore character. ", Hename(co));
            // how often somebody died is his own business (Astonia 4), and what he was saved from tells it as well
            if (cn == co || (ch[cn].flags & (CF_STAFF | CF_GOD))) {
                if (is_hardcore(co)) len = sapp(buf, ASIZE(buf), len, "%s died %d times. ", Hename(co), ch[co].deaths);
                else len = sapp(buf, ASIZE(buf), len, "%s has %d saves, was saved %d times and died %d times. ", Hename(co), ch[co].saves, ch[co].got_saved, ch[co].deaths);
            }
            if ((cnt = count_solved_labs(co))) len = sapp(buf, ASIZE(buf), len, "%s solved %d parts of the labyrinth. ", ch[co].name, cnt);

            if (check_first_kill(co, 403)) len = sapp(buf, ASIZE(buf), len, "%s has mastered Hell. ", Hename(co));
            else if (check_first_kill(co, 395) || check_first_kill(co, 396) ||
                     check_first_kill(co, 397) || check_first_kill(co, 398) ||
                     check_first_kill(co, 399) || check_first_kill(co, 400) ||
                     check_first_kill(co, 401) || check_first_kill(co, 402)) len = sapp(buf, ASIZE(buf), len, "%s has ventured into Hell. ", Hename(co));
            else if (check_first_kill(co, 388) || check_first_kill(co, 389) ||
                     check_first_kill(co, 390) || check_first_kill(co, 391) ||
                     check_first_kill(co, 392) || check_first_kill(co, 393) ||
                     check_first_kill(co, 394)) len = sapp(buf, ASIZE(buf), len, "%s got %s nose burned in Hell. ", Hename(co), hisname(co));
        }

        plr_send_inv(cn, co);

        len += show_prof_info(cn, co, buf + len, ASIZE(buf) - len);

        if (ch[co].flags & (CF_PLAYER | CF_PLAYERLIKE)) {
            if (!(ppd = set_data(co, DRD_RANK_PPD, sizeof(struct rank_ppd)))) return 0; // OOPS

            if (ppd->army_rank) {
                len = sapp(buf, ASIZE(buf), len, "%s is a %s in the Imperial Army. ", ch[co].name, get_army_rank_string(co));
            }
            len += show_clan_info(cn, co, buf + len, ASIZE(buf) - len);
            len += show_club_info(cn, co, buf + len, ASIZE(buf) - len);
        }
        log_char(cn, LOG_SYSTEM, 0, "%s", buf);
    }
    if (ch[cn].flags & CF_GOD) {
        int n, in, fn;

        for (n = 12; n < 30; n++) {
            if ((in = ch[co].item[n])) look_item(cn, it + in, -1);
        }

        for (n = 0; n < 4; n++) {
            if (!(fn = ch[co].ef[n])) continue;
            log_char(cn, LOG_SYSTEM, 0, "slot %d, effect type %d", n, ef[fn].type);
        }
    }

    return 1;
}

int set_army_rank(int cn, int rank) {
    struct rank_ppd *ppd;

    if (!(ppd = set_data(cn, DRD_RANK_PPD, sizeof(struct rank_ppd)))) return 0; // OOPS

    ppd->army_rank = min(ARMY_RANKS, rank);

    return 1;
}

// rank as the rules count it, at most ARMY_RANK_RULES
int get_army_rank_int(int cn) {
    return min(ARMY_RANK_RULES, get_army_rank_full(cn));
}

// rank with the titles above Warlord
int get_army_rank_full(int cn) {
    struct rank_ppd *ppd;

    if (!(ppd = set_data(cn, DRD_RANK_PPD, sizeof(struct rank_ppd)))) return 0; // OOPS

    return max(0, min(ARMY_RANKS, ppd->army_rank));
}

char *get_army_rank_string(int cn) {
    return (char *)army_rank_name(get_army_rank_full(cn));
}

int bigdir(int dir) {
    switch (dir) {
    case DX_RIGHTUP:
        return DX_RIGHT;
    case DX_RIGHTDOWN:
        return DX_RIGHT;
    case DX_LEFTUP:
        return DX_LEFT;
    case DX_LEFTDOWN:
        return DX_LEFT;

    default:
        return dir;
    }
}

int is_facing(int cn, int co) {
    int ok = 0;

    switch (ch[cn].dir) {
    case DX_RIGHT:
        if (ch[cn].x + 1 == ch[co].x && ch[cn].y == ch[co].y) ok = 1;
        break;
    case DX_LEFT:
        if (ch[cn].x - 1 == ch[co].x && ch[cn].y == ch[co].y) ok = 1;
        break;
    case DX_UP:
        if (ch[cn].x == ch[co].x && ch[cn].y - 1 == ch[co].y) ok = 1;
        break;
    case DX_DOWN:
        if (ch[cn].x == ch[co].x && ch[cn].y + 1 == ch[co].y) ok = 1;
        break;
    default:
        break;
    }

    return ok;
}

int is_back(int cn, int co) {
    int ok = 0;

    switch (ch[cn].dir) {
    case DX_LEFT:
        if (ch[cn].x + 1 == ch[co].x && ch[cn].y == ch[co].y) ok = 1;
        break;
    case DX_RIGHT:
        if (ch[cn].x - 1 == ch[co].x && ch[cn].y == ch[co].y) ok = 1;
        break;
    case DX_DOWN:
        if (ch[cn].x == ch[co].x && ch[cn].y - 1 == ch[co].y) ok = 1;
        break;
    case DX_UP:
        if (ch[cn].x == ch[co].x && ch[cn].y + 1 == ch[co].y) ok = 1;
        break;
    default:
        break;
    }

    return ok;
}

// create an item representing amount silver coins
int create_money_item(int amount) {
    int in;

    in = create_item("money");
    if (!in) return 0;

    if (amount > 9999999) {
        it[in].sprite = 109;
    } else if (amount > 999999) {
        it[in].sprite = 108;
    } else if (amount > 99999) {
        it[in].sprite = 107;
    } else if (amount > 9999) {
        it[in].sprite = 106;
    } else if (amount > 999) {
        it[in].sprite = 105;
    } else if (amount > 99) {
        it[in].sprite = 104;
    } else if (amount > 9) {
        it[in].sprite = 103;
    } else if (amount > 2) {
        it[in].sprite = 102;
    } else if (amount == 2) {
        it[in].sprite = 101;
    } else if (amount == 1) {
        it[in].sprite = 100;
    }
    snprintf(it[in].description, sizeof(it[in].description), "%.2fG.", amount / 100.0);

    it[in].value = amount;

    return in;
}

// destroy money item and return the amount of silver coins it represented
// money that comes into the game with cn, to be put into his hand or pack
int create_reward_item(int cn, int amount, enum econ_source src) {
    int in = create_money_item(amount);

    if (in) econ_gold(cn, src, amount);
    return in;
}

int destroy_money_item(int in) {
    int value;

    value = it[in].value;

    free_item(in);

    return value;
}

char *strcasestr(const char *haystack, const char *needle) {
    const char *ptr;

    for (ptr = needle; *haystack; haystack++) {
        if (toupper(*ptr) == toupper(*haystack)) {
            ptr++;
            if (!*ptr) return (char *)(haystack + (needle - ptr + 1));
        } else ptr = needle;
    }
    return NULL;
}

#include "econ.h"
#include "exchange.h"

void item_requirements(struct item *in) {
    int lvl, sum, high, n;

    for (n = sum = high = 0; n < MAXMOD; n++) {
        switch (in->mod_index[n]) {
        case V_WEAPON:
            break;
        case V_ARMOR:
            break;
        case V_SPEED:
            break;
        case V_DEMON:
            break;
        case V_LIGHT:
            break;
        case V_COLD:
            break;
        default:
            if (in->mod_index[n] >= 0 && in->mod_value[n] > 0) {
                high = max(high, in->mod_value[n]);
                sum += in->mod_value[n];
            }
            break;
        }
    }
    if (high >= 10) in->needs_class |= 8; // arch
    lvl = item_level_of(high);

    lvl += sum - high;
    in->min_level = min(255, lvl);
}

void set_item_requirements_sub(int in) {
    item_requirements(it + in);
}

void set_item_requirements(int in) {
    set_item_requirements_sub(in);
}

void set_legacy_item_lvl(int in, int cn) {
    if (it[in].flags & (IF_WNHEAD | IF_WNNECK | IF_WNBODY | IF_WNARMS | IF_WNBELT | IF_WNLEGS | IF_WNFEET | IF_WNLHAND | IF_WNRHAND | IF_WNEARRINGS | IF_WNLRING | IF_WNRRING | IF_WNTWOHANDED))
        set_item_requirements_sub(in);
}

int find_item_type(int in) {
    int n, m, s, dead, cnt, need;

    for (n = 0; n < special_items; n++) {
        for (m = dead = cnt = 0; m < MAXMOD; m++) {
            if ((s = it[in].mod_index[m]) < 0) continue;
            if (it[in].mod_value[m] < 1) continue;
            if (s == V_ARMOR || s == V_WEAPON || s == V_LIGHT || s == V_SPEED || s == V_DEMON || s == V_COLD) continue;
            if (special_item[n].mod_index[0] != s &&
                special_item[n].mod_index[1] != s &&
                special_item[n].mod_index[2] != s) {
                dead = 1;
                break;
            }
            cnt++;
        }
        if (special_item[n].mod_index[0] != -1) need = 1;
        else need = 0;
        if (special_item[n].mod_index[1] != -1) need++;
        if (special_item[n].mod_index[2] != -1) need++;

        if (!dead && cnt == need) {
            return n;
        }
    }
    return -1;
}

char *find_item_strength_text(int in) {
    int m, str, v, s;

    for (m = str = 0; m < MAXMOD; m++) {
        if ((s = it[in].mod_index[m]) < 0) continue;
        if ((v = it[in].mod_value[m]) < 1) continue;
        if (s == V_ARMOR || s == V_WEAPON || s == V_LIGHT || s == V_SPEED || s == V_DEMON || s == V_COLD) continue;
        str = max(str, v);
    }
    return item_strength_text(str);
}

int set_item_name(int in) {
    char *str_desc;
    int idx;

    if (it[in].min_level == 0) {
        snprintf(it[in].description, sizeof(it[0].description) - 1, "%slain %s.", (it[in].flags & IF_WNEARRINGS) ? "P" : "A p", it[in].name);
        it[in].description[sizeof(it[0].description) - 1] = 0;
        return 1;
    }

    idx = find_item_type(in);
    if (idx == -1) return 0;

    str_desc = find_item_strength_text(in);

    snprintf(it[in].description, sizeof(it[0].description) - 1, "%s%s of %s%s.",
             str_desc,
             it[in].name,
             special_item[idx].the ? "the " : "",
             special_item[idx].name);

    it[in].description[sizeof(it[0].description) - 1] = 0;
    return 1;
}

// Make a magic item out of the plain item called base.
// level: of the monster who leaves it, 0: nobody's.
static int enchant_new(char *base, int maxchance, int level) {
    int in, n, tot, cnt, m, nr, len, stats, strength;
    char buf[256];
    char *str_desc;

    in = create_item(base);
    if (!in) return 0;

    // find all fitting items
    for (nr = tot = 0; nr < special_items; nr++) {
        if (special_item[nr].needflag && (it[in].flags & IF_WEAPON) && !(it[in].flags & special_item[nr].needflag)) continue;
        if (maxchance < special_item[nr].chance) continue;
        tot += special_item[nr].chance;
    }
    if (!tot) return 0;

    // roll dice
    cnt = RANDOM(tot);

    // find correct item
    for (nr = tot = 0; nr < special_items; nr++) {
        if (special_item[nr].needflag && (it[in].flags & IF_WEAPON) && !(it[in].flags & special_item[nr].needflag)) continue;
        if (maxchance < special_item[nr].chance) continue;
        tot += special_item[nr].chance;
        if (tot > cnt) break;
    }
    if (nr == special_items) {
        elog("create_special_item(): dice wrong");
        return 0;
    }

    // strength: 1, or without limits as much as suits the level (nolimit.h)
    for (stats = 0; stats < 3 && special_item[nr].mod_index[stats] != -1; stats++);
    strength = drop_plus(level, stats);
    str_desc = item_strength_text(strength);

    len = snprintf(buf, sizeof(it[0].description) - 1, "%s%s of %s%s.",
                   str_desc,
                   it[in].name,
                   special_item[nr].the ? "the " : "",
                   special_item[nr].name);

    if (len < 3 || len == sizeof(it[0].description) - 1) return 0;

    for (n = m = 0; n < MAXMOD && m < 3; n++) {
        if (special_item[nr].mod_index[m] == -1) break;

        if (!it[in].mod_index[n]) { // add modifier
            it[in].mod_index[n] = special_item[nr].mod_index[m];
            it[in].mod_value[n] = strength;
            m++;
        }
    }

    // change description
    strcpy(it[in].description, buf);

    // add min_level and make arch-only if str>10
    set_item_requirements(in);
    calculate_complexity(in);
    set_worth(it + in);

    // note change
    it[in].ID = IID_GENERIC_SPECIAL;

    return in;
}

// A healing, mana or combo potion, bigger with more strength.
int create_special_potion(int strength) {
    static char *kind[] = {"healing_potion", "mana_potion", "combo_potion"};
    char buf[256];
    int n;

    strength += RANDOM(4);
    if (strength < 6) n = 1;
    else if (strength < 9) n = 2;
    else n = 3;

    snprintf(buf, sizeof(buf), "%s%d", kind[RANDOM(3)], n);
    return create_item(buf);
}

// potionprob: 1 (0%), 2(50%), 10(90%), ...
// maxchance: 10000 (normal), 1000 (no junk), 250 (better), 50 (good), 10 (real good), 1 (absolutely cool)
int create_special_item(int strength, int potionprob, int maxchance, int level) {
    char buf[256];
    int type;

    if (RANDOM(potionprob)) return create_special_potion(strength);

    type = RANDOM(6);

    switch (type) {
    case 0:
        snprintf(buf, sizeof(buf), "plain_gold_ring");
        break;
    case 1:
        snprintf(buf, sizeof(buf), "plain_gold_ring");
        break;
    case 2:
        snprintf(buf, sizeof(buf), "copper_earrings");
        break;
    case 3:
        snprintf(buf, sizeof(buf), "belt");
        break;
    case 4:
        snprintf(buf, sizeof(buf), "amulet");
        break;
    case 5:
        snprintf(buf, sizeof(buf), "boots");
        break;
    default:
        return 0;
    }

    return enchant_new(buf, maxchance, level);
}

// A magic item of any slot, armor and weapons of this tier (1 to 10)
// included: the choice of Astonia 3. Strength as above.
int create_special_item_any(int tier, int maxchance, int level) {
    static char *base[] = {"armor%dq3", "helmet%dq3", "sleeves%dq3", "leggings%dq3", "sword%dq3", "twohanded%dq3", "dagger%dq3", "staff%dq3",
                           "plain_gold_ring", "plain_gold_ring", "green_hat", "brown_hat", "copper_earrings", "brass_earrings", "belt", "amulet", "boots", "vest", "trousers", "bracelet"};
    char name[80];
    int type = RANDOM(ARRAYSIZE(base));

    if (type < 8) snprintf(name, sizeof(name), base[type], tier);
    else snprintf(name, sizeof(name), "%s", base[type]);
    return enchant_new(name, maxchance, level);
}

// gives non-gauss random values from 1 to val (inclusive)
// low numbers are a lot more probable. max value is 215
int lowhi_random(int val) {
    int p;

    p = sqrt(sqrt(RANDOM((val + 1) * (val + 1) * (val + 1) * (val + 1) - 1) + 1));

    return val - p + 1;
}

int create_spell_timer(int cn, int in, int pos) {
    switch (it[in].driver) {
    case IDR_BLESS:
        create_show_effect(EF_BLESS, cn, *(int *)(it[in].drdata + 4), *(int *)(it[in].drdata), 0, it[in].mod_value[0]);
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;
    case IDR_WARCRY:
        create_show_effect(EF_WARCRY, cn, *(int *)(it[in].drdata + 4), *(int *)(it[in].drdata), 0, 0);
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;
    case IDR_FREEZE:
        create_show_effect(EF_FREEZE, cn, *(int *)(it[in].drdata + 4), *(int *)(it[in].drdata), 0, 0);
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;
    case IDR_FROSTBOLT:
        destroy_effect_type(cn, EF_FREEZE); // the last hit's
        create_show_effect(EF_FREEZE, cn, *(int *)(it[in].drdata + 4), *(int *)(it[in].drdata), 0, 0);
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;
    case IDR_CLASSHEAL:
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        set_timer(ticker + HEALTICK, classfight_heal_tick, cn, in, pos, ch[cn].serial, it[in].serial);
        create_show_effect(EF_HEAL, cn, *(unsigned int *)(it[in].drdata) - HEALDURATION, *(unsigned int *)(it[in].drdata), 0, 0);
        break;
    case IDR_FLASH:
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;
    case IDR_ARMOR:
    case IDR_WEAPON:
    case IDR_HP:
    case IDR_MANA:
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;
    case IDR_POTION_SP:
        create_show_effect(EF_POTION, cn, *(int *)(it[in].drdata + 4), *(int *)(it[in].drdata), 0, it[in].mod_value[0]);
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;

    case IDR_CURSE:
        create_show_effect(EF_CURSE, cn, *(int *)(it[in].drdata + 4), *(int *)(it[in].drdata), 0, -it[in].mod_value[0]);
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;

    case IDR_POISON0:
    case IDR_POISON1:
    case IDR_POISON2:
    case IDR_POISON3:
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        set_timer(ticker + TICKS, poison_callback, cn, in, pos, ch[cn].serial, it[in].serial);
        break;
    case IDR_NONOMAGIC:
    case IDR_FIRE:
    case IDR_FLASHY:
    case IDR_INFRARED:
    case IDR_OXYGEN:
    case IDR_UWTALK:
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        break;
    case IDR_HEAL:
        set_timer(*(unsigned int *)(it[in].drdata), remove_spell, cn, in, pos, ch[cn].serial, it[in].serial);
        set_timer(ticker + HEALTICK, heal_tick, cn, in, pos, ch[cn].serial, it[in].serial);
        create_show_effect(EF_HEAL, cn, *(unsigned int *)(it[in].drdata) - HEALDURATION, *(unsigned int *)(it[in].drdata), 0, 0);
        break;
    }
    return 1;
}

int store_citem(int cn) {
    int n;

    for (n = 30; n < INVENTORYSIZE; n++) {
        if (ch[cn].item[n]) continue;
        return swap(cn, n);
    }
    return 0;
}

int store_item(int cn, int in) {
    int n;

    for (n = 30; n < INVENTORYSIZE; n++) {
        if (ch[cn].item[n]) continue;
        ch[cn].item[n] = in;
        it[in].carried = cn;
        return 1;
    }
    return 0;
}

void look_values_bg(int cnID, int coID) {
    int co, n;
    char buf[512];
    struct stash *st;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (ch[co].ID == coID) break;
    }
    if (!co) return;

    snprintf(buf, sizeof(buf), "%s, level %d, class %s%s%s",
             ch[co].name,
             ch[co].level,
             (ch[co].flags & CF_ARCH) ? "A" : "",
             (ch[co].flags & CF_WARRIOR) ? "W" : "",
             (ch[co].flags & CF_MAGE) ? "M" : "");
    tell_chat(0, cnID, 1, "%s", buf);

    snprintf(buf, sizeof(buf), "Desc: %s", ch[co].description);
    tell_chat(0, cnID, 1, "%s", buf);

    snprintf(buf, sizeof(buf), "Playing for %d hours.", stats_online_time(co) / 60);
    tell_chat(0, cnID, 1, "%s", buf);

    st = stash_peek(co);
    if (st) snprintf(buf, sizeof(buf), "Gold in hand: %.2fG, gold in bank: %.2fG", ch[co].gold / 100.0, st->gold / 100.0);
    else snprintf(buf, sizeof(buf), "Gold in hand: %.2fG", ch[co].gold / 100.0);
    tell_chat(0, cnID, 1, "%s", buf);

    snprintf(buf, sizeof(buf), "Mirror: %d, actual mirror: %d. Area %d, %s", ch[co].mirror, areaM, areaID, get_section_name(ch[co].x, ch[co].y));
    tell_chat(0, cnID, 1, "%s", buf);

    for (n = 0; n <= V_IMMUNITY; n += 3) {
        snprintf(buf, sizeof(buf), "%s: %d/%d \010%s: %d/%d \020%s: %d/%d",
                 skill[n].name, ch[co].value[1][n], ch[co].value[0][n],
                 n + 1 <= V_IMMUNITY ? skill[n + 1].name : "none",
                 n + 1 <= V_IMMUNITY ? ch[co].value[1][n + 1] : 0,
                 n + 1 <= V_IMMUNITY ? ch[co].value[0][n + 1] : 0,
                 n + 2 <= V_IMMUNITY ? skill[n + 2].name : "none",
                 n + 2 <= V_IMMUNITY ? ch[co].value[1][n + 2] : 0,
                 n + 2 <= V_IMMUNITY ? ch[co].value[0][n + 2] : 0);
        tell_chat(0, cnID, 1, "%s", buf);
    }
    snprintf(buf, sizeof(buf), "%s: %d/%d \010%s: %d/%d \020%s: %d/%d",
             skill[V_DURATION].name, ch[co].value[1][V_DURATION], ch[co].value[0][V_DURATION],
             skill[V_RAGE].name, ch[co].value[1][V_RAGE], ch[co].value[0][V_RAGE],
             skill[V_PROFESSION].name, ch[co].value[1][V_PROFESSION], ch[co].value[0][V_PROFESSION]);
    tell_chat(0, cnID, 1, "%s", buf);

    tell_chat(0, cnID, 1, "WV: %.2f, AV: %.2f", ch[co].value[0][V_WEAPON] / 20.0, ch[co].value[0][V_ARMOR] / 20.0);
}

void lollipop_bg(int cnID, int coID) {
    int co, in;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (ch[co].ID == coID) break;
    }
    if (!co) return;

    in = create_item("lollipop");
    if (give_char_item(co, in)) {
        log_char(co, LOG_SYSTEM, 0, "A lollipop dropped out of thin air into your hand.");
        tell_chat(0, cnID, 1, "Gave lollipop to %s.", ch[co].name);
    } else tell_chat(0, cnID, 1, "Could not give lollipop to %s.", ch[co].name);
}

void kick_char_by_sID(int sID) {
    int co;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (ch[co].sID == sID) break;
    }
    if (!co) return;

    exit_char(co);
    if (ch[co].player) player_client_exit(ch[co].player, "You have been kicked by game administration.");
}

static int shutdown_last = 0;

void shutdown_warn(void) {
    char buf[256];
    int min, n;

    if (!shutdown_at) return;

    min = (shutdown_at - realtime + 50) / 60;
    if (min != shutdown_last) {
        if (min > 0) snprintf(buf, sizeof(buf), "#03The server will go down in %d minute%s. Expected downtime: %d minutes.", min, min > 1 ? "s" : "", shutdown_down);
        else snprintf(buf, sizeof(buf), "#03The server will go down NOW. Expected downtime: %d minutes.", shutdown_down);
        for (n = 1; n < MAXCHARS; n++) {
            if (!(ch[n].flags & CF_PLAYER)) continue;
            log_char(n, LOG_SYSTEM, 0, "%s", buf);
        }
        shutdown_last = min;
        if (min < 3) nologin = 1;
    }
    if (realtime >= shutdown_at) {
        quit = 1;
    }
}

void shutdown_bg(int t, int down) {
    if (t) {
        shutdown_at = t;
        shutdown_down = down;
        shutdown_last = 999;
        shutdown_warn();
    } else if (shutdown_at || nologin) {
        int n;
        shutdown_at = nologin = 0;

        for (n = 1; n < MAXCHARS; n++) {
            if (!(ch[n].flags & CF_PLAYER)) continue;
            log_char(n, LOG_SYSTEM, 0, "\260c3Shutdown has been cancelled.");
        }
    }
}

int edemon_reduction(int cn, int str) {
    return max(0, str - ch[cn].value[0][V_DEMON]);
}

// can cn see co based on CF_INVIS etc.?
int is_visible(int cn, int co) {
    if (ch[co].flags & CF_INVISIBLE) return 0;

    return 1;
}

void destroy_char(int cn) {
    del_all_data(cn);
    purge_messages(cn);
    destroy_chareffects(cn);
    destroy_items(cn);
    free_char(cn);
}

void remove_destroy_char(int cn) {
    remove_char(cn);
    destroy_char(cn);
}

// Give co the rank his military points are worth and tell everybody. cn is
// the NPC who says so, 0 for none.
void army_promotion(int cn, int co) {
    struct military_ppd *ppd;
    char buf[256];
    int rank;

    if (!(ppd = set_data(co, DRD_MILITARY_PPD, sizeof(struct military_ppd)))) return;

    rank = army_rank_for(ppd->military_pts);
    if (rank <= get_army_rank_full(co)) return;

    set_army_rank(co, rank);
    if (cn) say(cn, "You've been promoted to %s. Congratulations, %s!", get_army_rank_string(co), ch[co].name);
    else log_char(co, LOG_SYSTEM, 0, "You've been promoted to %s!", get_army_rank_string(co));

    if (rank > 9) {
        snprintf(buf, sizeof(buf), "0000000000\260c10Grats: %s is a %s now!", ch[co].name, get_army_rank_string(co));
        server_chat(6, buf);
    }
}

void give_military_pts(int cn, int co, int pts, int exps) {
    struct military_ppd *ppd;

    if (!(ppd = set_data(co, DRD_MILITARY_PPD, sizeof(struct military_ppd)))) return;

    give_exp(co, exps);
    ppd->normal_exp += exps;

    ppd->military_pts += pts;
    army_promotion(cn, co);
    dlog(co, 0, "got %d military pts, %d exp", pts, exps);
}

void give_military_pts_no_npc(int co, int pts, int exps) {
    give_military_pts(0, co, pts, exps);
}

int create_drop_char(char *name, int x, int y) {
    int cn;

    cn = create_char(name, 0);
    if (!cn) return 0;

    if (drop_char(cn, x, y, 0)) {

        ch[cn].tmpx = ch[cn].x;
        ch[cn].tmpy = ch[cn].y;

        update_char(cn);

        ch[cn].hp = ch[cn].value[0][V_HP] * POWERSCALE;
        ch[cn].endurance = ch[cn].value[0][V_ENDURANCE] * POWERSCALE;
        ch[cn].mana = ch[cn].value[0][V_MANA] * POWERSCALE;

        ch[cn].dir = DX_RIGHTDOWN;

        return cn;
    }

    destroy_char(cn);

    return 0;
}

int check_dlight(int x, int y) {
    int m;
    if (x < 0 || y < 0 || x >= MAXMAP || y >= MAXMAP) return 0;

    m = x + y * MAXMAP;
    return (dlight * map[m].dlight) / 256;
}

int check_light(int x, int y) {
    int m;
    if (x < 0 || y < 0 || x >= MAXMAP || y >= MAXMAP) return 0;

    m = x + y * MAXMAP;
    return map[m].light;
}

char *lower_case(char *src) {
    static char buf[256], *dst;
    int n;

    for (n = 0, dst = buf; n < 255 && *src; n++) *dst++ = tolower(*src++);
    *dst = 0;

    return buf;
}

int give_char_item(int cn, int in) {
    int n;

    if (!ch[cn].citem) ch[cn].citem = in;
    else {
        for (n = 30; n < INVENTORYSIZE; n++) {
            if (!ch[cn].item[n]) {
                ch[cn].item[n] = in;
                break;
            }
        }
        if (n == INVENTORYSIZE) return 0;
    }
    exchange_got(cn, in);
    it[in].carried = cn;
    ch[cn].flags |= CF_ITEMS;
    return 1;
}

int take_money_for(int cn, int val, enum econ_source src) {
    if (ch[cn].gold < val) return 0;
    ch[cn].gold -= val;
    econ_gold(cn, src, -val);
    ch[cn].flags |= CF_ITEMS;
    return 1;
}

int take_money(int cn, int val) { return take_money_for(cn, val, ECON_FEE); }

void tabunga(int cn, int co, char *ptr) {
    int n;

    if ((ch[co].flags & CF_GOD) && strcasestr(ptr, "tabunga") && char_dist(cn, co) < 3) {
        say(cn, "%s (%d):", ch[cn].name, ch[cn].level);
        say(cn, "HP:        %3d/%3d (%d)", ch[cn].value[1][V_HP], ch[cn].value[0][V_HP], ch[cn].hp / POWERSCALE);
        say(cn, "Endurance: %3d/%3d (%d)", ch[cn].value[1][V_ENDURANCE], ch[cn].value[0][V_ENDURANCE], ch[cn].endurance / POWERSCALE);
        say(cn, "Mana:      %3d/%3d (%d)", ch[cn].value[1][V_MANA], ch[cn].value[0][V_MANA], ch[cn].mana / POWERSCALE);
        say(cn, "Wisdom:    %3d/%3d", ch[cn].value[1][V_WIS], ch[cn].value[0][V_WIS]);
        say(cn, "Intuition: %3d/%3d", ch[cn].value[1][V_INT], ch[cn].value[0][V_INT]);
        say(cn, "Agility:   %3d/%3d", ch[cn].value[1][V_AGI], ch[cn].value[0][V_AGI]);
        say(cn, "Strength:  %3d/%3d", ch[cn].value[1][V_STR], ch[cn].value[0][V_STR]);
        say(cn, "Hand2Hand: %3d/%3d", ch[cn].value[1][V_HAND], ch[cn].value[0][V_HAND]);
        say(cn, "Sword:     %3d/%3d", ch[cn].value[1][V_SWORD], ch[cn].value[0][V_SWORD]);
        say(cn, "Twohanded: %3d/%3d", ch[cn].value[1][V_TWOHAND], ch[cn].value[0][V_TWOHAND]);
        say(cn, "Attack:    %3d/%3d", ch[cn].value[1][V_ATTACK], ch[cn].value[0][V_ATTACK]);
        say(cn, "Parry:     %3d/%3d", ch[cn].value[1][V_PARRY], ch[cn].value[0][V_PARRY]);
        say(cn, "Tactics:   %3d/%3d", ch[cn].value[1][V_TACTICS], ch[cn].value[0][V_TACTICS]);
        say(cn, "Immunity:  %3d/%3d", ch[cn].value[1][V_IMMUNITY], ch[cn].value[0][V_IMMUNITY]);
        say(cn, "Bless:     %3d/%3d", ch[cn].value[1][V_BLESS], ch[cn].value[0][V_BLESS]);
        say(cn, "M-Shield:  %3d/%3d  (%d)", ch[cn].value[1][V_MAGICSHIELD], ch[cn].value[0][V_MAGICSHIELD], ch[cn].lifeshield / POWERSCALE);
        say(cn, "Flash:     %3d/%3d", ch[cn].value[1][V_FLASH], ch[cn].value[0][V_FLASH]);
        say(cn, "Freeze:    %3d/%3d", ch[cn].value[1][V_FREEZE], ch[cn].value[0][V_FREEZE]);
        say(cn, "F-Ball:    %3d/%3d", ch[cn].value[1][V_FIRE], ch[cn].value[0][V_FIRE]);
        say(cn, "Pulse:     %3d/%3d", ch[cn].value[1][V_PULSE], ch[cn].value[0][V_PULSE]);
        say(cn, "Percept:   %3d/%3d", ch[cn].value[1][V_PERCEPT], ch[cn].value[0][V_PERCEPT]);
        say(cn, "Stealth:   %3d/%3d", ch[cn].value[1][V_STEALTH], ch[cn].value[0][V_STEALTH]);
        say(cn, "Warcry:    %3d/%3d", ch[cn].value[1][V_WARCRY], ch[cn].value[0][V_WARCRY]);
        say(cn, "Offensive Value: %d, WV: %.2f", ch[cn].value[0][V_OFFENSE], ch[cn].value[0][V_WEAPON] / 20.0);
        say(cn, "Defensive Value: %d, AV: %.2f", ch[cn].value[0][V_DEFENSE], ch[cn].value[0][V_ARMOR] / 20.0);
        say(cn, "Speed          : %d", ch[cn].value[0][V_SPEED]);
        say(cn, "Light          : %d", ch[cn].value[0][V_LIGHT]);

        if (strcasestr(ptr, "items")) {
            for (n = 0; n < INVENTORYSIZE; n++) {
                int in;
                if ((in = ch[cn].item[n])) {
                    say(cn, "carrying in slot %d: %s", n, it[in].name);
                }
            }
        }
    }
}

int get_lifeshield_max(int cn) {
    if (ch[cn].value[0][V_MAGICSHIELD]) return ch[cn].value[0][V_MAGICSHIELD] / MAGICSHIELDMOD;
    return 0;
}

// May cn's Pulse touch co at all? Rules in pulse.h
int pulse_target(int cn, int co) {
    if (!pulse_works_on(demonkind_of(co), (ch[co].flags & CF_PLAYER) != 0)) return 0;
    return can_attack(cn, co) && lordbody_seen(cn, co);
}

// What a Pulse of this strength (pulse_strength) takes from co
int pulse_damage(int cn, int co, int strength) {
    return staff_damage(cn, co, pulse_power(ch[cn].value[0][V_PULSE], strength, ch[co].value[0][V_IMMUNITY]));
}

// Strength of a Pulse cn would cast now, 0: none
int pulse_cast(int cn) {
    return ch[cn].mana < POWERSCALE ? 0 : pulse_strength(spellpower(cn, V_PULSE), ch[cn].mana);
}

// Would a Pulse of this strength slay co, if it reaches him? The one rule for the spell, the fight driver and what the client shows
int pulse_finishes(int cn, int co, int strength) {
    int total = ch[co].value[0][V_HP] * POWERSCALE + get_lifeshield_max(co) * POWERSCALE;

    if (!pulse_kills(pulse_damage(cn, co, strength), ch[co].hp + ch[co].lifeshield, total, PULSE_WEAK)) return 0; // first, it costs least
    return pulse_target(cn, co);
}

int pulse_reaches(int cn, int co) {
    if (lordbody_is(co)) return lordbody_reached(co, ch[cn].x, ch[cn].y, PULSE_RANGE);
    return abs(ch[co].x - ch[cn].x) <= PULSE_RANGE && abs(ch[co].y - ch[cn].y) <= PULSE_RANGE;
}

void bondtake_item(int in, int cn) {
    it[in].flags |= IF_BONDTAKE;
    it[in].ownerID = ch[cn].ID;
}

void bondwear_item(int in, int cn) {
    it[in].flags |= IF_BONDWEAR;
    it[in].ownerID = ch[cn].ID;
}

int cnt_free_inv(int cn) {
    int n, cnt;

    for (n = 30, cnt = 0; n < INVENTORYSIZE; n++) {
        if (!ch[cn].item[n]) cnt++;
    }
    return cnt;
}

void do_whostaff(int cnID) {
    int co;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (ch[co].flags & CF_INVISIBLE) continue;
        if (!(ch[co].flags & CF_PLAYER)) continue;
        if (!(ch[co].flags & (CF_STAFF | CF_GOD))) continue;

        tell_chat(0, cnID, 1, "%s [%s]%s",
                  ch[co].name,
                  ch[co].staff_code,
                  ch[co].driver == 0 ? "" : " (lagging)");
    }
}

void do_whotutor(int cnID) {
    int co;

    for (co = getfirst_char(); co; co = getnext_char(co)) {
        if (ch[co].flags & CF_INVISIBLE) continue;
        if (!(ch[co].flags & CF_PLAYER)) continue;
        if (!(ch[co].flags & (CF_TUTOR | CF_STAFF | CF_GOD))) continue;

        tell_chat(0, cnID, 1, "%s%s%s",
                  !(ch[co].flags & CF_TUTOR) ? "\260c11" : "",
                  ch[co].name,
                  ch[co].driver == 0 ? "" : " (lagging)");
    }
}

void update_item(int in) {
    int cn;

    if (in < 1 || in >= MAXITEM) {
        elog("update item called with illegal in=%d", in);
        return;
    }
    if (!it[in].flags) {
        elog("update item called with freed in=%d (%s)", in, it[in].name);
        return;
    }

    if ((cn = it[in].carried)) {
        if (cn < 1 || cn >= MAXCHARS) {
            elog("update item wants to use illegal cn=%d", cn);
            return;
        }
        if (!ch[cn].flags) {
            elog("update item wants to use freed cn=%d (%s)", cn, ch[cn].name);
            return;
        }
        ch[it[in].carried].flags |= CF_ITEMS;
        return;
    }
    if (it[in].contained) return;

    if (it[in].x < 1 || it[in].x >= MAXMAP || it[in].y < 1 || it[in].y >= MAXMAP) {
        elog("update item wants to use illegal map pos %d,%d", it[in].x, it[in].y);
        return;
    }
    set_sector(it[in].x, it[in].y);
}

void player_use_potion(int cn) {
    int n, in;
    struct lostcon_ppd *ppd;

    if (has_spell(cn, IDR_HEAL)) return;

    ppd = set_data(cn, DRD_LOSTCON_PPD, sizeof(struct lostcon_ppd));
    if (!ppd) return; // oops...

    if (ch[cn].hp < ch[cn].value[1][V_HP] * (int)(POWERSCALE * 0.60)) {
        if (!ppd->nolife || !ppd->nocombo) {
            for (n = 30; n < INVENTORYSIZE; n++) {
                if ((in = ch[cn].item[n]) && it[in].driver == IDR_POTION && it[in].drdata[1] && !trade_locked(cn, in)) {
                    if (it[in].drdata[2] && !ppd->nocombo) {
                        use_item(cn, in);
                        break;
                    }
                    if (!it[in].drdata[2] && !ppd->nolife) {
                        use_item(cn, in);
                        break;
                    }
                }
            }
        }
    }
}

void player_use_recall(int cn) {
    int n, in;
    struct lostcon_ppd *ppd;

    // dont use recall *after* you died
    if (ch[cn].hp < (POWERSCALE / 2)) return;

    ppd = set_data(cn, DRD_LOSTCON_PPD, sizeof(struct lostcon_ppd));
    if (!ppd) return; // oops...

    if (ch[cn].hp < ch[cn].value[1][V_HP] * (int)(POWERSCALE * 0.40) && !ppd->norecall) {
        for (n = 30; n < INVENTORYSIZE; n++) {
            if ((in = ch[cn].item[n]) && it[in].driver == IDR_RECALL && it[in].drdata[0] >= ch[cn].level && !trade_locked(cn, in)) {
                use_item(cn, in);
                return;
            }
        }
    }
}

// Would a worn weapon be fine if it needed no weapon skill? Such a weapon is
// left in the hand: weapons got skill requirements while players had them on.
static int lacks_only_weapon_skill(int cn, int in) {
    int place, value, ok;

    if (!weaponrule_need(it + in, &place)) return 0;
    value = it[in].mod_value[place];
    it[in].mod_value[place] = 0;
    ok = can_wear(cn, in, WN_RHAND);
    it[in].mod_value[place] = value;
    return ok;
}

int check_can_wear_item(int cn) {
    int in, n;

    for (n = 0; n < 12; n++) {
        if ((in = ch[cn].item[n]) && !can_wear(cn, in, n)) {
            if (n == WN_RHAND && lacks_only_weapon_skill(cn, in)) continue;
            if (!give_char_item(cn, in)) continue;
            dlog(cn, in, "non-wearable item removed");
            ch[cn].item[n] = 0;
        }
    }
    return 0;
}

int count_enhancements(int in) {
    int m, cnt = 0;

    // check requirements
    for (m = 0; m < MAXMOD; m++) {
        if (!(it[in].mod_value[m])) continue; // ignore empty ones
        if (it[in].mod_index[m] < 0) continue; // ignore requirements

        switch (it[in].mod_index[m]) {
        case V_WEAPON:
            break;
        case V_ARMOR:
            break;
        case V_SPEED:
            break;
        case V_DEMON:
            break;
        case V_COLD:
            break;
        case V_LIGHT:
            break;
        default:
            cnt++;
            break;
        }
    }
    return cnt;
}

int _get_complexity_cost(const struct item *in) {
    int m, v, cost, cnt = 0;

    for (m = cost = 0; m < MAXMOD; m++) {
        switch (in->mod_index[m]) {
        case V_WEAPON:
            break;
        case V_ARMOR:
            break;
        case V_SPEED:
            break;
        case V_DEMON:
            break;
        case V_COLD:
            break;
        case V_LIGHT:
            break;
        default:
            if (in->mod_index[m] >= 0 && (v = in->mod_value[m]) > 0) {
                cost += (v * (v + 1)) * 125;
                cnt++;
            }
            break;
        }
    }
    if (cnt >= 2) cost *= 2;
    if (cnt >= 3) cost *= 2;

    return cost;
}

int get_complexity_cost(int in) {
    return _get_complexity_cost(it + in);
}

// Things from before the switch keep what they have, and the reading that is
// better for the owner counts. complexity stays in the item out of sight for
// welds, which make more of less strength (gearrule.c).
int item_full(const struct item *in) {
    int cost;

    if (!nolimit_on || in->complexity <= 0) return in->complexity;
    if (in->driver == IDR_ENCHANTITEM || in->ID == IID_ALCHEMY_INGREDIENT) cost = in->quality;
    else cost = _get_complexity_cost(in);

    return cost > 0 ? min(in->complexity, cost) : in->complexity;
}

void stone_from(int in, int level) {
    int strength;

    if (!nolimit_on || it[in].ID != IID_ALCHEMY_INGREDIENT || !(strength = stone_strength(it[in].drdata[0], level))) return;
    it[in].quality = it[in].complexity = strength;
    it[in].flags |= IF_NEWWORTH;
}

// A stone or an orb from before the switch. Doing it twice changes nothing.
static void strength_convert(int in) {
    int best = max(it[in].quality, it[in].complexity);

    if (!nolimit_on) return;
    if (it[in].ID == IID_ALCHEMY_INGREDIENT && stone_strength(it[in].drdata[0], 0)) {
        it[in].quality = it[in].complexity = max(best, stone_strength(it[in].drdata[0], 0));
        it[in].flags |= IF_NEWWORTH;
    } else if (it[in].driver == IDR_ENCHANTITEM && it[in].quality < best) {
        it[in].quality = best;
        set_worth(it + in);
    }
}

int calculate_complexity(int in) {
    int cost;

    cost = get_complexity_cost(in);
    if (cost > 0) {
        it[in].quality = (int)(cost * 1.1001);
        it[in].complexity = cost;
        return 1;
    }
    return 0;
}

// Items from old saves that are not made this way any more. Doing it twice
// changes nothing.
void update_fix_item(int in, int cn) {
    earrings_convert(it + in);
    starter_convert(it + in);
    weaponrule_handless(it + in);
    strength_convert(in);

    // two kinds of key parts had the ID of another quest's item
    if (it[in].ID == IID_CALIGARHOMDENRING && it[in].driver == IDR_CALIGAR) it[in].ID = IID_CALIGARPALACEKEYPART;
    if (it[in].ID == IID_ARKHATA_DICTIONARY && it[in].driver == IDR_ARKHATA) it[in].ID = IID_ARKHATA_AKEY1;

    if (it[in].ID != IID_CLANJEWEL) return;
    if (it[in].driver == IDR_CLANJEWEL) return;

    it[in].driver = IDR_CLANJEWEL;
    *(unsigned int *)(it[in].drdata + 0) = realtime - 60 * 59;
}
