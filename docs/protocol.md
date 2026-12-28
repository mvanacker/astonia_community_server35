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
| 3 | `EXT_SV_ITEMIMPACT`: item-impact numbers | |
| 4 | `EXT_SV_AREA`: reserved for smooth area transitions, unused so far (the client needs nothing beyond `SV_SERVER`, see below) | |

Add new sub-codes at the end of the lists in `ext.h` and here, and describe each payload in this file when it lands.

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

Danger: for melee and fire (fireball, fire ring) the server estimates the damage if the attack lands (average weapon roll or fireball damage, after the target's armor; 0 against immortal characters) relative to the target's hit points plus magic shield: under 10% low, under 25% medium, under 50% high, else deadly. Hit chance is not counted. Other kinds use a default: flash, freeze and earth mud medium; lightning ball, warcry (a stun) and earth rain high.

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

## Area changes

An area change is still `SV_SERVER` (21): the old area saves the character (`kick_char()`, the save sets `allowed_area` to the new area and clears `current_area`), sends the new area's address and port, and the client logs in there as at a normal login. Nothing in the protocol changed for smooth transitions: the Astonia 4 client keeps the old area's last frame on screen until the new area's first ticks have run, then cross-fades (client `src/client/areachange.c`). The new area's server now takes in new connections and finished database loads at the start of each tick (`io_login_pass()`, and `tick_login()` also before `tick_player()`), which cut the time from `SV_SERVER` to the new area's `SV_LOGINDONE` and full map from about 206 ms to about 119 ms (median of 12 changes, smoke stack in Docker). The save hand-over is unchanged: the new area still reads the character under a table lock in `load_char()` and sends the client back to the area that owns it if the old area's save hasn't landed yet.
