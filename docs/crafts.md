# Crafts

Everybody learns the basics of every craft, for the whole account and without experience: dig, pick, brew, forge, tailor. One account masters one craft: **alchemist**, **smith** or **enhancer**. Mercenary and Trader stay professions of one character, with points, as in 3.5.

Off by default: `crafts=1` in a config file, `AS35_CRAFTS=1`, or a god says `/crafts on` for one area until it restarts. Off means 3.5's professions, except that nothing that was made goes away.

## Who makes what

| | Smith | Enhancer | Alchemist |
|---|---|---|---|
| Makes | helmet, armor, sleeves, leggings, sword, two-handed sword, dagger, claws | hat, vest, trousers, bracelet, staff, gloves, amulet, earrings, belt, boots, ring | potions |
| Out of | silver (Mine) | hides (animals), demon parts (demons) | flowers, mushrooms, berries, stones |
| Everybody can | make the bases | make the bases | brew, as 3.5 without the profession |
| Only with a master | gold brings items above 105% and repairs cost 25% less metal, a weld takes 25% fewer essences, and it can be done anywhere | stones give orbs 25% more, three orbs of a skill become one of your choice, unbinding loses 15% instead of 25% and can be done anywhere | +12 power, pairs of mushrooms always work, the moon counts as a solstice |

**A master lends his mastery** to everybody within 3 tiles who sees him, himself included. Nothing has to be switched on. `/support` is only needed for Traders now. The smith in Aston welds and unbinds at the normal price for everybody, so nobody is stuck without a master.

## Masterwork bases

Mithril values of their tier, so as strong as the best a shop sells and no stronger, and **no stats**. They wear half as fast for good, also after orbs and welds, and say "Forged by X." (or "Made by X."): X is the master who stood there, else who made it. Drops stay worth having because they come with stats.

Tiers 1 to 10 for metal armor and weapons, staves, claws and gloves, and one kind of each piece of cloth and jewellery (they have no tiers in 3.5).

- **Claws** (warriors, Seyan'Du) and **gloves** (mages) fight with Hand to Hand and have a weapon value of their own: a dagger's. Bare hands stay as they are (`docs/weapons.md`).
- They sell for next to nothing (a tenth of what the material is worth), so making things is no income.

### Prices

Every price is one row in `src/craftrule.c`. n is the tier.

| Piece | Silver units | | Piece | Hides | Demon parts |
|---|---|---|---|---|---|
| Armor | 240n | | Vest | 40 | |
| Helmet | 120n | | Hat | 20 | |
| Sleeves, leggings | 100n each | | Trousers | 25 | |
| Sword | 200n | | Boots | 30 | |
| Two-handed sword | 250n | | Belt | 20 | |
| Dagger, claws | 120n each | | Bracelet | | 20 |
| | | | Amulet, earrings | | 30 each |
| | | | Ring | | 25 |
| | | | Staff | | 10 + 5n |
| | | | Gloves | 2n | 3n |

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

So a set is a goal for some evenings. Nobody needs it: shops and drops give the same armor and weapon value.

## Recipes

The account knows a recipe or not. A recipe for gear counts for all its tiers, one for a potion for every strength of it. Three ways to learn:

- **Trying**: shake the right flowers in a flask by hand, as always. For gear: `/craft study` with a piece of that kind in your hand takes it apart for good.
- **The teachers** at the University of Aston (3.5's professors): gear 50G, potions 50G for one skill, 100G for two, 200G for three.
- **Recipe books**: a rare drop with a random recipe, 1 in 4,000 demons or 1 in 1,000 animals. Read it or trade it.

## Potions

The flask works as before. With a recipe the window (or `/craft fire edyak azmey x3`) fills and shakes flasks for you: flowers come from the recipe, you name the mushroom (or two neighbours), the berry and maybe stones. It takes the smallest empty flask that holds them. Before that it shows what comes out now, and at full moon, equinox and solstice, when potions get stronger. The rules of 3.5 are in `src/potionrule.c`, checked against the old code for every mix.

## Mastery

- From level 20, `/craft mastery smith`, twice within 30 seconds. The first choice is free.
- **One change**, for 20 Demon Essences (some 15 to 20 hours of penting with missions). After that it stays.
- Above a master's head stands the sign of his craft (`docs/protocol.md`).

## From 3.5's professions

At the first login of each character with crafts on:

- Points in Smith, Alchemist, Miner and Enhancer go, and Profession goes down by as many, with **all the experience they cost given back**. Points would be worth nothing: Mercenary and Trader together take 50. Level and everything else stay.
- The best Miner of the account sets its mining experience, so nobody digs worse than before.
- The mastery is a free choice for everybody. He is told what he was.

## Mining

As in 3.5, but Miner belongs to the account and grows by digging: level n after 8n² walls, 25 (the old master) after 5,000, some 10 hours. Gathering skills, nodes and racing bars come later and can take over this number.

## Data

40 bytes in the account's depot record (`struct depot_ppd`, `craft`, before: `dummy[10]`, always 0), so no new save format. It is saved in one transaction with the character and his backpack: after a crash either both the material is gone and the piece there, or neither. Only one character of an account holds it at a time, the others are told so and can't craft meanwhile.

| Field | |
|---|---|
| mastery, changes | u8 each |
| recipes | 96 bits: potions from 0, gear from 64 |
| dug | walls dug, for the mining level |
| spare | 20 bytes, for the gathering skills |

Everything is done in one go in one tick: checked, paid, made. Nothing is used up if there is no room.

## Staves

A percentage on the damage of attack spells for mages who hold a staff: see `docs/weapons.md`. Starting value 1% per tier, one row in `src/craftrule.c`. Seyan'Du have no Staff skill and get nothing.

## Hand to hand: ideas, not built

1. **Fast hands**: each blow in a row on the same target adds to Speed for 3 seconds, lost on a miss. Good against one enemy, bad against groups, the other way round from two-handed swords.
2. **Open palm** (mages): a blow puts back some mana, so a mage in melee range has a reason to be there.
3. **Free hands**: claws and gloves leave the left hand free for a torch or shield and can't be parried in full. The plainest one: a small bonus to hit.
