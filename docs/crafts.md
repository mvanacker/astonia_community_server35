# Crafts

Everybody learns the basics of every craft, for the whole account and without experience: dig, pick, brew, forge, tailor. One account masters one craft: **alchemist**, **smith** or **enhancer**. Mercenary and Trader stay professions of one character, with points, as in 3.5.

Off by default: `crafts=1` in a config file, `AS35_CRAFTS=1`, or a god says `/crafts on` for one area until it restarts. Off means 3.5's professions, except that nothing that was made goes away, and whoever logged in while they were on has his points in the four craft professions back as experience.

## Who makes what

| | Smith | Enhancer | Alchemist |
|---|---|---|---|
| Makes | helmet, armor, sleeves, leggings, sword, two-handed sword, dagger | hat, vest, trousers, bracelet, staff, amulet, earrings, belt, boots, ring | potions |
| Out of | silver (Mine) | hides (animals), demon parts (demons) | flowers, mushrooms, berries, stones |
| Everybody can | make the bases | make the bases | brew, as 3.5 without the profession |
| Only with a master | gold brings items above 105% and repairs cost 25% less metal, a weld takes 25% fewer essences, and it can be done anywhere | stones give orbs 25% more, unbinding loses 15% instead of 25% and can be done anywhere | +12 power, pairs of mushrooms always work, the moon counts as a solstice |

**A master lends his mastery** to everybody within 3 tiles who sees him, himself included. Nothing has to be switched on. `/support` is only needed for Traders now. The smith in Aston welds and unbinds at the normal price for everybody, so nobody is stuck without a master.

## Masterwork bases

Mithril values of their tier, so as strong as the best a shop sells and no stronger, and **no stats**. They wear half as fast for good, also after orbs and welds, and say "Forged by X." (or "Made by X."): X is the master who stood there, else who made it. Drops stay worth having because they come with stats.

Tiers 1 to 10 for metal armor, weapons and staves, and one kind of each piece of cloth and jewellery (they have no tiers in 3.5).

- They sell for next to nothing (a tenth of what the material is worth), so making gear is no income. Potions are: merchants pay for them what they paid in 3.5, and who knows the flowers can live from it as an alchemist always could.

### Prices

Every price is one row in `src/craftrule.c`. n is the tier.

| Piece | Silver units | | Piece | Hides | Demon parts |
|---|---|---|---|---|---|
| Armor | 240n | | Vest | 40 | |
| Helmet | 120n | | Hat | 20 | |
| Sleeves, leggings | 100n each | | Trousers | 25 | |
| Sword | 200n | | Boots | 30 | |
| Two-handed sword | 250n | | Belt | 20 | |
| Dagger | 120n | | Bracelet | | 20 |
| | | | Amulet, earrings | | 30 each |
| | | | Ring | | 25 |
| | | | Staff | | 10 + 5n |

Hides come from wolves, bears, beasts and harpies, 1 in 4, whatever your level: there are few animals for high levels, and what hides make has no tiers. Demon parts come from demons that still give you experience, 1 in 10.

