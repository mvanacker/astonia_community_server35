# Gear for new characters

The user on 2027-01-01: new players "need a lot more help in terms of starter gear". A new character now starts with a plain full set of his class, and Ishtar sends him the next things at levels 3, 5, 10, 15 and 20. Everything below is a proposal.

Rules and numbers: `src/starter.h`, `src/starter.c` (`tests/unit/starter_test.c`). Giving: `src/starter_hook.c`. The first set: `zones/generic/player.chr`. Played through by `starter_gear()` in the smoke test.

## What he gets

| Level | Jewellery (6 pieces) | Armor and weapon | Potions | Recall scroll |
|---|---|---|---|---|
| 1 | plain boots, belt and earrings | iron, mages cloth and a dagger | 3 small | up to level 10 |
| 3 | +1 | | 2 small | |
| 5 | +2 | steel | 3 small | up to level 10 |
| 10 | +3 | steel, the weapon for his skill | 3 medium | up to level 20 |
| 15 | +4 | mithril | 3 medium | up to level 20 |
| 20 | +5 | mithril, the weapon for his skill | 3 medium | up to level 25 |

- Jewellery is two rings, amulet, earrings, belt and boots with one bonus each. Fighters: Attack, Parry, Immunity, their weapon skill, Hitpoints, Strength. Mages: the attack spell they raised most, Magic Shield, Immunity, Mana, Hitpoints, Intuition. A Seyan'Du gets what he raised more. A skill he doesn't have is replaced by Agility or Wisdom.
- The weapon is of the kind he raised most (sword or two-hander, dagger or staff), and its tier fits the raised skill, tier 4 at most. Mages get no armor, they wear cloth and there is one kind of it.
- Warriors get healing potions, mages two mana and one healing, a Seyan'Du who fights one mana and two healing.
- A gift stays below the best a character of its level may wear: +2 at 3, +3 at 5, +4 at 10, +5 at 15, +7 at 20. Found and enhanced gear of his own level is better.

## How

- Out of combat only (`regen_is_free()`), and with 19 free places in the backpack. Else it waits, and he is told once that his backpack is full.
- A gift is put on when the place is empty, when an older gift is there (which is gone then), or when he wears plain gear that is no better (which goes into his backpack). Anything else stays on and the gift goes into the backpack. Where he wears something as good, he gets nothing.
- Bound to the account for good, worth nothing to merchants, never lent, and the potions leave no flask. So nobody makes characters to sell it. That goes for the first set too, torches included.
- **Switched off** in the client's settings or with `/gifts off`: nothing comes, and nothing counts as given. `/gifts on` brings the newest one that is due. The first gift says so.
- **Enhanced and welded** like gear he found, see below. From then on the piece is his own: no later gift replaces it, the new one goes into the backpack.
- A spawner alt with proper gear gains nothing, since every piece is weaker than his. One without gear does get some.
- Once in a character's life (`DRD_STARTER_PPD`). Starting over as a Seyan'Du brings nothing again: he keeps his things and comes back to them level by level.
- A character from before this existed gets the gift of his level once if he is level 20 or below. Above that nothing changes for him.
- Hardcore characters get the same. Gods get none.

### Enhancing gifts

Orbs, orbs of one skill, silver, gold and welds work on them. `IF_GIFT` stays on the item whatever is done to it, and goes over to whatever a gift is welded into. Such an item can't be unbound or lent (`GEAR_GIFT`), and is worth nothing: orbs, metal, welds and wear all write a price into the item, so merchants, the trash bin and the tooltip ask `item_price()` instead of reading it. `gift_worked_on()` takes the mark off by which a later gift knows an older one.

A gift has the strength orbs would have put into it, at 100% (a find has 110%), so it wears like other gear, and silver and gold bring it to 105% and 120%. Plain armor and weapons have none, like those from the smith.

What somebody gets for nothing:

- *Out of the game: nothing.* No way leads from an item back to an orb or a stone, unbinding is refused, and the price is 0.
- *The first points.* A +5 piece holds 3,750 strength, the six of level 20 together 22,500. Who takes off every gift before the next one comes, or puts something into it, can keep all five sets, 52,500 in all. That is once per character, only for the account, in the stats and places of his class. Enhanced to +20 a piece takes 52,500, so a gift saves 7% of it.
- *Welds.* Three gifts at +5 from several characters make one piece with three stats, which an orb would ask 45,000 for. Pieces he enhanced himself do the same, at the same price in essence.

