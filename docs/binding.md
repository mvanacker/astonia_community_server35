# Gear bound to an account

Whoever enhances an item binds it to his account. All characters of the account can use it (so own spawner alts can be decked out), nobody else can. Drops, orbs, stones and essence stay free to trade. Rules without world state in `src/bondrule.c` (unit test `tests/unit/bond_test.c`), the rest in `src/bond.c`.

## When an item becomes bound

- With an orb (`enchant_item()` in base.c). The first use on an unbound item only says what will happen; the player has to use the orb again within 30 seconds. An item that is bound already is enhanced at once.
- With a force weld, at the smith or a shrine (docs/forceweld.md).
- Silver and gold do not bind: they repair, and add at most 20% that wears off again.

**Items from before stay unbound.** Nothing is bound, changed or lost by the update, however much it was enhanced: old gear can be traded as before, until somebody enhances it again. The alternative, binding everything enhanced at the first login, would have bound borrowed gear to whoever happened to hold it that day.

## What being bound means

`IF_BONDACCOUNT` and the account in `bond_account` (`struct item`). One question decides everywhere: `bond_mine(cn, in)`.

| Way to change hands | Bound item |
|---|---|
| give to a player | only to characters of the same account, else a line says why |
| give to an NPC | refused. So the trader never holds bound items |
| drop and pick up | anybody may walk by, only the account can pick it up. It decays like anything else |
| body of a player who died | the killer or a looter can't take it, neither one by one nor with "take all"; the owner can |
| grave keeper | when the body decays, into the owner's depot, still bound |
| depot of the character, depot of the account | allowed, as only the account opens either |
| sale to a merchant | pays as before, but the item is gone: it doesn't go on the shelf |
| trash bin, recovery | recovered as it was, bound. Never counts as trash when looting |
| area change, logout | travels in the item itself, so nothing can come apart |
| worn | `can_wear()` refuses it to other accounts; found on a wrong character at login it goes into the backpack |
| staff | a god who gives it to somebody binds it to that account (as for items bound to a character) |

Brundar in Aston frees an item again for essence and a part of its strength (docs/forceweld.md).

There is no mail and no clan store for items in 3.5; the clan armory gets its own rules.

If a character is moved to another account in the database, bound items it carries stay with the old account: staff can hand them over in the game (last row).

## Saves

Save version 4 (docs/saves.md). An older server refuses such a character instead of ignoring the binding.
