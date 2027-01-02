# Dialogue window and quest markers

Clicking an NPC opens a window with their text, the goal and reward of the quest, and choices. Markers over heads show who has something for you. Decided by the user 2026-12-30: typing keeps working and typed words stay as secrets, quests still start by themselves, the window lets you hand in at once, and no NPC text is rewritten. The messages are in docs/protocol.md (`EXT_SV_DIALOG`, `EXT_SV_MARKER`, `EXT_CL_DIALOG`); both are only sent to a client that asked for them, everyone else plays as before.

## How NPCs talk (unchanged)

Each NPC is a driver with a `switch` over a state saved on the player (`gwendy_state` in `struct area1_ppd` and so on). Seeing a player (`NT_CHAR`) says one line and moves the state on, at most every 5 seconds. Text the NPC hears (`NT_TEXT`) goes through a word list ("repeat", "aye"), and an item it is handed (`NT_GIVE`) is checked against item and state, pays and moves the state on. `questlog_open()` and `questlog_done()` keep the quest log.

## Design

**The drivers stay the only place with quest logic.** The window doesn't have its own dialogue tree. The server plays the driver and catches what it says:

- *Open*: if the NPC is walking or casting, the server waits up to 3 seconds. Then the NPC gets private `NT_CHAR` messages until it has nothing more to say, so the whole briefing lands in the window at once instead of a line per 5 seconds.
- *A choice* is one of: a word the driver already knows, sent as if typed (`NT_TEXT`); an item from the player's cursor or backpack, handed over as by hand (`NT_GIVE`); an old quest opened again (`questlog_reopen()`); or farewell. After each, the driver is played until it is quiet, and what it said is the next page.
- The driver's hook is one test, `dlg_talking(cn, co)`: while the window plays this NPC for this player, the "once every 5 seconds" and "busy with someone else" pauses don't apply.
- **Nobody walks off in the middle of a talk.** Who has a daily walk (William between his hut and the fire, everybody else with a place for the day and one for the night) waits while a player has his window open: until it is closed, and for two minutes after the last click at most. `secure_move_driver()` asks `dlg_holds()`, so every driver that goes to its place by it is covered. Fights don't use it, and somebody hurt since the last click isn't held. Merchants' stores keep their opening hours.
- Everything happens inside one tick on a message queue of its own, so other players' messages can't mix in.

The code is `src/dialogue.c`.

**A table (`src/dialogue_table.c`) says what the driver can't be asked without side effects**: which states belong to which quest, what is handed in where, and goal, reward and choice labels. Markers and choices come from it. `tests/unit/dialogue_test.c` and `dialogue_areas_test.c` play the real drivers in every state against the table, so the two can't drift apart.

What the player sees and what happens when:

