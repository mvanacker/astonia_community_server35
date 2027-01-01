/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Cheap respec, see respec.h. The NPC driver (respec_driver in aston.c)
 * passes what players say to respec_unlearn().
 */

#include <ctype.h>
#include <string.h>
#include <strings.h>

#include "server.h"
#include "skill.h"
#include "tool.h"
#include "database.h"
#include "statistics.h"
#include "respec.h"
#include "econ.h"

// Fee in silver for one step of unlearning.
int respec_fee(int level) {
    return max(1, level) * RESPEC_FEE_PER_LEVEL;
}

// The value (V_...) a player means by name, or -1. Only values that can be
// raised with experience can be unlearned.
int respec_find_value(const char *name) {
    int v;

    for (v = 0; v < V_MAX; v++) {
        if (!skill[v].cost || v == V_HAND) continue; // only monsters have Hand to Hand
        if (!strcasecmp(skill[v].name, name)) return v;
    }
    return -1;
}

// Fill v with up to count values cn can unlearn, those that give back the most
// experience first (the server doesn't know what was raised last). Returns how many.
int respec_suggest(int cn, int *v, int count) {
    int n, i, found = 0, cost;

    for (n = 0; n < V_MAX; n++) {
        if (!skill[n].cost || ch[cn].value[1][n] <= skill[n].start) continue;
        cost = raise_cost(n, ch[cn].value[1][n] - 1);

        for (i = found; i > 0 && raise_cost(v[i - 1], ch[cn].value[1][v[i - 1]] - 1) < cost; i--) {
            if (i < count) v[i] = v[i - 1];
        }
        if (i < count) {
            v[i] = n;
            if (found < count) found++;
        }
    }
    return found;
}

// line is what the NPC heard, as in 'Name says: "unlearn sword"'. If it is
// an unlearn request, handle it for cn, put the NPC's answer in reply and
// return 1; else return 0.
int respec_unlearn(int cn, const char *line, char *reply, size_t size) {
    char name[80];
    const char *p = line;
    int v, n, fee, before;

    // skip 'Name says: "'
    while (isalpha((unsigned char)*p)) p++;
    while (isspace((unsigned char)*p)) p++;
    while (isalpha((unsigned char)*p)) p++;
    if (*p == ':') p++;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '"') p++;

    if (strncasecmp(p, "unlearn", 7) || isalnum((unsigned char)p[7])) return 0; // the word unlearn, not unlearned
    p += 7;
    while (isspace((unsigned char)*p)) p++;

    for (n = 0; *p && *p != '"' && n < (int)sizeof(name) - 1; p++) name[n++] = *p;
    while (n > 0 && (isspace((unsigned char)name[n - 1]) || name[n - 1] == '.' || name[n - 1] == '!')) n--;
    name[n] = 0;

    fee = respec_fee(ch[cn].level);

    if (!name[0]) {
        snprintf(reply, size, "Tell me what to unlearn, %s: say 'unlearn' and the name of a skill or attribute, such as 'unlearn sword'. I will lower it by one and give back all the experience that step cost, for %dG %dS.", ch[cn].name, fee / 100, fee % 100);
        return 1;
    }
    if ((v = respec_find_value(name)) == -1) {
        snprintf(reply, size, "I know of no skill or attribute called %s.", name);
        return 1;
    }
    if (ch[cn].gold < fee) {
        snprintf(reply, size, "That costs %dG %dS, %s, and thou hast not enough gold.", fee / 100, fee % 100, ch[cn].name);
        return 1;
    }

    before = ch[cn].exp_used;
    if (!lower_value(cn, v)) {
        snprintf(reply, size, "Thy %s cannot go any lower, %s.", skill[v].name, ch[cn].name);
        return 1;
    }

    ch[cn].gold -= fee;
    econ_gold(cn, ECON_FEE, -fee);
    ch[cn].flags |= CF_ITEMS;
    stats_update(cn, 0, -fee);
    dlog(cn, 0, "unlearned %s for %d silver, %d exp freed", skill[v].name, fee, before - ch[cn].exp_used);

    snprintf(reply, size, "Done. Thy %s is %d now, and the %d experience it cost is thine to spend again. That will be %dG %dS.", skill[v].name, ch[cn].value[1][v], before - ch[cn].exp_used, fee / 100, fee % 100);
    return 1;
}
