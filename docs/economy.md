# Economy: where gold, items and experience come from and go

An audit of December 2026: every source and sink, what they are worth per hour, the ways to double or lose things that were found, and a proposal for the death penalty. Live numbers come from the telemetry (`gold`, `biggold` and `item` lines, docs/telemetry.md). Amounts are in G (100 silver); the code counts silver.

Read the per-hour numbers as a model, nothing here was measured with players. Kills and exp per hour are from `tools/builds/exprate.py` (normal player, typical gear, warrior; it models pentagrams only), mining from `tools/builds/minerate.py`. Drops were measured by creating every monster of every area 1,500 times with the server's own code and adding up what it carried. Merchants pay 75% to 95% of an item's value; 80% is used.

## What a player can earn per hour

| Level | Pentagram drops, sold | Ordinary monsters of the level, sold | Silver mine, sold | Mercenary pay on top, skill 10 / 25 | One step unlearned costs |
|---|---|---|---|---|---|
| 10 | 100 | 320 (zombies, area 2) | 16 | 65 / 160 | 2 |
| 25 | 95 | 480 (strong vampires, area 2) | 40 | 65 / 160 | 5 |
| 50 | 135 | 425 (knogers), students up to 2,600 | 80 | 60 / 150 | 10 |
| 75 | 110 | 510 (frawds), students up to 2,600 | 115 | 60 / 150 | 15 |
| 100 | 110, or 80 where there is exp | as at 75 | not modelled | 60 / 155 | 20 |

Assumed for ordinary monsters, a guess: 200 kills an hour at 10 and 25, 150 above. Trips to a merchant are not counted, so these are upper bounds.

