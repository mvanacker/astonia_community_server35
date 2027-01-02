/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The market (Astonia 4), see marketrule.h and docs/marketplace.md.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"
#include "drvlib.h"
#include "essence.h"
#include "item_id.h"
#include "marketrule.h"
#include "nolimit.h"
#include "save.h"
#include "skill.h"
#include "tool.h"

_Static_assert(SAVE_ITEM_SIZE == 252 && SAVE_ITEM_VERSION == 1, "struct item changed: convert the items in market_offer and pickup, too, and make their keys anew (docs/saves.md). Then correct this line");
_Static_assert(sizeof(struct item) == SAVE_ITEM_SIZE, "market_key() looks at the bytes of an item");

// ----- stacks -----

// Things that count their units in drdata. A new one needs a line here, or a
// stack of it is sold as one piece.
static const struct kind {
    int driver, type; // type: the first byte of drdata, 0: any
    int at; // where the number is
    int most;
    const char *one, *many; // descriptions, as the rest of the game writes them
} kinds[] = {
    {IDR_ENHANCE, 1, 1, MARKET_MAX_UNITS, "1 unit of Silver", "%s units of Silver."},
    {IDR_ENHANCE, 2, 1, MARKET_MAX_UNITS, "1 unit of Gold", "%s units of Gold."},
    {IDR_ESSENCE, 0, 0, ESSENCE_MOST, "1 Demon Essence.", "%s Demon Essences."},
    {IDR_RWWKEY, 0, 0, MARKET_MAX_UNITS, "A key from Rodney's Warped World.", "%s keys from Rodney's Warped World."},
};

static const struct kind *kind_of(const struct item *in) {
    int n;

    if (in->flags & IF_WEAR) return NULL;
    for (n = 0; n < ARRAYSIZE(kinds); n++) {
        if (in->driver == kinds[n].driver && (!kinds[n].type || in->drdata[0] == kinds[n].type)) return kinds + n;
    }
    return NULL;
}

static unsigned int number_in(const struct kind *k, const struct item *in) {
    unsigned int n;

    memcpy(&n, in->drdata + k->at, sizeof(n));
    return n;
}

int market_stacks(const struct item *in) { return kind_of(in) != NULL; }

int market_stack_most(const struct item *in) {
    const struct kind *k = kind_of(in);

    return k ? k->most : 1;
}

int market_units(const struct item *in) {
    const struct kind *k = kind_of(in);
    unsigned int n;

    if (!k) return 1;
    n = number_in(k, in);
    return n > (unsigned int)k->most ? 0 : (int)n;
}

// 1234567 as 1,234,567. Not bignumber(), which has one buffer for everybody.
static const char *commas(char *buf, size_t size, unsigned int n) {
    char tmp[16];
    int len = snprintf(tmp, sizeof(tmp), "%u", n), i, pos = 0;

    for (i = 0; i < len && pos + 2 < (int)size; i++) {
        if (i && !((len - i) % 3)) buf[pos++] = ',';
        buf[pos++] = tmp[i];
    }
    buf[pos] = 0;
    return buf;
}

void market_stack(struct item *in, const struct item *unit, int n) {
    const struct kind *k = kind_of(unit);
    char num[20];

    if (in != unit) *in = *unit;
    if (!k) return;
    memcpy(in->drdata + k->at, &n, sizeof(n));
    in->value = unit->value * (unsigned int)n;
    if (n == 1) snprintf(in->description, sizeof(in->description), "%s", k->one);
    else snprintf(in->description, sizeof(in->description), k->many, commas(num, sizeof(num), n));
    in->flags |= IF_FORCEUPDATE;
}

static void clean_text(char *text, size_t size) { // nothing behind the end, which may be left from a longer text
    size_t len = strnlen(text, size - 1);

    memset(text + len, 0, size - len);
}

