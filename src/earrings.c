/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Earrings, see earrings.h.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"
#include "item_id.h"
#include "tool.h"
#include "earrings.h"

// 3.5's capes that aren't enchanted: their description there and in zones/ now
static const struct {
    int sprite;
    const char *old, *now;
} plain[] = {
    {50124, "A brown cape.", "A pair of brass earrings."},
    {50125, "A blue cape.", "A pair of copper earrings."},
    {10432, "A black cape", "Gold earrings with black pearls"},
    {10456, "A cape", "Gold earrings, beautiful to look at"},
    {10454, "A cape", "Gold earrings with small ivory drops"},
    {53002, "A cape made of demon wings.", "Earrings made of demon claws."},
    {53031, "A cape made of a demon's tail.", "Earrings made of a red demon's teeth."},
    {53030, "A cape made of a demon's tail.", "Earrings made of a blue demon's teeth."},
};

#define PLAIN_CAPE "A plain Cape." // what set_item_name() made of a cape without stats

static const int cape_sprite[] = {50124, 50125, 50506, 10432, 10454, 10455, 10456, 53002, 53030, 53031};

static int letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// Finds the word cape or cloak, whatever its case
static char *find_word(char *text, int *len) {
    static const char *const word[] = {"cape", "cloak"};
    char *p;
    int n;

    for (p = text; *p; p++) {
        if (p > text && letter(p[-1])) continue;
        for (n = 0; n < ARRAYSIZE(word); n++) {
            *len = strlen(word[n]);
            if (!strncasecmp(p, word[n], *len) && !letter(p[*len])) return p;
        }
    }
    return NULL;
}

// "Weak Cape of Parry." becomes "Weak Earrings of Parry.", "A Cape of Weak
// Parry." becomes "Earrings of Weak Parry."
static int reword(char *text, int size) {
    char buf[256], *p, *start;
    int len, changed = 0;

    text[size - 1] = 0;
    while ((p = find_word(text, &len))) {
        start = p;
        if (p - text >= 2 && p[-1] == ' ' && (p[-2] == 'A' || p[-2] == 'a') && (p - text == 2 || !letter(p[-3]))) start = p - 2;
        snprintf(buf, sizeof(buf), "%.*s%sarrings%s", (int)(start - text), text, start == text || (*p >= 'A' && *p <= 'Z') ? "E" : "e", p + len);
        len = min(size - 1, (int)strlen(buf)); // a text that gets too long is cut
        memcpy(text, buf, len);
        text[len] = 0;
        changed = 1;
    }
    return changed;
}

int earrings_convert(struct item *in) {
    int n, old = 0, changed = 0;

    if (!(in->flags & IF_WNEARRINGS)) return 0;

    if (in->ID == IID_STAFF_SMUGGLECAPE) {
        in->flags &= ~IF_WNEARRINGS;
        return 1;
    }

    for (n = 0; n < ARRAYSIZE(cape_sprite); n++)
        if (in->sprite == cape_sprite[n]) old = 1;

    for (n = 0; n < ARRAYSIZE(plain); n++) {
        if (in->sprite != plain[n].sprite || strcmp(in->description, plain[n].old)) continue;
        snprintf(in->description, sizeof(in->description), "%s", plain[n].now);
        break;
    }
    if (!strcmp(in->description, PLAIN_CAPE)) snprintf(in->description, sizeof(in->description), "Plain Earrings.");
    if (reword(in->name, sizeof(in->name))) changed = 1;
    if (reword(in->description, sizeof(in->description))) changed = 1;
    if (!old && !changed) return 0;

    in->sprite = EARRINGS_SPRITE;
    return 1;
}
