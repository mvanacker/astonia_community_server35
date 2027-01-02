/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 */

// What a single character keeps (DRD_CHARDEPOT_PPD). The account's depot and
// bank were kept the same way until they became the stash (stash.h): the
// table depot may still hold some, so the layout must not change.
#define MAXDEPOT 120

struct depot_ppd {
    unsigned int changes; // serial number, gets increased with each change to depot contents
    unsigned int lastsave; // serial number of last save
    unsigned int loaded; // depot was loaded correctly and can be used
    int gold; // gold in depot (bank account)
    int payment_tokens; // number of payment tokens the player owns (for use with trader or own account)
    int grave_items; // items the grave keeper put here since the last login, for the login message
    int dummy[10]; // free for future extensions
    struct item itm[MAXDEPOT]; // items in depot
};
void player_depot(int cn, int nr, int flag, int fast, int is_account_depot);
