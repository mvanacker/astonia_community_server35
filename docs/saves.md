# Character saves and their format version

Characters live in the `chars` table as raw memory: `chr` is a `struct character`, `item` one `struct item` per filled inventory slot (then the hand item), `ppd` the persistent player data records. Before Astonia 4, nothing said which layout a row was written with, so changing either struct would silently load old rows as garbage.

## What the server does now

- Every save writes `save_version` (the `SAVE_VERSION` in `src/save.h`) next to the blobs.
- At login `save_load_check()` (`src/save.c`):
  - refuses a row written by a newer server ("saved by a newer server version"),
  - upgrades an older row step by step through the migrations in `save.c`,
  - refuses a played character whose `chr` blob is not exactly `SAVE_CHAR_SIZE` bytes, or whose `item` blob holds fewer items than its inventory slots say.
- A refused login is logged as `load_char: cannot load <name> ... : <reason>` and the player sees "Your character's saved data cannot be read by this server version." Nothing of the row is loaded or changed.
- New characters (a flags-only `chr` blob from `create_character`) skip the size checks and migrations.
- Each area server adds the `save_version` column to an older database at startup (`alter table ... add column if not exists`, default 1). Version 1 is the original 3.5 layout, so existing rows need no conversion.

## Changing struct character or struct item

The build fails on the `_Static_assert`s in `src/save.c` as soon as either struct changes size. Then:

1. Bump `SAVE_VERSION` and set `SAVE_CHAR_SIZE` / `SAVE_ITEM_SIZE` to the new sizes.
2. Add the migration from the previous version to `migrations[]` in `save.c`: it gets the old blobs and rewrites them in place (reallocate if they grow).
3. Add a test for it to `tests/unit/save_test.c` with a blob in the old layout.

Struct item is also in the `ppd` blob: `struct recovery_ppd` (src/recoveryrule.h, block `DRD_RECOVERY_PPD`) holds the items a player destroyed. The migration must convert those too; a second `_Static_assert`, in `src/recoveryrule.c`, stops the build until you have. `RECOVERY_FORMAT` in the block guards against reading a layout this server doesn't know: such items are left alone.

## Changing persistent player data

The `ppd` records have no size check at login: `set_data()` grows a record that is too short with zeros. Adding fields at the end is therefore safe. Moving, removing or reinterpreting fields needs a new version and a migration, written against frozen copies of the old and new layout. Pin the current struct to the newest copy with a `_Static_assert`, as `struct military_ppd` does.

| Version | Change |
|---|---|
| 1 | the 3.5 layout |
| 2 | `struct military_ppd`: one mission with a count instead of seven daily offers. Points stay, a running mission goes on with the demons slain or the silver found so far |
| 3 | weapons get the values and skill requirements of Astonia 3 (`weaponrule_convert()` in `src/weaponrule.c`): the inventory, the character's depot and the list of destroyed items |
| 4 | items can be bound to an account (`bond_account`, `armory` and `loan`, three of the four spare numbers of `struct item`, and `IF_BONDACCOUNT`; docs/binding.md, docs/armory.md). Everything saved before comes out unbound: the inventory, the character's depot and the list of destroyed items |
| 5 | earrings take the place of capes (`earrings_convert()` in `src/earrings.c`, docs/earrings.md): name, description and picture of every cape in the inventory, the character's depot and the list of destroyed items. Nothing else of an item changes, and each stays where it is |

The class picks (`docs/classes.md`) needed no new version: `struct classpick_ppd` (src/classpick.h) is a new block with a version of its own, and Whirlwind, Charge and Battle Standard use values 41 to 43, which every save has and which were always 0.

What random dungeons have paid (`docs/random-dungeons.md`) needed none: `struct dungeon_ppd` (src/dungeon.h) is a new block, and the level reached stays in 3.5's `struct shrine_ppd`, a byte, so the levels end at 250. The block grew by 16 bytes at its end for the levels from 128 on; a shorter one from before is filled up with zeros. An older server keeps the block and ignores it.

The luck with rare drops (`docs/fair-randomness.md`) needed no new version either: `struct rareluck_ppd` (src/rareluck.h) is a new block. A character without it, or with one too short, starts its tracks anywhere, as a new one does (the one for orbs of one skill halfway). An older server keeps the block and ignores it.

`SAVE_ITEM_VERSION` is the oldest version whose `struct item` equals today's. Items kept in the `graves` table carry the version they were written with and are delivered if it is not older than that.

A character saved by a newer version cannot log in on an older server, so going back to an older server after an update with a new version needs the database backup from before it.

