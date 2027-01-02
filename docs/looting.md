# Looting: areas, auto looting and trash

Who may open a body is decided in one place, `container_for()` in `src/container.c`: its owner or killer, for as long as the body lies there, and in a party's kill everybody who has a share, each his own (see "Group loot"). `src/looting.c` only spares the clicking. `src/lootrule.c` holds the rules without world state (unit test `tests/unit/lootrule_test.c`).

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
| 64 | `LOOT_DESTROY` | trash is destroyed instead of left on the body. Only works while `LOOT_AUTO` is on. Nobody has it on who didn't switch it on: the bit wasn't kept before |

## Reach

`LOOT_REACH` (4) steps on foot from the body that was opened, or from the player for auto looting. Walls and closed doors block, people don't, and a diagonal step doesn't squeeze between two corners. Nothing is taken through a wall.

The window stays open while there is something left: when the body that was opened is gone (an empty one vanishes within 5 seconds), the nearest other one takes its place in `SV_CONTAINER`, and the list in `EXT_SV_LOOT` 2 gets shorter by it (`loot_next_body()`). The reach is still counted from the tile that was clicked, and that tile's x, y keep naming the body in the window. It closes when nothing is left, when the player walks away, and for older clients as before, with the body they opened.

## Trash

`loot_trash()` is the one judgement. Never trash: quest items, money, bonded items, anything flagged `IF_NOJUNK`, `IF_NODROP` or `IF_NODEPOT`, anything with an item ID (keys, heads, stones), orbs and potions, anything worth more than 25 gold (only the player can destroy that, with the trash bin), and any kind of item not listed above.

- "Take all" and auto looting leave trash on the body. With `LOOT_AUTO` and `LOOT_DESTROY` both on they destroy what `loot_destroys()` allows, with a line in the chat.
- `loot_destroys()` is the one rule for that: trash by a switch the player has on, no gear with stats ("iron and steel gear" with stats stays on the body), nothing worth more than `LOOT_TRIFLE` (10 gold). What `recovery_keeps()` accepts can be taken back (docs/recovery.md).
- A single item put straight into the backpack (`CL_CONTAINER_FAST`, what older clients use) goes through the same rule, so without those two switches it is kept. Nothing is paid for it.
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
| 0 | flags (1), known flags (1) | what is switched on, and which bits this server knows. Older servers send only the first: don't show `LOOT_DESTROY` then |
| 1 | x (2), y (2), count (1), then x (2), y (2) each | the bodies that would open together with the one at x, y |
| 2 | count (1), then for each: x (2), y (2), items (1), then slot (1) and sprite (4) each | what is in the other open bodies, sent when it changes; count 0 closes them. The body that was clicked comes with `SV_CONTAINER` as ever |
| 3 | x (2), y (2), 1, body x (2), y (2) | auto looting from x, y took something from this body |

## Group loot

When a member of a party (docs/groups.md) kills a monster, every member who gets exp for the kill finds loot of his own in the body. Each opens the body himself, sees only his own share and takes it when he likes. Code: `src/lootshare.c`, overview in `src/lootshare.h`.

Who shares: the killer, and the members of his party who get exp for the kill (`killshare_looters()`, the same answer the exp split uses: near, alive, connected, helping, within the 10 levels). If a stranger lands the last hit the body is his, as before. Without a party, or with nobody else near, the body holds what the monster carried; only the rare things are rolled when a player kills it (docs/fair-randomness.md).

### What is in a share

