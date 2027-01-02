/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Economy telemetry (Astonia 4): how much gold comes into the game and leaves
 * it, by source and level, and which valuable items do. Call econ_gold() where
 * a purse gains or loses gold for good. Not for gold that only moves (between
 * players, into the bank, a grave or the hand). See docs/telemetry.md.
 */

#ifndef ECON_H
#define ECON_H

enum econ_source {
    ECON_LOOT, // from the bodies of monsters
    ECON_CHEST, // chests, junk piles
    ECON_QUEST, // rewards
    ECON_HEADS, // things NPCs buy again and again (swamp beast heads)
    ECON_SHOP, // sold to and bought from merchants
    ECON_MISSION, // the governor's pay for mercenaries
    ECON_SHRINE, // braveness gives, bribes take
    ECON_JUNK, // the trash bin, and what bringing things back costs
    ECON_FEE, // professors, unlearning, the gatekeeper, fines, entrance
    ECON_CLAN, // into and out of the treasury of a clan or club: moved, not made
    ECON_DECAY, // left on the ground until it was gone
    ECON_MARKET, // the market's cut of a sale
    ECON_GOD, // staff
    ECON_SOURCES
};

#define ECON_FLUSH (TICKS * 60 * 5) // how often the sums are written
#define ECON_BANDS 21 // levels 0-9, 10-19, ... 200 and above
#define ECON_BIG (1000 * 100) // silver: a single sum that gets a line of its own
#define ECON_ITEM (100 * 100) // silver: what an item must be worth to get a line

// cn got (amount > 0) or lost (amount < 0) so much silver. cn = 0: nobody's.
// Adds to a table, nothing is written until econ_flush().
void econ_gold(int cn, enum econ_source src, int amount);

// A valuable item came into the game with cn (made = 1) or left it (0).
// Call it while the item still exists. Cheap things are ignored.
void econ_item(int cn, enum econ_source src, int in, int made);

// Writes the sums and starts afresh
void econ_flush(void);

#endif