void market_unit(struct item *unit, const struct item *in) {
    const struct kind *k = kind_of(in);
    unsigned int n;

    *unit = *in;
    unit->flags |= IF_USED;
    unit->flags &= ~(IF_FORCEUPDATE | IF_VOID);
    unit->x = unit->y = unit->carried = unit->contained = unit->content = 0;
    unit->expire_sn = 0;
    unit->serial = 0;
    unit->next = NULL;
    unit->armory = unit->loan = 0;
    memset(unit->dummy, 0, sizeof(unit->dummy));
    clean_text(unit->name, sizeof(unit->name));
    clean_text(unit->description, sizeof(unit->description));
    if (!k) return;

    // a pile from a chest is the same silver or gold as any other
    if (k->driver == IDR_ENHANCE) {
        memset(unit->name, 0, sizeof(unit->name));
        strcpy(unit->name, k->type == 1 ? "Silver" : "Gold");
        unit->sprite = k->type == 1 ? 51054 : 51053;
    }
    n = max(1, number_in(k, in));
    unit->value = (in->value + n / 2) / n;
    memset(unit->description, 0, sizeof(unit->description));
    market_stack(unit, unit, 1);
    unit->flags &= ~IF_FORCEUPDATE;
}

// ----- alike or not -----

int market_pooled(const struct item *in) { return !(in->flags & IF_WEAR); }

void market_key(unsigned char *key, const struct item *in) {
    struct item it1;
    const unsigned char *p = (const unsigned char *)&it1;
    unsigned long long a = 0xcbf29ce484222325ull, b = 0x9e3779b97f4a7c15ull;
    int n, m;
    size_t i;

    market_unit(&it1, in);

    // the order of the bonuses says nothing, nor does a place without one
    for (n = 0; n < MAXMOD; n++)
        if (!it1.mod_value[n]) it1.mod_index[n] = 0x7fff;
    for (n = 1; n < MAXMOD; n++) {
        for (m = n; m > 0 && (it1.mod_index[m] < it1.mod_index[m - 1] || (it1.mod_index[m] == it1.mod_index[m - 1] && it1.mod_value[m] < it1.mod_value[m - 1])); m--) {
            signed short tmp = it1.mod_index[m];

            it1.mod_index[m] = it1.mod_index[m - 1], it1.mod_index[m - 1] = tmp;
            tmp = it1.mod_value[m];
            it1.mod_value[m] = it1.mod_value[m - 1], it1.mod_value[m - 1] = tmp;
        }
    }

    // a finished potion still knows what it was made from, which nobody can see or use
    if (it1.driver == IDR_FLASK && it1.drdata[2]) {
        unsigned char size = it1.drdata[0], minutes = it1.drdata[3];

        memset(it1.drdata, 0, sizeof(it1.drdata));
        it1.drdata[0] = size, it1.drdata[2] = 1, it1.drdata[3] = minutes;
    }
    if (it1.flags & IF_WEAR) {
        it1.quality = it1.value = 0;
        it1.flags &= ~IF_NEWWORTH; // only says how merchants count
    }

    for (i = 0; i < sizeof(it1); i++) {
        a = (a ^ p[i]) * 0x100000001b3ull;
        b = (b ^ p[i]) * 0xff51afd7ed558ccdull;
        b ^= b >> 32;
    }
    a ^= a >> 29;
    memcpy(key, &a, 8);
    memcpy(key + 8, &b, 8);
}

int market_accepts(const struct item *in) {
    if (!(in->flags & IF_USED)) return MARKET_NOTHING;
    if (in->flags & IF_MONEY) return MARKET_MONEY;
    if (in->armory) return MARKET_CLAN;
    if (in->flags & IF_GIFT) return MARKET_GIFT;
    if (in->flags & IF_BONDACCOUNT) return MARKET_BOUND_ACCOUNT;
    if (in->flags & (IF_BONDTAKE | IF_BONDWEAR)) return MARKET_BOUND_CHAR;
    if (in->flags & (IF_QUEST | IF_LABITEM)) return MARKET_QUEST;
    if (!(in->flags & IF_TAKE) || (in->flags & (IF_NODEPOT | IF_NODROP | IF_NOJUNK | IF_VOID | IF_PLAYERBODY | IF_MOVEBLOCK | IF_DEPOT)) || in->content) return MARKET_SPECIAL;
    if (IDR_DONTSAVE(in->driver) || IDR_ISSPELL(in->driver) || IDR_ONECARRY(in->driver)) return MARKET_SPECIAL;
    if (in->driver == IDR_TORCH && in->drdata[0]) return MARKET_LIT;
    if (market_units(in) < 1) return MARKET_SPECIAL;
    return MARKET_OK;
}

