# Telemetry

Every area server writes one `TEL` line per game event to its normal log (stdout in Docker), for balance, retention and bot-detection analysis:

```
TEL t=<unix time> a=<area> m=<mirror> ev=<event> key=value ...
```

| Event | When | Fields |
|---|---|---|
| `login` | a character enters this area server | `id lvl exp gold x y` |
| `leave` | a character leaves it (logout, area change, lag-out) | `id lvl secs` (time on this server), `dexp dgold` (change since entering), `cmds` (client commands received), `imean_ms isd_ms` (mean and spread of the gaps between commands) |
| `levelup` | a player gains a level | `id lvl exp` |
| `death` | a player dies without a save | `id lvl x y saves killer klvl kplayer` |
| `saved` | a save keeps a player alive | same as `death`, no killer |
| `move_wait` | a player's walk starts after a move command | `id ticks` (ticks the command waited for the previous action, usually the 4-tick idle, to end) |
| `bot_suspect` | a player shows signs of a bot (botcheck.c), at most every 10 minutes unless a new sign appears | `id timing path marathon` (0/1 each), `gap_mean` (ticks), `gap_cv` (spread of the gaps, permille of the mean), `distinct` (permille of the last 256 moves that went to a new tile), `active_min`. Staff see the same with `/suspects`. Nobody is punished automatically |
| `mission` | the governor pays for a mission, finished or ended early | `id lvl`, `type` (demons or silver), `demon` (level of the demons or of the part of the Mine), `done count` (slain or units dug, agreed), `secs` (since it was taken, -1 unknown), `exp pts pay` (silver) |
| `online` | once a minute | `players`, `chars` (characters in use, monsters included), `tick_us tick_max_us` (average and longest work of one tick in microseconds; 41,666 is all the time there is), `slow` (ticks over that) |
| `pents` | once a minute in a pentagram area where demons died by players, and when `/pents` is used | `dense` (0/1, `docs/pentagram_quest.md`), `players`, `kills` (demons), `groups` (groups finished), `swings` (blows of players at demons, without Surround Hit), `hits` (those that did damage, Surround Hit included), `demon` (average level), `exp` (kill exp before sharing) |
| `pentitem` | a demon of dense pents comes with a magic item or demon armor | `demon` (level), `gear` (1: demon armor), `item` (name) |

A session spanning several areas is the sequence of `login`/`leave` pairs with the same `id`. Very small `isd_ms` with many `cmds` (machine-regular input) is a bot signal for the anti-macro work in Phase 1.

Example, from Docker:

```
docker compose logs server | grep ' TEL ' | sed 's/.*TEL //'
```
