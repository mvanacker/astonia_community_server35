# Random dungeons

Status: being built on branch `random-dungeons`. The messages below are settled, the client can be built against them.

## Messages to the client: `EXT_SV_DUNGEON` (17)

For a map of the dungeon that fills while the group explores it, marks for the shrines, and a small panel with the state. Nothing is sent from the client to the server for this (no `CL` sub-code): opening and entering a dungeon is talking to the Apprentice, as before. Clients that don't know sub-code 17 skip it and play on without the map. With the old dungeons switched on (`new_dungeons` 0) the message never comes.

The messages go only to players who are **inside** a dungeon. All numbers are little-endian, `u8`, `u16` and `u32` unsigned. The first byte is the kind. A kind that the client doesn't know must be skipped, and bytes after the end of a known message ignored, so that more can be added at the end.

| Kind | Payload after the kind byte |
|---|---|
| 1 start | number u32, flags u8, level u8, left edge x u16, top edge y u16, width u8, height u8, players u8, full pay from u8 (percent slain), type name length u8, type name |
| 2 tiles | runs u8, then per run: y u8, x u8, length u8, then the tiles of the run, 2 bits each, `(length + 3) / 4` bytes, the first tile in the lowest two bits |
| 3 marks | count u8, then per mark: id u8, x u8, y u8, what u8, flags u8, name length u8, name |
| 4 state | state u8, slain u16, monsters u16, pay u8 (percent), closes in u16 (seconds, 65535: no time set), rewards left u8 |
| 5 end | reason u8 |

**Order.** On every way in (opening, coming back after death, logging in inside) the client gets 1, then 2 with everything the group has explored so far, then 3 and 4. After that 2, 3 and 4 come when something changes, at most once a second each. 5 comes when the player leaves or the dungeon is gone.

**Same tick.** 1 and the 2 with what is explored are sent in the same tick as the teleport into the dungeon, and 5 in the same tick as the teleport out of it. On a login inside they come with the first map tick. So the client never has a tick in which the character is in the dungeon without its map, or outside with it.

**Positions.** The left and top edge in kind 1 are map positions of area 14, the same numbers the client uses for the character (`EXT_SV_PARTY` sends the members' places the same way). All `x` and `y` in kinds 2 and 3 count from that edge, 0 to width - 1 and 0 to height - 1. Width and height are 40 today and can differ by type: take them from the message. The next dungeon may lie at the same place, so throw everything away at each kind 1.

**1 start.** `number` is different for every dungeon until the area server restarts: the same number means the same dungeon as before. `flags`: 1 this player gets the reward for the first time at this level. `type name` is for the title, such as "Crypt".

**2 tiles.** What the group knows, whoever of them saw it. 0 not explored, 1 floor, 2 wall, 3 door. A tile with 0 inside a run means "nothing new", leave what is there. A tile can come again with another value (a door that was broken), the last one counts. Nothing is ever sent about unexplored tiles, so there is nothing to hide on the client's side. The whole map fits in one message, at most 530 bytes at 40 x 40.

**3 marks.** Always the complete list, it replaces the one before. `id` stays the same for a mark as long as the dungeon lives. `what`:

| | | | |
|---|---|---|---|
| 1 | experience shrine | 5 | old shrine, works once per character |
| 2 | military shrine | 6 | entrance, and the way out |
| 3 | enhancement shrine | 7 | boss |
| 4 | welding shrine | 8 | gate that opens when the boss of level 99 is dead |

An unknown `what` gets a neutral mark with its name. `flags`: 1 explored, somebody of the group has seen it; without it the mark is only known from the experience shrine and may lie in the dark: show the mark, no way to it. 2 done: this player has used the shrine, or the boss is dead; draw it dimmed. The name is for a tooltip, such as "Shrine of Experience".

**4 state.** `state`: 0 open, 1 the boss is dead, 2 closing. `slain` of `monsters`, the boss included. `pay` is what the shrines pay at this moment, in percent of the full reward: it grows with the share of monsters slain and reaches 100 at the percentage from kind 1. `closes in` is counted down by the server, sent when it starts, when it stops (65535) and every 10 seconds between: count down yourself in between. `rewards left`: shrines this player hasn't used yet of those the closing waits for.

**5 end.** 0 the player is outside (he may come back while it is open), 1 the dungeon is closed. Put the map and the panel away for both.

**Sprites.** The crypt uses the tiles the old dungeons had, all of them in the 3D client's `tiles.csv`: walls 15246 to 15249, floor 15237 to 15245, skulls 15279 and 15280, chest 20088, steel door 20124 as the way out. The gate behind the last boss is 15541. New in use, each with a model already: 59391 experience (the shrine of continuity's, which the new dungeons don't have), 59396 military, 59402 welding (until now it looked like enhancement, 59394). The old shrines keep theirs, so a sprite tells the kind of shrine without any message.