## Same size, other meaning

A change that keeps the size but moves or reinterprets fields does not trip the assert: bump the version and write a migration for it anyway.

What an account knows of the crafts is in tables of its own, `craft_account` and `craft_recipe` (docs/crafts.md, "Data"). Nobody holds them, only changes are written, in the same transaction as the character who made them.

Every tab of the account's depot has the version it was written with (`save_version` in `stash_tab`, docs/stash.md) and is converted when it is read (`convert_old_item()` in `src/database.c`): a migration that changes items has to be added there too. A tab older than `SAVE_ITEM_VERSION` or newer than this server is not opened. Items in the `graves` table are converted on delivery, capes in the clan armory whenever one is read.

Hand to Hand went without a new version as well (docs/no-hand-to-hand.md): `forget_hands()` gives back the experience at every login that finds some, `weaponrule_handless()` turns the gloves into daggers in `update_fix_item()`, and both find nothing the second time.

Item IDs are the same kind of change. Two key parts once had the ID of another quest's item (Homden's ring and the palace chest's key parts, the dictionary and the first part of the golems' key), so one NPC could take the other's item. The key parts have IDs of their own now. `update_fix_item()` (`src/tool.c`) tells the old ones by their driver and gives them the new ID: when a character loads, and when something is taken out of a depot. It can run as often as it likes. An ID must never be used twice; `tests/unit/item_ids_test.py` checks `src/item_id.h`.

Names of items are saved with them too. The keys were renamed in 2027 ("Skel-Key-1" became "Skeleton Crypt Key 1"); `keyname_convert()` (`src/keyname.h`, called from `update_fix_item()`) gives a key from an old save its new name by its ID and old name. Nothing in the code may compare an item's name: quests, doors and chests go by the ID. The client does pick the picture of a key by its name and description, so a renamed or new key belongs into its list too (`tools/art/key_list.py` there).

## Exchanges: who is saved together

Characters, the stashes of accounts (depot and bank, docs/stash.md), clans, clubs, bodies and what is at the market are saved at different times. When something goes from one to the other and the area crashes after only one of them was saved, it would be there twice or not at all. So whoever shared something since the last save is saved together, in one database transaction (`src/exchange.c`).

**For a new feature: call `exchange(cn, co)` when two players gave each other something.** That is all. It may be called too often (a loop costs nothing), does nothing for NPCs, and doesn't save at once: it links the two, and the next save of either writes both and takes the link apart. Links add up: A with B and B with C makes all three one save.

| Call | When |
|---|---|
| `exchange(cn, co)` | from player to player: items, gold, anything in the save. The trade window calls it once for a whole trade (docs/trade.md) |
| `exchange_left(cn, in)`, `exchange_got(cn, in)` | the item lies somewhere in between, or an NPC passes it on. `give_char_item()` and taking from the ground or a body already call the second one |
| `exchange_clan(cn, cnr, money, jewels)`, `exchange_club(cn, cnr, money)` | gold or jewels into or out of the treasury, and how much. `clan_money_change()`, `add_jewel()` and `del_jewel()` do it |
| `stash_changed(st, tab, cn)` | something in the stash of his account changed. Links him to it with `exchange_stash()` |
| `exchange_save_gift(cn, gift)` | something goes from him into a table of its own: he is saved with it at once. Only the clan armory (`src/armory.c`) does this |
| `exchange_save_market(cn, step, steps)` | the same for the market (`src/market.c`): the steps move goods and gold between him and the tables `market_offer` and `pickup` in the transaction that saves him. If that save waits, they wait with it, and if it is refused they never happened (docs/marketplace.md, "Never twice, never lost"). `pickup` is there for whatever else will bring players things |

Change both sides first, in the same tick, then nothing can come between. An item in a new place needs a look at how that place is saved: if a loot roll holds items back from everybody, leave them in the monster's body until they are given.

How it is written:

