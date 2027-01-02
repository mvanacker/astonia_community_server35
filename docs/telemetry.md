# Telemetry

Every area server writes one `TEL` line per game event to its normal log (stdout in Docker), for balance, retention and bot-detection analysis:

```
TEL t=<unix time> a=<area> m=<mirror> ev=<event> key=value ...
```

| Event | When | Fields |
|---|---|---|
| `login` | a character enters this area server | `id lvl exp gold x y` |
| `leave` | a character leaves it (logout, area change, lag-out) | `id lvl secs` (time on this server), `dexp dgold` (change since entering), `cmds` (client commands received), `imean_ms isd_ms` (mean and spread of the gaps between commands) |
| `levelup` | a player gains a level | `id lvl exp hardcore` |
| `death` | a player dies without a save | `id lvl x y saves killer klvl kplayer` |
| `deathloss` | what it cost, right after `death` (or `saved` just before a shutdown) and not when a player killed him | `id lvl loss mins` (minutes of typical play to earn it back, by the model of `tools/builds/exprate.py`), `debt` (exp he was behind already), `hardcore` (0 or 1, docs/hardcore.md) |
| `hardcore` | a player becomes a hardcore character or gives it up | `id lvl`, `what` (join, leave), `deaths` |
| `starter` | a character gets one of the gifts for new characters (docs/starter-gear.md) | `id lvl`, `tier` (the level the gift is for), `worn packed` (pieces put on, things in the backpack), `spare` (pieces he had as good, not given) |
| `saved` | a save keeps a player alive | same as `death`, no killer |
| `move_wait` | a player's walk starts after a move command | `id ticks` (ticks the command waited for the previous action, usually the 4-tick idle, to end) |
| `bot_suspect` | a player shows signs of a bot (botcheck.c), at most every 10 minutes unless a new sign appears | `id timing path marathon` (0/1 each), `gap_mean` (ticks), `gap_cv` (spread of the gaps, permille of the mean), `distinct` (permille of the last 256 moves that went to a new tile), `active_min`. Staff see the same with `/suspects`. Nobody is punished automatically |
| `mission` | the governor pays for a mission, finished or ended early | `id lvl`, `type` (demons or silver), `demon` (level of the demons or of the part of the Mine), `done count` (slain or units dug, agreed), `secs` (since it was taken, -1 unknown), `exp pts pay` (silver) |
| `essence` | a demon lord leaves essence behind (`essence_drop()`) | `id lvl` of who killed it, `lord` (its level), `n` |
| `skillorb` | an orb of one skill (docs/skillorbs.md) | `what` (found or used), `id lvl`, `skill` (number of `src/server.h`); found: `lord` (his level); used: `plus` (the highest on the item), `stats` (how many it has now), `price` (strength paid on gear above +1, docs/skill-limit.md) |
| `weld` | a force weld is done | `id lvl plus stats` (how many the item has now), `n` (essences paid), `shrine` (its number, 0: the smith) |
| `unbind` | an item is freed from an account | `id lvl plus` (before), `n` (essences paid) |
| `craft` | gear or potions are made (docs/crafts.md) | `id lvl what` (recipe: potions from 0, gear from 64), `tier n`, `master` (who lent his mastery, 0: nobody), `silver hide part` (used) |
| `craftlearn` | an account learns a recipe | `id what how` (study, with `tier`: up to this one; book, teacher, try) |
| `craftmaster` | an account chooses or changes its mastery | `id lvl craft was` (1 alchemist, 2 smith, 3 enhancer), `n` (essences paid) |
| `craftorb` | three orbs become one (switched off) | `id from to` |
| `craftdrop` | a monster leaves a hide, a demon part or a recipe book | `id lvl mob what` |
| `craftmine` | an account's mining level goes up | `id lvl mining` |
| `craftstart` | a character's professions of 3.5 become crafts at login | `id lvl prof` (points that went), `miner` (his skill), `exp` (given back) |
| `trade` | two players traded in the trade window (docs/trade.md) | `id1 lvl1 items1 worth1 gold1` (what the first one gave: number of items, their value and the gold, both in silver), the same with 2, `secs` the window was open |
| `borrow` | a member borrows from the clan armory | `id lvl clan nr`, `need` (the level the item asks for) |
| `dungeon` | random dungeons (docs/random-dungeons.md) | `what`, `nr` (the same for all lines of a dungeon), `depth size` (players). `slain` and `of` count an elite as three. `open`: `id lvl type` (0 crypt, 1 mine, 2 robbers' den) `seed tries monsters of`, `shrine` (0 none, 2 military, 3 enhancement, 4 welding, 5 old). `door`, the boss's door opens: `secs slain of`. `elite`, a line for each who helped to slay one: `id lvl secs kind` (6 fast, 7 knight, 8 warded, 9 fire, 10 lightning, 11 frost), `nth` (his how manieth in this dungeon), `exp gear orb`. `boss`, a line for each member: `id lvl secs slain of pay` (percent), `first exp pts gear orb`, and another with `later=1` if monsters slain afterwards brought him the first time, an item or an orb. `shrine`: `id lvl shrine` (as above), `pay amount`. `closed`: `why` (done or empty), `secs slain of done kept` (things for the grave keeper) |
| `orbshrine` | a shrine of enhancement strengthens an orb | `id lvl depth n` (strength gained) |
| `grouploot` | a party's kill gave loot to more than one member (docs/looting.md) | `id` (the killer), `class lvl` (of the monster), `members`, `items worth` (things made for the others and their value in silver), `gold` (silver beyond what the monster had) |
| `classpick` | a player chooses or changes a class skill (`docs/classes.md`) | `id lvl`, `what` (pick, change, or anew: an old character gives up having them all), `skill from` (numbers of `src/server.h`, 0: none), `essence` (paid) |
| `lord` | the demon lord after a mission (missionlord.c) | `what`: `came`, `slain`, `lost` (the kill was not the hunted's), `won` (the hunted died or was saved), `left` (`why`). `id lvl` of the hunted, `dense` (came in dense pents), `demon` his level, `count` of the mission, `hp`, `secs` the fight took; for `slain` also `exp pts pay stones essence orb`, `hits misses` of his marked attacks, `party` |
| `gold` | every 5 minutes and at a shutdown, one line per source and band of levels that moved gold for good | `src`, `lvl` (first level of the band: 20 is 20 to 29), `n` (how often), `in out` (silver that came into purses and left them) |
| `biggold` | a single sum of 1,000G or more, at once (it is in the sums too) | `id lvl src amount` (silver, negative: paid) |
| `item` | an item worth 100G or more comes into the game or leaves it | `id lvl src`, `act` (new or gone), `value` (silver), `item` (its ID), `name` |
| `saves` | once a minute while a player is in the game | `groups` (transactions), `chars` (characters in them), `kb` (length of the queries), `db_ms` (time of the database thread for them), `oldest_s` (the longest any player in the game, connected or not, had gone without a save; docs/saves.md) |
| `saverefused` | **look into each one**: a save was not written at all, because a row did not belong to this area (docs/saves.md, "Exchanges"). Everybody in it was sent back to his last save | `why` (chars or depot: whose row isn't ours; earlier: it builds on one that was refused just before), `chars ids` (how many characters, and their numbers), `leaving` (of them on their way out: they come back as last saved), `gifts` (to a clan armory; those go to the grave keeper) |
| `marketoffer` | something is put up for sale (docs/marketplace.md) | `id lvl units price` (silver for one), `item` (name), `need` (lowest level) |
| `marketsale` | a purchase at the market | `id lvl` of the buyer, `units total` (silver he paid), `cut` (silver gone from the game), `item`, `need`. Who sold what at which price is in the table `market_sale` for 90 days |
| `marketpickup` | somebody picks up what waited at the market | `id lvl gold` (silver), `things rows` |
| `savelate` | **look into each one at once**: the database can't write a save. It is kept and tried again (docs/saves.md, "When the database can't write") | `what` (FAILED the first time, WAITS every 10 seconds, ALARM every 3 minutes, OVER when it is through, GIVENUP by staff with `/latesaves`, LOST at a shutdown), `why` (error and its number, `noanswer` when the database thread hangs), `ids` (characters), `tries`, `secs`, `waiting` (saves in the line) |
| `stash` | gold or an item worth 100G or more goes into or out of an account's stash (docs/stash.md) | `id acc lvl`, `act` (in, out, pay: a fine paid from the bank), `what=gold`: `amount bank` (silver, and what is there afterwards), `what=item`: `value` (silver), `item` (its ID), `name` |
| `stashwait` | an area had to wait for a stash another one had, or gave up | `acc ticks tries`, `failed` (1: gave up). `failed` lines mean an area that holds stashes and doesn't answer |
| `online` | once a minute | `players`, `chars` (characters in use, monsters included), `tick_us tick_max_us` (average and longest work of one tick in microseconds; 41,666 is all the time there is), `slow` (ticks over that) |
| `pents` | once a minute in a pentagram area where demons died by players, and when `/pents` is used | `dense` (0/1, `docs/pentagram_quest.md`), `players`, `kills` (demons), `groups` (groups finished), `more` (groups called on top for parties), `swings` (blows of players at demons, without Surround Hit), `hits` (those that did damage, Surround Hit included), `demon` (average level), `exp` (kill exp before sharing) |
| `raredrop` | a player finds something rare in a monster (docs/fair-randomness.md) | `id`, `what` (`gear`, `anyslot`, `armor`, `rolled`), `monster` (its level), `members` who share the kill, `item` (name) |
| `pentitem` | a demon of dense pents is made with a magic item or demon armor. What players find is in `raredrop`: theirs is rolled when he dies | `demon` (level), `gear` (1: demon armor), `item` (name) |

Sources of `gold` and `item` (`src/econ.h`): `loot` (monsters' bodies; what is put back counts as out), `chest`, `quest`, `heads` (the swamp beast heads bought in Aston), `shop`, `mission`, `shrine`, `junk` (trash bin and recovery), `fee` (professors, unlearning, gatekeeper, fines), `clan` (into and out of clan and club money: moved, not made), `decay` (left on the ground; level 0), `market` (the market's cut of a sale, out only), `god` (staff, whatever they did). Gold that only changes hands (players, bank, graves, the cursor) is not counted. Not covered for items: rewards NPCs hand over, orbs and materials used up, chests; the item log (`ilog`) has every movement of every item. Adding up costs a few instructions per event and nothing per tick; a new faucet needs one `econ_gold()` line. The gold in the world grows by all `in` minus all `out` without `clan`; more than that is a leak or a dupe:

```
docker compose logs server | grep ' ev=gold ' | grep -v 'src=clan\|src=god' | sed 's/.*in=\([0-9]*\) out=\([0-9]*\).*/\1 \2/' | awk '{i += $1; o += $2} END {print (i - o) / 100 "G"}'
```

A session spanning several areas is the sequence of `login`/`leave` pairs with the same `id`. Very small `isd_ms` with many `cmds` (machine-regular input) is a bot signal for the anti-macro work in Phase 1.

Example, from Docker:

```
docker compose logs server | grep ' TEL ' | sed 's/.*TEL //'
```
