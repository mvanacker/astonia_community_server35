# TODO

Open items for the Astonia 4 work on this fork. The plan itself is the roadmap; this file holds what is left over from finished phases.

## Left over from Phase 0

- **Test the save_version column on an existing database.** CI always starts from a fresh database, so the startup `alter table chars add column if not exists save_version` has never run against a 3.5 database with real rows. Add a smoke variant that loads a dump without the column, starts the server and logs in an old character.
- **Whole-area golden master.** `tests/unit/combat_test.c` covers the combat formulas only. Add a headless area with a seeded RNG and scripted bot clients that snapshots state and packets, before a change touches more than the formulas (AI, effects, death handling).
- **Rescue command and save versions.** `db_rescue_char` checks only the blob size; make it refuse rows whose `save_version` is not `SAVE_VERSION`.
- **Version the other raw blobs.** Clan, club and depot data are raw structs in the database with no version (see docs/saves.md).
- **Real serialization and 64-bit.** Saves are still raw memory and the server is still `-m32`; replace both with the first change to struct character or struct item.
