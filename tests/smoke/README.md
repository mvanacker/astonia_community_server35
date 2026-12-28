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