- **Chat**: lines not heard before are spoken aloud as always. Lines the window only repeats go to the window alone, so clicking an NPC twice doesn't fill the neighbours' chat.
- **Coming back** with the quest open: a short greeting, the goal with its progress, and "Tell me again." If the item is in the backpack or on the cursor, handing it in is the first choice, also on the very first visit.
- **After handing in**: the thanks and, if there is one, the next quest's briefing on the same page.
- **Done quests** the quest log can reopen: "Is there old work I could do again?", then the quest (or a page of up to 4). Same rules as in the quest log (10 times, one per series), less exp each time, no gold.
- **Quests that depend on others**: the driver stays silent as before; no marker, and no offer.
- **Level**: early quests stay open at any level (decided by the user 2026-12-30); only Kelly (22, 56) and Thomas (19) look at the level, as before. Below the quest log's recommended level the marker carries a bit, so the client can draw a duller exclamation mark, and the quest box has the level range.
- **Walking away** more than 6 straight tiles (4 diagonal ones; `char_dist()` over 12), losing sight, dying, logging out or changing area closes the window. Nothing is lost: the state is where the driver left it.
- **Fights**: talking never protects or stops you. Losing hitpoints closes the window.
- **Two players at once**: every player has their own window and the NPC serves both; without a window the old rule stays (one listener at a time).
- **Maren** explains what unlearning does, what it costs and how to type it. Up to three choices lower the values that give back the most experience (the server doesn't record what was raised last); the rest are typed, since a character has far more than fit.
- **Merchants**: a click opens the store at once, with no page in between. The same with a market keeper and the market (docs/marketplace.md).
- **Words the NPC marks** in its text (colour 4: "advice", "Aye", Ruby's modifiers) become choices by themselves. That covers James, Sir Jones, Ruby, the Governor and the professors without a line of data; a word that isn't marked stays a secret.
- **NPCs whose words need a name or amount** (bank, club master, arena managers), and the Gatekeeper: marker only for now, they stay typed. Their windows need input fields.

Markers, highest first: question mark (can hand in), exclamation mark (has quest text you haven't heard), waiting (your quest is open), bag (merchant), useful, none. James and Thomas get the exclamation mark although the quest is handed in elsewhere, since that is where it starts.

## Quests of Cameron and Aston

States are those of the giver. "Hand in" lists the states in which the driver takes the item.

| Quest | Giver | Told in | Waits in | Hand in | Needs first | Reward (first time) |
|---|---|---|---|---|---|---|
| 0 Lydia's Potion | James 0-2 or Lydia 0-3 | 0-3 | 4 | Lydia 0-4: potion | | 15 exp, a potion |
| 1 Find the Magic Item | Gwendylon | 0-4 | 5 | 0-5: first skull | | 75 exp, 1.25G |
| 2 The Second Skull | Gwendylon | 6-8 | 9 | 6-9: second skull | quest 1 | 150 exp, 2.50G |
| 3 The Third Skull | Gwendylon | 10-11 | 12 | 10-12: third skull | quest 2 | 300 exp, 4G |
| 4 Kill the Foul Magician | Gwendylon | 13-15 | 16 | 13-16: fourth skull | quest 3 | 800 exp, 6G |
| 5 Bear Hunt | Yoakin | 2-3 (0-1 small talk) | 4 | 0-4: bear's teeth | quest 9 | 600 exp, 5G |
| 6 A Fool's Request | Nook | 5-10 (0-4 small talk) | 11 | 5-11: cap | quest 3 | 400 exp |
| 7 Mages Gone Berserk | Guiwynn | 0-4 | 5 | 0-5: potion | quest 4 | 800 exp, 2.50G |
| 8 The Recipe for Happiness | Guiwynn | 6-7 | 8 | 6-8: recipe | quest 7 | 900 exp, 5G |
| 9 Knightly Troubles | Logain | 0-4 | 5 | 0-5: note | quest 8 | 1200 exp, 5.50G, key |
| 17 The Unwanted Tenants | Reskin | 4-6 (0-3 ingredients) | 7 | 7, guild master killed: just talk | quest 9, Terion's story | 1250 exp, a recipe |
| 10 Loisan's House | Seymour 0-8, or Logain from level 8 opens it and sends them to him | 0-8 | 9 | 9: skull | | 850 exp, army rank |
| 11 The Silver Skull | Seymour | 10 | 11 | 11: silver skull | quest 10 | 1000 exp, army points |
| 12 Find Loisan | Seymour | 12-14 | 15 | 15: note | quest 11 | 1500 exp, army points |
| 13 Jeepers Creepers | Kelly | 2-4 (0-1 greeting) | 5 | 0-5: head | quest 12 | 1850 exp, army points |
| 14 Underground Park Shrines | Kelly | 6-8 | 9 | 9, new shrines found: just talk | quest 13 | exp and army points per shrine |
| 15 In Search of Clara | Kelly | 10-14 | 15 | 15, spoke to Clara: just talk | quest 14, level 22 | 2500 exp, army points |
| 60 The Emperor's Plaque (with 54) | Kelly | 17-24 | 25 | 25: plaque | quest 15, level 56 | 160000 exp, 5000G |
| 16 The Astronomer's Notes | Gerassimo | 0-3 | 4 | 0-4: notes | | 5000 exp, 25G |
| 18 The Toughest Monster | Sir Jones, sent by Thomas | 1-8, asks in 5 and 7 | 9 | 10: just talk | level 19 | 7500 exp, 25G if you haggled |
| 19 The Toughestest Monster | Sir Jones | 12-13 | 14 | none, the kill pays | quest 18 | 12000 exp |
| 20 Wanted: Occult Staff | Carlos | 0-4 | 5 | 0-5: staff | | 40000 exp |

Terion tells stories in step with Gwendylon's quests and Reskin's; Geronimo mutters the way through the telescope garden to himself; the Governor has missions without a daily limit, their state is in `struct military_ppd`: his marker is the question mark when one is solved and "waiting" while one runs. He marks at most 4 words per answer, so length, level, silver, hearing it again and ending it are all choices; any other level is typed ("level 45").

## The other quests

Same shape, a row per quest in `src/dialogue_table.c` and the hook in the driver. Items of several-item quests are in `handins[]`, progress ("2 of 3") in `collections[]`.

| Quests | Giver (driver) | Handed in |
|---|---|---|
| 21 The Swamp Beast | Clara (swamp.c), after Kelly's report | kill, then talk |
| 22, 23 | William (forest.c); the Imp counts the bears | bears: talk to the Imp; mantis |
| 24 | Hermit (forest.c), after quest 23's story | kill, then talk |
| 25-28 | Guild master (exkordon.c), members only | "I am done"; barrels burnt: talk; agreement; golden lockpick |
| 29 | Sanwyn (exkordon.c) | three papers, paid one by one |
| 30, 31 | Skeleton, Cervik (exkordon.c) | cross; poison |
| 32-34 | Kalanur, Kir Laas, Kir Garan (nomad.c) | 100 ounces of salt; letter; statue |
| 35-37 | Imperial Commander (below_aston2.c) | book; contraband, paid one by one; kill, then talk |
| 38, 39 | Aristocrat, Yoatin (bran_forest.c) | amulet; bear head |
| 40-44 | Count, Brenneth, Spirit (brannington.c) | jewels, paid one by one; dagger, potion, journal; relic |
| 45, 46 | Broklin (brannington.c) | pickaxe; kill, then talk |
| 55-59 | Glori, Homden (caligar.c) | training grounds watched, obelisks, key parts, key: talk; ring |
| 64-78 | Brannington's guard (64, brannington.c), Arkhata (arkhata.c) | items; kills; 71 letters and 76 notes one by one; 75 and 76 against the clock |
| 47-53 | Dwarven chief and shaman of Grimroot | only names in the quest log: there is no driver in this repository |
| 61 | Carlos (aston.c), level 26, a state of its own beside quest 20 | scroll |
| 62, 63 | Rouven (below_aston2.c), after Carlos | skulls seen, then talk; journal |

Windows without a quest log quest: barkeeper and thieves' guards of Exkordon, Broklin's trade, Grinnich, Shanra, the salt traders and dice players, Arquin and the smith of Caligar, Fiona's fights, Gregor and Johan, the captain, the judge and the freed student.

Things that differ from Cameron and Aston:

- **One driver, several people**: the nomads share a driver and so do the monks. `dlg_id()` gives each a number of their own (`DLG_NOMAD + nr`, `DLG_MONK + 1` to `4`).
- **One person, two quests at a time**: Carlos has the ritual (61) and the staff (20), each with its own state. `dlg_topic()` says which one he is about now: what he has begun to tell, then whatever he is brought, then what is untold, the ritual before the staff. His driver asks it too, a window tells one quest at a time, and his marker follows it.
- **Two hand-ins fit on a page**; with more in the backpack the next one is offered on the page after.
- **Lost things**: "Send me to the basement again." (Shanra), "I need another watch." (clerk), "I lost one of the papers." (judge) are choices for words the driver knew already. The guild master notices a lost tool by himself and starts over, as before.
- **A second try**: whoever is too late for the clerk's notes (quest 76) hears that he failed, and then that the next transport's notes are gone as well: his question comes again and the time starts anew, as often as needed. Players who failed before this existed get the same offer.
- **"Repeat"** tells a story again and never finishes a quest or pays a second time; both dialogue tests try it with every NPC in every state.
- **"Tell me again"** never pays twice: Clara's replay starts after the point where she hands out exp for the report.
- **Smith of Caligar**: key and dictionary now come with a line saying what was paid.

## Secrets: only by typing or handing over

Never offered by the window, on purpose:

- Everyone: "how are you", "what's up", "hello", "hail".
- The shrike talisman for Yoakin (hand it over), which the quest log doesn't know either.
- Bank, clubs and arenas: their words with names and amounts.
- "trade" said to a merchant by name still works.
- The four demon names below Aston (below_aston.c), the lizard greeting (nomad.c), "bet" with a number (nomad.c), "raise" with a skill (Fiona, arkhata.c), "reset me" (a god's word for testing). The servants and guards inside Exkordon's palace have no window: "chat", "bribe" and "threaten" are clicked or typed in the chat, because what one of them does depends on having been caught.
- Not secret, because the NPC marks them: "pay a fee" and "buy pass" (exkordon.c), the dice names (nomad.c), "thousand gold" and "five thousand silver" (brannington.c), "pay 10000g" and "yes, okay" (caligar.c), "aye" and "enter" (arkhata.c).
- Areas without windows yet: the chatter of the fire army (fdemon.c), Yendor and the shrines (random.c), the words of the warped world (warped.c), and the riddle words of the Labyrinth (lab1.c to lab5.c). Keep them out of the tables when those areas get windows.
- Dead words: "promise", "word", "oath" (cameron.c), "list" and "money" (aston.c) are in the word lists, but nothing answers them.
