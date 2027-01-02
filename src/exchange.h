/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Exchanges (Astonia 4): whoever shared something since the last save is
 * saved together, in one database transaction, so a crash can neither double
 * nor lose what changed hands. See docs/saves.md, "Exchanges".
 *
 * New ways to hand something over: call exchange(cn, co) when it happened,
 * or exchange_left() and exchange_got() if an item lies about in between.
 * Nothing else is needed, saving takes care of the rest.
 */

#ifndef EXCHANGE_H
#define EXCHANGE_H

// who had something last, and in which of his saves he still has it
struct exchange_tag {
    int node, save;
};

// Players cn and co gave each other something (item, gold, anything saved).
// Does nothing if one of them is no player, or both are the same.
void exchange(int cn, int co);

// Item in leaves cn's hands and doesn't go to another player right now.
void exchange_left(int cn, int in);

// cn has item in now: joins him with whoever left it. give_char_item() and
// act_take() do this already. Call it before the item is merged or destroyed.
void exchange_got(int cn, int in);

// The same without an item number, for copies of an item (a merchant's stock)
struct exchange_tag exchange_tag(int cn);
void exchange_with(int cn, struct exchange_tag tag);

// cn changed the gold or jewels of a clan or club, or what lies in his or
// somebody's body (ct: its container). Not a player's body: does nothing.
// money, jewels: what the treasury got from him (less than 0: he took it), for
// the case that the save is refused and he goes back to the last one.
void exchange_clan(int cn, int cnr, int money, int jewels);
void exchange_club(int cn, int cnr, int money);
void exchange_body(int cn, int ct);
// The same for the stash of his account; stash_changed() does it.
void exchange_stash(int cn, int nr);
void exchange_left_body(int ct, int in);

// Things an NPC holds for player cn (the trader). They are saved as his, and
// the grave keeper brings them to him if the server goes down. deal: 0 for a
// new one. Returns its number, 0: no room. item[] is copied.
int exchange_hold(int deal, int cn, const int *item, int cnt, int tokens);
// cn got something out of it, the rest is item[]
void exchange_take(int deal, int cn, const int *item, int cnt);
// The end of both sides of a deal (0: none): what is still in them goes to
// the grave keeper, for these characters, together with what was handed out
void exchange_end(int deal1, int cID1, int deal2, int cID2);

// Things of character cID that are about to vanish somewhere else than in his
// body: the grave keeper gets them, at once. The caller destroys the items.
// Saves whoever put them down a moment ago with it, so nothing is there twice.
// Account sID gets so many payment tokens when this deal ends, in the same save.
void exchange_tokens(int deal, int sID, int tokens);
void exchange_deal_stash(int deal, int stash); // or its stash is here, and is saved with the deal
int exchange_deal_lost(int deal); // a save was refused, and nothing of it is there any more? It is over then
void exchange_grave(int cID, const int *item, int cnt);

// Save cn and everybody he shared something with. area: as in save_char(),
// for cn only. The account's stash goes with the last of its characters.
int exchange_save(int cn, int area);
// The tick of the last save of cn, or of whoever in his group has waited longer.
// A login counts as a save. group: the same number for everybody in it
int exchange_saved(int cn, int *group);
// A player's character came into the game (tick_login()). It stays in the list
// of exchange_players() until it is freed, connected or not. The list is only
// good until somebody comes or goes; returns how many there are.
void exchange_enter(int cn);
int exchange_players(const int **list);
// The same, and gift goes to his clan's armory with it (armory.c)
int exchange_save_gift(int cn, const char *gift);
void exchange_save_clan(int cnr);
void exchange_save_club(int cnr);
void exchange_save_stash(int nr);

// A player's body is about to vanish: what is in it goes to the grave keeper.
// destroy_item_container() does this.
void exchange_bury(int ct);

// The number is free for somebody else now
void exchange_forget_char(int cn);
void exchange_forget_body(int ct);
void exchange_forget_item(int in);
void exchange_forget_stash(int nr);
void exchange_last_save_stash(int nr); // it leaves with the save that is just made

// The database refused the save with these nodes ("<node> <save>,"...). Called
// by its thread; exchange_tick() takes back what the game did since.
void exchange_refused(const char *nodes);
void exchange_tick(void);

// Saves that the database couldn't do yet: pairs of node and save, late 1 or 0. Called by its thread
void exchange_late(const int *pairs, int cnt, int late);
int exchange_put_off(int cn); // his last one waits: another one would only wait behind it. It is his turn later

void exchange_shutdown(void);

#endif
