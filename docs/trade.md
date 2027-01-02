# Trade between two players

A window in which both see what they give and get, and nothing changes hands before both have said yes twice. Asked for by the user on 2027-01-02. Messages: docs/protocol.md, "Trade window". Rules: `src/traderule.h`, `src/traderule.c` (unit test `tests/unit/trade_test.c`), the game's side: `src/trade.c`. The trader NPCs are gone; who wants to sell to anybody uses the market (docs/marketplace.md).

## How it goes

1. **Ask.** The other gets an invitation for 30 seconds. It is a message only: nothing is opened, stopped or blocked. He can say no, and then the same player can't ask him again for 30 seconds. Asking is possible every 5 seconds. Who is on the other's ignore list can't ask. If both ask each other, that is a yes.
2. **First screen.** Up to 12 items of the backpack and gold from each side. The items stay in their owner's backpack, only marked.
3. Every change takes both acceptances back, marks what changed for 10 seconds and locks accepting for 3 seconds.
4. **Second screen**, once both accepted: everything written out with all bonuses, nothing can be changed. Both confirm; that is locked for 3 seconds too. "Back" leads to the first screen, and nothing is accepted there any more.
5. **The exchange** happens in one go in one tick, and both are saved together.

Warnings: one side gets nothing; the other took something back, exchanged it or lowered his gold since the trade began; his offer changed since the second screen was shown last. Adding something is no reason for a warning, or there would always be one.

## Who can trade

Both are players of the same area and mirror, at most 3 tiles apart, in sight of each other, out of combat (the rule for regeneration while moving, so a few seconds after the last blow too), alive, connected, with a client that has the window, and could not attack each other (arena, clans at war), as for giving something by hand. It is checked every tick, and whatever stops being true ends the trade. Nothing has moved then, so nothing has to be put back. An invitation lasts while both are there; who walked too far away can step closer and say yes.

**Hardcore** characters trade like everybody else: docs/hardcore.md has no limit on giving and taking, so there is none here. If one is decided, `standing()` in `src/trade.c` is the place.

## What can't be offered

| What | Why |
|---|---|
| bound to an account or to a character | the other could do nothing with it. Also between characters of one account: they can't be in the game together, and the depot is there for that |
| borrowed from the clan armory | it is the clan's |
| quest items, items of the labyrinth, what can't be dropped | as by hand |
| money in the backpack | it has a field of its own |
| what the other can't carry (a second clan jewel) | he would have to refuse it |
| anything worn, or on the cursor | only the backpack counts |

Room in both backpacks and the most gold a purse holds here (20,000,000G, so no number overflows) are looked at when somebody accepts and once more at the exchange. What he gives away counts as room.

## Against cheats

- **On offer is locked**: the item can't be moved, worn, used, dropped, sold, sorted or handed to an NPC (`trade_locked()`, asked by `swap()`, `use_item()`, `equip_item()`, the dialogue window, the market and `/sort`). The gold on offer isn't spent at the market either (`trade_gold_offered()`). Crafts, welds, unbinding, Demon Essences and magic stones that pay for something leave it out too. Automatic potions and recalls take another one.
- **And it is compared.** Plenty of scripts take things out of a backpack, and a lock in each of them would be forgotten in the next one. So the trade keeps a copy of every item on offer and compares number, serial, place and the whole content every tick and before every step. What is gone or different counts as a change by its owner: acceptances gone, marked, warned about, back to the first screen. The same for gold that isn't in the purse any more.
- **Revisions**: who accepts says which offer he saw. A click that crosses a change on the way does nothing.
- **One trade at a time**, found by the character, never by what the client says. The client's trade number only tells apart old messages.
- Numbers from the client are checked for range before anything is looked up, and the length of every message too. Amounts are unsigned and compared with the purse, so there is no negative gold.
- Everything is checked again at the exchange, all of it before the first thing moves. From there nothing can fail.
- Who leaves the area, loses his connection, or whose lag control took over, is out. A character's number used by somebody else isn't him (serial and connection are compared).

`tests/unit/tradeplay_test.c` plays two and three clients against the real server code with random and with broken messages and counts all items and gold all the time; `tests/unit/exchange_test.c` kills the server at every point of a trade; the smoke test trades for real.

## Records

One `trade` line in the telemetry (docs/telemetry.md), one line in the item log for each item and one for the gold on each side, and both players read in the chat what they gave and got.

## Numbers chosen here

12 places, 3 tiles, 30 seconds, 5 seconds, 3 seconds: as asked for. 10 seconds for the mark, 30 seconds after a no, and 20,000,000G: proposals, all in `src/traderule.h`.