const char *market_refusal(int code) {
    switch (code) {
    case MARKET_OK:
        return "";
    case MARKET_NOTHING:
        return "There is nothing in that place.";
    case MARKET_BOUND_ACCOUNT:
        return "It is bound to your account.";
    case MARKET_BOUND_CHAR:
        return "It is bound to one character.";
    case MARKET_CLAN:
        return "It belongs to your clan's armory.";
    case MARKET_QUEST:
        return "It is needed for a quest.";
    case MARKET_GIFT:
        return "It is a gift of Ishtar.";
    case MARKET_MONEY:
        return "That is money already.";
    case MARKET_TRADED:
        return "It is on offer in your trade. Take it back there first.";
    case MARKET_LIT:
        return "Put it out first.";
    default:
        return "The market doesn't take it.";
    }
}

int market_slots(const struct item *in) {
    int n, bits = 0;

    for (n = 0; n < 13; n++) {
        if (in->flags & (IF_WNHEAD << n)) bits |= 1 << n;
    }
    return bits;
}

int market_category(const struct item *in) {
    if (in->flags & IF_WEAR) {
        if (in->flags & (IF_WEAPON | IF_WNRHAND | IF_WNTWOHANDED)) return MARKET_WEAPONS;
        if (in->flags & (IF_WNNECK | IF_WNBELT | IF_WNEARRINGS | IF_WNLRING | IF_WNRRING)) return MARKET_JEWELRY;
        return MARKET_ARMOR;
    }
    if (in->ID == IID_ALCHEMY_INGREDIENT) return in->drdata[0] >= 0x15 && in->drdata[0] <= 0x18 ? MARKET_MATERIALS : MARKET_INGREDIENTS;
    switch (in->driver) {
    case IDR_ENHANCE:
    case IDR_ESSENCE:
        return MARKET_MATERIALS;
    case IDR_ENCHANTITEM:
    case IDR_SKILLORB:
        return MARKET_ORBS;
    case IDR_POTION:
    case IDR_SPECIAL_POTION:
    case IDR_OXYPOTION:
        return MARKET_POTIONS;
    case IDR_FLASK:
        return in->drdata[2] ? MARKET_POTIONS : MARKET_INGREDIENTS;
    case IDR_RECALL:
    case IDR_STATSCROLL:
        return MARKET_SCROLLS;
    }
    return MARKET_OTHER;
}

static void line(struct market_line *l, int *cnt, int type, const char *format, ...) __attribute__((format(printf, 4, 5)));
static void line(struct market_line *l, int *cnt, int type, const char *format, ...) {
    va_list args;

    if (*cnt == MARKET_LINES) return;
    l += (*cnt)++;
    l->type = type;
    va_start(args, format);
    vsnprintf(l->text, sizeof(l->text), format, args);
    va_end(args);
}

