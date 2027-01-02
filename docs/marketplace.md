# The market

One market for the whole world (Astonia 4). Players offer goods at a price for one, others buy any number from the cheapest offers, whoever they belong to. It took the place of the trader NPCs. The model is the auction house of WoW: Forever, where alike goods are sold by the unit.

Code: `src/marketrule.c` (rules and arithmetic, no world state), `src/market.c` (database and game), the keeper's driver in `src/base.c`. Tests: `tests/unit/marketrule_test.c`, the market scenarios in `tests/unit/exchange_test.c`, `market()` in the smoke test, and `tests/stress/market.sh`: real MariaDB, three areas, players who come and go, killed servers and cut connections for a minute, and then everything is counted.

## For players

- **Market keepers** stand where the traders stood: one in Cameron, three in Aston, four in Brannington. A click on him, or the word "market", opens the window. All see the same offers. Everything needs a keeper within 10 tiles. `/market` tells anywhere what waits for you.
- **Buying:** pick a line, say how many, see what it costs in all, buy. The goods come straight into the backpack, the gold is what you carry. If somebody was faster and it costs more now, nothing is bought and the new total is shown. What doesn't fit into the backpack can't be bought.
- **Selling:** pick something in the backpack, say how many and the price for one. The suggested price is filled in. The market keeps 5% of what is sold, nothing for offering. An offer can be taken back at any time; what is left of it then waits to be picked up.
- **Picking up:** what your goods brought, and what you took back, waits at every market keeper, as long as you like, for all characters of the account. One line per offer, taken one by one or all at once.
- Something sold? You are told in the chat wherever you are, and at the next login what waits.
- Hardcore characters use the same market.

## What is alike

**Alike things are sold by the unit, and two things are alike only if nothing a player can see or use differs** (`market_key()`): name, description, look, every bonus and requirement, level, class, strength and complexity, merchants' price, what it does and what is left in it, flags. So a potion that lasts 20 minutes never shares a line with one that lasts 30, nor an orb with a stronger one. An unfinished potion says what is in it. Left out is what says nothing: who had it last, the order of the bonuses, and which flowers a finished potion was made of.

Silver, gold, Demon Essence, the crafts' hides and demon parts and the keys of the warped world are stacks. One unit of a stack is the thing that is sold, so offers of 40 and 4,000 silver are in one line, and a pile from a chest is the same as what a miner digs. **A new kind of stack needs a line in `kinds[]` in `marketrule.c`**, or a stack of it is sold as one piece.

**Gear (whatever can be worn) is sold piece by piece**, each in a line of its own with all its bonuses, requirements and its condition. Its key, used to find what the same piece was sold for, leaves out how worn it is.

**Stones and orbs of different strength are not alike**, so stones of demons of different levels are in lines of their own. With the switch of docs/skill-limit.md old ones are converted here as everywhere (`strength_convert()`): what is offered has been converted when its owner was loaded, what was offered before the switch when an area server starts, and what waits to be picked up when it is taken. So no old stone stays in the market.

Not accepted (`market_accepts()`): bound to a character or an account, lent by a clan's armory, needed for a quest or the labyrinth, given by Ishtar, money, burning torches, and what can't be dropped, stored or thrown away. What is on offer in the trade window (docs/trade.md) can't be sold, and the gold on offer there not spent, before it is taken back; what is bought goes into no stack that is on offer.

## Prices

