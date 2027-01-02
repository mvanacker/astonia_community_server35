# Earrings instead of cloaks

Worn gear is visible now, and arches are known by their capes. So nobody wears a cape as an item any more: the cloak slot is for earrings, one slot for a pair. A cape is only a look, never stats.

## What changed

- Slot 2 is `WN_EARRINGS` (was `WN_CLOAK`), the item flag `IF_WNEARRINGS` (was `IF_WNCLOAK`). The numbers are the same, slot 2 and bit 14, so old clients work as before.
- Every cape became a pair of earrings with the same stats, requirements, price, ID and flags. Drop chances are the same: 1 in 6 of the magic items monsters carry, 2 in 20 of those of any slot in the pentagrams. Orbs, welds, clan armory and binding treat them like any other gear.
- Other players aren't told about earrings (`EXT_SV_WORN`), as with rings and necklaces.

## Item by item

| Was | Is now | Template | Where it comes from |
|---|---|---|---|
| Cape, brown | Earrings, brass | `brass_earrings` | shops, drops |
| Cape, blue | Earrings, copper | `copper_earrings` | shops, drops |
| Cape, black (2,500) | Earrings, gold with black pearls | `ad_earrings1` | jewellers, Christmas tree |
| Cape, grey fur (2,500) | Earrings, gold | `ad_earrings2` | jewellers, Christmas tree |
| Cape, light fur (2,500) | Earrings, gold with ivory drops | `ad_earrings3` | jewellers, Christmas tree |
| Cape of demon wings | Earrings of demon claws | `demon_earrings1` | pentagram demons |
| Cape of a demon's tail, red | Earrings of a red demon's teeth | `demon_earrings2` | pentagram demons |
| Cape of a demon's tail, blue | Earrings of a blue demon's teeth | `demon_earrings3` | pentagram demons |
| Cape of Extremely Weak Magic Shield / Parry | Earrings of the same | `treasure_30`, `treasure_31` | chests below Aston |
| Ice Cape, three strengths | Ice Earrings | `ice_earrings1` to `3` | Ice Underground, Ice Palace |
| Elias Cape | Elias Earrings | `lab2_elias_earrings` | a grave in the labyrinth |
| Leopard Cloak | stays a cloak, can't be worn | `smuggle_cont3` | contraband for the Smuggler quest below Aston |

The daemon at the family vault still wants Elias' hat, belt, boots and now his earrings, and says so. The Leopard Cloak never had stats; it is only handed in, so the quest is the same.

## Items from before

`earrings_convert()` (`src/earrings.c`) changes name, description and picture of a cape and nothing else. It knows a cape by its picture or by the word in its texts, so a second call finds nothing to do. Enchanted ones keep their text: "Strong Cape of Parry." becomes "Strong Earrings of Parry."

| Where the item is | When it is converted |
|---|---|
| worn, backpack, cursor, character's depot, destroyed items | save version 5 (`migrate_4_to_5()` in `src/save.c`), once, at login |
| account depot | whenever it is loaded, it has no version |
| bodies kept by the grave keeper | on delivery |
| the market: offers, and what waits to be picked up | whenever an item is read |
| clan armory | whenever an item is read: list, loan, return |

An old Leopard Cloak loses only the flag that says it can be worn. Whoever has it on finds it on the cursor or in the backpack after the login; with no room it stays where it is until he takes it off.

## The cape of an arch

`update_char()` (`src/create.c`) picks a player's body sprite by class, sex and `CF_ARCH`: arch mages 65 and 70, arch warriors 80 and 90, arch Seyan'Du 100 and 110, plus 0 to 4 for what they hold. Those pictures have the cape in them, and a 3D client hangs one on exactly these bodies. Items never mattered for it. More looks for capes later need something a client can tell apart, such as more body sprites or a field of their own, not an item in slot 2.

## Picture

All earrings use sprite 10335 (`EARRINGS_SPRITE`), two gold hoops that were in the client's pictures all along without being used. The server can't tint an item's picture: a client that wants brass, copper, ice or bone needs new sprite numbers from us, or its own table by name.
