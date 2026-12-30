# TODO

Open items for the Astonia 4 work on this fork. The plan itself is the roadmap; this file holds what is left over from finished phases.

## Left over from Phase 0

- **Test the save_version column on an existing database.** CI always starts from a fresh database, so the startup `alter table chars add column if not exists save_version` has never run against a 3.5 database with real rows. Add a smoke variant that loads a dump without the column, starts the server and logs in an old character.
- **Whole-area golden master.** `tests/unit/combat_test.c` covers the combat formulas only. Add a headless area with a seeded RNG and scripted bot clients that snapshots state and packets, before a change touches more than the formulas (AI, effects, death handling).
- **Rescue command and save versions.** `db_rescue_char` checks only the blob size; make it refuse rows whose `save_version` is not `SAVE_VERSION`.
- **Version the other raw blobs.** Clan, club and depot data are raw structs in the database with no version (see docs/saves.md).
- **Real serialization and 64-bit.** Saves are still raw memory and the server is still `-m32`; replace both with the first change to struct character or struct item.

## Left over from Phase 1

- **Grave keeper, storing side.** Only delivery (graves table to depot at login) is tested; `grave_store()` runs when a body decays after 30 minutes, which no test waits for. Make the decay time configurable and add a smoke step where a character dies.
- **Bodies at area shutdown.** A player body still on the map when its area server stops is lost with its items; hand them to `grave_store()` on shutdown too.
- **A grave keeper NPC.** Items go straight to the depot now; an NPC in Aston to talk to (and a place to see what was recovered) would make it visible in the world. The same NPC could answer "recover" by calling `recovery_command()` (docs/recovery.md).
- **Calibrate bot detection, then retire the Macro Daemon.** The thresholds in botcheck.h (gap spread under 15%, under 10% new tiles in 256 moves, 6 hours without a 15 minute break) come from reasoning, not data. Check `bot_suspect` lines against real players (and known bots) once there are any; when the false-positive rate is low, remove the Macro Daemon quiz (zones/generic/macro.chr, base.c).

## Client

- **Ranks above Warlord.** The server has 46 army ranks since the governor's missions have no limit; the community client's list (`_game_rankname` in gui/display.c) ends at Warlord and shows that for everything above. Give both clients the names from `rankname[]` in src/tool.c.
- **New sounds.** The Unreal client gets the original 3.5 sounds first. Replace them one at a time with fuller versions that keep their character, then add what 3.5 never had: footsteps that depend on the ground, sounds of the place (birds, wind, echo in dungeons), and music only at rare moments.
