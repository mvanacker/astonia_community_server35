/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Crafts in the game, see craft.h.
 *
 * What an account knows is a part of its depot, which one character of it
 * holds at a time. A character without it asks for it (as the bank does) and
 * his command waits until it is there. The others can read it: who digs without
 * it has the same mining level, and his walls count if the one who has it is in
 * the same area. Everything that is made is checked,
 * paid and made in one go in one tick, and depot, backpack and character are
 * saved in one transaction, so nothing can be had twice or lost by a crash.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include "server.h"
#include "client.h"
#define NEED_PLAYER_STRUCT
#include "player.h"
#undef NEED_PLAYER_STRUCT
#include "create.h"
#include "database.h"
#include "date.h"
#include "death.h"
#include "depot.h"
#include "drdata.h"
#include "drvlib.h"
#include "econ.h"
#include "essence.h"
#include "exchange.h"
#include "gearrule.h"
#include "item_id.h"
#include "log.h"
#include "lootshare.h"
#include "map.h"
#include "potionrule.h"
#include "craftrule.h"
#include "prof.h"
#include "see.h"
#include "skill.h"
#include "skillorb.h"
#include "talk.h"
#include "telemetry.h"
#include "tool.h"
#include "trade.h"
#include "craft.h"

#define FETCH_TRIES 6 // half a second apart
#define LOOK_TICKS (TICKS * 60)
#define FETCH_TICKS (TICKS / 2)
#define CONFIRM_TIME 30 // seconds
#define ARRIVE_TIME 60 // seconds: who had the record this short ago comes from another area with it

struct craft_ppd { // DRD_CRAFT_PPD
    int had; // time_now
};

static struct session {
    int cn, serial;
    char want[100]; // a command that waits for the record
    int tries, last; // at fetching it
    int looked; // whether it is free, nobody asked for it
    char holder[40]; // who has it
    int mining; // his level, as it was saved last
    int digs, told; // walls that count for nobody, and that he heard so
    int arrived; // he had the record in the last area and gets it back
    unsigned int study; // serial of the piece to take apart, to confirm
    int study_time;
    int asked, asked_time; // a mastery to confirm
    int had; // the client knows that he has the record
} sessions[MAXPLAYER];

static struct session *session_of(int cn) {
    int nr = ch[cn].player;
    struct session *s;

    if (!(ch[cn].flags & CF_PLAYER) || nr < 1 || nr >= MAXPLAYER) return NULL;
    s = sessions + nr;
    if (s->cn != cn || s->serial != ch[cn].serial) {
        memset(s, 0, sizeof(*s));
        s->cn = cn;
        s->serial = ch[cn].serial;
        s->last = s->looked = ticker - TICKS * 60;
    }
    return s;
}

