# Looting: areas, auto looting and trash

Who may open a body has not changed: its owner or killer, for as long as the body lies there. `src/looting.c` only spares the clicking. `src/lootrule.c` holds the rules without world state (unit test `tests/unit/lootrule_test.c`).

## What a player can switch on

Until a character first sets them only `LOOT_AREA` is on, which changes nothing for older clients. Kept in the character's data block `DRD_LOOT_PPD` (one int, `LOOT_*` bits), so no save format changed; older servers ignore the block.

| Bit | Name | Meaning |
|---|---|---|
| 1 | `LOOT_AREA` | opening a body also opens the bodies near it that the player may open |
| 2 | `LOOT_AUTO` | the server picks things up for the player |
| 4 | `LOOT_LOWGEAR` | trash: iron and steel armor and weapons, with or without stats |
| 8 | `LOOT_NOSTATS` | trash: iron, steel or mithril gear whose only modifiers are armor, weapon, speed, offense, defense or light |
| 16 | `LOOT_FLASKS` | trash: empty flasks |
| 32 | `LOOT_JUNK` | trash: used potions, small teeth without a quest, ale and food |

## Reach

`LOOT_REACH` (4) steps on foot from the body that was opened, or from the player for auto looting. Walls and closed doors block, people don't, and a diagonal step doesn't squeeze between two corners. Nothing is taken through a wall.

The window stays open while there is something left: when the body that was opened is gone (an empty one vanishes within 5 seconds), the nearest other one takes its place in `SV_CONTAINER`, and the list in `EXT_SV_LOOT` 2 gets shorter by it (`loot_next_body()`). The reach is still counted from the tile that was clicked, and that tile's x, y keep naming the body in the window. It closes when nothing is left, when the player walks away, and for older clients as before, with the body they opened.

## Trash

`loot_trash()` is the one judgement. Never trash: quest items, money, bonded items, anything flagged `IF_NOJUNK`, `IF_NODROP` or `IF_NODEPOT`, anything with an item ID (keys, heads, stones), orbs and potions, anything worth more than 25 gold (only the player can destroy that, with the trash bin), and any kind of item not listed above.

- "Take all" and auto looting leave trash on the body.
- A single item put straight into the backpack (`CL_CONTAINER_FAST`, what older clients use) is destroyed if it is trash, with a line in the chat. Nothing is paid for it.
- An item taken onto the pointer is kept: that is a choice. So is everything from a player's body, and whatever was bought, given or already owned.

## Auto looting

Four times a second the server looks for the nearest body in reach with something the player wants, and empties that one body into the backpack and the purse. Other players' bodies take a click. When the backpack is full, things stay where they are and the player hears it once.

## Messages

`EXT_CL_LOOT` (3), first byte:

| Byte | Payload | Meaning |
|---|---|---|
| 0 | none, or flags (1) | ask for the switches, or set them. Answer: `EXT_SV_LOOT` 0 |
| 1 | x (2), y (2) | which bodies would open together with this one? Answer: `EXT_SV_LOOT` 1, or none if it can't be opened or area looting is off |
| 2 | x (2), y (2), slot (1), 0 backpack or 1 pointer | take one item from an open body |
| 3 | none | take everything but trash from all open bodies |
| 4 | x (2), y (2), slot (1), number (2) | describe an item. The text comes as usual with `ITEMDESC` 3000 + number (0 to 999) |

`EXT_SV_LOOT` (6), first byte:

| Byte | Payload | Meaning |
|---|---|---|
| 0 | flags (1) | what is switched on |
| 1 | x (2), y (2), count (1), then x (2), y (2) each | the bodies that would open together with the one at x, y |
| 2 | count (1), then for each: x (2), y (2), items (1), then slot (1) and sprite (4) each | what is in the other open bodies, sent when it changes; count 0 closes them. The body that was clicked comes with `SV_CONTAINER` as ever |
| 3 | x (2), y (2), 1, body x (2), y (2) | auto looting from x, y took something from this body |

## Later: loot for a group

`body_open()` decides who may take from a body and `take_all()` what a player gets from it. A share for each member of a group belongs in those two; the messages can stay.
