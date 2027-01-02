# Force weld and Demon Essence

## Demon Essence

What demon lords leave behind, and what force welds are paid with. One item (`essence` in `zones/generic/essence.itm`) holds any number of them. Use one stack on another to put them together, use a stack with an empty hand to take one off. It can be traded, sold and stored like the stones. Code: `src/essence.c`.

A monster's `CDT_DEAD` driver calls `essence_drop(cn, co, n)`: `cn` the dying monster, `co` who killed it, `n` how many. They lie in the body like any other loot, and a `TEL ... ev=essence` line counts them (docs/telemetry.md). `essence_create(n)` makes the item for any other source.

## Force weld

Brundar, the smith in Aston (next to Maren and Carlos), moves one stat from one item to another. Rules: `src/gearrule.c` with every number in one place at the top of `gearrule.h` and in its `weld_price` table; the talking and the doing: `src/gearsmith.c`.

- The item to keep goes in the first place of the backpack, the one to use up in the second. `weld` lists the stats that can be moved, `weld parry` shows the result and the price, `confirm weld` does it, within 2 minutes. The dialogue window has the same words as buttons.
- Both items are worn in the same place, are normal gear (what orbs refuse is refused here too) and have the same + on all their stats.
- The result has at most 3 stats, in a combination that `src/special_item.c` knows. Every step has to be such a combination, so 6 of the 32 three-stat ones can't be built from three single-stat items (Magical Defense, Hell, Hell Mage, Battle, Onehanded and Twohanded Fighting).
- It never fails, the donor is gone for good (it is not among the destroyed items that can be recovered), and the result is bound to the account (docs/binding.md). A bound donor is fine if it is bound to the same account.
- Price in Demon Essence: +1 to +3: 1, +6: 2, +9: 3, +12: 5, +15: 8, +18: 12, +20: 16. Above +20, which only exists without the limit on items (docs/skill-limit.md), n x (n + 1) / 26 for +n: +24: 23, +30: 35.
- The result is worth, and costs to repair, what went into it: the kept item plus the donor's share of that stat. With what an orb would have wanted for it, a weld would create money (165,000 instead of 41,250 for three stats at +10).

## Unbinding

The same smith, the item in the first place of the backpack: `unbind`, then `confirm unbind`. Every stat loses a quarter of its +, rounded up (+10 becomes +7, +20 becomes +15); it costs one essence per started 5 of the +. An item with nothing above +1 can't be unbound. With crafts on, a master enhancer beside you loses only 15%, and a master smith welds for a quarter fewer essences, both anywhere (docs/crafts.md).

## Shrines

Those above depth 52 (12, 18, 25, 27, 32, 35, 44, 46) are shrines of enhancement now: they add 100 strength per depth to the orb on the cursor or the first one in the backpack, 1200 to 4600 (a gold stone is worth about 60). Without an orb nothing happens and the shrine isn't used up.

From depth 52 on (52, 56, 62, 65, 72, 77, 81, 89, 95, 98) shrines of welding do a force weld from any slot to any other, at the smith's price. The shrine shows the choices, then `/weld parry` and `/weld confirm`. It is used up by the weld, not by asking. All shrines keep their number, so whoever used one of the old ones doesn't get it again.

**Items without a stat**: both items must have the same +, so a plain helmet can't get any here, at the smith or at a shrine (decided 2027-01-01: welding a first stat would mostly waste a good donor). That is what the rare orbs of one skill are for, docs/skillorbs.md. Such an orb works only while no stat is above +1, so all stats keep the same + and the item can be welded later.

## What can go wrong

Everything belongs to one character and is changed in one tick, so a save has all of it or nothing: a crash or a logout can't leave the essence paid without the weld or the donor next to the result. At the confirmation everything is checked again: the same two items with the same stats and quality, the essence, the distance to the shrine, that it wasn't used. An offer is forgotten when the character leaves the area server. `tests/unit/gearsmith_test.c` goes through these.