What that is in hours (silver: `tools/builds/minerate.py`, about 20 units an hour per level without mining experience, 3.5 times that with all of it; demons: `exprate.py`, 200 kills an hour in 3.5's pentagrams and 600 in dense ones):

| A whole set | Material | New miner | Experienced miner |
|---|---|---|---|
| Warrior with a sword, tier 3 (level 30) | 2,280 silver | 3.9 h | 1.1 h |
| The same, tier 10 (level 80) | 7,600 silver | 5.1 h | 1.5 h |

| | Material | 3.5's pentagrams | Dense pentagrams |
|---|---|---|---|
| Staff, tier 10 | 60 parts | 3 h | 1 h |
| Jewellery: ring, ring, amulet, earrings, bracelet | 130 parts | 6.5 h | 2.2 h |
| Cloth: hat, vest, trousers, belt, boots | 135 hides | 2.7 h at 200 animals an hour | |

(`exprate_nolimit.json`: 485 to 900 demons an hour from level 10 to 120, mostly 600 to 700, so a staff of tier 10 takes 1 to 1.2 hours.)

So a set is a goal for some evenings. Nobody needs it: shops and drops give the same armor and weapon value.

### With the higher limits switched on (docs/skill-limit.md)

Nothing here has to change:

- A base has no stats, so it has no strength, `set_worth()` has nothing to count, and its price stays a tenth of its material. With the first stat it is worth what any item of that strength is, by the new worth, and is marked like one.
- The mines give as much silver as before and a base costs units, not strength, so the hours above hold. A unit repairs and improves 2.5 times as much, which gear of the new strengths needs.
- The enhancer's 25% count for every stone, one by one, all at once, and when stones pay for an orb of a skill on enhanced gear: the same strength takes a fifth fewer stones. The smith's 25% are off the metal, whatever a unit gives.
- Stones in an orb are worth less at merchants than whole, also with the enhancer's 25%: 125 silver instead of 500 (Earth), 313 instead of 750 (Fire), 625 instead of 1,000 (Ice). Only Hell stones come out even (1,250), and up to 15% ahead from the strongest demons of Hell, which buying and selling at merchants about eats up.
- Masterwork wears half as fast as the same item, in the new count too.

## Recipes

A recipe belongs to the account, one for a potion counts for every strength of it. Three ways to learn:

- **Trying**: shake the right flowers in a flask by hand, as always. For gear: `/craft study` with a piece of that kind in your hand takes it apart for good and teaches the kind **up to the tier of this piece**; a better piece teaches more. If it has stats, was improved or is bound to the account, you are asked first and have to do it twice.
- **The teachers** at the University of Aston (3.5's professors) teach the whole kind, every tier: gear 50G, potions 50G for one skill, 100G for two, 200G for three.
- **Recipe books**: a rare drop with a random recipe, whole, 1 in 4,000 demons or 1 in 1,000 animals. Read it or trade it.

## Potions

The flask works as before. With a recipe the window (or `/craft fire edyak azmey x3`) fills and shakes flasks for you: flowers come from the recipe, you name the mushroom (or two neighbours), the berry and maybe stones. It takes the smallest empty flask that holds them. Before that it shows what comes out now, and at full moon, equinox and solstice, when potions get stronger. The rules of 3.5 are in `src/potionrule.c`, checked against the old code for every mix.

## Mastery

- From level 20, `/craft mastery smith`, twice within 30 seconds. The first choice is free.
- **One change**, for 20 Demon Essences (some 15 to 20 hours of penting with missions). After that it stays.
- Above a master's head stands the sign of his craft (`docs/protocol.md`).

## From 3.5's professions

At the first login of each character with crafts on:

- Points in Smith, Alchemist, Miner and Enhancer go, and Profession goes down by as many, with **all the experience they cost given back**. Points would be worth nothing: Mercenary and Trader together take 50. Level and everything else stay.
- The first of his characters who brings Miner points sets the account's mining experience, so he digs no worse than before. Only once: the points come back as experience, and where crafts are off they could be spent on Miner again.
- The mastery is a free choice for everybody. He is told what he was.

## Mining

As in 3.5, but Miner belongs to the account and grows by digging: level n after 8n² walls, 25 (the old master) after 5,000, some 10 hours. Gathering skills, nodes and racing bars come later and can take over this number.

## Data

40 bytes in the account's depot record (`struct depot_ppd`, `craft`, before: `dummy[10]`, always 0), so no new save format. It is saved in one transaction with the character and his backpack: after a crash either both the material is gone and the piece there, or neither. Only one character of an account holds it at a time, the others can read it. So two of them can dig at once: both with the account's mining level, and every wall counts if they are in the same area. In another area than the holder's the walls don't count, and the digger is told once who has it. Digging never takes it from anybody.

It comes to whoever needs it: a second character types his command, waits a moment and it is done, and the first one fetches it back the same way. If it can't come (3 seconds of trying), he is told which character has it, and nothing is done or lost. Without it he lends no mastery. Whoever is without it looks once a minute whether it is free, so a master who logs in while another character is still leaving gets it without typing anything. Who comes from another area with it asks for it there as a command does (`DRD_CRAFT_PPD` has when he had it last), so an idle character can't keep it. Logging out frees it; after a crash the area's start does.

| Field | |
|---|---|
| mastery, changes, Miner counted | u8 each |
| recipes | 96 bits: potions from 0, gear from 64, with every tier |
| tiers | 4 bits for each of the first 16 kinds of gear: studied up to this tier |
| dug | walls dug, for the mining level |
| spare | 12 bytes, for the gathering skills |

Everything is done in one go in one tick: checked, paid, made. Nothing is used up if there is no room.

## Three orbs for one

An enhancer could turn three orbs of one skill into one of another (`/craft orb parry into immunity`). It is written and switched off (`CRAFT_ORBS` in `src/craftrule.h`) until the list of orbs is settled.

## Staves

With crafts on, a mage who holds a staff does **10% more damage** with Fire (ball and ring), Lightning (flash and ball), Freeze (Frostbolt) and Pulse, **against monsters**. Tier 10 takes Staff 90; the staff that fits his level has tier level / 10 + 1, and each tier below that costs 2 of the 10 points. Numbers: `STAFF_...` in `src/balance.h`, the rule: `staff_damage()` in `src/balance.c`, its twin: `staff_percent()` in `tools/builds/combat.py`.

- A dagger of the same tier costs the same skill points, so against it the whole 10% is gain. A mage who never raised a weapon skill pays 2 to 12% of his spell damage at level 10 for the Staff skill, 0.2 to 2% from 20 to 50 and about nothing from 60. So 8 to 10% are left from level 20 on. Nothing else a mage can hold in his left hand adds to attack spells.
- Seyan'Du get nothing (no Staff skill, and the rule asks for a mage). The staff has no second weapon value.
- Experience per hour in pentagrams, by `exprate.py` at levels 50 and 80: about 4% more on average with Fire or Pulse, about 10% more with Lightning. Single runs differ by 5 to 10% either way.
- **Nothing against players** (`STAFF_PVP 0`). Two equal mages in `tools/meta`, one with the staff of his tier and one with the dagger; how often the staff wins if this share of the bonus counted:

| Level | none | a quarter | half | all |
|---|---|---|---|---|
| 24 | 48% | 49% | 70% | 84% |
| 34 | 50% | 72% | 86% | 98% |
| 46 | 53% | 77% | 89% | 94% |
| 64 | 49% | 62% | 74% | 78% |
| 92 | 47% | 54% | 63% | 72% |

  Mage duels are that close, so any share makes the staff a must there. Against fighters all of it would be worth 0 to 7 more wins in 100.

## Tests

`tests/unit/craftrule_test.c` (prices, names, recipes, and 4.9 million potion mixes against the checksum of 3.5's code), the scenarios "crafts" in `tests/unit/exchange_test.c` (a crash after every single write while two characters of an account craft, trade and log out: nothing twice, nothing lost), the staff bonus in `tests/unit/combat_py_test.c`, and `crafts()` in the smoke test.
