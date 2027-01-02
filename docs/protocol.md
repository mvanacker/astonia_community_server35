# Protocol versions

The client sends `0x8fd46100 | version` at login. The server refuses versions below `min_client_version` ("Your client is too old", config `min_client_version`, env `AS35_MIN_CLIENT_VERSION`) and answers with `SV_PROTOCOL` = the lower of the client's and its own version (`SERVER_PROTOCOL_VERSION` in player.c). Both sides then speak that version for the whole session.

| Version | What it added |
|---|---|
| 1 | `SV_PROTOCOL` |
| 2 | (3.5 community changes) |
| 3 | view distance 40 instead of 25 (the 3.5 community client today) |
| 4 | Astonia 4: the `SV_EXT` / `CL_EXT` envelope below; Phase 2 messages travel in it |

## Rules for Astonia 4

- **Bump once per release, not per message.** All Phase 2 additions go into version 4; client and server change `CLIENT_PROTOCOL_VERSION` / `SERVER_PROTOCOL_VERSION` in the same release.
- **Send new messages only to clients that negotiated them.** Every new `SV_` command is guarded by the session's version (`player[nr]->client_version >= 4`), so a version 3 client never sees bytes it cannot parse. Its old client simply lacks the new feature.
- **Every new command carries its own length** (fixed size, or a length byte/short after the code), so a parser can stay strict and fail loudly on anything unknown, like the smoke client does.
- **Version 3 clients stay accepted while Astonia 4 is in development** (`min_client_version` 3), so the stock 3.5 community client keeps working for comparison and testing.
- **At the first public Astonia 4 release, raise `min_client_version` to 4.** Old clients then get the "please update" message instead of playing without hit chances and enemy intent. After that, each release that needs the new client raises it again.
- **Tests follow the protocol.** The smoke client (`tests/smoke/astonia_client.py`) learns every new command in the same PR, and the smoke test checks both a current client and one version older: the older one must still log in and play, or be refused with the update message once the minimum has been raised.

## The Astonia 4 envelope (version 4)

The old protocol has only a few free command codes, so every Astonia 4 message travels inside one envelope with a sub-code and its own length (`src/ext.h`, `src/ext.c`; client `src/client/ext.c`):

| Direction | Layout |
|---|---|
| server to client | `SV_EXT` (41), sub-code (1 byte), length (2 bytes, little-endian), payload |
| client to server | `CL_EXT` (42), sub-code (1 byte), length (1 byte, at most 250), payload |

`ext_send()` only sends to clients that negotiated version 4. A side that gets a sub-code it doesn't know skips it by its length. A `CL_EXT` from a client below version 4, or one longer than 250 bytes, is dropped and logged.

| Sub-code | Server to client | Client to server |
|---|---|---|
| 1 | `EXT_SV_HITCHANCE`: hit chance and modifiers | `EXT_CL_HITCHANCE`: ask for a hit chance (if needed) |
| 2 | `EXT_SV_INTENT`: enemy intent / telegraphs | `EXT_CL_ITEMIMPACT`: ask for an item's impact |
| 3 | `EXT_SV_ITEMIMPACT`: item-impact numbers | `EXT_CL_LOOT`: looting, its first byte says what (docs/looting.md) |
| 4 | `EXT_SV_AREA`: area pre-connect, exit hints and the view-only connection (see "Area pre-connect") | |
| 5 | `EXT_SV_WORN`: what a player character in view wears | |
| 6 | `EXT_SV_LOOT`: looting (see docs/looting.md) | `EXT_CL_RECOVERY`: destroyed items, its first byte says what (docs/recovery.md) |
| 7 | `EXT_SV_COMBAT`: is the player in combat | `EXT_CL_KINDS`: this client can draw the kinds of demons |
| 4 | | `EXT_CL_DIALOG`: dialogue window: subscribe, open, choose, close |
| 8 | `EXT_SV_MARKER`: marker above a character in view | `EXT_CL_AREA`: on a view connection only, where the player is (see "Area pre-connect") |
| 9 | `EXT_SV_DIALOG`: dialogue window: a page, or close it | |
| 11 | `EXT_SV_RECOVERY`: destroyed items that can be taken back (see docs/recovery.md) | |
| 10 | `EXT_SV_PARTY`: the party's members and invitations | |
| 12 | `EXT_SV_LOOTSHARE`: bodies in which the player has a share of his party's kill (see docs/looting.md, "Group loot") | |
| 12 | | `EXT_CL_CLASS`: class skills: pick, change, use |
| 11 | | `EXT_CL_ARMORY`: the clan armory (docs/armory.md, "Messages") |
| 14 | `EXT_SV_ARMORY`: the clan armory: list, answers (docs/armory.md, "Messages") | |
| 15 | `EXT_SV_CLASS`: class skills: the choice, waiting times | |
| 16 | `EXT_SV_QUESTS`: the quest log: steps, places, the way there (see docs/questlog.md) | |
| 18 | `EXT_SV_LIMITS`: how far skills and items go, 0: no end | |
| 13 | | `EXT_CL_QUESTS`: the quest log: ask for it, hide a quest, guide, ask the way |
| 17 | `EXT_SV_DUNGEON`: the random dungeon the player is in, its explored parts, marks and state (see docs/random-dungeons.md) | |
| 20 | `EXT_SV_OPTIONS`: the options the player can switch, all in one list | |
| 24 | `EXT_SV_PULSE`: the demons in view that a Pulse would slay now | |
| 15 | | `EXT_CL_OPTIONS`: ask for the options, set one |
| 22 | `EXT_SV_MARKET`: the market (docs/marketplace.md, "Messages") | |
| 17 | | `EXT_CL_MARKET`: the market (docs/marketplace.md, "Messages") |
| 21 | `EXT_SV_TRADE`: the trade window between two players | |
| 16 | | `EXT_CL_TRADE`: the trade window: ask, answer, offer, accept |
| 23 | `EXT_SV_STASH`: the depot and the bank of the account (docs/stash.md, "Messages") | |
| 18 | | `EXT_CL_STASH`: the same: move, name, pay in and out (docs/stash.md, "Messages") |

SV 19 and CL 14 belong to branches that aren't merged yet.

Add new sub-codes at the end of the lists in `ext.h` and here, and describe each payload in this file when it lands.

### Item flags (`SV_SETITEM`, `SV_SETCITEM`)

The flags say as in 3.5 if the item can be used (bit 4) and where it is worn (bits 5 to 17). Three bits more, 18 to 20, say what a use of it from the backpack really does, for the client's words; 3.5's client ignores them. `src/usehint.c`, unit test `tests/unit/usehint_test.c`.

