# Clan armory

Members give gear to the clan, others borrow it, and the clan keeps it. Rules and numbers: `src/armoryrule.h`; database, commands and checks: `src/armory.c`.

| Command | Who | |
|---|---|---|
| `/armory` | members | what the clan has, and who has it now |
| `/armory give`, then `/armory give confirm` | members, on a blue square | the item on the cursor becomes the clan's for good. Bound items are welcome |
| `/armory borrow <nr>` | members, on a blue square | up to 3 at a time |
| `/armory return <nr>` | the borrower | also if the copy was lost |
| `/armory recall <nr>` | rank 3 and up | from anybody, also when he is offline |
| `/armory destroy <nr>`, twice | rank 4 | to make room |

A clan has 40 places. Nothing ever comes out of the armory for good: otherwise a clan would be a way around the binding (docs/binding.md). Only normal gear goes in, the same that can be welded.

A borrowed item can be worn, repaired and handed back. It can't be dropped, given, sold, put in a depot, thrown away, enhanced, welded or unbound. Nobody can loot it. Wear and repairs stay on the item. If its body decays the copy is gone, and `/armory return` or borrowing it again brings the item back.

## Why nothing can be doubled

The table `clan_armory` is the truth, and the clan's item never leaves it. The borrower gets a copy that carries the number of the item and of this loan. The loan number goes up with every loan, return and recall, so a copy is good only while the row names this character and this loan. Every area looks at the borrowed items of its players right after login, once a minute, and when another area says so (chat message 1045). So a copy out of an old save after a crash, or one kept by leaving the clan, goes away at the next look. If the database can't be asked, nothing is taken away.

Lending is one conditional `update` in the database, so two members in two areas can't both get the item.

Giving is the only step that moves an item from a character to the table. The new row is part of the transaction that saves the giver, and everybody he shared something with, without the item (docs/saves.md, "Exchanges"). A lost connection or a deadlock repeats all of it, so the player only sees the answer a little later. If the clan's last place was just taken, the grave keeper gets the item in the same transaction and puts it into the owner's depot at the next login.

If the save is refused (`save refused` in the log), the clan has nothing, and in the database the giver still has the item. In the game nobody has it: the database thread remembers it, and the giver's next save that works, which is the one that takes it from him in the database, hands it to the grave keeper in the same transaction. The player is told to look in his depot after his next login. If he logs in again from the old save instead, he still carries it and the note is thrown away. So it is there once at every moment.

## Open

- Items of a clan that dissolves stay in the table, out of reach. Nobody gets them.
- No window in the client yet (extension messages SV 14 and CL 11 are reserved for it).
