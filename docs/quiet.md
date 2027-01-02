# A quiet place for tests

The smoke test plays in areas full of monsters that walk about, stand in the way, run at whoever they see and miss or hit by the dice. So it failed now and then for reasons that had nothing to do with what it checks. On a test server a god can take all of that away with `/quiet` (`src/quiet.h`).

**Only on a test server.** `AS35_TEST_SERVER=1` (config `test_server`) is set in `tests/smoke/docker-compose.yml` and nowhere else. Everywhere else the command doesn't exist, whoever types it. Never set it where people play.

It works for the area the god is in, until it is switched off there or that area server restarts. It stays when the god leaves.

| Words | What happens |
|---|---|
| `/quiet on` | Every monster leaves, none comes back, and pentagrams call nobody by themselves or when touched. Chosen groups (`/pents group`) still come, and the demon lord of a mission. Said again, it sends away those the test called. Outside it is bright day until `/quiet off` or `/dlight 0`; for caves there is `/infrared`. Merchants, quest givers and everybody else who can't be attacked stay. |
| `/quiet on 26 51 2` | The same, but those in the 5x5 tiles around 26,51 stay. |
| `/quiet call mad_knight 113 64` | A monster by the name of its template in the zone files, on exactly that tile. The answer has its number. It doesn't come back when slain. |
| `/quiet hold`, `/quiet go` | Monsters stand still and do nothing, and then do as they like again. |
| `/quiet put 712 113 64` | Number 712 stands on that tile now: a monster, or anybody else who is no player. |
| `/quiet hits`, `/quiet dice` | Every blow of a player hits, and then by the dice again. |
| `/quiet empty` | The god's own backpack and hand are empty. Unlike the bin it leaves nothing in the list of `/recover`. |
| `/quiet off` | All of it ends. The monsters are back within a second, the pentagrams fill up as they always do. |

In `smoke_test.py` use `quiet(c, "on", "hold")` and `call(c, template, x, y)`, on the open ground of `FIELD` (Cameron), `HALL` (earth pentagrams) or `FIRE_HALL`. In the groups `together` and `pentagrams` Cameron is quiet from the start (`quiet_village()`): a new check there calls the monsters it needs.

Rules for a new check: it decides who is there; it waits for what the server says or shows, never for a number of seconds; and if something in it depends on the dice, it makes them certain first.