int market_lines(struct market_line *l, const struct item *in) {
    int n, v, s, e, cnt = 0;
    char a[20], b[20];

    for (n = 0; n < MAXMOD; n++) {
        if (!(v = in->mod_value[n]) || (s = in->mod_index[n]) < 0 || s >= V_MAX) continue;
        if (s == V_ARMOR || s == V_WEAPON) {
            line(l, &cnt, 1, "%s %+.2f", skill[s].name, v / 20.0);
            continue;
        }
        // worn gear gives less, silver and gold give more: as look_item() tells it
        e = v;
        if (in->complexity > 0 && s != V_LIGHT && s != V_SPEED && s != V_DEMON && s != V_COLD && s != V_OFFENSE && s != V_DEFENSE) e = (int)round(v * ((double)in->quality / item_full(in)));
        if (e != v) line(l, &cnt, 1, "%s %+d (base %+d)", skill[s].name, e, v);
        else line(l, &cnt, 1, "%s %+d", skill[s].name, v);
    }
    if (in->driver == IDR_POTION) {
        if (in->drdata[1]) line(l, &cnt, 1, "%d hitpoints", in->drdata[1]);
        if (in->drdata[2]) line(l, &cnt, 1, "%d mana", in->drdata[2]);
        if (in->drdata[3]) line(l, &cnt, 1, "%d endurance", in->drdata[3]);
    }
    if (in->driver == IDR_FLASK && in->drdata[2]) line(l, &cnt, 3, "Lasts %d minutes", in->drdata[3]);
    if (in->driver == IDR_FLASK && !in->drdata[2] && in->drdata[1]) { // what it will be is the buyer's guess, what is in it is not
        static const char *const ingredient[] = {"Adygalah", "Bhalkisa", "Chrysado", "Domari", "Elithah", "Firuba", "Ghethiye", "Akond", "Barun", "Chylmoth", "Dizul", "Edyak", "Forud", "Ghestroz", "Hangot", "Ivnan", "Azmey", "Beelough", "Ciuba", "Dyelshi", "Fiery Stone", "Icy Stone", "Earth Stone", "Hell Stone"}; // zones/generic/alchemy.itm
        char text[sizeof(l->text)] = "";
        int len = 0;

        line(l, &cnt, 3, "%d of %d ingredients", in->drdata[1], in->drdata[0] * 3);
        for (n = 1; n <= ARRAYSIZE(ingredient); n++) {
            if (!in->drdata[10 + n]) continue;
            snprintf(b, sizeof(b), in->drdata[10 + n] > 1 ? "%d " : "", in->drdata[10 + n]);
            if (len + strlen(b) + strlen(ingredient[n - 1]) + 3 > sizeof(text)) {
                line(l, &cnt, 3, "%s", text);
                len = 0;
            }
            len += snprintf(text + len, sizeof(text) - len, "%s%s%s", len ? ", " : "", b, ingredient[n - 1]);
        }
        if (len) line(l, &cnt, 3, "%s", text);
    }
    if (in->driver == IDR_RECALL) line(l, &cnt, 2, "Up to level %d", in->drdata[0]);

    for (n = 0; n < MAXMOD; n++) {
        if ((v = in->mod_value[n]) && (s = -in->mod_index[n]) > 0 && s < V_MAX) line(l, &cnt, 2, "Needs %s %d", skill[s].name, v);
    }
    if (in->min_level) line(l, &cnt, 2, "Needs level %d", in->min_level);
    if (in->max_level) line(l, &cnt, 2, "Only up to level %d", in->max_level);
    if (in->needs_class & 1) line(l, &cnt, 2, "Only for warriors");
    if (in->needs_class & 2) line(l, &cnt, 2, "Only for mages");
    if (in->needs_class & 4) line(l, &cnt, 2, "Only for Seyan'Du");
    if (in->needs_class & 8) line(l, &cnt, 2, "Only for arches");

    if (in->driver == IDR_DECAYITEM) {
        unsigned short used, all;

        memcpy(&used, in->drdata + 3, sizeof(used));
        memcpy(&all, in->drdata + 5, sizeof(all));
        line(l, &cnt, 3, "%d%% of its time is used up", all ? 100 * used / all : 0);
    }
    if (in->driver == IDR_TORCH && in->drdata[2]) line(l, &cnt, 3, "%d%% burnt", 100 * in->drdata[1] / in->drdata[2]);
    if (in->complexity && nolimit_on) { // as look_item() has it, but for an orb that was good before: it has less complexity
        if (in->driver != IDR_ENCHANTITEM && in->ID != IID_ALCHEMY_INGREDIENT) line(l, &cnt, 3, "Condition %.0f%%", min(120.0, 100.0 * in->quality / item_full(in)));
        else {
            line(l, &cnt, 1, "Strength %s", commas(a, sizeof(a), in->quality));
            if (in->complexity != in->quality) line(l, &cnt, 3, "From before, complexity %s", commas(b, sizeof(b), in->complexity));
        }
    } else if (in->complexity) {
        if (in->driver == IDR_ENCHANTITEM && in->quality == in->complexity) line(l, &cnt, 1, "Strength %s", commas(a, sizeof(a), in->quality));
        else line(l, &cnt, 3, "Magic strength %s of %s", commas(a, sizeof(a), in->quality), commas(b, sizeof(b), in->complexity));
    }
    if (in->flags & IF_NOENHANCE) line(l, &cnt, 3, "Can't be enhanced");
    if (in->ID == IID_HARDKILL) line(l, &cnt, 3, "Holy weapon, level %d", in->drdata[37]);
    if (!(in->flags & IF_WEAR) && !kind_of(in) && in->description[0]) line(l, &cnt, 3, "%.80s", in->description);

    return cnt;
}

