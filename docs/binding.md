# Gear bound to an account

Whoever enhances an item binds it to his account. All characters of the account can use it (so own spawner alts can be decked out), nobody else can. Drops, orbs, stones and essence stay free to trade. Rules without world state in `src/bondrule.c` (unit test `tests/unit/bond_test.c`), the rest in `src/bond.c`.

## When an item becomes bound

- With an orb (`enchant_item()` in base.c). The first use on an unbound item only says what will happen; the player has to use the orb again within 30 seconds. An item that is bound already is enhanced at once.
- With an orb of one skill (docs/skillorbs.md), which shows the finished item first.
- With a force weld, at the smith or a shrine (docs/forceweld.md).
- Silver and gold do not bind: they repair, and add at most 20% that wears off again.

**Items from before stay unbound.** Nothing is bound, changed or lost by the update, however much it was enhanced: old gear can be traded as before, until somebody enhances it again. The alternative, binding everything enhanced at the first login, would have bound borrowed gear to whoever happened to hold it that day.

## What being bound means

`IF_BONDACCOUNT` and the account in `bond_account` (`struct item`). One question decides everywhere: `bond_mine(cn, in)`.

| Way to change hands | Bound item |
|---|---|
| give to a player | only to characters of the same account, else a line says why |
| give to an NPC | refused |
| market | can't be offered (docs/marketplace.md) |
| trade window | refused when it is offered (docs/trade.md) |
| drop and pick up | anybody may walk by, only the account can pick it up. It decays like anything else |
| body of a player who died | the killer or a looter can't take it, neither one by one nor with "take all"; the owner can |
| grave keeper | when the body decays, into the owner's depot, still bound |
| depot of the character, depot of the account | allowed, as only the account opens either |
| sale to a merchant | pays as before, but the item is gone: it doesn't go on the shelf |
| trash bin, recovery | recovered as it was, bound. Never counts as trash when looting |
| area change, logout | travels in the item itself, so nothing can come apart |
| worn | `can_wear()` refuses it to other accounts; found on a wrong character at login it goes into the backpack |
| staff | a god who gives it to somebody binds it to that account (as for items bound to a character) |

Brundar in Aston frees an item again for essence and a part of its strength (docs/forceweld.md). Not gifts of Ishtar, nor what one was welded into (docs/starter-gear.md): they stay bound for good.

There is no mail and no clan store for items in 3.5, and the market takes nothing bound. What a clan lends to its members has its own rules: docs/armory.md.

If a character is moved to another account in the database, bound items it carries stay with the old account: staff can hand them over in the game (last row).

## Saves

Save version 4 (docs/saves.md). An older server refuses such a character instead of ignoring the binding.

## Gear caps

In the labyrinth and the random dungeons a worn item gives at most what is reasonable for the place, so a character decked out by a richer one can't walk through at the lowest level. It is the highest + an item for a character of that level could have (`level2maxitem()`):

| Place | Most per item and stat |
|---|---|
| Labyrinth, by part: 10, 15, 20, 25, 30 | +4, +5, +7, +8, +10 |
| Random dungeon, by depth: 10, 20, 30, 40, 50, 60 | +4, +7, +10, +13, +16, +19 |
| from depth 63 | no difference (+20) |

`CAP_LAB_LEVELS` and `CAP_DUNGEON_LEVELS` in `src/gearrule.h` move this by levels. The cap includes what gold and silver add. It counts per stat and item, so three stats on one item stay an advantage. Armor and weapon values, spells and potions aren't capped. Everything else is as before outside: clan spawners, pents and the clan dungeons have no cap.

A player is told when his gear is held back. Items aren't changed: `src/gearcap.c` looks at the place once a tick and `update_char()` counts less. The item tooltips use the same numbers.
