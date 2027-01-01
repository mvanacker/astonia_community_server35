# Item recovery

What a player destroyed in the last 30 days can be taken back, once every 30 days, as many items as they like in one go. It replaces a confirmation on the trash bin. Rules in `src/recoveryrule.c` (no world state, unit test `tests/unit/recoveryrule_test.c`), the rest in `src/recovery.c`.

## For the player

- `/recover`: the ten most valuable items, numbered. `/recover list` shows all.
- `/recover look 3`: the full description of number 3.
- `/recover take 1 3 5-8` or `/recover take all`: back into the backpack, and the 30 days start.

The numbers are those of the last list shown, also if something was destroyed since. Nothing comes back, and the 30 days don't start, if the backpack hasn't room for all of them, if the player lacks the gold the bin paid for them (it is returned, or destroying and recovering would make money), or if one is no longer there.

## What is kept

Everything destroyed with the trash bin (`CL_JUNK_ITEM`) or as trash while looting (`loot_picked()`), except:

- empty flasks, used potions, food, small teeth, and iron or steel gear without stats (the judgement of `loot_trash()`),
- quest items (whoever gave them gives them again, so they would exist twice), labyrinth items, and what no save keeps.

Only those two places call `recovery_store()`. Items used up, sold, dropped, decayed or taken by a quest never get there.

At most `RECOVERY_MAX` (40) items per character: when it is full, the least valuable one makes way. So hours of auto looting can't push out anything better.

## What counts as valuable

`recovery_worth()`, in silver: the item's price, plus for gear twice what its enhancements cost in orb strength (the arithmetic of `_get_complexity_cost()`, 10 silver a point) and 1 gold per level needed. One +5 comes to 750 gold, three of them to 9000, while the smith's plain gear is priced at 33 at most and the dearest plain sword at 320. An orb of one skill (docs/skillorbs.md) counts as 10,000 gold, whatever its low price says. It only orders the list and decides who makes way.

## Where it is stored, and why not in a table

In the character's data block `DRD_RECOVERY_PPD` (`struct recovery_ppd`), in the `chars` row. Backpack, purse, kept items and the time of the last recovery are written by one `update`, so an item is always in exactly one place, wherever the server stops, however slow the database is, and through every area change. With a table of its own, a crash between that write and the character's save would leave an item twice or not at all. It also belongs to one character for good, and goes when the character does. The block takes 10.7 KB, compressed on saving; items past 30 days are dropped whenever it is used.

Changing `struct item`: see docs/saves.md.

## To change

In `src/recoveryrule.h`: `RECOVERY_KEEP`, `RECOVERY_PAUSE`, `RECOVERY_PER_USE` (1 for a single item each time), `RECOVERY_MAX` (a bigger number needs no migration).

The trash bin takes anything not flagged `IF_NOJUNK`, however valuable, as long as it can be recovered: money and quest items worth more than 25 gold are still refused. Looting never destroys anything worth more than 25 gold by itself (`LOOT_MAXVALUE`); a single +1 already prices gear above that. The bin pays a third of the price but never more than 8G 35S (`JUNK_MAXPAID` in player.c). Shops pay at least three quarters, so it is never the better sale, and whoever destroyed something precious can still afford to take it back.

## Messages

`EXT_CL_RECOVERY` (6), first byte:

| Byte | Payload | Meaning |
|---|---|---|
| 0 | none | ask for the list. Answer: `EXT_SV_RECOVERY` 0 |
| 1 | id (4) each | take these back, all or none. Answers: `EXT_SV_RECOVERY` 1, then 0 |
| 2 | id (4), number (2) | describe an item. The text comes as usual with `ITEMDESC` 4000 + number (0 to 999) |

At most 8 requests a second are answered.

`EXT_SV_RECOVERY` (11), first byte, all values little-endian:

| Byte | Payload | Meaning |
|---|---|---|
| 0 | seconds until the next recovery, 0 now (4), items one recovery may take (1), count (1), then for each, most valuable first: id (4), sprite (4), seconds since it was destroyed (4), silver to return (4), worth (4), length of the name (1), name | the list |
| 1 | result (1), number of items asked for (1) | 0 done, 1 none named, 2 too soon, 3 one isn't there any more, 4 too many, 5 not enough room, 6 not enough gold, 7 not possible now. The chat says so as well |