| Value | A use of it |
|---|---|
| 0 | does something by itself, if bit 4 is set; older servers always send this. Without bit 4 a right click puts on what can be worn, and does nothing else |
| 1 | does nothing: many keys have bit 4 and are only looked at |
| 2 | needs another item on the cursor: parts of keys, skill orbs, an empty flask, a single coin of a stack |
| 3 | takes some off the stack |
| 4 | an orb without limits (docs/skill-limit.md): adds the magic stones of the backpack, or goes onto the item on the cursor |

### `EXT_SV_WORN` (5): what others wear

The map only carries a body sprite per character; a 3D client needs the items to dress it. Sent to every protocol 4 client for each player character its map shows (so line of sight, light and invisibility apply as they do there): in the tick the character comes into view, and again in the tick its visible gear changes, also when a worn torch is lit. Also for the client's own character (for the enchants; its items come with `SV_SETITEM`). Never for monsters and NPCs, so getting the message also says "this is a player". Neck, earrings (slot 2, where 3.5 had the cloak) and rings are left out: bit 2 of the mask is never set any more. The cape of an arch comes from the body sprite, see docs/earrings.md. `src/worn.c` (payload, unit test `tests/unit/worn_test.c`), `src/worn_net.c` (sending).

Payload, 4 bytes plus 5 per item, little-endian:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | character number (as in the map's `cn`) |
| 2 | 2 | slot mask: bit n set means slot n (`WN_*` in `server.h`) has an item |
| 4 | 4 each | item sprite, one per set bit, lowest slot first |
| after the sprites | 1 each | how strongly the item is enchanted, same order: its highest modifier other than armor, weapon, speed, demon, light and cold, 0 for a plain item. Cloth has one sprite for all strengths, so this is what a client can dress a mage by. Older servers leave these bytes out |

It is the whole outfit every time: a slot whose bit is clear is empty. An `SV_NAME` for a character makes the client forget its outfit (the number may now belong to someone else); the server sends the outfit again in the same tick if it is a player.

### `EXT_CL_KINDS` (7): the kinds of demons

One byte, 1: this client has models for the demon sprites 700 (small), 701 (big) and 702 (caster) of the earth pentagrams, 703 to 705 of the fire and 706 to 708 of the ice pentagrams. Send it once after every login (`SV_LOGINDONE`), area changes included; the server then sends the map in view again. Without it a client gets 3.5's demon, sprite 27, 157 or 39, on the map and for bodies (`100000 + sprite * 1000 + frame`).

With the byte 2 it has models for the demon lords too, 709 (earth), 710 (fire) and 711 (ice), so a lord's body can be told from an ordinary demon's. With 1, what clients from before the lords' sprites say, a lord is 3.5's demon as he always was. With the byte 3 it has models for the demons of Hell too, 712 (small), 713 (big), 714 (caster) and 715 (the lord), see docs/hell.md. With 2 it gets the fire kinds 703 to 705 and the fire lord 710 for them, with 1 the fire kinds and 3.5's fire demon 157 for the lord, and without the message sprite 361, which the community client has and which is 157 for a client that says 1 or 2. An older server takes anything higher for the highest it knows. The lords have these sprites in dense pents only; elsewhere they are 3.5's demon for everybody.

With the byte 4 it has models for the crypt's elites 720 (skeleton knight) and 721, 722 and 723 (skeleton mages of fire, lightning and frost; one model with different hands will do), and with 5 for 724 (skeleton runner) and 725 (warded skeleton) too. 6 adds the elites and the boss of the mine, 726 to 732, and 7 those of the robbers' den, 733 to 739, with the chief's guards 740 and 741. Every number means all those below it as well. Without them a client gets a sprite of 3.5 instead: the crypt's skeletons 299, or 8 for the mages, golems and a spider for the mine, robbers for the den (docs/random-dungeons.md, "What each type looks like"). Elites are meant to be drawn bigger than others, and stand on one tile.

The protocol version can't tell: the community client speaks version 4 too, and a sprite it lacks would leave the demon invisible. The view-only connection of the area pre-connect always gets 3.5's. Rules in `src/demonkind.h`.

### Pulse: an old spell with a new number

Mages and Seyan'Du have the skill Pulse again (`src/pulse.h`, `docs/pentagram_quest.md`). It uses only messages Astonia 3 and 3.5 already had, so nothing is negotiated; a client that doesn't know the skill simply doesn't show it. What a client needs:

| What | How |
|---|---|
| The skill | value number 44 in `SV_SETVAL0`, `SV_SETVAL1` and item modifiers: "Pulse", bases Intuition, Intuition, Wisdom, cost factor 1, starts at 1, raised with `CL_RAISE` like Bless. Show it with the spells of whoever has it above 0. 41 to 43 are the class picks' numbers |
| Casting | `CL_PULSE` (38), one byte without a target. Where it can't work the server answers with a line of text and no mana is spent |
| What he is doing | `SV_ACT` with 19 (`PAC_PULSE`), no coordinates. On the map the action is 22, the gesture of Freeze |
| Effect 21, `cef_pulse` (`nr`, `type`, `start`) | the wave, at the caster's tile (`SV_UEFFECT`), 6 ticks from `start`, out to 2 tiles |
| Effect 22, `cef_pulseback` (`nr`, `type`, `cn`, `x`, `y`) | life drawn from the slain character `cn` to the caster on tile `x`, `y`, 7 ticks. One for each demon it slew: the sign that it worked |
| Settings | text commands `/autopulse` (cast by itself as soon as it would slay one demon) and `/nopulse` (not while the lost connection fights on) |

Useful on the action bar: it reaches demons within 2 tiles (a square) that have at most 75% of their life left, and slays those with less than its power. Power in points of life = strength x (100 + 4 x (Pulse - Immunity)) / 1000, at least strength / 100, where strength is Pulse, or 8 x mana if that is less. It costs strength / 8 mana.

### `EXT_SV_PULSE` (24): whom a Pulse would slay now

Life in percent doesn't tell it: a Pulse must take all the life a demon has left, and a big demon at 70% has three times what it takes. So the server says it, by the rule the spell itself uses (`pulse_finishes()` in `src/tool.c`), with the caster's Pulse and mana of this moment. To protocol 4 clients whose character has Pulse, when it changed, looked at 6 times a second; once after every login even if it is empty, so a client knows that the server sends it.

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | bit 0: Pulse works where he is (dense pentagrams). Bit 1: a Pulse cast now would slay somebody. Ignore the others |
| 1 | 2 each | character numbers, little-endian: every demon in view that a Pulse would slay if he were in reach. At most 64 |

It is the whole list every time. Mark these demons and no others; light the button while bit 1 is set. With less mana than the full cost (Pulse / 8) the spell is weaker and the list is for that weaker spell. A Pulse that slays nobody costs the same and says so in a line of text, at most every 5 seconds.

### `EXT_SV_COMBAT` (7): in combat

In combat a player regenerates neither hp nor mana; out of it he does, standing or walking (`src/regen.h` has the rule). Sent to protocol 4 clients when it changes; until the first one arrives the client is out of combat. Payload, 1 byte: 0 out of combat, 1 in combat or less than 4 seconds after, 2 the same against players, 10 seconds. A trap, poison or logging in counts as 1. Tested by `tests/smoke/smoke_test.py` (`regeneration()`).

### `EXT_SV_PARTY` (10): the party

For health bars, markers and an invitation window (`docs/groups.md` has the rules). Commands go the old way, as chat text (`/invite`, `/accept`, `/party leave`, ...). Sent to protocol 4 clients: a roster soon after every login and area change, also if there is no party, and whenever the members change; in between only updates, at most 4 a second and only for members something changed for. Until the first roster arrives keep showing the old one. The first byte is the kind, all values little-endian:

| Kind | Payload after the kind |
|---|---|
| 1 roster | party id u32 (0: no party), most members u8, count u8, then per member the record below, name length u8, name |
| 2 update | count u8, then that many records; members not named are unchanged |
| 3 invitation | inviter's character id u32, seconds left u16, name length u8, name. Answer with `/accept <name>` or `/decline <name>`. May come again after an area change |

Member record, 18 bytes:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | character id, the same in every area |
| 4 | 1 | flags: 1 leader, 2 this is you, 4 online |
| 5 | 2 | character number (as in the map's `cn`), 0 if not near |
| 7 | 1 | level |
| 8 | 1 | class: 1 warrior, 2 mage, 4 arch (1 + 2 is a Seyan'Du) |
| 9 | 1 | hp in percent (at least 1 while alive) |
| 10 | 1 | mana in percent |
| 11 | 1 | area, 0 if offline |
| 12 | 1 | mirror |
| 13 | 2 | x, 0 if not near |
| 15 | 2 | y |
| 17 | 1 | spare |

Near means in the same area and mirror and at most 40 tiles away. hp and mana of members in other areas are up to 2 seconds old.

### Class picks (`EXT_SV_CLASS` 15, `EXT_CL_CLASS` 12)

Which class skills a character chose and may choose (`docs/classes.md`). Nothing is sent while the picks are switched off on the server. Values are little-endian; skills are the numbers of `src/server.h` (20 Warcry, 28 Heal, 29 Freeze, 31 Lightning, 32 Fire, 41 Whirlwind, 42 Charge, 43 Battle Standard). The first byte of the payload is the kind.

| `EXT_SV_CLASS` kind | Payload after the kind |
|---|---|
| 1 state | flags u8 (1: picks are on, 2: the character was made before them and has every skill of 3.5), picks open now among the warrior's skills u8, among the mage's u8, price of the next change in demon essences u8, count u8, then per skill: skill u8, pool u8 (0 warrior, 1 mage), chosen u8, raised value u8, total value u16. After every login and area change, every pick or change, and at level 10 |
| 2 fight | what the standard he stands near adds u8 (0: none), ticks until the next Charge u16, until the next Battle Standard u16. When one of them starts; count down yourself |
| 3 seen | what u8, character u16, value u8, ticks u16, number u32. Something to draw about a character in view, for everybody who sees it (whoever comes into view later isn't told, but for the standard). See below |

| what (kind 3) | Character | Value, ticks and number |
|---|---|---|
| 1 | nobody can stun or freeze him | ticks: until then, 4 seconds after the present one ends |
| 2 | slowed by Frostbolts | value: how many add up, 1 to 3; ticks: until it is over if no other hits |
| 29 Freeze | gets ready to throw a Frostbolt, or threw it | number 0: gets ready, ticks: how long. Else the effect (`nr` in `SV_CEFFECT`) that is sent as a fireball. Its aura reaches 2 tiles around it on its way; whom it chills gets a 2 of his own |
| 41 Whirlwind | turns once round | value: turns left with this one; ticks: how long it takes. Sent for each turn |
| 42 Charge | gets ready to charge | ticks: then he stands beside the target; number: the target's character number |
| 43 Battle Standard | is a standard, not a statue | value: tiles it reaches; ticks: how long it stands; number: 1 if it helps the one told. Once a second |

| `EXT_CL_CLASS` kind | Payload after the kind |
|---|---|
| 1 ask | none, answered by a state |
| 2 pick | skill u8 |
| 3 change | skill given up u8, skill learned u8. Only near the trainer, Maren in Aston |
| 4 use | skill u8 (Whirlwind, Charge, Battle Standard, or Freeze for a Frostbolt), character number u16 as in the map, 0: whoever he fights or is nearest |

The answers in words come as normal text. All of it can also be typed (`/class`, `/whirlwind`, ...), so older clients can play. Such a client sees the actions it knows: Whirlwind and Charge as blows, planting as using, a Frostbolt as a fireball.

### Crafts (`EXT_SV_CRAFT` 19, `EXT_CL_CRAFT` 14)

The crafting window and the signs over masters' heads (`docs/crafts.md`, `src/craftnet.c`). Nothing is sent before the client subscribes. Little-endian; the first byte is the kind, text is a length byte and that many bytes.

| `EXT_CL_CRAFT` kind | Payload after the kind |
|---|---|
| 0 subscribe | u8: 1 on, 3 with the window open (then kind 5 comes too), 0 off. Again after every login and area change |
| 1 command | the text that would follow `/craft `, up to 99 bytes: `sword 3 x2`, `show fire edyak azmey`, `#68 3 x2` (by the recipe's number), `study`, `mastery smith`. Empty: an overview. The account's knowledge comes by itself, with flag 2 of the state |

| `EXT_SV_CRAFT` kind | Payload after the kind |
|---|---|
| 0 state | flags u8 (1: crafts are on, 2: the account's knowledge is here, 4: orbs can be combined), mastery u8 (0 none, 1 alchemist, 2 smith, 3 enhancer), changes of it left u8, mining level u8, walls dug u32, known recipes 3 x u32 (bit n of the 96 is recipe n, with all its tiers), then 16 x u8 for gear 64 to 79: the highest tier he can make, 0 none. When something changes |
| 1 recipes | count u8, then each: number u8, craft u8, gold for a lesson u16, 9 bytes, name. From 64 on it is gear: tiers u8, silver per tier u16, hides u16, demon parts u16, more parts per tier u16. Below it is a potion: flowers of the 7 kinds u8 each (all 0 as long as the account doesn't know it), 2 unused. After subscribing, and before the state whenever one was learnt |
| 2 preview | recipe u8, tier u8, number of skies u8 (0 for gear, 4 for potions: now, full moon, equinox, solstice), then for each: power u16, minutes u8, three times skill u8 (255: none) and + u8. For gear, the piece it would be: picture u32, lowest level u8, class bits u8 (1 warrior, 2 mage, 4 Seyan'Du, 8 arch), count u8, then for each: value i8 (the numbers of `V_...`; below 0 the value -n is needed), amount i16. Answers `show`, which without a tier takes the one usual for the character |
| 3 reply | text: what came of a command. It comes as normal text too |
| 4 sign | character u16 as in the map, craft u8 (0: none). When a character comes into view or changes |
| 5 backpack | silver u32, hides u32, demon parts u32, Demon Essences u16, recipe of the piece in the hand u8 (what `study` would teach, 255: none), masters near him or himself u8 (bit 1 alchemist, 2 smith, 3 enhancer), free slots u8, empty flasks for 3, 6 and 9 ingredients u8 each, ingredients of the kinds 1 to 24 u8 each (7 flowers, 9 mushrooms, 4 berries, 4 stones, names in `potion_ingredient`). While the window is open, when something changes |

### Options (`EXT_SV_OPTIONS` 20, `EXT_CL_OPTIONS` 15)

What a player can switch, for the client's settings window. One pair of messages for all of it: a later option only needs a new id in the table below. Values are little-endian.

`EXT_CL_OPTIONS` (client to server), by the first byte:

| Kind | Payload after the kind |
|---|---|
| 1 ask | none. Send it once after every login (`SV_LOGINDONE`), area changes included. Before that the server sends nothing |
| 2 set | id u8, value i16 |

`EXT_SV_OPTIONS` (server to client): count u8, then that many records of 8 bytes:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | id |
| 1 | 1 | type: 0 switch, 1 number |
| 2 | 2 | value i16. Of a switch: 0 off, 1 on |
| 4 | 2 | lowest value i16 (switch: 0) |
| 6 | 2 | highest value i16 (switch: 1) |

It is always the whole list and replaces the one before. An option that isn't in it does not apply to the character, say for a skill he hasn't got: don't show it. The records come in the order they are best shown in. The list comes after an ask, after every set, and within half a second after something in it changed in another way, by a typed command or a new skill. After a set the server sends what is true now: an id it doesn't know or a value out of bounds changes nothing, and the answer shows the old value, so draw the switch from the answer. Skip ids and types you don't know. Nothing is written into the chat for a set.

Switches are in the positive sense, 1 means it happens. The typed commands stay as they were, where "no" ones mean the opposite. Ids never change their meaning and are not used again:

| Id | Option | Type | Typed | Only for | At first |
|---|---|---|---|---|---|
| 1 | Gifts of Ishtar: gear at certain levels (docs/starter-gear.md) | switch | `/gifts` | | on |
| 2 | Hints | switch | `/hints` | | on |
| 3 | Seconds without an answer from the client until the server fights on for him | number, 3 to 20 | `/maxlag` | | 10 |
| 4 | While the connection is lost: use healing potions | switch | `/nolife` | | on |
| 5 | ... mana potions | switch | `/nomana` | | on |
| 6 | ... combo potions | switch | `/nocombo` | | on |
| 7 | ... a recall scroll | switch | `/norecall` | | on |
| 8 | ... Warcry | switch | `/nowarcry` | Warcry | on |
| 9 | ... Magic Shield | switch | `/noshield` | Magic Shield | on |
| 10 | ... Pulse | switch | `/nopulse` | Pulse | on |
| 11 | Cast Bless again by itself when it ran out | switch | `/autobless` | Bless | off |
| 12 | Cast Pulse by itself in pentagrams | switch | `/autopulse` | Pulse | off |
| 13 | Turn to another attacker by itself when he is surrounded | switch | `/autoturn` | | off |
| 14 | Walk after the enemy when fighting back | switch | `/nomove` | | on |

### `EXT_SV_INTENT` (2): enemy intent

Sent when a monster starts an attack or offensive spell aimed at a player, to every player who can see the monster (`src/intent.c` for the rules, `src/intent_hook.c` for the hook on the first tick of each action in `tick_char()`). It exposes what already happens: no wind-up is added and monster behaviour is unchanged. Actions that resolve in fewer than `INTENT_MIN_TICKS` (4) ticks are not sent, and attacks by players are not sent (`INTENT_TELEGRAPH_PLAYERS` 0). Only dangerous attacks are sent: plain melee swings never (no auto attack is telegraphed), spells only from danger high up (`INTENT_MIN_DANGER`). Telegraphs are meant for designed boss attacks that can be dodged; melee stays in the kind list for those. A tile or area spell is only sent if a player it can hurt is in its area.

Payload, 12 bytes, little-endian (a client accepts longer payloads and ignores the extra bytes, so fields can be added at the end):

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | attacker: character number (as in the map's `cn`) |
| 2 | 1 | kind, see below |
| 3 | 1 | danger: 0 low, 1 medium, 2 high, 3 deadly |
| 4 | 1 | ticks until the action resolves (the swing lands, the spell goes off; a fireball or lightning ball still flies after that) |
| 5 | 1 | radius in tiles around the target tile (0: a single target) |
| 6 | 2 | target: character number, 0 for a tile or an area |
| 8 | 2 | target tile x (absolute map coordinate; for melee where the target stands, for areas around the caster the caster's tile) |
| 10 | 2 | target tile y |

| Kind | Action | Target | Radius |
|---|---|---|---|
| 1 melee | `AC_ATTACK1`-`3` | the character | 0 |
| 2 fireball | `AC_FIREBALL1` | the aimed tile (and the player standing there, if any) | 1 |
| 3 lightning ball | `AC_BALL1` | the aimed tile (and the player standing there, if any) | 1 |
| 4 fire ring | `AC_FIRERING` | around the caster | 1 |
| 5 flash | `AC_FLASH` | around the caster | 5 |
| 6 freeze | `AC_FREEZE` | around the caster | 3 |
| 7 warcry | `AC_WARCRY` | around the caster | 10 |
| 8 earth rain | `AC_EARTHRAIN` | the aimed tile | 1 |
| 9 earth mud | `AC_EARTHMUD` | the aimed tile | 1 |
| 10 heavy blow | `AC_SMASH` | the tile the victim stood on when it began (and the player standing there) | 1 |
| 11 call | a boss calls servants | only as a mark of marked ground, see below: one will rise on this tile. Hurts nobody | 0 |
| 12 strike | the Stone Golem of a random dungeon | a mark as well: the ground bursts on these tiles | 1 |
| 13 sand | the Robber Chief of a random dungeon | a mark as well: whoever stands there when it flies is slowed for three seconds. Hurts nobody | 2 |
| 14 missile | the same, his knives, and the bolts of his guard with the crossbow | a mark as well: something flies along the line when its time is up. The server shows no missile for it, draw one; its damage comes at once on the whole line | 0 |

A heavy blow (big demons, `src/demonkind.h`) is always sent, whatever its danger. It lands 42 ticks after it starts and hits everybody who then stands in the area, with no hit roll. On the map it is action 6 (`AC_ATTACK3`) with that long duration. Draw it on the tile: it does not follow the target.

Danger: for melee and fire (fireball, fire ring) the server estimates the damage if the attack lands (average weapon roll or fireball damage, after the target's armor; 0 against immortal characters) relative to the target's hit points plus magic shield: under 10% low, under 25% medium, under 50% high, else deadly. Hit chance is not counted. Other kinds use a default: flash, freeze and earth mud medium; lightning ball, warcry (a stun) and earth rain high.

**Marked ground.** A demon lord (`docs/pentagram_quest.md`) or the boss of a random dungeon announces an attack on several places in one message: the 12 bytes as above (`x`, `y` the tile of the player he hunts, `radius` 1, `kind` and `ticks` of the first mark, `target` 0), then

| Offset | Type | Field |
|---|---|---|
| 12 | u8 | number of marks, at most 24 (`LORD_MARKS`) |
| 13 + 8n | s8 x4 | `x1 y1 x2 y2`: a line from one tile to the other, relative to `x`, `y`; a single tile if both are the same |
| 17 + 8n | u8 | `radius` of tiles around every tile of the line, a square |
| 18 + 8n | u8 | `ticks` until it hits, 48 for the first wave, 36 for a call, a strike, sand and missiles |
| 19 + 8n | u8 | `stay`: ticks it stays dangerous after that (acid rain, mud), else 0 |
| 20 + 8n | u8 | `kind` |

Tile i of a line is x1 + round((x2 - x1) * i / length), halves up, with length the greater of the two distances, y alike (`lord_line_tile()`). Lines already end at walls. A client that doesn't know the marks shows the square around the player's own tile. The hunted gets the message even when the lord is out of his sight.

The client keeps one intent per attacker (a new one replaces the old), drops it when its ticks have run out or the attacker is no longer on its map, and draws a placeholder telegraph (`src/client/intent.c`, `src/game/game_intent.c`).

### Hit chance (sub-code 1 both ways)

The client asks for its melee hit chance against a character it sees, and the server answers with the chance and the modifiers that make it up. The server computes them with the same function `sub_attack()` rolls against (`hitchance_gather()` in `src/act.c`, arithmetic in `src/hitchance.c`), so the shown number is the real one.

`EXT_CL_HITCHANCE` (client to server), 2 bytes: `cn` u16, the character to attack. Sent when the hovered character changes, and again about once a second while it stays hovered (position and light change during a fight). The server answers at most 8 requests per player and second and ignores the rest, and ignores a request for yourself.

`EXT_SV_HITCHANCE` (server to client), 22 bytes, all values little-endian:

| Offset | Type | Field |
|---|---|---|
| 0 | u16 | `cn`, the character asked about |
| 2 | u8 | flags: bit 0 set = the numbers below are valid. Clear when you can't see the character or may not attack it (peace zone, not attackable): the client then shows no chance, and every field below is 0 |
| 3 | u8 | hit chance in percent, the real probability (the roll is d100 below the internal chance, so this is internal chance minus 1; 9 to 89) |
| 4 | s16 | your offense value (Offense skill plus rage) |
| 6 | s16 | the target's defense value (Defense skill plus rage) |
| 8 | s16 | position: +4 when the target doesn't face you, +4 more when you stand behind it |
| 10 | s16 | your darkness: -8 when the target stands in the dark and you have no infravision |
| 12 | s16 | their darkness: +8 when you stand in the dark and the target has no infravision |
| 14 | s16 | your terrain: minus your swamp/mud penalty (players only) |
| 16 | s16 | their terrain: plus the target's swamp/mud penalty (player targets only) |
| 18 | s16 | demon: earth demon rules (signed) |
| 20 | s16 | difference: offense - defense + all modifiers above |

Every modifier is in skill points, signed by its effect for you: positive helps you hit. Near an even fight, 6 points of difference are about 1% of hit chance; the chance stays within 9% to 89%. This is melee only (Offense against Defense); spells use other rolls and show no chance.

### Item impact (`EXT_CL_ITEMIMPACT` 2, `EXT_SV_ITEMIMPACT` 3)

The client asks what equipping an item would do; the server answers with expected melee damage per second dealt and taken, now and with the item, in three situations. The server computes everything (`src/itemimpact.c`, math in `src/impact.c`), so the numbers follow the live rules.

Request, client to server (2 bytes):

| Offset | Size | Field |
|---|---|---|
| 0 | u8 | slot: inventory slot 0-69 (`ch.item[]`: 0-11 worn, 12-29 spells, 30-69 backpack), or 255 for the item on the mouse cursor |
| 1 | u8 | tag: echoed back; the client changes it when its inventory changes, so it can drop stale answers |

Answer, server to client (6 + 18 * count bytes):

| Offset | Size | Field |
|---|---|---|
| 0 | u8 | slot, as asked |
| 1 | u8 | tag, as asked |
| 2 | u8 | status: 0 numbers follow, 1 numbers follow but the player doesn't meet the item's requirements yet, 2 the item can't be worn (count 0), 3 no item there (count 0) |
| 3 | u16 | the player's level (the level the monster models use) |
| 5 | u8 | count: number of situation rows (3 today) |
| 6 | 18 * count | rows |

Each row:

| Offset | Size | Field |
|---|---|---|
| 0 | u8 | situation: 1 one monster of your level, 2 a pack of monsters of your level, 3 PvP against a player like you |
| 1 | u8 | enemies in the situation (1, or the pack size, 3 today) |
| 2 | i32 | damage dealt per second now |
| 6 | i32 | damage dealt per second with the item |
| 10 | i32 | damage taken per second now |
| 14 | i32 | damage taken per second with the item |

Units: POWERSCALE, 1000 = 1 hitpoint per second. Damage taken is after armor and before the magic shield (the shield is a pool that empties, not a rate). For a backpack or cursor item, "with the item" means put on where equipping it would put it (the first free place that fits, else the first place that fits), with what is there taken off, and a shield or two-handed weapon that blocks it too. For a worn item (slot 0-11), "with the item" means with it taken off. Spells (12-29) answer status 2.

The models (all in `src/itemimpact.c`, one function each so they can be tuned): the monster is the random dungeon's level-scaled monster (`build_enemy()` in `random.c`) at the player's level; the pack is 3 of them, one in front and two at your sides (side attackers get the position bonus, your surround hits reach the two at your sides); the PvP opponent is the player as they are now. Fights are melee only, back to back swings at normal speed mode, full rage for builds with rage, lit ground, no spells, no regeneration. The server answers at most 4 requests per player per tick.

### Limits (`EXT_SV_LIMITS` 18)

Right after a login, and again when a god changes it: how far skills can be raised and items enhanced (docs/skill-limit.md). Payload, little-endian: u16 highest raised value of this character once he is an arch (100, or 120), u16 highest + on an item (20). **0 means there is no end**; only the price, the item level table and the exp end it then. The limits before arch (50) and of professions don't change. A server that doesn't send it has 100 and 20.

### Dialogue window and markers (`EXT_CL_DIALOG` 4, `EXT_SV_MARKER` 8, `EXT_SV_DIALOG` 9)

Design and reasons are in docs/dialogue.md, the code in `src/dialogue.c` and `src/dialogue_table.c`. Nothing is sent to a client that didn't subscribe. All values are little-endian. A string is its length (u8, or u16 where noted) and that many bytes in Latin-1, without a zero and without colour codes. Read by position and ignore extra bytes at the end.

`EXT_CL_DIALOG` (client to server), by the first byte:

| Kind | Size | Fields |
|---|---|---|
| 0 subscribe | 2 | kind u8, features u8 (bit 0: markers, bit 1: windows). Send it after every login and area change (at `SV_LOGINDONE`); the server starts from "nothing told yet" |
| 1 open | 3 | kind u8, `cn` u16: the player clicked this character |
| 2 choose | 8 | kind u8, window id u32, page u16, choice u8. Ignored if the page isn't the current one, so a double click is harmless |
| 3 close | 5 | kind u8, window id u32: the player closed the window |

`EXT_SV_MARKER` (server to client), 4 bytes: `cn` u16, marker u8, flags u8. Sent when it changes, for characters the map shows; compared every 6 ticks. A character without a message has marker 0, and `SV_NAME` for a character resets it to 0 (character numbers are reused).

| Marker | Meaning |
|---|---|
| 0 | none |
| 1 | quest: has quest text you haven't heard (exclamation mark) |
| 2 | can be handed in now (question mark) |
| 3 | you are working on this NPC's quest |
| 4 | merchant (bag) |
| 5 | useful in another way (Ruby, bank, professors, Maren and so on) |

Flag bit 0, with marker 1: the player is below the quest's recommended level.

`EXT_SV_DIALOG` (server to client), by the first byte:

Kind 1, a page. It replaces the page before; the first one for a new id opens the window.

| Type | Field |
|---|---|
| u8 | kind, 1 |
| u32 | window id |
| u16 | page, counts up |
| u16 | `cn` of the NPC |
| string (u16 length) | text, lines separated by `\n`. May be empty (the list of old quests) |
| u8 | number of quests, 0 or 1 today, and for each: |
| u8 | - quest number, as in `SV_QUESTLOG` |
| u8 | - state, as a marker: 1, 2 or 3 |
| u8, u8 | - recommended level, from and to |
| u32 | - exp for you, now |
| u32 | - gold for you, in silver (100 = 1G) |
| u8, u8 | - progress: have, need |
| string | - title |
| string | - goal |
| string | - other reward, may be empty |
| u8 | number of choices, 1 to 4, and for each: |
| u8 | - number to send back |
| u8 | - type: 1 say a word, 2 hand over an item, 3 tell me again, 4 do an old quest again, 5 list the old quests, 6 farewell |
| string | - label |

Kind 2, close: kind u8, window id u32, reason u8.

| Reason | Meaning |
|---|---|
| 1 | too far away: opening needs a distance of 10, staying 12, measured by `char_dist()`: twice the longer of the two axes plus the shorter one, so a straight tile counts 2 and a diagonal one 3 (5 and 6 straight tiles, 3 and 4 diagonal ones). The client walks closer first |
| 2 | out of sight |
| 3 | the player got hurt |
| 4 | the NPC or the player left or died |
| 5 | farewell |
| 6 | a merchant: the store opens instead, by the old messages. The player has to stand still |
| 7 | the NPC is walking or busy, try again |
| 8 | no window for this character: do what a click did before |

An open that fails is answered with a close and a new window id, so every open gets exactly one page or close (after up to 3 seconds while the NPC finishes a step). An area change or logout ends the window without a message.

What the NPC says for the first time also arrives as normal chat text (`SV_TEXT`), so a client may want to hide lines in the chat that it shows in the window. Repeated lines only come in the page.

### Trade window (`EXT_SV_TRADE` 21, `EXT_CL_TRADE` 16)

Two players trade with each other (rules and reasons: docs/trade.md). Rules in `src/traderule.c`, the game's side in `src/trade.c`. All values are little-endian, ticks are 24 a second. A string is its length (u8) and that many bytes in Latin-1, without a zero. Read by position and ignore extra bytes at the end.

The server decides everything: a client only says what its player would like. Nothing but invitations is ever pushed on somebody, and only on a client that said it has the window (kind 0). The community client speaks version 4 too, so the version can't tell.

`EXT_CL_TRADE` (client to server), by the first byte. A message of the wrong length, for another trade than the open one, or that isn't possible at the moment is ignored or answered with a notice:

| Kind | Size | Fields |
|---|---|---|
| 0 hello | 2 | kind u8, version u8 (1). This client has the window. After every login and area change (at `SV_LOGINDONE`). The answer is kind 7 with `cn` 0 and 0 ticks: this server has the trade window |
| 1 ask | 3 | kind u8, `cn` u16: invite this character |
| 2 answer | 6 | kind u8, id u32 of who invites, yes u8 (1 yes, 0 no) |
| 3 offer | 7 | kind u8, trade u32, slot u8 (backpack, 30 to 69), on u8 (1 offer, 0 take back). Says what shall be, not "the other way round", so a click that is sent twice does no harm |
| 4 gold | 9 | kind u8, trade u32, amount u32 in silver: all he offers now, 0 none |
| 5 accept | 9 | kind u8, trade u32, revision u32. On the first screen |
| 6 back | 5 | kind u8, trade u32. From the second screen to the first |
| 7 confirm | 9 | kind u8, trade u32, revision u32. On the second screen |
| 8 close | 5 | kind u8, trade u32 |
| 9 look | 7 | kind u8, trade u32, side u8 (0 his own, 1 the other's), place u8 (0 to 11). The full description comes as text like any other, with `ITEMDESC` 6000 + 12 x side + place. At most 24 a second |
| 10 withdraw | 1 | kind u8: takes his own invitation back |

`accept` and `confirm` carry the revision the player was looking at. If anything on offer has changed since, the numbers differ and the click does nothing. So nobody can swap something in the instant before the other one clicks.

`EXT_SV_TRADE` (server to client), by the first byte:

| Kind | Fields after the kind |
|---|---|
| 1 invited | id u32 (character id, as in the party), `cn` u16, ticks left u16, level u8, name string |
| 2 invitation over | id u32, why u8: 1 time is up, 2 the other left or took it back, 3 answered |
| 3 state | trade u32, revision u32, stage u8 (1 offer, 2 confirm), flags u8, lock u16 (ticks until accept or confirm works), `cn` of the other u16, his id u32, his level u8, his class u8 (1 warrior, 2 mage, 4 arch), his name string, then for himself and then for the other: accepted u8, gold u32 in silver, mark u16 |
| 4 place | trade u32, side u8 (0 his own, 1 the other's), place u8 (0 to 11), mark u16, there u8 (0: empty now, nothing follows), slot u8 (backpack slot of his own item, 0 for the other's), sprite u32, name string, description string, lines u8, and for each: type u8 (1 bonus, 2 requirement, 3 note), text string |
| 5 end | trade u32, why u8, text string |
| 6 notice | trade u32, text string: why something didn't work |
| 7 asked | `cn` u16, ticks left u16: his own invitation is on its way; 0 ticks: it is over, or there is none (the answer to hello) |

- A new trade starts with a state; its number differs from the last one's, all places are empty.
- When something changes, the places that changed come first and the state last, all in one tick. Show it when the state arrives.
- `mark`: for so many ticks this place, or this gold, counts as changed a moment ago. An empty place can have a mark too: something was taken away there.
- Flags of a state: 1 he gets nothing, 2 he gives nothing, 4 the other took something back, exchanged it or lowered his gold since the trade began, 8 the other's offer changed since the second screen was shown last.
- Why it ended: 1 done, 2 he closed it, 3 the other closed it, 4 too far apart or out of sight, 5 a fight, 6 somebody died, 7 the other is gone, 8 not possible here. The text is a whole sentence for the window; the same is in the chat.

## Area changes

An area change is still `SV_SERVER` (21): the old area saves the character (`kick_char()`, the save sets `allowed_area` to the new area and clears `current_area`), sends the new area's address and port, and the client logs in there as at a normal login. For an unpredictable jump (recall, `/goto`, a transport menu, a spell, death) nothing in the protocol changed: the Astonia 4 client keeps the old area's last frame on screen until the new area's first ticks have run, then cross-fades (client `src/client/areachange.c`). The new area's server now takes in new connections and finished database loads at the start of each tick (`io_login_pass()`, and `tick_login()` also before `tick_player()`), which cut the time from `SV_SERVER` to the new area's `SV_LOGINDONE` and full map from about 206 ms to about 119 ms (median of 12 changes, smoke stack in Docker). The save hand-over is unchanged: the new area still reads the character under a table lock in `load_char()` and sends the client back to the area that owns it if the old area's save hasn't landed yet.

## Area pre-connect

For predictable exits the change is seamless: the client looks into the new area before the player steps through and shows that view instead of freezing and fading. Server `src/preconnect.c` (pure parts in `src/preconnect_logic.c`, tests in `tests/unit/preconnect_test.c`), client `src/client/preconnect.c` and `preconnect_view.c`. Only protocol 4 clients take part; a version 3 client never gets a hint and changes areas as before.

1. **Exit hints.** At its first tick an area server lists its exits to other areas: `IDR_TELEPORT` items on the map with a target area (doors you use and step traps). Every 6 ticks it checks each protocol 4 player against that list: the nearest exit within 32 tiles (Chebyshev distance), and before all others a paired edge exit (below) within 46 tiles, past the 40 tiles a player sees, so the client has the land across before it comes into view; an unpaired one comes before a paired one only when it is nearer and at most 5 tiles away. It must be one that the player may pass (the door's level limits, arch-only, the Brannington rule; `pc_may_pass()`) is hinted. The target mirror and its address come from `get_mirror()` / `get_area()` as at the door. The server writes a one-time pass to the shared database (table `preconnect`) and, once that write is done, sends `EXT_SV_AREA` kind 1. Moving out of range, a nearer exit to somewhere else, or 120 seconds without stepping through (a renewal, with a new pass) send kind 2 for the old hint.
2. **The view.** The client opens a second connection to the hinted port and logs in with the character name, the pass and the magic `0x8fd46a00 | version` (below). The target server checks the pass in its database thread: it must exist, be unused, not expired (60 seconds after it was written), be for this area and mirror, for this character name, and come from the address the player is connected from. Any try with an unused pass uses it up, so a pass works once. A refused view gets `SV_EXIT` "Pass refused." An accepted view gets `EXT_SV_AREA` kind 4 and from then on, each tick, the map a player standing on the pass's arrival spot would see (`player_map()` from that spot; names, what players wear, effects and scrolling as usual). For a paired exit the pass also carries the passage in the target's coordinates and the strength of the light the player carries: the view's eye walks along the passage level with the player, one tile a tick, when the client tells where he is (`CL_EXT` sub 8, below), never leaves the passage or stands on a blocked tile, and his torch lights the land across as it does the near side, never better than it would if he stood at the eye (`pc_eye()`, `pc_torch()`). A hint is renewed when the strength of his light changes. There is no character in the world: a placeholder in `ch[]` that is in neither the character list nor on the map gives the line of sight, so monsters never notice it, nothing saves it, it counts as no player online, and nobody can see it. Apart from the player's position everything the view connection sends is thrown away (any byte only keeps it alive); the client sends `CL_TICKER` once a second. A view is closed after 150 seconds, after 20 seconds without input, 3 seconds after the character itself logged in on that server, or when a newer view for the same character opens. At most 32 views per area server.
3. **Handover.** When the player uses the hinted exit, `change_area()` sends `EXT_SV_AREA` kind 3 with the hint's id, the spot the player will arrive on and the player's facing right before `SV_SERVER`, if the target, the arrival spot and the server and port are exactly the hinted ones (for a paired edge exit, below: the target, server and port, and an arrival within 16 tiles of the hinted spot). The client may then skip the freeze and fade (`pc_decide()`): its view must be open, accepted, have map data, have sent a tick within the last second, and the depart must name its hint in the same tick as `SV_SERVER` to the hinted port. It then copies the view into the game's map with the player's own character standing on the arrival spot, keeps it updated from the view, drops input meanwhile, logs in to the new area as usual, and at `SV_LOGINDONE` (whose tick carries the full map) the real connection takes over and the view is closed. Without a matching depart (recall, `/goto`, death, a transport menu, a mirror that changed in the meantime) the client closes the view and changes areas the old way. The view was kept instead of upgrading its socket into the real login: the login path and the save hand-over stay exactly as they are, and a viewer can never become a player.

4. **Paired edge exits.** Where two areas meet at their map borders (Aston's east edge and Cameron's west edge), each side has its own exit and its own fixed arrival a few tiles inland, so lining the maps up with either pair gives a different picture, and stepping through jumps. Area servers don't load each other's maps, so at its first tick each area server replaces its rows in the shared table `area_exits` (`area`, `x`, `y`, `to_area`, `tx`, `ty`, `side`: every exit to another area), and then reads the rows that lead to it (every 5 seconds for its first 3 minutes, while other areas start, then every minute). A passage is the exits of one area with the same target area and arrival (a block of step traps). A passage within 8 tiles of its map border is paired with a passage of the target area that leads back when each side's arrival lies within 8 tiles of the other side's exits and they lie on opposite borders (east and west, or north and south); doors, stairs and portals inland are left alone. Two areas can also meet inland (Aston's swamp road, the ice caves and the palace) or in a corner of the map, where the nearest border may be the wrong one (the swamp's end of that road): there the exit items name the side of their land the passage lies on (byte 13 of the driver data: 1 west, 2 east, 3 north, 4 south; column `side`), and who stands on the area's own land past such a passage gets no hint of it, because the next area would be drawn over the ground under his feet. Both sides use one seam offset (target minus this area): across the border the inner edges of the two passages meet (the edge that faces away from the border), along it their middles (the floor of the halves) line up. Computed the same way on both sides, the two offsets are each other's negation (`pc_pair_exits()`). A paired exit sends the player to its own position plus the offset (the mirrored spot) instead of its fixed arrival; the character keeps its facing (`CF_SEAMCROSS`, cleared at login), and if the mirrored spot is the other side's step trap the drop doesn't fire it, so the next step inland walks on and a step back walks back. The hint's arrival spot (and so the view's centre) is the mirrored spot of the hinted exit, and the hint is kept while the player walks along the same passage. Aston (3) and Cameron (1): Aston's 3x9 traps at 251-253,237-245 meet Cameron's 3x6 traps at 2-4,21-26 with offset -247,-218 (Aston 251,240 is Cameron 4,22).

   The client draws the next area past the edge with the hint's seam offset, and taking over it centres the view on the depart's arrival spot (the view may be centred up to 16 tiles away when the player walks along the passage before stepping through), with the player facing the depart's direction. A left click (or a held button) on a tile drawn from the next area walks to the hinted exit instead, and once the new area took over (`SV_LOGINDONE`) on to the clicked spot moved by the seam offset; any other walk or order forgets that click, and so does an area change through another passage. Held W/A/S/D keys keep walking right after the takeover. The tiles drawn from the next area carry no characters, items or flags, so a click there only ever walks.

5. **Announced login.** Close to a hinted exit the client may open the connection of its next login ahead: the login packet with the magic `0x8fd46b00 | version` in place of the usual one hands in name and password only. The server checks them ahead (a wrong password counts as a failed try, as at any login), loads nothing, shows nothing and changes nothing: the character stays where it is, saved and played by one area only. After `SV_SERVER` the client sends the normal login packet on that connection, and its database round trips are shorter by the password check. If the old area's save hasn't landed yet the server waits up to half a second for it before it sends the client back as before. An announced connection is closed after 30 seconds without a byte (repeat the packet as a keepalive) or after 150 seconds; at most 32 per area server.

6. **What goes along.** Over a paired exit the regeneration state goes on instead of starting with the wait of a fresh login: the ticks left of the wait after a fight or a fight with a player are saved with the character (`regen_carry()`, `regen_arrive()`, `DRD_SEAM_PPD`). Time spent on the way counts in whole seconds, rounded against the player. Spells were already kept with their remaining time.

The smoke test (`tests/smoke/smoke_test.py`, `preconnect()`) walks Godtest next to the step trap from Cameron to Aston, opens a view with the hinted pass, checks it sees the map around the arrival spot with no character there and no change in the database or the online count, that a reused, forged or malformed pass is refused, and that stepping through lands on the arrival spot with the view live up to the switch. On the smoke stack the real map is there about 115 ms after `SV_SERVER`; the view keeps updating meanwhile (longest pause between map updates across the switch about 50 ms, a tick is 42 ms), where the old path freezes that long plus 3 ticks and fades for 300 ms.

`EXT_SV_AREA` payloads, little-endian (a client accepts longer payloads and ignores the extra bytes):

| Kind | Size | Fields |
|---|---|---|
| 1 hint | 53 | kind u8, hint id u32, target area u16, target mirror u16, server u32 (as in `SV_SERVER`), port u16, arrival x u16, arrival y u16, pass 16 bytes (`a`-`z`, `0`-`9`), exit x u16, exit y u16 (the exit in this area), seam dx s16, seam dy s16 (target area minus this area: a tile x,y here is x+dx,y+dy there; arrival minus exit, also for unpaired exits), flags u8 (bit 0: paired edge exit; bit 1: what follows is there), the passage as x0, y0, x1, y1 u16 (its exits in this area; every one of them leads to its own mirrored spot), the border it lies on u8 (1 west, 2 east, 3 north, 4 south). Older clients read the first 35, 39 or 44 bytes and ignore the rest |
| 2 cancel | 5 | kind u8, hint id u32 |
| 3 depart | 10 | kind u8, hint id u32, arrival x u16, arrival y u16 (where the player will stand in the new area; for a paired exit it may differ from the hint's arrival), direction u8 (the player's facing, kept across a paired exit). Older clients read the first 5 bytes |
| 4 viewer | 5 | kind u8, arrival x u16, arrival y u16 (on the view connection: the pass was accepted) |

On the view connection the client sends `CL_EXT` sub 8 (`EXT_CL_AREA`): kind u8 (1), x s16, y s16, the player's position in the view's coordinates (his own plus the seam offset, so it may lie outside the map). Any other connection's sub 8 is ignored.

View login, client to target server (72 bytes, the layout of the normal login): character name (40 bytes, zero padded), pass (16 bytes, not encrypted), magic `0x8fd46a00 | protocol version` (4 bytes, version 4 or higher), 12 bytes the server ignores. The table (`install/create_tables.sql`; area servers also create it at start): `pass`, `cID`, `name`, `from_area`, `to_area`, `to_mirror`, `x`, `y`, `ip`, `vflags` (bit 0: infravision, so the view sees in the dark as the player does), `created`, `expires`, `used`, `light` (strength of his light), `x0`, `y0`, `x1`, `y1` (the passage in the target's coordinates; all 0 for an unpaired exit); rows older than an hour are deleted.