// ----- prices -----

long long market_cut(long long gross) { return gross * MARKET_CUT / 100; }

int market_fill(const struct market_offer *offer, int cnt, int want, int *take, long long *total) {
    int n, got = 0;

    *total = 0;
    for (n = 0; n < cnt; n++) {
        take[n] = min(want - got, offer[n].amount);
        got += take[n];
        *total += (long long)take[n] * offer[n].price;
    }
    return got;
}

int market_real_amount(int merchant_value) {
    if (merchant_value < 1) return 2;
    return max(2, (MARKET_REAL_SILVER + merchant_value - 1) / merchant_value);
}

static int by_price(const void *a, const void *b) {
    unsigned int pa = ((const struct market_sale *)a)->price, pb = ((const struct market_sale *)b)->price;

    return pa < pb ? -1 : pa > pb;
}

int market_merchants(int value) { return value < 1 ? 0 : (int)(value * 95ll / 100); } // buyprice() in store.c

static int by_amount(const void *a, const void *b) { // the most first
    double x = *(const double *)a, y = *(const double *)b;

    return x > y ? -1 : x < y;
}

// How much one buyer can count, so that nobody is more than a fifth of all
// that counts. With only four of them all count the same.
static double most_of_one(double *bought, int buyers) {
    double rest = 0;
    int n;

    qsort(bought, buyers, sizeof(*bought), by_amount);
    for (n = 0; n < buyers; n++) rest += bought[n];
    for (n = 0; n < min(buyers, 5); n++) {
        if (bought[n] <= rest / (5 - n)) return rest / (5 - n);
        rest -= bought[n];
    }
    return buyers ? bought[buyers - 1] : 0;
}

unsigned int market_suggest(const struct market_sale *sale, int sales, int merchant_value) {
    static __thread struct market_sale s[MARKET_SALES];
    static __thread double by_buyer[MARKET_SALES], weight[MARKET_SALES];
    double sum = 0, half = 0, most;
    int n, m, buyers = 0, sellers = 0;

    sales = min(sales, MARKET_SALES);
    if (sales < 1) return 0;
    memcpy(s, sale, sizeof(*s) * sales);
    qsort(s, sales, sizeof(*s), by_price);

    for (n = 0; n < sales; n++) {
        double bought = 0;

        sellers |= s[n].seller[0] != s[0].seller[0] || s[n].seller[1] != s[0].seller[0];
        for (m = 0; m < n && s[m].buyer != s[n].buyer; m++);
        if (m < n) continue;
        for (; m < sales; m++)
            if (s[m].buyer == s[n].buyer) bought += s[m].amount;
        by_buyer[buyers++] = bought;
    }
    if (buyers < MARKET_BUYERS || !sellers) return 0;
    most = most_of_one(by_buyer, buyers);

    for (n = 0; n < sales; n++) {
        double bought = 0;

        for (m = 0; m < sales; m++)
            if (s[m].buyer == s[n].buyer) bought += s[m].amount;
        sum += weight[n] = bought > most ? s[n].amount * most / bought : s[n].amount;
    }
    if (sum + 1e-6 < market_real_amount(merchant_value)) return 0;
    for (n = 0; n < sales - 1; n++)
        if ((half += weight[n]) * 2 >= sum - 1e-6) break;

    return s[n].price < (unsigned int)market_merchants(merchant_value) ? 0 : s[n].price;
}
