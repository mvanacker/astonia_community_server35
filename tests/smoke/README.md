# Smoke test

One end-to-end test of the whole server: it builds the Docker image, starts all 30 area servers with a fresh database, creates a character, and drives it through the real network protocol with a small scripted client (`astonia_client.py`, Python standard library only).

It checks that a new character can log in, walk, drop an item and pick it up again, log out on a rest area, and that the inventory survives each logout and login (so the database save works). At the end of the group `pentagrams` one player gives another gold and a sword and logs out, the area server is killed and started again, and both must have exactly what they had (`crash()`). It finishes by checking that all area servers are running.

Run it from anywhere (needs Docker and Python 3):

```
tests/smoke/run.sh
```

The checks are in three groups, which need nothing from each other: `play` (one character: login, fights, looting, the governor, dialogues, items, the clan armory, the stash), `together` (parties, lost connections, the borders between areas, class picks) and `pentagrams` (demons, Pulse, death, a crash, many players at once). CI plays each on a server of its own, about 10 minutes with the build; `tests/smoke/run.sh` plays all of them on one, `tests/smoke/run.sh --group play` one of them. A new check goes into `GROUPS` in `smoke_test.py`, into the shortest group where it fits: the log prints how long each took. `grown_up()` gives Godtest and Othertest what the other groups expect of them. A check of the server log in `run.sh` stands in `if only GROUP` when only that group makes its lines. `tests/unit/smoke_groups_test.py` fails when a check is in no group or CI leaves a group out.

Set `KEEP=1` to leave the server running afterwards. The test uses the game ports 27584-27620, so stop any other local Astonia server first. Or give it another address of this computer, then any number of them run side by side: `SMOKE_HOST=127.0.0.31 tests/smoke/run.sh --group play`. CI runs it on every push and pull request.

To see whether a check depends on luck, play everything many times on GitHub: `gh workflow run repeat-smoke.yml --ref <branch> -f rounds=10` (every group in both builds, side by side).

Nothing in a check should depend on monsters that happen to be there, on the dice or on how fast the computer is: `/quiet` ([docs/quiet.md](../../docs/quiet.md)) empties an area, calls monsters onto a tile and lets them stand still.

When the protocol changes, update `astonia_client.py`: its command lengths mirror `prefetch()` in the community client, and it stops with an error on any command it doesn't know.

The client keeps a copy of the map (`tile()`, `characters()`, `find_character()`) and follows area changes mid-game. The god character Godtest uses that to read the map in Cameron, fight the Wolf in the woods (a live run of the hit rolls), `/goto` Aston and have Maren unlearn a skill.

Governor missions: Godtest gets the military record of a 3.5 save written into the database (save version 1 with a running mission), ends that mission for its share once with no rank and once as a Second Lieutenant, who gets more for the same demons, takes a new one by typing it, touches Earth Pents (at most 39, invisible, so that no other demon comes running) until one calls three small level 20 demons, slays them, which counts as one demon and only with the last of the three, and ends it early. All 39 fail to call such a group about 1 time in 500, then the step fails. Then the same for silver: he digs in the Mine until a wall holds some, at most 150 seconds (1 wall in 15 does, so now and then a run finds none and only checks the talking and the digging). Last, the same Governor in the dialogue window: taking and ending a mission by its choices alone.

Demon lord: Godtest gets a mission with one level 20 demon to go, slays it, and the lord must come, mark the ground under him (all fields of the message are checked), and pay 6.2% of the mission when slain, in exp at least that of 2.5 times the demon's level, as the pentagrams are dense. `/lords plain` must stop the attacks for 10 seconds and `/lords mark` bring them back. Then the governor pays the mission, by rank.

The closed Long Tunnel: the database says Godtest was in area 33 when the server went down. He must come back in the hut in the swamp, and its sign and shaft only tell what happened.

Area looting (docs/looting.md): Godtest kills the Mad Knights that come running, opens one of the bodies and empties three of them; the window has to go on with the next body each time.

What others wear (`EXT_SV_WORN`): Smoketest watches Godtest put a breastplate on and take it off.

Earrings (docs/earrings.md): Godtest puts a pair on, then the saved one is turned back into a cape of an older server (save version 4) in the database, and after the next login he wears earrings again, with the same armor.

Pentagrams in the tests: what a pentagram calls is a roll, and most have a group by the time a test comes by. A test that needs certain demons says `/pents group 1 20` as a god and touches the pentagram (`call_group()`): the first group of the table in `src/demonkind.c`, of level 20, comes in place of the one that is there. The server says their character numbers, so demons that happen to stand there aren't taken for them. The setting is one of the area he is in: say it after arriving. It goes invisible first, so that nobody else comes along, and says `/pents group 0` afterwards.

Kinds of demons (docs/protocol.md, `EXT_CL_KINDS`): in the earth pentagrams Godtest sees only 3.5's demon until it says it knows the kinds, then small, big and casting ones, a heavy blow announced, and a caster's fireball that hurts from a distance.