static void tell(int cn, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void tell(int cn, const char *format, ...) {
    char buf[600];
    va_list args;

    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    log_char(cn, LOG_SYSTEM, 0, "%s", buf);
    craft_send_reply(cn, buf);
}

static struct depot_ppd *depot_of(int cn) {
    struct depot_ppd *ppd;

    if (!crafts_on || !(ch[cn].flags & CF_PLAYER)) return NULL;
    ppd = get_data(cn, DRD_DEPOT_PPD, sizeof(struct depot_ppd));
    return ppd && ppd->loaded ? ppd : NULL;
}

// The character of his account in this area who has the record, 0: nobody here
static int holder_here(int cn) {
    const int *list;
    int n, all;

    if (!crafts_on || !(ch[cn].flags & CF_PLAYER)) return 0;
    if (depot_of(cn)) return cn;
    all = exchange_players(&list);
    for (n = 0; n < all; n++)
        if (ch[list[n]].sID == ch[cn].sID && depot_of(list[n])) return list[n];
    return 0;
}

struct craft_record *craft_of(int cn) {
    struct depot_ppd *ppd = depot_of(cn);

    return ppd ? &ppd->craft : NULL;
}

// The depot is only written if this says so.
static void changed(int cn) {
    struct depot_ppd *ppd = depot_of(cn);

    if (!ppd) return;
    ppd->craft.version = CRAFT_VERSION;
    ppd->changes++;
}

// ---- getting the record ----

static void fetch(int cn, struct session *s) {
    if (ticker - s->last < FETCH_TICKS) return;
    s->last = ticker;
    s->tries++;
    load_depot_for_char(ch[cn].ID, ch[cn].sID);
}

// His command, for later. want "": nothing, he only should have the record
static void wait_for_record(int cn, const char *want) {
    struct session *s = session_of(cn);

    if (!s) return;
    if (want[0]) snprintf(s->want, sizeof(s->want), "%s", want);
    s->tries = 0;
    s->holder[0] = 0;
    fetch(cn, s);
}

void craft_held(int cn, const char *name, const struct craft_record *r) {
    struct session *s = session_of(cn);

    if (!s) return;
    snprintf(s->holder, sizeof(s->holder), "%s", name);
    s->mining = craft_mining(r->dug);
}

// ---- who can do what ----

int craft_master(int cn, int craft) {
    struct craft_record *r;
    int x, y, co;

    if (!crafts_on || craft == CRAFT_NONE || !(ch[cn].flags & CF_PLAYER)) return 0;
    if ((r = craft_of(cn)) && r->mastery == craft) return cn;

    for (y = max(0, ch[cn].y - CRAFT_RANGE); y <= min(MAXMAP - 1, ch[cn].y + CRAFT_RANGE); y++) {
        for (x = max(0, ch[cn].x - CRAFT_RANGE); x <= min(MAXMAP - 1, ch[cn].x + CRAFT_RANGE); x++) {
            if (!(co = map[x + y * MAXMAP].ch) || co == cn) continue;
            if (ch[co].flags & (CF_DEAD | CF_INVISIBLE)) continue;
            if (!(r = craft_of(co)) || r->mastery != craft) continue;
            if (char_see_char(cn, co)) return co;
        }
    }
    return 0;
}

int craft_prof(int cn, int p) {
    static const int craft[] = {[P_SMITH] = CRAFT_SMITH, [P_ALCHEMIST] = CRAFT_ALCHEMIST, [P_MINER] = CRAFT_NONE, [P_ENHANCER] = CRAFT_ENHANCER};

    if (p == P_MINER) return craft_miner(cn);
    return craft_master(cn, craft[p]) ? CRAFT_PROF : 0;
}

int craft_miner(int cn) {
    struct session *s;
    int co;

    if (!crafts_on) return ch[cn].prof[P_MINER];
    if ((co = holder_here(cn))) return craft_mining(craft_of(co)->dug);
    return (s = session_of(cn)) ? s->mining : 0; // it is in another area
}

// What was points in 3.5: the experience comes back. The first Miner of the
// account sets its mining, and nobody after him: the points are back, so they
// could be spent on another one where crafts are off.
static void convert(int cn, struct craft_record *r) {
    static const int gone[] = {P_SMITH, P_ALCHEMIST, P_MINER, P_ENHANCER};
    int n, points = 0, back = 0, old = ch[cn].value[1][V_PROFESSION], miner = ch[cn].prof[P_MINER];
    char was[120];

    for (n = 0; n < (int)ARRAYSIZE(gone); n++) points += ch[cn].prof[gone[n]];
    if (!points) return;

    show_prof_info(cn, cn, was, sizeof(was));
    if (miner && !r->miner) {
        r->miner = 1;
        r->dug = max(r->dug, craft_walls(min(miner, MINER_MOST)));
        changed(cn);
    }
    for (n = 0; n < (int)ARRAYSIZE(gone); n++) ch[cn].prof[gone[n]] = 0;
    while (points-- > 0 && ch[cn].value[1][V_PROFESSION] > max(1, skill[V_PROFESSION].start)) back += raise_cost(V_PROFESSION, --ch[cn].value[1][V_PROFESSION]);
    back = min(back, ch[cn].exp_used);
    ch[cn].exp_used -= back;
    ch[cn].flags |= CF_PROF | CF_UPDATE;
    update_char(cn);

    dlog(cn, 0, "crafts: Profession %d to %d, Miner was %d, %d exp freed", old, ch[cn].value[1][V_PROFESSION], miner, back);
    tel("craftstart", "id=%d lvl=%d prof=%d miner=%d exp=%d", ch[cn].ID, ch[cn].level, old, miner, back);
    log_char(cn, LOG_SYSTEM, 0, "\260c2The crafts belong to everybody now: thou mayest dig, brew, forge and tailor, and so can all thy characters. Thou wast %s", was);
    log_char(cn, LOG_SYSTEM, 0, "\260c2%s experience from thy professions is free to spend again. Type /craft to see what thou canst make.", bignumber(back));
}

// ---- materials ----

// What is on offer in a trade stays as it is: nothing here counts or takes it.
static int in_bag(int cn, int slot) {
    int in = ch[cn].item[slot];

    return trade_locked(cn, in) ? 0 : in;
}

static unsigned int *amount_of(int in, int material) {
    if (in < 1 || in >= MAXITEM) return NULL;
    if (material == MAT_SILVER) return it[in].driver == IDR_ENHANCE && it[in].drdata[0] == 1 ? (unsigned int *)(it[in].drdata + 1) : NULL;
    if (it[in].driver != IDR_CRAFT || it[in].ID != (material == MAT_HIDE ? IID_CRAFT_HIDE : IID_CRAFT_PART)) return NULL;
    return (unsigned int *)it[in].drdata;
}

static void describe(int in, int material) {
    int n = *amount_of(in, material);

    if (material == MAT_SILVER) snprintf(it[in].description, sizeof(it[in].description), "%s units of %s.", bignumber(n), it[in].name);
    else snprintf(it[in].description, sizeof(it[in].description), "%s %s%s.", bignumber(n), craft_material[material], n == 1 ? "" : "s");
    it[in].flags |= IF_FORCEUPDATE;
}

static void set_amount(int in, int material, int n) {
    unsigned int *has = amount_of(in, material);
    int each = it[in].value / max(1, *has);

    *has = n;
    it[in].value = each * n;
    describe(in, material);
}

int craft_has(int cn, int material) {
    unsigned int *has;
    int n, sum = 0;

    for (n = 30; n < INVENTORYSIZE; n++)
        if ((has = amount_of(in_bag(cn, n), material))) sum += min(*has, 100000000);
    return sum;
}

static void take(int cn, int material, int left) {
    unsigned int *has;
    int n, in, part;

    for (n = 30; n < INVENTORYSIZE && left; n++) {
        if (!(has = amount_of(in = in_bag(cn, n), material))) continue;
        part = min((unsigned int)left, *has);
        left -= part;
        if (*has > (unsigned int)part) set_amount(in, material, *has - part);
        else {
            remove_item_char(in);
            destroy_item(in);
        }
    }
    if (left) elog("craft: %d %s missing from %s", left, craft_material[material], ch[cn].name);
    ch[cn].flags |= CF_ITEMS;
}

// "240 Silver, 5 Hides"
static void need_text(const int *need, int count, char *buf, size_t size) {
    size_t len = 0;
    int n;

    buf[0] = 0;
    for (n = 0; n < MATS; n++) {
        if (!need[n] || len >= size) continue;
        len += snprintf(buf + len, size - len, "%s%s %s%s", len ? ", " : "", bignumber(need[n] * count), craft_material[n], n != MAT_SILVER && need[n] * count != 1 ? "s" : "");
    }
}

// ---- gear ----

static int free_slots(int cn, int *slot, int most) {
    int n, cnt = 0;

    for (n = 30; n < INVENTORYSIZE && cnt < most; n++)
        if (!ch[cn].item[n]) slot[cnt++] = n;
    return cnt;
}

int craft_make(int cn, int gear, int tier, int count) {
    const struct craft_gear *g = craft_gear + gear;
    struct craft_record *r = craft_of(cn);
    int need[MATS], slot[CRAFT_MOST], n, k, in, master, can = count;
    char name[40], text[120];

    if (!r || count < 1 || count > CRAFT_MOST || tier < 1 || tier > g->tiers) return 0;
    if (!craft_knows(r, CRAFT_GEAR + gear)) {
        tell(cn, "Thou dost not know how to make this. Take one apart with /craft study, ask a professor in Aston, or find a book.");
        return 0;
    }
    if (tier > craft_tier(r, gear)) {
        tell(cn, "Thou canst make this up to tier %d. Take apart a better one, or learn all of it from a professor in Aston or out of a book.", craft_tier(r, gear));
        return 0;
    }
    craft_price(gear, tier, need);
    for (k = 0; k < MATS; k++)
        if (need[k]) can = min(can, craft_has(cn, k) / need[k]);
    if (!can) {
        need_text(need, 1, text, sizeof(text));
        tell(cn, "That takes %s. It must be in thy backpack.", text);
        return 0;
    }
    if ((can = free_slots(cn, slot, can)) < 1) {
        tell(cn, "There is no room in thy backpack.");
        return 0;
    }

    master = craft_master(cn, g->craft);
    snprintf(name, sizeof(name), g->item, tier); // without a %d in it the tier is not used
    for (n = 0; n < can; n++) {
        if (!(in = create_item(name))) { // nothing is paid yet for this one
            elog("craft: no item %s", name);
            break;
        }
        for (k = 0; k < MATS; k++)
            if (need[k]) take(cn, k, need[k]);
        craft_sign(it + in, gear, tier, ch[master ? master : cn].name);
        set_item_requirements(in);
        ch[cn].item[slot[n]] = in;
        it[in].carried = cn;
        it[in].flags |= IF_FORCEUPDATE;
        dlog(cn, in, "crafted");
    }
    if (!n) return 0;
    ch[cn].flags |= CF_ITEMS;
    tel("craft", "id=%d lvl=%d what=%d tier=%d n=%d master=%d silver=%d hide=%d part=%d", ch[cn].ID, ch[cn].level, CRAFT_GEAR + gear, tier, n, master ? ch[master].ID : 0, need[0] * n, need[1] * n, need[2] * n);
    need_text(need, n, text, sizeof(text));
    if (g->tiers > 1) tell(cn, "Thou hast made %d %s of tier %d for %s.", n, g->name, tier, text);
    else tell(cn, "Thou hast made %d %s for %s.", n, g->name, text);

    return n;
}

// what would come out, only to look at
static int sample(int gear, int tier, struct item *out) {
    char name[40];
    int in;

    snprintf(name, sizeof(name), craft_gear[gear].item, tier);
    if (!(in = create_item(name))) return 0;
    set_item_requirements(in);
    *out = it[in];
    destroy_item(in);
    return 1;
}

// The best weapon his skill allows. Armor asks for nothing but is heavier with
// every tier: there, the one usual at his level.
static int usual_tier(int gear, int cn) {
    struct item tmp;
    int tier, n;

    for (tier = min(craft_gear[gear].tiers, ch[cn].level / 10 + 1); tier > 1; tier--) {
        if (!sample(gear, tier, &tmp)) continue;
        for (n = 0; n < MAXMOD; n++)
            if (tmp.mod_index[n] < 0 && ch[cn].value[1][-tmp.mod_index[n]] < tmp.mod_value[n]) break;
        if (n == MAXMOD) break;
    }
    return tier;
}

// Is it more than the plain piece? Then nobody should lose it by mistake.
static int is_precious(int in, int gear, int tier) {
    struct item plain;
    int n, k, stat[MAXMOD];

    if (gear_stats(it + in, stat) || (it[in].flags & IF_BONDACCOUNT)) return 1;
    if (!sample(gear, tier, &plain)) return 1;
    for (n = 0; n < MAXMOD; n++) {
        if (it[in].mod_value[n] <= 0) continue;
        for (k = 0; k < MAXMOD && (plain.mod_index[k] != it[in].mod_index[n] || plain.mod_value[k] < it[in].mod_value[n]); k++);
        if (k == MAXMOD) return 1;
    }
    return 0;
}

static void study(int cn) {
    struct craft_record *r = craft_of(cn);
    struct session *s = session_of(cn);
    int in = ch[cn].citem, gear, tier;
    char upto[40] = "";

    if (!s) return;
    if (!in || (gear = craft_gear_like(it + in)) == -1) {
        tell(cn, "Take a piece of armor, a weapon, cloth or jewellery in thy hand (the mouse cursor). Studying it takes it apart for good, and thou learnst to make its kind, up to its tier.");
        return;
    }
    if (trade_refuses(cn, in)) return;
    tier = craft_gear_tier(it + in, gear);
    if (craft_gear[gear].tiers > 1) snprintf(upto, sizeof(upto), " up to tier %d", tier);
    if (craft_tier(r, gear) >= tier) {
        tell(cn, "Thou couldst learn nothing from it: thou canst make %s%s already.", craft_gear[gear].name, upto);
        return;
    }
    if (is_precious(in, gear, tier) && (s->study != (unsigned int)it[in].serial || realtime - s->study_time > CONFIRM_TIME)) {
        s->study = it[in].serial;
        s->study_time = realtime;
        tell(cn, "This is no plain piece: %s. Studying it destroys it, with all that is on it, and thou wouldst learn to make %s%s. Do it again if that is what thou wantst.", it[in].name, craft_gear[gear].name, upto);
        return;
    }
    s->study = 0;
    if (!craft_study(r, gear, tier)) return;
    changed(cn);
    dlog(cn, in, "taken apart to learn %s%s", craft_gear[gear].name, upto);
    ch[cn].citem = 0;
    ch[cn].flags |= CF_ITEMS;
    destroy_item(in);
    tel("craftlearn", "id=%d what=%d how=study tier=%d", ch[cn].ID, CRAFT_GEAR + gear, tier);
    tell(cn, "Thou hast taken it apart and learnt to make %s%s.%s", craft_gear[gear].name, upto, tier < craft_gear[gear].tiers ? " A better one teaches more, a professor in Aston or a book all of it." : "");
    craft_send(cn);
}

// ---- potions ----

void craft_sky(int cn, struct potion_sky *sky) {
    sky->fullmoon = fullmoon;
    sky->newmoon = newmoon;
    sky->solstice = solstice;
    sky->equinox = equinox;
    sky->hour = hour;
    sky->skill = get_support_prof(cn, P_ALCHEMIST);
}

void craft_tried(int cn, int recipe) {
    struct craft_record *r = craft_of(cn);

    if (recipe < 0 || !r || !craft_learn(r, recipe)) return;
    changed(cn);
    tel("craftlearn", "id=%d what=%d how=try", ch[cn].ID, recipe);
    log_char(cn, LOG_SYSTEM, 0, "\260c2Thou wilt remember these flowers: %s. See /craft.", craft_recipe_name(recipe));
    craft_send(cn);
}

static int is_ingredient(int in, int type) {
    return in && it[in].ID == IID_ALCHEMY_INGREDIENT && it[in].drdata[0] == type;
}

int craft_empty_flask(int in) {
    return in && it[in].driver == IDR_FLASK && !it[in].drdata[1] && !it[in].drdata[2] && it[in].drdata[0] >= 1 && it[in].drdata[0] <= 3;
}

// "Edyak (2, thou hast 1)" for the first that is missing, 0: nothing is
static int missing(int cn, const unsigned char *n, char *buf, size_t size) {
    int type, k, has;

    for (type = 1; type < POTION_TYPES; type++) {
        if (!n[type]) continue;
        for (k = 30, has = 0; k < INVENTORYSIZE; k++) has += is_ingredient(in_bag(cn, k), type);
        if (has >= n[type]) continue;
        snprintf(buf, size, "%d %s, and thou hast %d", n[type], potion_ingredient[type], has);
        return 1;
    }
    return 0;
}

static void add_extra(unsigned char *n, int recipe, const unsigned char *extra, int *total) {
    int k;

    memset(n, 0, POTION_TYPES);
    memcpy(n + 1, potion_recipe[recipe].flower, POTION_FLOWERS);
    for (k = POTION_MUSHROOM; k < POTION_TYPES; k++) n[k] = extra[k];
    for (k = 1, *total = 0; k < POTION_TYPES; k++) *total += n[k];
}

int craft_brew(int cn, int recipe, const unsigned char *extra, int count) {
    unsigned char n[POTION_TYPES];
    struct potion_sky sky;
    struct potion p;
    int total, made, k, type, left, in, flask, slot;
    char text[80] = "";

    if (!craft_of(cn) || count < 1 || count > CRAFT_MOST) return 0;
    if (!craft_knows(craft_of(cn), recipe)) {
        tell(cn, "Thou dost not know this recipe. Try the flowers in a flask, ask the professor in Aston, or find a book.");
        return 0;
    }
    add_extra(n, recipe, extra, &total);
    if (total > POTION_MOST) {
        tell(cn, "The largest flask only holds %d ingredients, these are %d.", POTION_MOST, total);
        return 0;
    }
    craft_sky(cn, &sky);
    if (!potion_mix(n, &sky, &p)) {
        tell(cn, "A potion needs at least one mushroom for its power and one berry for its duration, like: /craft %s edyak azmey", craft_recipe_name(recipe));
        return 0;
    }

    for (made = 0; made < count; made++) {
        if (missing(cn, n, text, sizeof(text))) break;
        for (k = 30, flask = 0; k < INVENTORYSIZE; k++) {
            in = in_bag(cn, k);
            if (!craft_empty_flask(in) || it[in].drdata[0] * 3 < total) continue;
            if (!flask || it[in].drdata[0] < it[flask].drdata[0]) flask = in;
        }
        if (!flask) {
            snprintf(text, sizeof(text), "an empty flask for %d ingredients", total);
            break;
        }
        for (type = 1; type < POTION_TYPES; type++) {
            for (slot = 30, left = n[type]; slot < INVENTORYSIZE && left; slot++) {
                if (!is_ingredient(in = in_bag(cn, slot), type)) continue;
                remove_item_char(in);
                destroy_item(in);
                left--;
            }
        }
        it[flask].drdata[1] = total;
        for (type = 1; type < POTION_TYPES; type++) it[flask].drdata[type + 10] = n[type];
        potion_fill(it + flask, &p);
        it[flask].flags |= IF_FORCEUPDATE;
        dlog(cn, flask, "alchemy: brewed %s", craft_recipe_name(recipe));
    }
    if (made) {
        ch[cn].flags |= CF_ITEMS;
        tel("craft", "id=%d lvl=%d what=%d tier=%d n=%d master=%d silver=0 hide=0 part=0", ch[cn].ID, ch[cn].level, recipe, p.power, made, craft_master(cn, CRAFT_ALCHEMIST) ? ch[craft_master(cn, CRAFT_ALCHEMIST)].ID : 0);
        tell(cn, "Thou hast brewed %d: %s, power %d.", made, craft_recipe_name(recipe), p.power);
    }
    if (made < count && text[0]) tell(cn, "For %s thou needst %s.", made ? "more" : "this", text);

    return made;
}

// ---- mastery ----

static void choose(int cn, const char *name) {
    struct craft_record *r = craft_of(cn);
    struct session *s = session_of(cn);
    int craft, price;

    for (craft = CRAFTS - 1; craft > 0 && (strlen(name) < 3 || strncasecmp(name, craft_name[craft], strlen(name))); craft--);
    if (!s) return;
    if (!craft) {
        tell(cn, "An account masters one craft: /craft mastery alchemist, smith or enhancer.");
        return;
    }
    if (r->mastery == craft) {
        tell(cn, "Thou art a master %s already.", craft_name[craft]);
        return;
    }
    if (ch[cn].level < CRAFT_LEVEL) {
        tell(cn, "Thou must be level %d to master a craft.", CRAFT_LEVEL);
        return;
    }
    if (r->mastery && r->changes >= CRAFT_CHANGES) {
        tell(cn, "Thou art a master %s, and hast changed once already.", craft_name[r->mastery]);
        return;
    }
    price = r->mastery ? CRAFT_CHANGE_ESSENCE : 0;
    if (price && essence_count(cn) < price) {
        tell(cn, "To change takes %d Demon Essences, and thou hast %d.", price, essence_count(cn));
        return;
    }
    if (s->asked != craft || realtime - s->asked_time > CONFIRM_TIME) {
        s->asked = craft;
        s->asked_time = realtime;
        if (price) tell(cn, "Thou wouldst be no %s any more but a master %s, for %d Demon Essences. This is the only time thou canst change, for all thy characters. Type it again to do it.", craft_name[r->mastery], craft_name[craft], price);
        else tell(cn, "All thy characters would be of one craft: %s. Thou canst change it once later, for %d Demon Essences. Type it again to do it.", craft_name[craft], CRAFT_CHANGE_ESSENCE);
        return;
    }
    s->asked = 0;
    if (price) {
        if (!essence_pay(cn, price)) return;
        r->changes++;
    }
    dlog(cn, 0, "crafts: master %s, was %s, %d essences", craft_name[craft], craft_name[r->mastery], price);
    tel("craftmaster", "id=%d lvl=%d craft=%d was=%d n=%d", ch[cn].ID, ch[cn].level, craft, r->mastery, price);
    r->mastery = craft;
    changed(cn);
    tell(cn, "Thou art a master %s now. Whoever stands within %d tiles can use thy mastery too.", craft_name[craft], CRAFT_RANGE);
    craft_send(cn);
}

// Three orbs of one skill for one of another. Off: CRAFT_ORBS
static void orbs(int cn, const char *word[], int words) {
    char name[2][40] = {"", ""};
    int stat[2] = {-1, -1}, found[3], n, k, cnt = 0, in;

    if (!CRAFT_ORBS) {
        tell(cn, "Nobody knows yet how to make one orb out of three.");
        return;
    }
    for (n = k = 0; n < words; n++) { // "Magic Shield into Immunity"
        if (!strcasecmp(word[n], "into")) {
            k = 1;
            continue;
        }
        snprintf(name[k] + strlen(name[k]), sizeof(name[k]) - strlen(name[k]), "%s%s", name[k][0] ? " " : "", word[n]);
    }
    for (n = 0; n < skillorb_cnt; n++)
        for (k = 0; k < 2; k++)
            if (!strcasecmp(name[k], skill[skillorb_stats[n]].name)) stat[k] = skillorb_stats[n];
    if (stat[0] == -1 || stat[1] == -1 || stat[0] == stat[1]) {
        tell(cn, "Say which: /craft orb parry into immunity");
        return;
    }
    if (!craft_master(cn, CRAFT_ENHANCER)) {
        tell(cn, "Only a master enhancer can do that, or somebody next to him.");
        return;
    }
    for (n = 30; n < INVENTORYSIZE && cnt < 3; n++)
        if ((in = in_bag(cn, n)) && skillorb_stat(in) == stat[0]) found[cnt++] = n;
    if (cnt < 3) {
        tell(cn, "That takes three orbs of %s in thy backpack.", skill[stat[0]].name);
        return;
    }
    if (!(in = skillorb_create(stat[1]))) return;
    for (n = 0; n < 3; n++) {
        k = ch[cn].item[found[n]];
        dlog(cn, k, "used up for an orb of %s", skill[stat[1]].name);
        remove_item_char(k);
        destroy_item(k);
    }
    ch[cn].item[found[0]] = in;
    it[in].carried = cn;
    ch[cn].flags |= CF_ITEMS;
    dlog(cn, in, "made of three orbs of %s", skill[stat[0]].name);
    tel("craftorb", "id=%d from=%d to=%d", ch[cn].ID, stat[0], stat[1]);
    tell(cn, "Three orbs have become one: %s.", it[in].name);
}

// ---- /craft ----

static void stat_text(const struct potion *p, char *buf, size_t size) {
    size_t len = 0;
    int k;

    buf[0] = 0;
    for (k = 0; k < 3 && len < size; k++)
        if (p->stat[k] >= 0) len += snprintf(buf + len, size - len, "%s%s +%d", len ? ", " : "", skill[p->stat[k]].name, p->val[k]);
}

static void show(int cn, int recipe, int tier, const unsigned char *extra) {
    static const char *const when[] = {"Now", "Full moon", "Equinox", "Solstice"};
    struct craft_record *r = craft_of(cn);
    unsigned char n[POTION_TYPES];
    struct potion_sky sky;
    struct potion p[4];
    struct item made;
    char text[200], out[500];
    int need[MATS], k, total;
    size_t len;

    if (recipe >= CRAFT_GEAR) {
        craft_price(recipe - CRAFT_GEAR, tier, need);
        need_text(need, 1, text, sizeof(text));
        if (!craft_send_preview(cn, recipe, tier, NULL, 0, sample(recipe - CRAFT_GEAR, tier, &made) ? &made : NULL)) {
            if (craft_gear[recipe - CRAFT_GEAR].tiers > 1) log_char(cn, LOG_SYSTEM, 0, "%s, tier %d: %s.%s", craft_recipe_name(recipe), tier, text, craft_knows(r, recipe) ? "" : " Thou dost not know it yet.");
            else log_char(cn, LOG_SYSTEM, 0, "%s: %s.%s", craft_recipe_name(recipe), text, craft_knows(r, recipe) ? "" : " Thou dost not know it yet.");
        }
        return;
    }

    add_extra(n, recipe, extra, &total);
    memset(p, 0, sizeof(p));
    for (k = 0; k < 4; k++) {
        craft_sky(cn, &sky);
        if (k) {
            sky.newmoon = 0;
            sky.hour = 1; // neither noon nor midnight
            sky.fullmoon = k == 1;
            sky.equinox = k == 2;
            sky.solstice = k == 3;
        }
        potion_mix(n, &sky, p + k);
    }
    if (craft_send_preview(cn, recipe, 0, p, 4, NULL)) return;

    len = snprintf(out, sizeof(out), "%s%s:", craft_recipe_name(recipe), craft_knows(r, recipe) ? "" : " (thou dost not know it yet)");
    if (craft_knows(r, recipe))
        for (k = 1; k <= POTION_FLOWERS && len < sizeof(out); k++)
            if (n[k]) len += snprintf(out + len, sizeof(out) - len, " %d %s", n[k], potion_ingredient[k]);
    log_char(cn, LOG_SYSTEM, 0, "%s", out);
    if (p[0].duration < 1) {
        log_char(cn, LOG_SYSTEM, 0, "Name a mushroom (the later in the alphabet the stronger: Akond to Ivnan) and a berry (Beelough 10 minutes, Ciuba 20, Dyelshi 30, Azmey 60) to see what comes of it.");
        return;
    }
    for (k = 0; k < 4; k++) {
        stat_text(p + k, text, sizeof(text));
        log_char(cn, LOG_SYSTEM, 0, "%s: %s for %d minutes.", when[k], text, p[k].duration);
    }
}

static void overview(int cn, int craft) {
    struct craft_record *r = craft_of(cn);
    int n, c;
    char text[700];
    size_t len;

    for (c = 1; c < CRAFTS; c++) {
        if (craft && c != craft) continue;
        for (n = 0, len = 0, text[0] = 0; n < CRAFT_RECIPES; n++) {
            if (!craft_knows(r, n) || craft_recipe_craft(n) != c || len >= 380) continue;
            len += snprintf(text + len, sizeof(text) - len, "%s%s", len ? "; " : "", craft_recipe_name(n));
            if (!craft_knows_all(r, n) && len < sizeof(text)) len += snprintf(text + len, sizeof(text) - len, " up to tier %d", craft_tier(r, n - CRAFT_GEAR));
        }
        log_char(cn, LOG_SYSTEM, 0, "\260c3%s%s:\260c0 %s%s", craft_name[c], r->mastery == c ? " (thy mastery)" : "", len ? text : "no recipe yet", len >= 380 ? "; and more" : ".");
    }
    if (craft) return;
    log_char(cn, LOG_SYSTEM, 0, "Thou hast %s Silver, %d Hides and %d Demon Parts. Mining: %d of %d.", bignumber(craft_has(cn, MAT_SILVER)), craft_has(cn, MAT_HIDE), craft_has(cn, MAT_PART), craft_mining(r->dug), MINER_MOST);
    log_char(cn, LOG_SYSTEM, 0, "/craft sword 3 makes a sword of tier 3, /craft fire edyak azmey x3 brews three potions, /craft show and the same shows what it takes. /craft study takes the piece in thy hand apart and learns to make its kind up to its tier, /craft mastery chooses thy craft.");
}

static int number(const char *p) {
    int n;

    if (!*p || strlen(p) > 4) return 0;
    for (n = 0; p[n]; n++)
        if (!isdigit((unsigned char)p[n])) return 0;
    return atoi(p);
}

static int ingredient(const char *word) {
    int k;

    if (strlen(word) < 3) return 0;
    for (k = POTION_MUSHROOM; k < POTION_TYPES; k++)
        if (!strncasecmp(word, potion_ingredient[k], strlen(word))) return k;
    return 0;
}

static void run(int cn, const char *args) {
    static const char *word[20];
    static char line[100];
    unsigned char extra[POTION_TYPES] = {0};
    int words = 0, used, recipe, n, k, showing = 0, count = 1, tier = 0;
    char *p;

    snprintf(line, sizeof(line), "%s", args);
    for (p = strtok(line, " "); p && words < (int)ARRAYSIZE(word); p = strtok(NULL, " ")) word[words++] = p;

    if (!words) {
        overview(cn, 0);
        return;
    }
    if (!strcasecmp(word[0], "list")) {
        for (n = CRAFTS - 1; n > 0 && (words < 2 || strncasecmp(word[1], craft_name[n], 3)); n--);
        overview(cn, n);
        return;
    }
    if (!strcasecmp(word[0], "study")) {
        study(cn);
        return;
    }
    if (!strcasecmp(word[0], "mastery")) {
        choose(cn, words > 1 ? word[1] : "");
        return;
    }
    if (!strcasecmp(word[0], "orb")) {
        orbs(cn, word + 1, words - 1);
        return;
    }
    if (!strcasecmp(word[0], "show")) showing = 1;

    if ((recipe = craft_recipe_find(word + showing, words - showing, &used)) == -1) {
        tell(cn, "There is no recipe of that name. /craft lists what thou knowest.");
        return;
    }
    for (n = showing + used; n < words; n++) {
        if (tolower((unsigned char)word[n][0]) == 'x' && (k = number(word[n] + 1))) count = k;
        else if (recipe >= CRAFT_GEAR && (k = number(word[n]))) tier = k;
        else if (recipe >= CRAFT_GEAR && !strcasecmp(word[n], "tier")) continue;
        else if (recipe < CRAFT_GEAR && (k = ingredient(word[n]))) extra[k]++;
        else if (recipe < CRAFT_GEAR && !strcasecmp(word[n], "stone")) continue;
        else {
            tell(cn, "I do not understand \"%s\".", word[n]);
            return;
        }
    }
    if (count > CRAFT_MOST) {
        tell(cn, "No more than %d at once.", CRAFT_MOST);
        return;
    }
    if (recipe >= CRAFT_GEAR) {
        if (!tier) {
            tier = usual_tier(recipe - CRAFT_GEAR, cn);
            if (craft_knows(craft_of(cn), recipe)) tier = min(tier, craft_tier(craft_of(cn), recipe - CRAFT_GEAR));
        }
        if (tier > craft_gear[recipe - CRAFT_GEAR].tiers) {
            tell(cn, "There %s only %d tier%s of this.", craft_gear[recipe - CRAFT_GEAR].tiers == 1 ? "is" : "are", craft_gear[recipe - CRAFT_GEAR].tiers, craft_gear[recipe - CRAFT_GEAR].tiers == 1 ? "" : "s");
            return;
        }
    }

    if (showing) show(cn, recipe, tier, extra);
    else if (recipe >= CRAFT_GEAR) craft_make(cn, recipe - CRAFT_GEAR, tier, count);
    else craft_brew(cn, recipe, extra, count);
}

int craft_command(int cn, const char *args) {
    struct craft_record *r;

    if (!crafts_on || !(ch[cn].flags & CF_PLAYER)) return 0;
    while (isspace((unsigned char)*args)) args++;

    if (!(r = craft_of(cn))) wait_for_record(cn, args[0] ? args : " ");
    else {
        convert(cn, r);
        run(cn, args);
    }
    return 1;
}

void craft_switch(int cn, const char *args) {
    int nr;

    while (isspace((unsigned char)*args)) args++;
    if (!strcasecmp(args, "on")) crafts_on = 1;
    if (!strcasecmp(args, "off")) crafts_on = 0;
    log_char(cn, LOG_SYSTEM, 0, "Crafts are %s in area %d. Change with /crafts on or off.", crafts_on ? "on" : "off", areaID);
    for (nr = 1; nr < MAXPLAYER; nr++)
        if (player[nr] && player[nr]->state == ST_NORMAL && player[nr]->cn) craft_send(player[nr]->cn);
}

void craft_tick(int nr) {
    struct craft_record *r;
    struct craft_ppd *ppd;
    struct session *s;
    char want[100];
    int cn;

    if (!crafts_on || (ticker + nr) % 6 || !player[nr] || !(cn = player[nr]->cn) || !(s = session_of(cn))) return;

    r = craft_of(cn);
    if ((ppd = set_data(cn, DRD_CRAFT_PPD, sizeof(*ppd)))) {
        if (!s->arrived) s->arrived = !r && ppd->had && time_now - ppd->had < ARRIVE_TIME ? 1 : 2;
        if (r) ppd->had = time_now;
        else if (s->arrived == 2) ppd->had = 0; // another one took it here
    }
    if (r) {
        s->arrived = 2;
        s->digs = s->told = 0;
        convert(cn, r);
        if (s->want[0]) {
            strcpy(want, s->want);
            s->want[0] = 0;
            run(cn, want);
        }
    } else if (s->want[0]) {
        if (s->tries < FETCH_TRIES) fetch(cn, s);
        else if (ticker - s->last >= FETCH_TICKS) {
            s->want[0] = 0;
            if (s->holder[0]) tell(cn, "Thy account's craft knowledge is with %s right now. Nothing was done or lost. Try again in a moment.", s->holder);
            else tell(cn, "Thy account's craft knowledge is not here yet. Nothing was done or lost. Try again in a moment.");
        }
    } else if (s->arrived == 1) { // his knowledge comes along, also if an idle character of his was quicker
        s->looked = ticker;
        if (s->tries < FETCH_TRIES) fetch(cn, s);
        else s->arrived = 2;
    } else if (ticker - s->looked >= LOOK_TICKS) { // the character who had it may be gone: a master should lend his mastery without typing anything
        s->looked = ticker;
        load_depot_if_free(ch[cn].ID, ch[cn].sID);
    }
    if (!r && s->digs && !s->told && s->holder[0]) {
        s->told = 1;
        log_char(cn, LOG_SYSTEM, 0, "%s is in another area with what thy account knows of the crafts. Thou digst with the same mining, %d, but thy walls do not count for the next level. Type /craft to have it here.", s->holder, s->mining);
    }
    if (!player[nr]) return;
    if (s->had != (r ? 1 : 2)) {
        s->had = r ? 1 : 2;
        craft_send(cn);
    }
    if (player[nr]) craft_send_signs(nr);
    craft_send_pack(nr);
}

// ---- materials and books in the world ----

// Used with an empty cursor: take half. With more of it on the cursor: put them together.
static void stack(int in, int cn, int material) {
    unsigned int *has = amount_of(in, material), *more;
    int in2, n;

    if (!(in2 = ch[cn].citem)) {
        if (*has < 2) {
            log_char(cn, LOG_SYSTEM, 0, "An enhancer makes things out of this. See /craft.");
            return;
        }
        if (!(in2 = create_item(material == MAT_HIDE ? "craft_hide" : "craft_part"))) return;
        n = *has / 2;
        set_amount(in2, material, n);
        set_amount(in, material, *has - n);
        ch[cn].citem = in2;
        it[in2].carried = cn;
    } else {
        if (!(more = amount_of(in2, material))) {
            log_char(cn, LOG_SYSTEM, 0, "Nothing happens.");
            return;
        }
        if (*has + *more > 1000000) {
            log_char(cn, LOG_SYSTEM, 0, "That is too much for one stack.");
            return;
        }
        n = *more;
        ch[cn].citem = 0;
        destroy_item(in2);
        set_amount(in, material, *has + n);
    }
    ch[cn].flags |= CF_ITEMS;
    log_char(cn, LOG_SYSTEM, 0, "%s", it[in].description);
}

static void read_book(int in, int cn) {
    struct craft_record *r = craft_of(cn);
    int recipe = it[in].drdata[0];

    if (!crafts_on) {
        log_char(cn, LOG_SYSTEM, 0, "Nobody can make anything of this book now.");
        return;
    }
    if (!r) {
        wait_for_record(cn, "");
        log_char(cn, LOG_SYSTEM, 0, "It takes a moment to remember what thy account knows. Try again.");
        return;
    }
    if (!craft_learn(r, recipe)) { // whoever only studied a piece learns the other tiers
        log_char(cn, LOG_SYSTEM, 0, "Thou knowest this already. Somebody else may want the book.");
        return;
    }
    changed(cn);
    dlog(cn, in, "read, learnt %s", craft_recipe_name(recipe));
    tel("craftlearn", "id=%d what=%d how=book", ch[cn].ID, recipe);
    remove_item_char(in);
    destroy_item(in);
    ch[cn].flags |= CF_ITEMS;
    log_char(cn, LOG_SYSTEM, 0, "\260c2Thou hast learnt a recipe: %s%s. See /craft.", craft_recipe_name(recipe), recipe >= CRAFT_GEAR && craft_gear[recipe - CRAFT_GEAR].tiers > 1 ? ", of every tier" : "");
    craft_send(cn);
}

void craft_driver(int in, int cn) {
    if (!cn || it[in].carried != cn || !(ch[cn].flags & CF_PLAYER)) return;

    if (it[in].ID == IID_CRAFT_HIDE) stack(in, cn, MAT_HIDE);
    else if (it[in].ID == IID_CRAFT_PART) stack(in, cn, MAT_PART);
    else if (it[in].ID == IID_CRAFT_BOOK) read_book(in, cn);
}

static int random_recipe(void) {
    int n = RANDOM(potion_recipes + craft_gears);

    return n < potion_recipes ? n : CRAFT_GEAR + n - potion_recipes;
}

void craft_drops(int cn, int co) {
    int animal, from_demon, in, slot, book;
    char *template;

    if (!crafts_on || !co || !(ch[co].flags & CF_PLAYER) || (ch[cn].flags & CF_PLAYER)) return;
    animal = craft_is_animal(ch[cn].name);
    template = animal ? "craft_hide" : "craft_part";
    from_demon = (ch[cn].flags & CF_DEMON) && kill_score(cn, co) > 0;
    if (!animal && !from_demon) return;

    if (!RANDOM(animal ? CRAFT_BOOK_ANIMAL : CRAFT_BOOK_DEMON)) book = 1;
    else if (!RANDOM(animal ? CRAFT_HIDE : CRAFT_PART)) book = 0;
    else return;

    if (book) template = "craft_book";

    // who leaves no body drops only this one thing
    if (ch[cn].flags & (CF_NOBODY | CF_ITEMDEATH)) slot = ch[cn].item[30] ? INVENTORYSIZE : 30;
    else
        for (slot = 30; slot < INVENTORYSIZE && ch[cn].item[slot]; slot++);
    if (slot == INVENTORYSIZE) return;

    if (!(in = create_item(template))) return;
    if (book) {
        it[in].drdata[0] = random_recipe();
        snprintf(it[in].description, sizeof(it[in].description), "How to make: %s.", craft_recipe_name(it[in].drdata[0]));
    }
    ch[cn].item[slot] = in;
    it[in].carried = cn;
    tel("craftdrop", "id=%d lvl=%d mob=%d what=%s", ch[co].ID, ch[co].level, ch[cn].level, template + 6);
}

void craft_dug(int cn) {
    struct session *s;
    struct craft_record *r;
    int old, co = holder_here(cn);

    if (!co) {
        if ((s = session_of(cn))) s->digs = 1;
        return;
    }
    r = craft_of(co);
    if (r->dug >= craft_walls(MINER_MOST)) return;
    old = craft_mining(r->dug);
    r->dug++;
    changed(co);
    if (craft_mining(r->dug) > old) {
        log_char(cn, LOG_SYSTEM, 0, "\260c2Thy mining is %d now. Thou findst more and tirest less.", old + 1);
        tel("craftmine", "id=%d lvl=%d mining=%d", ch[cn].ID, ch[cn].level, old + 1);
    }
}

// ---- the professors in Aston ----

int craft_teacher(int cn, int prof_nr, const char *line, char *reply, size_t size) {
    static const int craft[] = {[P_SMITH] = CRAFT_SMITH, [P_ALCHEMIST] = CRAFT_ALCHEMIST, [P_MINER] = CRAFT_NONE, [P_ENHANCER] = CRAFT_ENHANCER};
    struct craft_record *r;
    const char *word[20], *p;
    char said[100], *w;
    int n = 0, words = 0, k, price;
    size_t len;

    if (!crafts_on || prof_nr < 0 || prof_nr > P_ENHANCER) return 0;
    if (!(p = strchr(line, '"'))) return 0;
    for (p++; *p && *p != '"' && n < (int)sizeof(said) - 1; p++) said[n++] = *p;
    said[n] = 0;
    for (w = strtok(said, " "); w && words < (int)ARRAYSIZE(word); w = strtok(NULL, " ")) word[words++] = w;
    if (!words) return 0;

    if (!strcasecmp(word[0], "teach") || !strcasecmp(word[0], "help") || !strcasecmp(word[0], "repeat") || (!strcasecmp(word[0], "learn") && words == 1)) {
        if (!craft[prof_nr]) {
            snprintf(reply, size, "There is no lesson for it: whoever digs gets better at it, and all his characters with him.");
            return 1;
        }
        len = snprintf(reply, size, "I teach recipes whole, every tier, for a fee in gold. Say \260c4learn\260c0 and its name:");
        r = craft_of(cn);
        for (k = 0, n = 0; k < CRAFT_RECIPES && len < size; k++) {
            if (!craft_recipe_ok(k) || craft_recipe_craft(k) != craft[prof_nr] || (r && craft_knows_all(r, k))) continue;
            len += snprintf(reply + len, size - len, "%s %s", n++ ? "," : "", craft_recipe_name(k));
        }
        if (!n) snprintf(reply, size, "There is nothing left that I could teach thee.");
        else if (len < size) snprintf(reply + len, size - len, ".");
        return 1;
    }
    if (strcasecmp(word[0], "learn")) return 0;

    if (!craft[prof_nr]) {
        snprintf(reply, size, "I have no recipes. Go and dig.");
        return 1;
    }
    k = craft_recipe_find(word + 1, words - 1, &n);
    if (k != -1 && craft_recipe_craft(k) != craft[prof_nr] && words > 1 && craft[prof_nr] == CRAFT_ALCHEMIST && words + 1 < (int)ARRAYSIZE(word)) { // "learn dagger" from him is the potion
        for (n = words; n > 1; n--) word[n] = word[n - 1];
        word[1] = "potion";
        words++;
        k = craft_recipe_find(word + 1, words - 1, &n);
    }
    if (k == -1 || n < words - 1 || craft_recipe_craft(k) != craft[prof_nr]) {
        snprintf(reply, size, "I do not teach that. Ask me what I \260c4teach\260c0.");
        return 1;
    }
    if (!(r = craft_of(cn))) {
        wait_for_record(cn, "");
        snprintf(reply, size, "Let me look up what thou knowest. Ask me again in a moment.");
        return 1;
    }
    price = craft_recipe_price(k) * 100;
    if (craft_knows_all(r, k)) snprintf(reply, size, "Thou knowest that already.");
    else if (ch[cn].gold < (unsigned int)price) snprintf(reply, size, "My fee is %dG, and thou dost not have it.", price / 100);
    else {
        ch[cn].gold -= price;
        ch[cn].flags |= CF_ITEMS;
        econ_gold(cn, ECON_FEE, -price);
        craft_learn(r, k);
        changed(cn);
        dlog(cn, 0, "learnt %s for %dG", craft_recipe_name(k), price / 100);
        tel("craftlearn", "id=%d what=%d how=teacher", ch[cn].ID, k);
        snprintf(reply, size, "For %dG I have taught thee: %s%s.", price / 100, craft_recipe_name(k), k >= CRAFT_GEAR && craft_gear[k - CRAFT_GEAR].tiers > 1 ? ", of every tier" : "");
        craft_send(cn);
    }
    return 1;
}