- **Nearly all gold is made by merchants, not by monsters.** Few monsters carry gold (0.02G to 0.2G per kill on average, none in the pentagrams); they wear armor and weapons, and a merchant buys any number of those.
- **The Fighting School (area 37, levels 53 to 59) stands out**: its 23 students wear gear worth 20G to 27G each, five times what others of that level wear, and come back after 60 seconds, the default because `Fighting_School.chr` sets no `respawn`. Not played, so what stops a player in practice is open.
- **Swamp beasts (area 15, about level 25 to 33)** are the best steady gold for their level: every head brings 2G to 4.25G at Kelly's in Aston (the king's 8.75G), 400G to 850G at 200 kills an hour if there are that many.
- Only the gatekeeper, unlearning and what is bought take gold again and again. The big fees (professions, Caligar, Arkhata's teacher at 10,000G a step) come once or late, so the model says gold piles up; the telemetry will tell.

## Gold in

| Source | Where | How much |
|---|---|---|
| Monsters' purses | `create.c:996` made, `looting.c:177` and `do.c:1318` taken | 1 kill in `gold_prob` (mostly 25): `gold_base` + random, mostly 0.5G to 6.5G |
| Merchants | `store.c:81` price, `store.c:247` paid | value x (75% to 95%, by Barter, Trader and clan) |
| Trash bin | `player.c:919` | a third of the value, at most 8.35G; bringing it back costs the same |
| Chests | `base.c:1985` | once a day each: 1 in 4, on average d² x 0.01G where d is 20 to 130, so 1G a day in Cameron and up to 43G in the ice pentagrams |
| Sewer crates (1,044) | `sewers.c:219` | once a day each, 1 in 4; all of them about 500G, the best room about 1G per crate |
| Junk piles | `random.c:2324` | 1 in 10: up to 1G x level of the dungeon |
| Swamp beast heads | `aston.c:442` | 1.25G + 0.75G x size (1 to 4, the king's 10) per head, any number |
| Missions | `military.c:318`, `mission.c` | only for mercenaries: (demon level + 75) x skill / 30 silver per demon |
| Quests | `questlog.c`, the NPC drivers | gold only the first time: Cameron 1.25G to 6G each, Aston 25G, 25G and 5,000G (Kelly), forest 20G, 97G and 176G, Brannington 250G, 125G three times, Bran forest 1,000G, dug holes 5 x 250G to 500G, Arkhata 200G, 150G, 3,000G and 5,000G |
| Labyrinth 5 | `lab5.c:1019` | 500G twice and 7,500G twice per character |
| Shrine of braveness | `random.c:1873` | a tenth of a level's exp in silver, once per dungeon level |
| Warped world | `warped.c:331` | 0.1G x level², one of several random rewards |
| Ingredients | `cameron.c:2043` | five times the value, once per kind |

## Gold out

Merchants (105% to 155% of the value, `store.c:43`), professors (`professor.c:332`, `:347`), unlearning (`respec.c:103`), James' hint (level³ silver, `cameron.c:1092`), Exkordon's fines and entrance (`exkordon.c:412`, `:429`, `:743`), bribes there (20G to 100G), gatekeeper (100G a try, `gatekeeper.c:297`), founding a club (500G), Caligar's key and the dictionary (5,000G and 10,000G, `caligar.c:960`, `:986`), Arkhata's teacher (10,000G a step, `arkhata.c:684`), the shrine of bribes (gold becomes exp 1:1 in silver, once per shrine), money left on the ground (`expire.c:22`).

Moved, not made: bank (`bank.c:285`), purse and cursor (`player.c:827`), graves (`database.c:430`), clan and club money, trade between players.

## Items

- **In:** worn and carried things of monsters, random items (`create.c:967`), special items 1 in `special_prob` (mostly 100; four of five are potions), chests, quest rewards, merchants (always-stock is without limit), mining, plants once a day each, clan jewels, recovery.
- **Out:** merchants, trash bin, trash rule when looting, decay on the ground, use (potions, scrolls, orbs, materials), refining mistakes, quest hand-overs. Worn items stay on at death; the backpack goes to the body and then to the grave keeper, so dying destroys nothing.
- Items worth 100G or more drop once in several thousand kills. Valuable gear is made by players (silver, gold, orbs), not found.

## Experience per hour

| Level | Kills | Pentagrams | Solving | Missions | Together | Mine |
|---|---|---|---|---|---|---|
| 10 | 2,100 | 1,000 | 900 | 550 | 4,600 | 1,000 |
| 25 | 4,300 | 3,200 | 2,800 | 1,500 | 11,800 | 2,500 |
| 50 | 6,700 | 6,200 | 5,600 | 3,000 | 21,500 | 4,200 |
| 75 | 8,700 | 8,100 | 7,500 | 3,900 | 28,200 | 5,400 |
| 100 | 0 | 0 | 0 | 4,100 | 4,100 (15,900 for a daring player in the best gear) | not modelled |

Only once, or limited by the day: quests (repeats give 82% down to 15%, ten times at most, `questlog.c:209`), exploring (a tenth of a level per place, `base.c:2392`), demon shrines, random shrines, bones, the long tunnel, warped world, lollipops, labyrinth, the macro check (a twentieth of a level). Exp is destroyed only by dying (`death.c:415`).

## Problems found and fixed

Each has its own commit and a test in `tests/unit/economy_test.c` that fails without the fix.

| Problem | Effect |
|---|---|
| A player who carried nothing at all took the area server down at his next save (`database.c`, at most 85 seconds later) | crash at will, which opened the doublings below |
| Clan treasury written up to 20 seconds late and not at all at a shutdown | gold withdrawn just before was doubled, gold deposited was lost |
| Bodies on the ground at a shutdown | backpack and gold in them lost |
| Clubmaster handed an item | the gift was lost and an item of somebody else was linked to him as well |
| Clan jewel won with a full backpack | destroyed an item of somebody else |
| Dying where no body fits | worn items, backpack and gold all lost |
| `/logout` during the half second of dying, on a blue square | the death was escaped |
| Coming back to a character still in the game | the depot was taken for a copy that nobody got and stayed taken; what the grave keeper brought was lost |
| A login the player didn't wait for | the same |
| Failed sale in a shop; nomad's remembered dice | a leak; a sure win at small stakes |

## Known, not fixed: what a crash can double or lose

Proven by reading the code; not tried, and only possible when an area server crashes (or is killed) at the right moment. A normal shutdown is safe.

A character is saved when he leaves an area and otherwise every 85 seconds (`server.c`, `save_char(n, 0)`), each on his own. Whatever two places know at different times is doubled or lost when the area crashes in between:

1. A gives B an item, B leaves the area (saved at once), the area crashes: A comes back with his save from before, both have it. The same by way of the ground, and the other way round it is lost.
2. Clan money: 85 seconds of difference between the treasury and the purse, in both directions. Clubs write the club at once and the character later: a deposit is doubled, a withdrawal lost.
3. The depot is written on its own, before the character (`save_char()` queues two updates): a crash of the database connection between the two.
4. The grave keeper: `deliver_graves()` deletes the graves before the depot with the items in it is saved. Lost.
5. Bodies on the ground at a crash. Lost.
6. The trader NPC (`base.c`, `trader_driver()`) holds what was handed to him in memory. Lost at a restart, also a normal one, and when a partner has left.

Proposed as one piece of work, about the size of the recovery feature: mark both characters whenever something changes hands between them or goes into something saved elsewhere, and before anything of that is written, write all marked characters, depots and treasuries in one database transaction. Periodic backups go through the same call. For 5, write the grave when the body is made and delete it when it is emptied.

Small losses, left alone: a few NPCs and chests drop a reward when the backpack is full (in `caligar.c`, `brannington.c` and `sewers.c`), becoming a Seyan'Du with a full backpack.

## Looked at and ruled out

Followed through the code to the end, no way to double or lose anything: bank (amounts beyond the integer range too), purse and `/gold`, merchants' price limits and stacking of equal items in stock, the character's own and the account's depot, swapping in the depot, recovery, giving, taking and dropping, two looters at one body, a body decaying while open, a second login while the first is in the game, saving after an area change, the NPCs' ways of handing things back, trader double returns, alchemy, splitting and enhancing metals, smelters, professions, unlearning, the gatekeeper's refund, becoming a Seyan'Du, labyrinth gold, random shrines, missions, reopened quests, pentagram solves, parties and shared kills, the views into neighbouring areas (they only show).

## Death penalty: a proposal, not built

Today a death costs 4% of all experience. In minutes of typical play, from the same model (warrior and mage averaged up to 70, warrior above; pentagrams and missions, no quests):

| Level | Exp/h | Today: 4% of all exp | A: 360 x level | B: a minute per level, at most an hour | C: 5% of the current level |
|---|---|---|---|---|---|
| 10 | 5,400 | 400 = 4 min | 3,600 = 40 min | 800 = 9 min | 232 = 3 min |
| 25 | 14,100 | 15,600 = 1.1 h | 9,000 = 38 min | 5,000 = 21 min | 3,300 = 14 min |
| 50 | 25,600 | 250,000 = 9.8 h | 18,000 = 42 min | 20,000 = 47 min | 25,800 = 1 h |
| 70 | 33,900 | 960,000 = 28 h | 25,200 = 45 min | 33,600 = 1 h | 70,100 = 2.1 h |
| 75 | 29,400 | 1.27 million = 43 h | 25,200 = 51 min | 33,600 = 1.1 h | 86,100 = 2.9 h |
| 80 | 25,000 | 1.64 million = 65 h | 25,200 = 1 h | 33,600 = 1.3 h | 104,000 = 4.2 h |
| 90 | 22,400 | 2.62 million = 117 h | 25,200 = 1.1 h | 33,600 = 1.5 h | 148,000 = 6.6 h |
| 100 | 4,100 | 4 million = 979 h | 25,200 = 6.2 h | 33,600 = 8.2 h | 203,000 = 50 h |

A and B count the level as 70 above 70, where exp per hour stops growing. As code, B is `8 * min(level, 70) * min(level, 60)`: a player makes about 8 exp x level per minute from 10 to 70.

**Advice: B.** It is felt from the middle levels on, stays within 15 minutes and 2 hours from about level 20 to 95, and lets a newcomer off lightly, where A takes three quarters of level 10 at once. No constant percentage can do this, neither of all exp nor of the level: a level takes 1 hour at 10 and 132 at 90, so C is nothing at the start and a day's play at the top.

- Below level 10: no loss (today none below 5).
- Above 95 the model finds almost no exp for a normal player alone, so every rule is harsh there; a daring one in the best gear makes 15,900 an hour at 100, for whom B is 2.1 hours. Look again when there are monsters for that level.
- Dying again while in debt: keep today's rule. Five deaths in a row cost 3.2 times one, ten cost 5.2 times.
- One place to change: `death_loss()` in `combat.c`, which would get the level as well; `die_char()` and the shutdown save use it, `combat_golden.txt` and the build calculator follow.
- Check it with the telemetry after some weeks: `death` and `levelup` lines give the real exp per hour by level, and the 8 is the only number to tune.