If that turns out too much, `{20, 5, ...}` in `starter_tier[]` is the number to lower.

## Why

Modelled with the formulas of `tools/builds/combat.py`: experience spread evenly, full life, normal speed, nobody runs away, no potions, a mage casts Lightning and Magic Shield. The numbers of new characters on a test server agree with the model. The fights themselves were not played.

Around Cameron and below Aston monsters wear iron up to level 24, one kill in 500 or so leaves something with a bonus, and no merchant sells any. So a player went on in his first set:

| Chance to win against | Warrior before | with gifts | Mage before | with gifts |
|---|---|---|---|---|
| level 5: two Guards of the warlock (6) | 33% | 100% | 62% | 100% |
| level 10: two Weak Zombies (10) | 34% | 100% | 81% | 100% |
| level 10: two Zombies (12) | 2% | 99% | 26% | 96% |
| level 15: one Strong Collector (18) | 43% | 100% | 71% | 100% |
| level 15: two Weak Collectors (16) | 0% | 99% | 0% | 68% |
| level 20: one Lesser Vampire (21) | 12% | 100% | 25% | 100% |

A Seyan'Du is within a few percent of the warrior. "Before" is the first set, which is the worst case: plain steel for all places costs about 16G and mithril about 39G, and the quests of Cameron pay about 32G up to level 10.

Of other servers only Resurgence describes something like it in public: [newbie items](https://wiki.astoniaresurgence.com/w/Gear) from chests in the first quest areas, which can't be enhanced, and a [shrine](https://wiki.astoniaresurgence.com/w/Starter_Gear_Shrine) in Cameron that upgrades the starter weapon.

## What else may make a newcomer quit

Likeliest first. From reading the code and the texts, not from watching players.

| What | Now |
|---|---|
| The Macro Daemon asked a sum from level 5 on, and who didn't answer within seven minutes was punished like a cheat | nobody is asked below level 15 or in his first 5 hours in the game, and the first miss of a character only logs him out (`src/macro.h`) |
| After the first death he had no idea where his backpack was | told. The body could also be on the map |
| From level 9 on the quests are in Aston, and nobody sent him there | Logain in the tavern of Cameron does, from level 8, with an exclamation mark over his head. That opens Seymour's quest in the log, with the way to him as its first step |
| Two monsters at once kill a fighter around level 5 to 15, and nothing said so beforehand | gifts, and a hint at the first two enemies he sees close together |
| Hints named windows and clicks of the old client, came three times each, and mixed warnings about accounts with help | `src/hints.c`: in the words of our client, each once, no warnings. Those belong where one makes an account |
| Two blue squares in all of Cameron, and a long walk after every death in the far woods | a third one beside the road to Aston at (83,36) |
| Orbs, silver and pentagrams were explained at level 2 | from level 8 on |
| Experience has to be spent by hand, and the hint for it stops | a mark in the client, see below |

Welcome, deaths and worthless things were put right with the gear: the welcome says Astonia 4, a death says where the things are, a merchant says when something was worth nothing.

### Hints

`src/hints_hook.c` looks at what the player is doing and `hint_pick()` takes the first hint of the table that fits, was not shown yet and is for his class and level. 20 seconds lie between two, 5 before the one about two enemies, and the general ones wait for three minutes without any. `/hints off`, `on` and `reset` work as before. Whoever stands in the dark without a torch still gets one, five times at most.

Enemies count as a pair when both are in sight within 10 tiles, no more than 5 apart, and not more than 2 levels below him. The advice fits how they fight: each comes when it sees him, and its friends help when they see the fight, so a corner between them or a doorway makes one out of two.

### For the client: a mark while experience can be spent

The client has the beginning: "C: raise a skill" above the experience bar. It needs nothing more from the server, since it knows the unspent experience and every cost (`RaiseCount()` in `AstoniaConnection`). What is missing:

- *Only for what matters.* It shows while anything at all can be raised, Bartering too, so after some levels it is always there and nobody sees it any more. Count the main skills only: for fighters the weapon skill with the highest base, Attack, Parry and Immunity; for mages Lightning or Fire, whichever is higher, Magic Shield and Immunity. The server's own hint uses Sword, Two-Handed, Attack, Parry, Lightning and Magic Shield (`can_raise()` in `src/hints_hook.c`).
- *Where one looks.* A golden + on the experience bar itself that brightens for a second when a level is gained, and a click on it opens the character window.
- *Inside the window* a brighter + beside those same skills.
- Gone while none of them can be raised, and while the window is open.
