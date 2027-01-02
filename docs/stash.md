# The stash: depot and bank of an account

All characters of an account share one depot and one bank account, and all of them can use it at the same moment, in the same area or in different ones. `src/stash.c` keeps it, `src/stashrule.c` has the rules without database and game.

## What players have

- 4 tabs of 60 places (`STASH_FREE`, `STASH_SIZE` in `src/stashrule.h`, the only place these numbers are in). Bought tabs come on top, up to 40 tabs in all (`STASH_TABS`).
- A tab can have a name of up to 20 characters and one of 12 colours. The client owns the palette, the server only keeps a number.
- The bank's gold is the same gold the bankers and the depot window show. A pile of gold put into the depot goes to the bank.
- If an account has fewer tabs than it has things in (a purchase was undone), the tabs beyond stay in sight while something is in them. Taking out works, putting in doesn't.
- Refused: items with `IF_NODEPOT`, quest items and items bound to one character. Items bound to the account are fine (docs/binding.md). What is on offer in a trade stays in the backpack until it is taken back (docs/trade.md).
- `/depotsort` sorts every tab, `/depotsort 2` only the second. Nothing moves from one tab to another.
- What the grave keeper brings goes into the first empty place, the first tabs first (older clients see only two), and his message names the tabs. If there is none, the rest waits for the next login.

The depot of one character (the other kind of chest) and the clan's are not part of this and work as before.

## Who has it

Every area is a process of its own. The row of the account in the table `depot` says which one holds the stash (`area` and `mirror`, -1: nobody).

1. The first character who needs it makes his area take it. It is not loaded at login, so walking through areas costs nothing. Everybody of the account in that area uses the same copy in memory. The game runs in one thread, so two clicks at the same moment are two clicks one after the other: the second finds the place empty.
2. Somebody of the account needs it in another area: that area sees in the row who has it, asks (`STASH_CHAT_RELEASE` through the chat server) and tries again every 3 ticks. The holder writes the stash and gives the row free in one transaction, then the other one takes it. This usually takes a few ticks. After 5 seconds (`GIVE_UP`) the player is told to try again.
3. Nobody has the depot open and nobody used it for 30 seconds: it is given free. The last character of the account who leaves the area takes the same step in the save he leaves with.

So an item is in one place in the database at every moment, and only one process can move it.

**Crashes.** Whoever changed something in the stash is linked with it (docs/saves.md, "Exchanges"): the next save of either writes both in one transaction. If the area dies before that, both are as they were. The row stays taken until the area starts again and sweeps, like its characters. `/rescue` of the staff frees it too, but only if the area it frees the character from is the one that has the stash.

**A save that is refused.** Every save checks that the row still belongs to this area. If it doesn't (somebody changed the database by hand), nothing of the save is written, and everybody who was in it or got something from it goes back to his last save, also players of other accounts (docs/saves.md, "When a save is refused"). The stash is read again.

## Using it in the code

```
struct stash *st = stash_get(cn);      // NULL: not here, but asked for now
if (!st && stash_coming(cn)) return;   // ask again in the next tick
```

`stash_when(cn, fn, data, len)` calls back instead, for commands. `stash_peek()` doesn't ask for it, for greetings and staff commands. After a change call `stash_changed(st, tab, cn)`, or it isn't saved; `tab` -1 is for gold, tokens and the like. For gold use `stash_gold()` and `stash_pay()`, which do that and the telemetry.

Never keep the pointer: after the tick the stash may be gone.

`stash_give_tokens(sID, n, deal)` is for tokens an NPC held. They are written in the save that ends the deal, together with the items: into the stash if it is here, else into the column `owed`, and whoever takes the stash next finds them. Before, payment tokens of a trade were lost if the one who should get them had left.

## Tables

| Table | |
|---|---|
| `depot` | one row per account: `area mirror` (who has it), `version`, `gold` and `tokens`, `graves` (things the grave keeper brought that nobody was told about), `bought` (tabs), `owed` (tokens on the way). `data` is 3.5's blob, NULL once it is moved |
| `held_tokens` | payment tokens the trader holds, until the trade is over (docs/saves.md) |
| `stash_tab` | one row per tab that was ever used: `name color items`, and the `save_version` of its items |
| `depot_old` | a copy of every blob that was moved, with the time. Nothing reads it. It can be dropped when nobody misses anything |

