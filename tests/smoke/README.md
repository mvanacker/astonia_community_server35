# Smoke test

One end-to-end test of the whole server: it builds the Docker image, starts all 30 area servers with a fresh database, creates a character, and drives it through the real network protocol with a small scripted client (`astonia_client.py`, Python standard library only).

It checks that a new character can log in, walk, drop an item and pick it up again, log out on a rest area, and that the inventory survives each logout and login (so the database save works). It finishes by checking that no area server crashed.

Run it from anywhere (needs Docker and Python 3):

```
tests/smoke/run.sh
```

Set `KEEP=1` to leave the server running afterwards. The test uses the game ports 27584-27620, so stop any other local Astonia server first. CI runs it on every push and pull request.

When the protocol changes, update `astonia_client.py`: its command lengths mirror `prefetch()` in the community client, and it stops with an error on any command it doesn't know.

The client keeps a copy of the map (`tile()`, `characters()`, `find_character()`) and follows area changes mid-game. The god character Godtest uses that to read the map in Cameron, fight the Wolf in the woods (a live run of the hit rolls), `/goto` Aston and have Maren unlearn a skill.

Governor missions: Godtest gets the military record of a 3.5 save written into the database (save version 1 with a running mission), ends that mission for its share, takes a new one by typing it, slays a demon in Earth Pents and ends it early. Then the same for silver: he digs in the Mine until a wall holds some, at most 150 seconds (1 wall in 15 does, so now and then a run finds none and only checks the talking and the digging). Last, the same Governor in the dialogue window: taking and ending a mission by its choices alone.

Demon lord: Godtest gets a mission with one level 20 demon to go, slays it, and the lord must come, mark the ground under him (all fields of the message are checked), and pay 6.2% of the mission when slain. Then the governor pays the mission as before.

Area looting (docs/looting.md): Godtest kills the Mad Knights that come running, opens one of the bodies and empties three of them; the window has to go on with the next body each time.

What others wear (`EXT_SV_WORN`): Smoketest watches Godtest put a breastplate on and take it off.

The dialogue window (docs/dialogue.md): Dialogtest plays Lydia's quest only through the window's choices and checks her marker, Typetest plays it only by typing and handing the potion over, and gets none of the new messages.

Regeneration out of combat (`src/regen.h`): Godtest walks up and down in Cameron and gets hp back, does the same with a wolf after him and does not, then gets away from it (`EXT_SV_COMBAT` says when).

Parties (docs/groups.md): Fighttest, Healtest and Oldtest (a protocol 3 client) invite, decline, ignore and accept, share the exp of a Wolf, talk across areas, lose the connection and come back, duel and team up in the arena in Aston, kick and leave. Then Fighttest slays two demons in the earth pentagrams, and one of them counts for the governor's mission of Healtest, who only stands by.

Area pre-connect (docs/protocol.md): Godtest stands next to the step trap from Cameron to Aston, gets the exit hint, opens a view of Aston with its pass (`Viewer` in `astonia_client.py`), checks the view and that no character appeared there, that reused, forged and malformed passes are refused, then steps through and prints how long the view stood in for the real map. `run.sh` checks from the server log that the view was not counted as a player online. `border()` then checks what makes the border invisible: the hint 44 tiles away, the view's eye following the player along the passage and never leaving it, an announced login that lands without a detour, and a player who left out of combat arriving out of combat.

The area change to Aston is timed (`Client.area_timing`: ms after `SV_SERVER` until the old socket closed, the new one connected, the new area sent `SV_LOGINDONE`, and the map was complete); the smoke test prints it and fails only above 5 seconds. With a server running (`KEEP=1`), `python measure_area.py 127.0.0.1 Godtest smokepass1 12` bounces between Cameron and Aston and prints the times per change and the medians (the first step does nothing if the character already stands in Aston).
