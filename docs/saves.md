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

The class picks (`docs/classes.md`) needed no new version: `struct classpick_ppd` (src/classpick.h) is a new block with a version of its own, and Whirlwind, Charge and Battle Standard use values 41 to 43, which every save has and which were always 0.

`SAVE_ITEM_VERSION` is the oldest version whose `struct item` equals today's. Items kept in the `graves` table carry the version they were written with and are delivered if it is not older than that.

A character saved by a newer version cannot log in on an older server, so going back to an older server after an update with a new version needs the database backup from before it.

## Same size, other meaning

A change that keeps the size but moves or reinterprets fields does not trip the assert: bump the version and write a migration for it anyway.

The account depot (`depot` table) has no version, so `load_depot()` converts its weapons every time; converting a converted weapon does nothing. Weapons in the `graves` table are converted on delivery.

Item IDs are the same kind of change. Two key parts once had the ID of another quest's item (Homden's ring and the palace chest's key parts, the dictionary and the first part of the golems' key), so one NPC could take the other's item. The key parts have IDs of their own now. `update_fix_item()` (`src/tool.c`) tells the old ones by their driver and gives them the new ID: when a character loads, and when something is taken out of a depot. It can run as often as it likes. An ID must never be used twice; `tests/unit/item_ids_test.py` checks `src/item_id.h`.

## Not covered yet

- `db_rescue_char` (the admin rescue command) still checks only the blob size.
- Clan, club and depot blobs are raw structs too and have no version.
