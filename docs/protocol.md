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
| 4 | `EXT_SV_AREA`: smooth area transitions (if needed) | |

Add new sub-codes at the end of the lists in `ext.h` and here, and describe each payload in this file when it lands.