| Kind | Rule |
|---|---|
| Rolled things: `ritem` (the stones of the pents), potions from `special_prob` | a separate roll for each member, at the percentage below of the usual chance |
| Rare things: gear with a stat (`special_prob`, the Ring of Light), magic items of any slot, demon armor | the same chances, but each member, the killer too, rolls with his own luck, so nobody waits for ever: docs/fair-randomness.md |
| What every monster of the kind carries (`item`): the gear it wears, swamp beast heads, potions | for each member, the killer too, his own copy of each thing with the percentage below as its chance. Nearly all gold in the game comes from selling such things (docs/economy.md), so a party must not get more of them than of money |
| What a member needs to go on, or was promised: keys and other quest items, things of the labyrinth, palace bomb and cap, alchemy stones a monster always has | one for each member, always (`lootshare_whole()`) |
| Ore of golems | one for each, with the percentage below of the units |
| Quest items that are rolled (skulls, parchments, contraband) | rolled once at the usual chance, and then everybody gets one |
| Money | rolled once, each gets the percentage below of it |
| The demon lord of a mission | the body is the hunted's and his party's, whoever lands the last hit: all the stones for each, the essence and an orb of one skill (docs/skillorbs.md) for the hunted alone |
| Dense pents (docs/pentagram_quest.md) | the first demon of a group carries what one demon would, so the others roll for it alone; the other demons give nobody anything. Magic items of any slot and demon armor at their own odds. The percentage here is not the one below but that of the exp, 25% more a member: 63, 50, 44, 40 and 38% for 2 to 6, because pentagrams call more demons for a party |
| Anything the monster came by some other way | exists once, and is the killer's |

| Members who share | 1 | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|---|
| chance and money for each, percent | 100 | 90 | 82 | 75 | 69 | 64 |
| for all together, percent | 100 | 180 | 246 | 300 | 345 | 384 |

These numbers are `LOOTSHARE_PERCENT` in `src/lootshare.h`, the only place (dense pents: `percent_of()` in `src/lootshare.c`, from `KILLSHARE_BONUS`).

- A quest item is something with an item ID that is no alchemy stone, or with `IF_QUEST` and without stats (the Ring of Light has the flag only so that it can't be sold, so it is rolled for each). The server can't tell who still has a quest open, so "needs it" means: could take it. Of the things one may carry only once (palace bomb and cap, clan jewel), who has one gets no second.
- Monsters that leave no body but drop one thing on the ground (elementals, palace guards, golems) leave a bag in a party's kill (sprite 16174, "Left behind by ..."), a body like any other with a share for each. Killed alone they drop the thing itself, for everybody, as before.
- A body goes when all shares are empty, or after the usual 5 minutes (15 in area 32) with what is left in it.
- Players' bodies are never shared. Owner, killer and the grave keeper work as before.
- When three quarters of the item slots of an area are in use, no shares are made and the kill counts as one without a party (`LOOTSHARE_ITEMS`; the log says so).

### Why nothing can be there twice

A share is a container of its own, linked to the body (`next_share`). Things for the others are made new when the monster dies (own serial number); they are never the same item seen by two. So an item lies in one container, and taking it is the same code as ever. Leaving the party, logging out, dying or changing area doesn't touch the shares: they belong to the character ID, and are still there if he comes back in time. When the body goes, all its containers go with it.

`loot_mark()` remembers where each of a monster's things came from. Drivers that hand a monster loot in code (mine.c, random.c) must call it, or the thing counts as existing once. A driver that takes away or changes what the template gives says so with `loot_source()`.

### Telemetry

`grouploot`, see docs/telemetry.md: what each kill made beyond what one player would have found.

### What a client must show

`EXT_SV_LOOTSHARE` (12): the bodies in view in which the player has or had a share. First byte 0, then count (1), then for each: x (2), y (2), state (1). Always the whole list, sent when it changes (looked at every 6 ticks), so a body that is no longer in it is gone or out of view. Only for kills of the player's party; other bodies are never in it. A client that reads more kinds later should skip a first byte it doesn't know.

| State | Meaning | Show |
|---|---|---|
| 0 | nothing for the player, or he took it | dim the body, no outline, no "open" cursor. It may lie there for minutes because others haven't taken theirs |
| 1 | something for him | a mark on the body that is seen from a distance (a glint in the loot color, say) until he took it |
| 2 | only what he calls trash | like 0, but it can be opened |

- Opening, taking and looking use the messages above, unchanged. `SV_CONTAINER`, `EXT_SV_LOOT` 1 and 2 only ever hold the player's own share, so circles on the ground and the combined window are right without a change.
- The window closes, or goes on to the next body, as soon as his share is empty, though the body stays.
- Clicking a body with state 0 gives the line "There is nothing for you here."; with area looting on, the next body in reach opens instead. A body of others gives "Permission denied." as before.
- Nothing tells a player what the others found, and a client must not hint at it: "others still have things here" is all that can be known.
- Sprite 16174 as a usable item is the bag of a monster without a body and needs a model.
- Older clients work: they click the body and see their share, only without the marks.
