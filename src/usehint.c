/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * What a use of an item does (Astonia 4), see usehint.h. Follows the drivers
 * in base.c, mine.c, alchemy.c, essence.c, craft.c and skillorb.c for an empty cursor.
 */

#include <string.h>

#include "server.h"
#include "drvlib.h"
#include "item_id.h"
#include "usehint.h"

static int stack(const struct item *in, int at) {
    unsigned int n;

    memcpy(&n, in->drdata + at, sizeof(n));
    return n > 1 ? USE_SPLIT : USE_ONTO; // a single one can only be put on another stack
}

int use_hint(const struct item *in, int nolimit) {
    if (!(in->flags & IF_USE) || in->content || (in->flags & IF_DEPOT)) return USE_PLAIN;
    if (!in->driver || in->driver >= 1000) return USE_NOTHING; // item_driver()

    switch (in->driver) {
    case IDR_ENCHANTITEM:
        return nolimit ? USE_ORB : USE_ONTO;
    case IDR_SKILLORB:
    case IDR_ASSEMBLE:
    case IDR_SHRIKEAMULET:
    case IDR_MINEGATEWAYKEY:
        return USE_ONTO;
    case IDR_ENHANCE: // silver and gold
        return stack(in, 1);
    case IDR_NOMADSTACK:
    case IDR_DEMONCHIP:
    case IDR_ESSENCE:
        return stack(in, 0);
    case IDR_CRAFT: // hides and demon parts; a recipe book is read
        return in->ID == IID_CRAFT_BOOK ? USE_PLAIN : stack(in, 0);
    case IDR_FLASK: // empty and not shaken: it waits for an ingredient
        return in->drdata[1] || in->drdata[2] ? USE_PLAIN : USE_ONTO;
    default:
        return USE_PLAIN;
    }
}
