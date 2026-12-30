# Move delay: where the time between a click and a step goes

Measured 2026-12-28 on a local server (Docker, no network latency) with `tests/smoke/measure_move.py`: 40 one-tile moves of a new character at normal speed, clicks at random moments in the tick cycle. The server side comes from the `move_wait` telemetry event (docs/telemetry.md).

| | Time |
|---|---|
| Click until the client sees the new tile | median 594 ms (518-684) |
| The walk itself (10 ticks at 24 ticks/s) | 417 ms |
| **Delay before the walk** | **median 177 ms (102-268)** |

The delay has three parts:

1. **Idle re-check (server, 42-167 ms):** a player with nothing to do gets a 4-tick idle action (`do_idle(cn, 4)` in `player_driver.c`), and new orders are only picked up when it ends. Measured `move_wait`: 1 tick 10x, 2 ticks 16x, 3 ticks 5x, 4 ticks 11x.
2. **Tick alignment (server, up to ~42 ms each way):** input is read once per tick in `tick_player()`, and the result goes out at the end of a tick.
3. **Network:** one round trip on top, on a real connection. Zero in this measurement.

A fourth cause shows up when a player sends commands quickly: `read_input()` handles **one command per player per tick**, so a burst of clicks queues up at 42 ms each. (The smoke test client first sent a keep-alive every tick and built a permanent backlog this way, which looked like 1-2 s of delay; the real client sends one per second.)

## After the Phase 1 fix

Two server changes (player_driver.c `wake()`, player.c `read_inputs()`):

- A new order ends an idle action on the next tick instead of waiting for its 4 ticks. Idle regeneration is paid for the ticks actually idled, so frequent orders gain nothing. (Since regeneration out of combat, `src/regen.h`, that only concerns endurance: hp and mana are paid by the tick.) Rage decay and flash equipment wear happen once per idle end, as before, so they can come slightly more often for a player giving many orders.
- Up to 8 commands per player are handled per tick instead of 1 (stopping at a second text command, which would overwrite the first before it runs).

Same measurement, 40 steps:

| | Before | After |
|---|---|---|
| Click until the client sees the new tile | median 594 ms (518-684) | median 539 ms (512-573) |
| Delay before the walk | median 177 ms (102-268) | median 123 ms (95-156) |
| `move_wait` | 1-4 ticks | always 1 tick |

The smoke test now fails if any walk waits more than 1 tick. What is left is tick alignment (up to one tick each way) and the network round trip, which only client-side prediction can hide.

## Options for Phase 1 ("Less move delay")

- End the idle action as soon as a new order arrives (or idle for 1 tick instead of 4): removes part 1, about 80 ms on average and up to 167 ms.
- Read all complete commands each tick instead of one: removes queueing during bursts.
- Client-side: start the walk animation on click and correct if the server disagrees, which hides the round trip; this matters most for players far from the server.
- Not delay: the 417 ms per tile is the walking pace, a design choice tied to the 24-tick combat rhythm.