Pulse (docs/pentagram_quest.md): the mage Pulsetest loses the skill and has it again at the next login, is refused it in Cameron and with `/pents old`, and in the fire pentagrams wears demons down with weak lightning until Pulse slays them, with both effects shown and their life as his mana. He casts only when the server says that it would slay somebody (`EXT_SV_PULSE`), but for one Pulse too early, which must tell him so: a big demon must be much weaker than a small one before Pulse can finish it, otherwise it does nothing and costs all the same, and in a fight mana comes back only from Pulse and potions. Until January 2027 he cast it at every demon below 70%, and when a big one stood at the pentagram he was without mana after 5 casts and stood there until the time was up.

Hell (docs/hell.md): Godtest goes in by the door in Brannington, out and in again, slays a group of level 104 that ends a mission, sees it as three kinds of clients do, and slays the lord it brings. Then he finds a boss's door shut, lights pentagrams until he solves, and goes in to the boss and out. Last, the governor must offer him demons of level 118. He fights with far better skills than his level has, or it would take minutes.

The dialogue window (docs/dialogue.md): Dialogtest plays Lydia's quest only through the window's choices and checks her marker, Typetest plays it only by typing and handing the potion over, and gets none of the new messages. Then Godtest talks to Sanwyn (three papers, one by one), William and Kalanur, to see the windows work in the other area servers.

The quest log (docs/questlog.md): Questtest takes the first quest from James, and the log's messages follow each step to Lydia, the thieves and back: text, mark, the guide's way, hiding, and that the guide is still on at the next login.

The Imperial Vault (docs/vault.md): Vaulttest plays its three quests from Carlos down to Rouven, the skulls, the journal, both keys, the scroll and back, through the windows and with the quest log's steps. He is invisible, so the only fight is the one with the officer.

Regeneration out of combat (`src/regen.h`): Godtest walks up and down in Cameron and gets hp back, does the same with a wolf after him and does not, then gets away from it (`EXT_SV_COMBAT` says when).

A death that costs experience (`death()`): Godtest, without a save and with few hitpoints, dies in the fire pentagrams. His loss must be the one in the `deathloss` line of the telemetry. `run.sh` checks the `saves` lines: no player in the game went longer than 2 minutes without a save, and no save was refused (`saverefused`).

Hardcore characters (`hardcore()`, docs/hardcore.md): Godtest switches them on in Cameron, the new character Hardtest chooses it, answers both questions, is still one after a new login, and at level 50 loses 500,000 exp to the Mad Knights. Among them he is refused to stop being hardcore; on the blue square where he wakes he can.

A lost connection (`lose_connection()`, `come_back()`): Othertest's drops away from a blue square. He is saved at once, then in turn while nobody is connected, and a few tests later, in the same group, he comes back to where he was.

Parties (docs/groups.md): Fighttest, Healtest and Oldtest (a protocol 3 client) invite, decline, ignore and accept, share the exp of a Wolf, talk across areas, lose the connection and come back, duel and team up in the arena in Aston, kick and leave. Then Fighttest slays two demons in the earth pentagrams, and one of them counts for the governor's mission of Healtest, who only stands by.

Area pre-connect (docs/protocol.md): Godtest stands next to the step trap from Cameron to Aston, gets the exit hint, opens a view of Aston with its pass (`Viewer` in `astonia_client.py`), checks the view and that no character appeared there, that reused, forged and malformed passes are refused, then steps through and prints how long the view stood in for the real map. `run.sh` checks from the server log that the view was not counted as a player online. `border()` then checks what makes the border invisible: the hint 44 tiles away, the view's eye following the player along the passage and never leaving it, an announced login that lands without a detour, and a player who left out of combat arriving out of combat.

Piercing: in an empty hall two demons stand in a line before Pulsetest, 4 tiles apart. A Frostbolt and a lightning ball through the first must hurt the second as well (docs/classes.md, "How balls and bolts fly").

Many players at once (`crowd.py`, last, not with `SANITIZE=1`): 16 god characters go round the earth pentagrams for two and a half minutes, each touching pentagrams and slaying the groups that come. `run.sh` prints the tick times of those minutes from the telemetry (`ev=online`) and fails when the average is over 20,000 of the 41,666 us a tick has.

The switch of docs/skill-limit.md (`switch_test.py`, last in the group `play`): a character gets skills at 100, stones, an orb and a ring at +20, `run.sh` restarts the area servers with the switch on, everything is there and converted, he raises to 120; then they restart with it off, and he still has it.

The area change to Aston is timed (`Client.area_timing`: ms after `SV_SERVER` until the old socket closed, the new one connected, the new area sent `SV_LOGINDONE`, and the map was complete); the smoke test prints it and fails only above 5 seconds. With a server running (`KEEP=1`), `python measure_area.py 127.0.0.1 Godtest smokepass1 12` bounces between Cameron and Aston and prints the times per change and the medians (the first step does nothing if the character already stands in Aston).