Each area server adds missing columns and tables at its start.

`bought` is written by `/stashtabs` only, never by a save, so a website can write it too: `insert into depot (ID,area,mirror,cID,version,bought) values (<account>,-1,-1,-1,2,<n>) on duplicate key update bought=bought+<n>`. An area that holds the stash sees it when it reads it the next time, after at most 30 seconds without use; `/stashtabs` makes it read at once.

## Version and migration

`STASH_VERSION` is 2. Version 1 is 3.5's blob with 120 places. The first time an account uses its stash, everything is moved in the transaction that takes it: places 0 to 59 are the first tab, 60 to 119 the second, each in its place, with gold and tokens. Then the copy goes to `depot_old` and `data` becomes NULL. A blob that can't be read stays as it is and the stash stays closed (the log says so).

If an older server was started in between and wrote a new blob, it is moved as well, into empty places. An older server does not see what is in `stash_tab`, so go back only with the backup.

A new version: raise `STASH_VERSION`, add the step to `load_stash()`, and a test to `tests/unit/stashrule_test.c`. A server does not open a stash with a newer version than its own.

Items lie in a tab as they were put in. What has to become something else, such as 3.5's stones (docs/skill-limit.md), is converted in one place when it is taken out, whatever the tab, the window or the way (`lift()` in `src/stash.c`, `update_fix_item()`).

## Staff

`/stashtabs <character>` shows how many tabs the account has bought, `/stashtabs <character> <n>` sets it. For gods, also when nobody of the account is online.

## Messages

Numbers are little endian. Texts are a length byte and then the bytes.

A client that has a window for the stash says so once after each login and area change with `EXT_CL_STASH` `0`. From then on it gets `EXT_SV_STASH` while a depot of the account is open, and the old container messages are empty for it. Without that the old window works as before and shows the first two tabs as its 120 places.

**`EXT_CL_STASH` (18)**

| Byte 0 | Then | |
|---|---|---|
| 0 knows | | the client has the window |
| 1 cursor | `tab u8, place u8, nr u32` | take, drop or swap with the cursor |
| 2 take | `tab u8, place u8, nr u32` | into the backpack |
| 3 put | `pos u8, tab u8, place u8` | from position `pos` (30 and up) of the inventory. `tab` and `place` 255: the first empty one |
| 4 tab | `tab u8, colour u8, name` (the rest, without length) | name and colour |
| 5 deposit | `silver u32` | |
| 6 withdraw | `silver u32` | |
| 7 look | `tab u8, place u8, nr u32, answer u16` | the text comes as item description number 8000 + `answer` (0 to 999) |
| 8 sort | `tab u8` | |
| 9 close | | |

`nr` is the number the client saw in this place, 0 for an empty one. If something else is there by now nothing happens, and the client is told what is. So a click meant for one item never moves another.

**`EXT_SV_STASH` (23)**

| Byte 0 | Then |
|---|---|
| 1 head | `state u8, places u8, usable u8, most u8, silver u32, count u8`, then for each tab `flags u8` (1: things can be put in), `colour u8, used u8, name` |
| 2 items | `tab u8, count u8`, then for each place that changed `place u8, nr u32`, and if `nr` isn't 0 `sprite u32, name, description` |
| 3 text | why something didn't work (the rest, without length) |

`state`: 0 closed (nothing follows, forget everything), 1 on its way, 2 here, 3 another character of the account uses it in another area, 4 can't be had right now, it is tried again. In the states 1, 3 and 4 the rest is what it was when it was here last. In state 3 the next thing the player does in the window fetches it back.

After the window opens all tabs are sent, a few per tick, so the client can search all of them. Later only what changed.

## Tests

- `tests/unit/stashrule_test.c`: rules, and 3.5's depot moved.
- `tests/unit/exchange_test.c`: the stash between two areas, two characters of one account at one place, the old depot, the grave keeper, a refused save, old stones out of two tabs, each with the server killed between any two steps and any two queries. Nothing may be there twice or be gone.
- The smoke test (`stash` in `tests/smoke/smoke_test.py`) with a real server and real characters.
