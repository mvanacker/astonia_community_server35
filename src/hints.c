/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * The hints for newcomers, see hints.h.
 *
 * The place in the table is the priority, and the id is what a character
 * remembers: never change or reuse an id, give a new hint the next one.
 */

#include "hints.h"

const struct hint hint[] = {
    // clang-format off
    {0, HN_LOGIN, 0, 1, 2, "#Welcome to Astonia 4, %s.$Click the ground to walk and a person to talk. James is close by and has work for you.$/hints off ends these hints, /hints on brings them back."},
    {1, HN_PAIR, 0, 1, HINT_LEVEL_PAIR, "#Two of them, and two at once are more than twice the trouble. Let one see you, step back around a corner and fight him there. Or stand in a doorway, where only one can reach you."},
    {2, HN_DARK_HAND, 0, 1, 0, "#It is dark here. Press I for the inventory and right-click the torch in your hand to light it."},
    {3, HN_DARK_BAG, 0, 1, 0, "#It is dark here, and you carry a torch. Press I for the inventory, click the torch, click the place for your left hand, then right-click it there to light it."},
    {4, HN_DARK_GIVEN, 0, 1, 0, "#In the dark without a torch? Here is one, in your left hand. Press I for the inventory and right-click it to light it. The merchants have more."},
    {5, HN_KILL, 0, 1, 0, "#Your enemy is down. Click the body to see what is in it, then click what you want to keep."},
    {28, HN_GIVE, 0, 1, 0, "#You have what she asked for. Click her to talk, then choose to hand it over."},
    {6, HN_IDLE, 0, 1, 2, "#An exclamation mark over somebody's head means work for you. Click him to hear what it is."},
    {7, HN_QUEST, 0, 1, 0, "#Your quests stand below the small map, with what to do now. Click one to see the place on the large map. Click Line off there, and dots on the ground lead you to it."},
    {8, HN_WARCRY, HINT_FIGHTER, 1, 0, "#Out here things may turn on you. Click an enemy to attack him, and press E for your Warcry: it slows all who stand around you."},
    {9, HN_BLESS, HINT_MAGE, 1, 0, "#Out here things may turn on you. Before a fight hold SHIFT and press R for Bless, then E for Magic Shield. It takes the blows until it is used up."},
    {10, HN_FLASH, HINT_MAGE, 1, 0, "#Lightning is your weapon. Press R for a Flash when enemies are close, and E to throw a ball at one who is still far off."},
    {11, HN_WOODS, 0, 1, 0, "#Your skills are on Q, E, R and F, with more places while you hold SHIFT, ALT or both. Click a place on the bar at the bottom to put another skill there."},
    {12, HN_SHOP, 0, 1, 0, "#In a shop a click buys. To sell, right-click your own things. Point at something to see what it is and what it costs."},
    {13, HN_CHEST, 0, 1, 0, "#That chest may hold what you are looking for. Click it to open it. If it is locked, somebody in this place had the key: search the bodies."},
    {14, HN_HOLDS, 0, 1, 0, "#You still hold something on the pointer. Press I and click a free place in the backpack to keep it, or click the ground to drop it."},
    {15, HN_RAISE, 0, 1, 0, "#You have experience to spend, and only what you spend makes you stronger. Press C and click the + beside a skill."},
    {16, HN_ASTON, 0, 8, 0, "#A rider came from Aston with word for strong arms. Logain in the tavern of Cameron knows more."},
    {17, HN_REDO, 0, 1, 0, "#If a quest is still too hard, do an old one again for some experience. Press L for the quest log and click Do again beside it."},
    {18, HN_POTION, 0, 1, 0, "#Keep an eye on the red orb: it is your life. When it runs low press 1, 2, 3 or 4, and you drink the first potion in that column of your backpack."},
    {19, HN_QUIET, 0, 1, 0, "#In the inventory a click picks up and a right click uses or wears. Out in the world a right click only looks, and never does any harm."},
    {20, HN_QUIET, HINT_FIGHTER, 2, 0, "#A fighter does best when his weapon skill, Attack and Parry grow together. Then come Immunity, against spells, and Tactics."},
    {21, HN_QUIET, HINT_MAGE, 2, 0, "#A mage does best with Lightning, Magic Shield and Immunity. Raise Dagger or Staff a little too, and he is hit less often."},
    {22, HN_QUIET, 0, 2, 0, "#Press ENTER, say something, and press ENTER again: those around you hear it. To speak with the whole world type /join 2 once, then /c2 before your words."},
    {23, HN_QUIET, 0, 5, 0, "#Want to buy or sell? The Market Keeper, in a small house on the eastern side of Cameron, knows what players everywhere offer. What you earn waits with him."},
    {24, HN_QUIET, 0, HINT_LEVEL_TRADE, 0, "#Jeremy in Aston sells the Orb of Enhancement. Take a piece of gear with a bonus on the pointer and right-click the orb: every bonus on it grows by one."},
    {25, HN_QUIET, 0, HINT_LEVEL_TRADE, 0, "#Stairs in Aston lead down to the Pentagrams. Touch one and demons come. When enough of them are lit, all who helped gain experience."},
    {26, HN_QUIET, 0, HINT_LEVEL_TRADE, 0, "#The demons of the Pentagrams leave gear with bonuses, and Earth, Fire and Ice Stones. Take a stone on the pointer and right-click your orb: it grows stronger."},
    {27, HN_QUIET, 0, HINT_LEVEL_TRADE, 0, "#Gear with bonuses wears out in use. Take it on the pointer and right-click silver to mend it, or gold to make it better than it was. Both lie in the mines north of Aston."},
    // clang-format on
};
const int hints = sizeof(hint) / sizeof(hint[0]);

static int seen(const struct hints_ppd *p, int id) {
    return p->shown[id / 32] >> id % 32 & 1;
}

int hint_pick(const struct hints_ppd *p, int level, int hero, unsigned int moments) {
    int n;

    if (p->off) return -1;
    for (n = 0; n < hints; n++) {
        if (!(hint[n].moment & moments) || seen(p, hint[n].id)) continue;
        if (hint[n].hero && hint[n].hero != hero) continue;
        if (level < hint[n].from || (hint[n].to && level > hint[n].to)) continue;
        return n;
    }
    return -1;
}

void hint_mark(struct hints_ppd *p, int nr) {
    p->shown[hint[nr].id / 32] |= 1u << hint[nr].id % 32;
}