- `save_char()`, `db_update_clan()` and `db_update_club()` all save the whole group. Backups, logouts, area changes and the shutdown need nothing of their own.
- A group is one entry in the database thread's queue (`DT_SAVE`): `start transaction`, a check that every character and depot row still belongs to this area and mirror (locked until the end), the writes, `commit`. If one row isn't ours, nothing of the group is written, the log says `save refused`, and everybody involved goes back to his last save (below). The telemetry has each as `saverefused`, and the smoke test fails if there is one.
- A lost connection or a deadlock, also one that comes with the rows of a locking select, repeats the whole transaction, not the last query. The table `last_save` tells whether a commit whose answer was lost had worked.
- All tables of a save must be InnoDB. Each area server checks at start and converts them if not.
- A player's body is written to `graves` with the player who died and with everybody who takes something out of it, under its `area`, `mirror` and `keep` number. Every body and every deal gets a `keep` of its own (`batch_number()`), which is never used again, also not after a restart: a save that waits may be written long after the next body took its place. When it decays, the rows go to the grave keeper (`area` 0). An area server that starts hands over what its last run left. Things that are cleared away elsewhere (a random dungeon that collapses) go straight to the grave keeper with `exchange_grave()`, in one transaction with whoever put them down since his last save.
- `deliver_graves()` (`src/stash.c`) moves the items from `graves` to the stash in the transaction that takes the stash.
- The text of a query is made without the connection (`db_escape()`): the database thread may be restoring it at that moment.

### When a save is refused

Then the database has nothing of it, so nothing of it may stay in the game, or an item would be there twice. Everybody in that save is treated alike, and so is everybody who got something from one of them since.

1. Every save has a list of who is in it, with his save number, and of the saves it builds on: the one before of each of them, and those others took something from. The database thread remembers the refused ones and refuses whatever builds on them (`why=earlier` in the telemetry). So no half of an exchange is written later.
2. It tells the game (`exchange_refused()`), and `exchange_tick()` takes back what happened since: the characters are sent out without being saved and are told that the last few minutes are gone and why, stashes are thrown away and read again, bodies are removed and the grave keeper gets what the database has of them, what they put on the ground, into a container or into an NPC's hand is gone, and so are a merchant's wares from them.
3. The treasury of a clan or club stays, only what these players put in or took out is corrected, with a line in the clan's log. Every movement is kept until the save it belongs to is written, however many there are (`move` in `src/exchange.c`). Its next save waits for an older one of its own that isn't through yet.

Only the check of the rows refuses a save (or one before it that was refused). Any other error is a save that waits, see below. So it should never happen: a row belongs to somebody else only if it was changed by hand or an area was started twice. Look into every line (`saverefused`).

Who goes back together can be many: everybody who bought or sold the same kind of thing at one merchant since his last save is linked, as nobody can tell whose of them it was.

One thing can get lost: Anna drops an item and is saved without it, Bert picks it up, and his save is refused. Then it is in no save, like things lying loose in a crash.

### When the database can't write

Disk full, a table that is locked, missing or broken, a value it doesn't take: everybody plays on, and the save is kept in memory and tried again after 1, 2, 4 ... and at most 30 seconds (`LATE_PAUSE`, `src/database.c`), however long it takes.