- **Order:** the cheapest offer first. Of offers with the same price, the oldest.
- **The cut** is 5% of everything an offer has brought so far, rounded down. So selling one by one costs the same as selling all at once.
- **The suggested price** (`market_suggest()`) is what the buyer in the middle paid in the last 14 days. First everybody's own price is worked out, all he paid divided by all he got; then these are put in order and the middle one counts (of an even number the lower). **Every account counts the same, however much it bought**, so a ring of friends who sell to each other moves the price beyond what the others paid only if they are as many accounts as all the others together. There is a suggestion only if at least four accounts bought from at least two, and together a real amount (worth 5G to a merchant, at least two pieces; nobody counts for more than a quarter of it). If the price is less than what merchants pay, there is none.
- **Without a suggestion** the window shows what merchants pay (at most 95% of a thing's value, `market_merchants()`) and the cheapest offer, and the seller sets the price himself. It warns whoever asks for less than a merchant pays.
- Highest price for one: 10,000,000G.

## Locked accounts and staff

- **What a locked account offers is neither shown nor sold** while it is locked (`banned`, `banned_till` or too much karma, the same as for the login), and comes back with it. Its goods stay where they are, and nobody has to remember them. What was sold before waits for it.
- `/marketoffers <character>` shows staff all offers of an account with their numbers, `/marketremove <number>` takes one off the market. The goods wait for the seller, he loses nothing. Who did it is in the log.

## Limits

**30 places for an account**: every offer takes one, and so does every thing (not gold) that waits to be picked up. With fewer, somebody who sells gear piece by piece would always be out of places; with more, or without counting what waits, the market would be a free depot. **Offers don't run out**: a place that is taken is reason enough to take an old offer back, and there is no deposit to lose.

A purchase can be made up of at most 100 offers, a list has 12 lines a page.

## Never twice, never lost

Goods and gold are always in exactly one place in the database: with a character, in `market_offer`, or in `pickup`. They move only in the transaction that saves the character (docs/saves.md, "Exchanges"), as a step of it:

| Step | What it does |
|---|---|
| `O` offer | the goods have left the backpack; they become an offer, or wait in `pickup` if all places are taken |
| `B` buy | the gold has left the purse; the cheapest offers are locked, and if the number is there for that much gold, they shrink, the sellers' gold and the goods are written to `pickup`. If somebody was faster, the buyer's gold is |
| `T` take | something from `pickup` is in the character's hands now, so it leaves the table |

What a purchase brings is handed over a moment later with a `T` step, so to the player it comes straight into the backpack. If the server dies in between, it waits to be picked up.

- **A row on its way to a character is claimed** for him (`claim`), so it isn't handed out twice. The claim ends with the `T` step, or when the character is loaded from the database again. A claim of a character who isn't in the game counts for nothing, so nobody who is gone blocks anything.
- **A save that waits** because the database can't write (docs/saves.md) keeps its steps and does them when it can. What is for sale is looked at only then, so if somebody was faster meanwhile the buyer gets his gold back.
- **A refused save** (a row isn't ours) never happened: he goes back to his last save and has what he offered or paid, and what was on its way to him waits again.
- **The gold of an offer is in one row of `pickup`, or in two**: if more is sold while a row is on its way to the seller, the new gold gets a row of its own, and the first one can come back (he left, his purse was full, he was dead). Every sale pays into one of them only.
- **Deadlocks** are tried again, also those the database only tells when the answer is fetched. If the answer to a claim or a commit is lost, the market looks what became of it before it says anything.
- **Two buyers for the last one:** the rows are locked, the second one finds it gone and gets his gold back within the same moment.
- Taking an offer back moves it to `pickup` in a transaction of its own; no character is part of it.

`pickup` is general on purpose: an account, where it comes from (`source`), a text, gold, an item and how many. A mail system can use it as it is.

If `struct item` changes, the items in both tables and the keys must be converted; an assertion in `marketrule.c` is a reminder.

## Messages

`EXT_CL_MARKET` (17) and `EXT_SV_MARKET` (22). Little-endian; a string is its length (u8) and that many bytes in Latin-1. Prices and sums are in silver. Ignore extra bytes at the end.

Client to server, by the first byte:

| Kind | Fields after the kind |
|---|---|
| 0 hello | version u8 (1): this client has the window. After every login and area change (at `SV_LOGINDONE`). Answer: kind 6 |
| 1 list | number u8 (comes back in the answer), category u8 (0 all), order u8 (0 name, 1 cheapest, 2 dearest, 3 lowest level, 4 highest level), page u8, slots u16 (0 all), bonus u8 (its number, 255 none), at least u16, level from u8, level to u8, search string |
| 2 ladder | piece u32 (0: sold by the unit), key 16 bytes |
| 3 quote | backpack slot u8 (30 to 69): what about selling this? |
| 4 mine | nothing |
| 5 buy | piece u32, key 16 bytes, how many u32, the total he agreed to u32 |
| 6 offer | slot u8, mark u32 (from the quote, so nothing else can be sold by mistake), how many u32, price for one u32 |
| 7 take back | offer u32 |
| 8 take | row u32, 0 for all |
| 9 close | nothing |

Questions (1 to 4) are answered one at a time; of each kind only the last one asked counts, so a client may ask with every key pressed in the search field. 5 to 8 are answered with a result (kind 5), at most four a second. All need an open window.

Server to client:

| Kind | Fields after the kind |
|---|---|
| 0 open | the keeper's `cn` u16, cut in percent u8, places u8, highest price u32, his name string. The player talked to a keeper |
| 1 list | number u8, page u8, is there another page u8, lines u8, and for each: key 16 bytes, piece u32 (0: sold by the unit), cheapest price u32, how many others offer u32, how many he offers himself u32, *thing* |
| 2 ladder | key 16 bytes, piece u32, how many fit into one place of the backpack u32, *worth*, steps u8, and for each: price u32, how many u32, cheapest first, without his own |
| 3 quote | slot u8, mark u32, refused u8; if not 0 then a string says why and nothing follows. Else: units he has in the backpack u32, free places u8, *worth*, *thing* |
| 4 mine | offers u8, and for each: offer u32, price u32, left u32, of how many u32, *thing*. Then rows u8, is there more u8, and for each: row u32, source u8 (1 sold, 2 taken back, 3 bought, 4 gold back), name string, sold units u32, gold i64, units of the thing u32, age in seconds u32, sprite u32 |
| 5 result | code u8, number i64, text string. 1 bought (number: paid), 2 nothing bought, it costs more now (the new total), 3 nothing bought, there are only so many (how many), 4 offered, 5 taken back, 6 picked up (gold), 7 it didn't work |
| 6 waits | gold i64, things u16: what waits to be picked up. After hello, and whenever it changes |
| 7 closed | nothing. He walked away from the keeper |

*thing*: sprite u32, name string, lowest level u8, category u8, lines u8, and for each: type u8 (1 bonus, 2 requirement, 3 note), text string.

*worth*: suggested price u32 (0: none), where it comes from u8 (0 none, 1 sales), cheapest offer of others u32, how many others offer u32, how many were sold in 14 days u32, what a merchant pays at most u32.

Categories: 1 metals and stones, 2 orbs, 3 potions, 4 scrolls, 5 ingredients, 6 weapons, 7 armor, 8 jewelry, 9 other. Slots, by bit: 0 head, 1 neck, 2 body, 3 arms, 4 belt, 5 legs, 6 feet, 7 left hand, 8 right hand, 9 earrings, 10 left ring, 11 right ring, 12 both hands.

Between areas, channel 1050 carries every sale (`<account> <silver> <units> <name>`), so the seller hears of it wherever he is.

## Telemetry

`marketoffer`, `marketsale`, `marketpickup`, and the cut as source `market` of the `gold` lines (docs/telemetry.md). Every sale is in the table `market_sale` for 90 days.
