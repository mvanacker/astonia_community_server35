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
- Bound to the account, worth nothing to merchants, never enhanced, welded or lent, and the potions leave no flask. So nobody makes characters to sell it. That goes for the first set too, torches included.
- A spawner alt with proper gear gains nothing, since every piece is weaker than his. One without gear does get some.
- Once in a character's life (`DRD_STARTER_PPD`). Starting over as a Seyan'Du brings nothing again: he keeps his things and comes back to them level by level.
- A character from before this existed gets the gift of his level once if he is level 20 or below. Above that nothing changes for him.
- Hardcore characters get the same. Gods get none.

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

Likeliest first. From reading the code and the texts, not from watching players. Changed here: the welcome says Astonia 4, a death says where the things are, a hint no longer names an email address of the old operator, a merchant says when something was worth nothing.

| What | Proposal |
|---|---|
| The Macro Daemon asks a sum from level 5 on, five minutes after a login at the earliest, and who doesn't answer within seven minutes is punished like a cheat. A newcomer who went for a coffee comes back to that | no check below level 15 or in the first 5 hours played, and for the first failure only a logout |
| After the first death he had no idea where his backpack was | told now. Also show the body on the map |
| From level 9 on the quests are in Aston, and the only word about it is an aside of Logain's ("if you ever get to Aston, pay this Loisan a visit") | Logain or Gwendylon sends him to Seymour, and the quest log shows that as the next step |
| Two monsters at once kill a fighter around level 5 to 15, and nothing says so beforehand | gifts, and a hint to lure one at a time |
| Hints name windows and clicks of the old client ("blue orbs in the bottom left window") | texts for the new client |
| Hints repeat up to three times and mix security warnings with help | each once, warnings at login |
| Experience has to be spent by hand, and the hint for it stops after three times | a mark on the skills panel while something can be raised |
| Two blue squares in all of Cameron, the village (126,178) and the tower room at (192,122): every death in the far woods means a long walk | one more in the west, near the ruins |
| Orbs, silver and pentagrams are explained while he is level 2 | from level 8 on |