- Whatever builds on a save that waits, waits behind it. Everybody else's go on. A character whose save waits gets no regular saves on top of it, so the list stays short.
- **One save that is never written holds up others too**: everybody who shared something with that character since, from one to the next (a trade, a gift, a thing picked up, the same ware at one merchant, the same club or clan bank). They play on, but what they do isn't written either, and it is lost if the area stops.
- Whoever of them leaves can't log in before his save is through ("Please try again"), and the stash of his account stays shut for his other characters, also as long as only its release waits after a refusal (`BATCH_STASH` beside the queries says whose stash they change). So nobody ever comes back from an older save while a newer one is on its way.
- **How the operator sees it:** `SAVE FAILED: <error>, characters <numbers>, ...` in the area's log at the first failure, `SAVE WAITS` every 10 seconds as long as there is one, `SAVE ALARM` once the database has been behind for 3 minutes and every 3 minutes from then on (`LATE_ALARM`), also in the staff channel of the chat (31), and `SAVE OVER` at the end; the error's own text is in the `save:` line above. The same as `savelate` in the telemetry. What to do: fix the database (free the disk, repair the table). Don't restart the area servers before that: the saves are only in their memory.
- **The alarm comes from the game thread** (`late_alarm()`, every second), by the age of the oldest thing the database hasn't done, wherever it is: in the list of saves that wait, in the queue, or in the hands of the database thread. Anything counts, not only saves, as nobody is saved while there is something in the queue. So it also comes when that thread hangs: the database is gone, or a table is locked and a query doesn't return. Then the reason is `no answer` (`noanswer` in the telemetry), and there is no `SAVE FAILED` or `SAVE WAITS` before it. `/latesaves` answers then too and says how many are in the queue; a `giveup` is done as soon as the database answers again.
- **If one save can never be written** (the others go through, this one doesn't), a god can give it up. In the area the alarm names, `/latesaves` lists what waits there, with a number for each and behind which one it waits. `/latesaves giveup <number>` gives up that one, and then it counts as refused (above): everybody in it, and everybody who shared something with them since, is sent out to his last good save. Nothing is there twice, but their last minutes are gone. It only works for one that doesn't wait behind another. What frees the rows afterwards is a save too, so as long as the database takes nothing at all, they can't log in: repair it first.
- If the area server is shut down all the same, it goes on trying for 20 seconds (`LATE_QUIT`), then it writes `SAVE LOST` for each and stops. That is like a crash for these characters: everybody is back at his last save that worked, and nothing is there twice.

What a crash can still cost: things lying loose on the ground, if the one who dropped them was saved since (as if they had decayed), and what an NPC has in his hand between being given it and looking at it, at most a second. Everybody comes back as he was at his last save, so progress since then is gone, for a group all at once: at most 2 minutes, see "How often".

Cost on the game thread, per save, with 40 items in the backpack and 80 in the depot: 0.28 ms for one player (0.27 ms before this), 0.6 ms for two, 1.6 ms for five, 3.3 ms for ten, 6.3 ms for twenty. A tick has 41.7 ms.

`tests/unit/exchange_test.c` plays every exchange and kills the server between any two steps and any two queries; add yours to its list. The smoke test does it once with a real server.

Each body has a number of its own (`keep` in `graves`, 64 bits). The first start of an area server after the update widens the column: 42 seconds with 300,000 old rows on a small database, next to nothing with a few thousand, and only once.

### The market's steps

What is offered, paid and picked up at the market (docs/marketplace.md) is a step in the character's own save, done in its transaction, so it follows the same rule: it waits with the save, and if that is refused or given up there is no offer, no purchase, and the gold or the thing still lies at the market. Nobody is told that a step worked before its save is written (`market_trx_end()`).

## How often

Everybody in the game is saved at least every 2 minutes, connected or not, however many there are (`SAVE_INTERVAL` in `src/savepace.h`), and besides that whenever he leaves an area. 3.5 saved one player every 85 seconds, so with 40 in an area each had his turn once an hour.

- `backup_players()` (`src/player.c`) looks every tick who has waited longest. `save_due()` says when it is time: as late as possible, but so that everybody still gets his save in time. That spreads them evenly, with 200 players one every 14 ticks, also when all came at the same moment.
- At most one save a tick, with the whole group (above). For a group there is one turn, and whoever was saved with somebody else, or for another reason, goes to the end of the line.
- While the database thread has something waiting, no save is added. After a slow database those who are late come one after the other. The `saves` line of the telemetry has the longest wait (`oldest_s`).
- Whoever loses his connection is saved at once, unless he was saved in the last 5 seconds (`SAVE_FRESH`), or as soon as the database thread has time. While his character stays in the game (`LAGOUT_TIME`, 5 minutes) he keeps his place in the line.
- The line is `exchange_players()`: `tick_login()` puts a character in, `free_char()` takes it out. So nothing has to walk all characters every tick.

What it costs, measured with 40 items in every backpack, 80 in the depot and 4 KB of quests and the like (`tests/unit/exchange_test.sh bench <players> [file]`; its file played into a MariaDB 10.11 with default settings on a desktop computer):

| Players in one area | 1 | 40 | 200 |
|---|---|---|---|
| Saves an hour | 30 | 1,200 | 6,170 |
| Game thread, seconds an hour | 0.04 | 0.5 | 3.3 |
| Database thread at 3 ms a save, seconds an hour | 0.1 | 4 | 19 |
| Queries, MB an hour | 0.3 | 11 | 55 |
| Written to the disk, MB an hour | 9 | 60 to 370 | 300 to 1,900 |

A save takes 0.4 to 0.5 ms of a tick's 41.7 ms. What is written depends on how much the database can put together: about 50 KB a save when many come close to each other, 310 KB (whole pages, each written twice) when every save is flushed on its own.

## Areas that were closed

Somebody may still be saved in an area that is gone. `save_open_area()` and `save_leave_closed()` (`src/save.c`) bring those of the Long Tunnel (33) to the hut in the swamp (15: 225,61): the area in the row, the position and the rest point in the character. Nothing else of the save changes, so this needs no version. The swamp's server also frees at its start what the closed area's server would have freed after a crash: who was online there, depots in use, bodies.

## Not covered yet

- `db_rescue_char` (the admin rescue command) still checks only the blob size.
- Clan and club blobs are raw structs too and have no version.
