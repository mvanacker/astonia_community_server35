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

## Messages

The client's window does the same as the commands, by the same rules. What a command would say in the chat goes into the window instead, and a new list follows every answer. Little-endian, a text is its length (1) and the letters.

`EXT_CL_ARMORY` (11), first byte:

| Byte | Payload | Meaning |
|---|---|---|
| 0 | none | ask for the list, once a second at most; asked too soon there is no answer |
| 1 | 0 or 1 (1) | give the item on the cursor. 0: may I? 1: yes, for good. Without a 0 about this item in the last minute, 1 counts as 0 |
| 2 | number (4) | borrow |
| 3 | number (4) | give back |
| 4 | number (4) | recall |
| 5 | number (4) | throw away, at once: the client has to ask |
| 6 | number (4), number for the answer (2) | describe an item. The text comes as usual with `ITEMDESC` 5000 + number (0 to 999). 6 a second |

`EXT_SV_ARMORY` (14), first byte:

| Byte | Payload | Meaning |
|---|---|---|
| 0 | state (1): 0 fine, 1 in no clan, 2 can't be reached; rights (1): 1 borrow, 2 recall, 4 throw away; places (1); items one member can have (1); count (1); then for each: number (4), sprite (4), level it needs (1), who has it (1): 0 nobody, 1 you, 2 somebody else, seconds since then (4), name, stats, borrower (texts) | the list |
| 1 | the rest is the text | what came of it, or why not |
| 2 | none | the item on the cursor can be given: ask the player if he is sure, then send 1 1 |

A server without these messages says nothing at all.

## Open

- Items of a clan that dissolves stay in the table, out of reach. Nobody gets them.
