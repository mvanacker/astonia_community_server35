# Quest log: steps, marks and the guide

Wanted by the user (2027-01-01): a modern quest log drawn over the game. New quests pop into it by themselves and can be hidden, the objectives of the quests in the log are marked on the maps, and a dotted line can be switched on that leads to the nearest next objective. The server side is described here, for whoever writes the client's window, marks and line. The server sends this only to a client that asks; every other client keeps the old `SV_QUESTLOG` and sees no change.

## What the client gets

For every open quest one message with everything the log needs: name, giver, recommended levels, the step the player is at in plain words, a count if there is one, and up to four places. The message comes again whenever anything in it changes, so the client keeps the last one per quest and never works out a step itself. The client needs no quest table of its own for the open quests.

All numbers are little-endian. A *text* is a length byte and that many bytes (latin-1). Ignore bytes after the fields you know: more may be added at the end.

### `EXT_SV_QUESTS` (16)

| Kind (u8) | Payload after the kind |
|---|---|
| 1 start | guide on u8. Empty the log; all open quests follow |
| 2 quest | one open quest, see below |
| 3 gone | quest u8, done u8 (1: done, 0: closed without). Take it out of the log |
| 4 way | the answer to *ask the way*, see below |
| 5 party | quest u8, count u8, then per member: character id u32 (as in `EXT_SV_PARTY`), flags u8 (1: can hand in), have u16, need u16. Count 0: nobody else has it any more |

**Quest (kind 2)**

| Field | Size | |
|---|---|---|
| quest | u8 | number as in `SV_QUESTLOG` |
| flags | u8 | 1 can be handed in now, 2 hidden, 4 was open before this login or area change, 8 the count has no end |
| have, need | u16, u16 | 3 of 10. Both 0: nothing to count, and with flag 8 only `have` means something |
| levels | u8, u8 | recommended, from and to |
| times done | u8 | over 0: opened again |
| experience | u32 | what it gives now, 0 if unknown |
| name, giver, step | 3 texts | the step is a whole sentence, at most 140 characters |
| places | u8 | count, 0 to 4, then per place the next five fields |
| area | u8 | |
| flags | u8 | 1 the way in (a hole, stairs), 2 somewhere in the circle |
| x, y | u16, u16 | |
| radius | u8 | in tiles, 0: this tile |
| where | text | name of that part of the area, may be empty |

- *New quest:* the first message for a quest the log doesn't have, without flag 4. That is the moment for it to pop in.
- *Marks:* radius 0 is a pin. With a radius draw a soft circle and no pin in its middle: finding it is the point of the quest, and the middle isn't where it is. Flag 1 is a mark on the map above for a place that lies below; draw it a little smaller, and only on the map of its own area.
- *No place:* a riddle. Show the text alone. Today this is only one step of quest 78.

**Way (kind 4)**

| Field | Size | |
|---|---|---|
| answer | u8 | 0 here is the way, 1 you are there, 2 a locked door is on the way and he has no key, 3 there is a way, but not for him yet (level, arch, or something he must have), 4 none known or nothing to lead to |
| quest | u8 | which quest it leads to, 255 with answer 4 |
| goal | u8 area, u16 x, u16 y | the middle of the place it leads to |
| end | u8 kind, u16 x, u16 y | where the line in this area ends: 0 the place, 1 an exit, hole, ladder or stairs, 2 a locked door, 3 a transport, 4 somebody who sends him on (Gwendylon, for Caligar) |
| leads to | u8 | area behind that end |
| transport | u8 | with end 3: the number of the place to choose there (`CL_TELEPORT`) |
| tiles | u16 | all the way, about |
| points | u8 count, then u16 x, u16 y each | corners of the line, without the player's own tile, at most 40. Between two corners the line is straight and free to walk |

With answers 1, 3 and 4 there are no points and the end is 0. With answer 2 the line goes as far as he gets, up to the door or the exit before it. If 40 corners aren't enough the line stops early; ask again on the way.

### `EXT_CL_QUESTS` (13)

| Kind (u8) | Payload after the kind |
|---|---|
| 1 ask for the log | u8 1 (0: no more). After each login and area change, once the character is in the game. Starts over with kind 1 |
| 2 hide | quest u8, u8 1 hide, 0 show |
| 3 guide | u8 1 on, 0 off. Only remembers it: the client asks for ways while it is on |
| 4 ask the way | quest u8, 255: the nearest mark of the quests that aren't hidden |

Hidden quests and the guide's switch are saved with the character, on the server. A hidden quest still sends its changes, with flag 2. When it is done or closed it isn't hidden any more, so if it is opened again it pops in.

### For the dotted line

- Ask once a second at most; of more questions only the last counts. Ask again when the player has left the line by some tiles, when a quest message changes the step, and after an area change. Between answers drop the corners he has passed.
- The line is a hint for people: it doesn't know other characters in the way, doors are free to open, and it doesn't avoid enemies.
- Worked out for the nearest by steps on foot, not as the crow flies. A transport counts as 40 steps, a hole or exit as 10.

## Where the steps come from

`src/queststep.c` has one table with a row per step. For a quest the first row that fits is its step; the last row always fits. Conditions are the state of an NPC's talk, an item carried or not, the area, and how far the holy weapon is. They and the counts are read from the quest's own state every time (through `src/dialogue_table.c`, as the dialogue window does), and nothing is saved, so the log can't disagree with the quest. Once a second per player `src/questtrack.c` works out all open quests and sends those that changed.

A new quest needs a row in `dialogue_table.c` and steps here. `tests/unit/queststep_test.c` fails if a quest somebody gives has no steps, if a state has no step, if a step has no place, or if a row can never come up.

Logain in Cameron opens Seymour's first quest from level 8 (`dlg_aston_word()`), before they have met. Until then its step is the way to him, so the guide leads to Aston.

How places were chosen:

- The quest's text tells where to go, or it is a person: the exact spot.
- Searching is the quest: a wide circle around where the text sends the player.
- The place is below ground: also the hole that leads there.
- Deliberate puzzles: nothing that gives them away. The dwarf smith of quest 78 has a text only. The palace of Caligar (quest 60) and the library's teleport maze (quest 70) are marked at their entrance only.

## How the guide finds the way

In the player's own area the server floods the real map from his feet: walls, and doors with a lock he has no key for, stop it. For everything behind an exit there is a table, `src/questway_data.c`, made from the zone files: every teleport, hole, locked door, transport and how far each is from the others (`src/questway.c` searches it). Level limits of exits, arch areas, transports the player has touched and keys he carries are respected. What can't be known from files is left out: teleports that appear only after a riddle, mirrors of the labyrinth, other players' doors.

After changing a map or a step run `python tools/quests/ways.py`. The unit tests fail if the table is old, if a place doesn't exist, can't be stood on or can't be reached, and they follow the guide from seven starting points to every place on the real maps.

Cost: about 1 ms for an answer on the developer's computer, at most two in one tick for the whole server (a tick is 41 ms), one a second for a player. The others wait a tick.

## Parties

Members who have the same quest open and are in the same area see each other's count. Members in another area are on another server process and are not shown.
