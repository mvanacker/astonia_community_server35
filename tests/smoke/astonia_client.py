"""Minimal scripted Astonia 3.5 client for smoke tests.

Speaks just enough of the game protocol to log in, follow area changes
(at login and mid-game), keep a copy of the map with the characters on it,
walk, send text commands and read back what the server reports. Command
lengths mirror prefetch() in the community client
(astonia_community_client/src/client/protocol.c); if the server starts
sending a command this parser does not know, it fails loudly rather than
guessing.
"""

import socket
import struct
import time
import weakref
import zlib

LOGIN_PORT = 27584
CLIENT_PROTOCOL_VERSION = 4

# Server -> client command codes (src/client.h)
SV_SCROLL_UP, SV_SCROLL_DOWN, SV_SCROLL_LEFT, SV_SCROLL_RIGHT = 1, 2, 3, 4
SV_SCROLL_LEFTUP, SV_SCROLL_RIGHTUP, SV_SCROLL_LEFTDOWN, SV_SCROLL_RIGHTDOWN = 5, 6, 7, 8
SV_TEXT = 9
SV_SETVAL0, SV_SETVAL1 = 10, 11
SV_SETHP, SV_SETMANA = 12, 13
SV_SETITEM = 14
SV_ORIGIN = 15
SV_TICKER = 16
SV_SETCITEM = 17
SV_ACT = 18
SV_EXIT = 19
SV_NAME = 20
SV_SERVER = 21
SV_CONTAINER, SV_CONCNT = 22, 23
SV_ENDURANCE, SV_LIFESHIELD = 24, 25
SV_EXP, SV_EXP_USED = 26, 27
SV_PRICE, SV_CPRICE = 28, 29
SV_GOLD = 30
SV_LOOKINV = 31
SV_ITEMPRICE = 32
SV_AREAINFO = 33
SV_CEFFECT, SV_UEFFECT = 34, 35
SV_REALTIME = 36
SV_SPEEDMODE = 37
SV_CONTYPE, SV_CONNAME = 39, 40
SV_LOGINDONE = 43
SV_SPECIAL = 44
SV_TELEPORT = 45
SV_SETRAGE = 46
SV_MIRROR = 47
SV_PROF = 48
SV_PING = 49
SV_MIL_EXP = 51
SV_QUESTLOG = 52
SV_PROTOCOL = 53
SV_EXT = 41  # Astonia 4 envelope (protocol 4): [41][sub][len u16][payload], see src/ext.h
EXT_SV_INTENT = 2  # enemy intent, see src/intent.h and docs/protocol.md
INTENT_KINDS = {1: "melee", 2: "fireball", 3: "lightning ball", 4: "fire ring", 5: "flash", 6: "freeze", 7: "warcry", 8: "earth rain", 9: "earth mud", 10: "heavy blow"}

# SV_EXT / CL_EXT sub-codes (src/ext.h)
EXT_SV_HITCHANCE = 1
EXT_CL_HITCHANCE = 1
EXT_SV_AREA = 4  # area pre-connect (src/preconnect.c, docs/protocol.md "Area pre-connect")
AREA_KINDS = {1: "hint", 2: "cancel", 3: "depart", 4: "viewer"}
PRECONNECT_MAGIC = 0x8FD46A00  # viewer login: sent in place of 0x8fd46100 | version
PRELOGIN_MAGIC = 0x8FD46B00  # name and password of a login that follows later on the same connection
EXT_CL_AREA = 8  # on a view: where the player is
HITCHANCE_FIELDS = ("offense", "defense", "position", "dark_you", "dark_them", "terrain_you", "terrain_them", "demon", "diff")

# Client -> server command codes
CL_MOVE = 2
CL_KILL = 6
CL_EXT = 42  # [42][sub][len u8][payload]
CL_SWAP = 3

# SV_EXT / CL_EXT sub-codes (src/ext.h)
EXT_SV_ITEMIMPACT = 3
EXT_SV_WORN = 5  # what a player character in view wears (src/worn.h)
EXT_SV_COMBAT = 7  # is our character in combat (src/regen.h)
EXT_CL_ITEMIMPACT = 2
EXT_SV_LOOT = 6  # area and auto looting (docs/looting.md)
EXT_SV_LOOTSHARE = 12  # bodies in which each member of a party has a share (docs/looting.md)
EXT_CL_LOOT = 3
EXT_SV_RECOVERY = 11  # destroyed items to take back (docs/recovery.md)
EXT_CL_RECOVERY = 6
EXT_SV_LIMITS = 18  # how far skills can be raised and items enhanced, 0: no end (src/nolimit.h)
EXT_CL_KINDS = 7  # we can draw the kinds of demons (src/demonkind.h)
LOOT_AREA, LOOT_AUTO, LOOT_LOWGEAR, LOOT_NOSTATS, LOOT_FLASKS, LOOT_JUNK, LOOT_DESTROY = 1, 2, 4, 8, 16, 32, 64
LOOT_ALL = 127
EXT_CL_DIALOG = 4  # dialogue window (src/dialogue.h, docs/protocol.md)
EXT_SV_MARKER = 8
EXT_SV_DIALOG = 9
EXT_SV_ARMORY = 14  # the clan armory (docs/armory.md)
EXT_CL_ARMORY = 11
EXT_SV_STASH = 23  # depot and bank of the account (docs/stash.md)
EXT_CL_STASH = 18
EXT_SV_CLASS = 15  # class picks (docs/classes.md)
EXT_CL_CLASS = 12
EXT_SV_QUESTS = 16  # the quest log's steps, places and ways (docs/questlog.md)
EXT_CL_QUESTS = 13
EXT_SV_PULSE = 24  # demons in view that a Pulse would slay now (src/pulse.h)
EXT_SV_OPTIONS = 20  # what the player can switch (docs/protocol.md, "Options")
EXT_SV_MARKET = 22  # src/market.h
EXT_CL_OPTIONS = 15
EXT_CL_MARKET = 17
EXT_SV_DUNGEON = 17  # the random dungeon we are in (docs/random-dungeons.md)

EXT_SV_CRAFT = 19  # crafts (docs/crafts.md)
EXT_CL_CRAFT = 14
EXT_SV_TRADE = 21  # the trade window (docs/protocol.md, docs/trade.md)
EXT_CL_TRADE = 16
EXT_SV_PARTY = 10  # the party, see docs/protocol.md
ITEMIMPACT_CURSOR = 255  # request slot: the item on the mouse cursor
CL_TAKE = 4
CL_GIVE = 25
CL_DROP = 5
CL_TEXT = 8
CL_RAISE = 15
CL_USE = 9
CL_USE_INV = 16
CL_WARCRY = 19
CL_FIREBALL = 11
CL_HEAL = 12
CL_FLASH = 17
CL_BALL = 18
CL_PULSE = 38
CL_TICKER = 33
CL_CONTAINER = 7
CL_CONTAINER_FAST = 34
CL_LOOK_INV = 22
CL_JUNK_ITEM = 30

FIXED_LEN = {
    SV_SCROLL_UP: 1, SV_SCROLL_DOWN: 1, SV_SCROLL_LEFT: 1, SV_SCROLL_RIGHT: 1,
    SV_SCROLL_LEFTUP: 1, SV_SCROLL_RIGHTUP: 1, SV_SCROLL_LEFTDOWN: 1, SV_SCROLL_RIGHTDOWN: 1,
    SV_SETVAL0: 4, SV_SETVAL1: 4,
    SV_SETHP: 3, SV_SETMANA: 3, SV_SETRAGE: 3, SV_ENDURANCE: 3, SV_LIFESHIELD: 3,
    SV_SETITEM: 10, SV_ORIGIN: 5, SV_TICKER: 5, SV_SETCITEM: 9, SV_ACT: 7,
    SV_CONTAINER: 6, SV_PRICE: 6, SV_CPRICE: 5, SV_CONCNT: 2, SV_ITEMPRICE: 6, SV_CONTYPE: 2,
    SV_MIRROR: 5, SV_GOLD: 5, SV_EXP: 5, SV_EXP_USED: 5, SV_MIL_EXP: 5,
    SV_LOOKINV: 17 + 12 * 4, SV_AREAINFO: 7, SV_UEFFECT: 9, SV_SERVER: 7,
    SV_REALTIME: 5, SV_SPEEDMODE: 2, SV_LOGINDONE: 1, SV_SPECIAL: 13,
    SV_TELEPORT: 9,           # v3.5: 64 teleport bits
    SV_PROF: 10 + 1,          # P35_MAX + 1
    SV_PING: 5,
    SV_QUESTLOG: 101 + 36,    # 100 quests + struct shrine_ppd
    SV_PROTOCOL: 2,
}

# sizeof(struct cef_*) by effect type (amod_structs.h; all-int structs, same on 32 and 64 bit)
CEFFECT_LEN = {
    1: 16, 2: 28, 3: 20, 4: 28, 5: 12, 7: 16, 8: 16, 9: 24, 10: 16, 11: 20, 12: 16,
    13: 12, 14: 24, 15: 12, 16: 8, 17: 32, 18: 24, 19: 12, 20: 12, 21: 12, 22: 20,
    23: 16, 24: 12,
}

_SECRET = [
    b"\x00cgf\x00de8etzdf\x00dx\x00",
    b"jrfa\x00v7d\x00drt\x00edm\x00",
    b"t6zh\x00dlr\x00fu4dms\x00\x00",
    b"jkdm\x00u7z5g\x00j77\x00g\x00",
]


def parse_item_impact(p: bytes) -> dict:
    """EXT_SV_ITEMIMPACT payload: slot, tag, status, level (u16), count, then
    count rows of situation, enemies and four i32 (dealt now/new, taken
    now/new, 1000 = 1 HP per second). Raises ProtocolError if malformed."""
    if len(p) < 6:
        raise ProtocolError("item impact too short: %d bytes" % len(p))
    slot, tag, status, level, count = struct.unpack_from("<BBBHB", p, 0)
    if len(p) != 6 + 18 * count:
        raise ProtocolError("item impact with %d rows has %d bytes" % (count, len(p)))
    rows = []
    for i in range(count):
        sit, enemies, dn, dw, tn, tw = struct.unpack_from("<BBiiii", p, 6 + 18 * i)
        rows.append({"situation": sit, "enemies": enemies, "dealt_now": dn, "dealt_new": dw, "taken_now": tn, "taken_new": tw})
    return {"slot": slot, "tag": tag, "status": status, "level": level, "rows": rows}


def parse_quests(p: bytes) -> dict:
    """EXT_SV_QUESTS: one message of the quest log (docs/questlog.md)."""
    pos = 1

    def get(fmt):
        nonlocal pos
        vals = struct.unpack_from("<" + fmt, p, pos)
        pos += struct.calcsize("<" + fmt)
        return vals if len(vals) > 1 else vals[0]

    def text():
        nonlocal pos
        n = get("B")
        pos += n
        if pos > len(p):
            raise ValueError("EXT_SV_QUESTS string past the end")
        return p[pos - n:pos].decode("latin-1")

    if p[0] == 1:
        out = {"kind": "start", "guide": get("B")}
    elif p[0] == 2:
        out = dict(zip(("qnr", "flags", "have", "need", "minlevel", "maxlevel", "done", "exp"), get("BBHHBBBI")))
        out.update(kind="quest", name=text(), giver=text(), text=text(), places=[])
        for _ in range(get("B")):
            place = dict(zip(("area", "flags", "x", "y", "radius"), get("BBHHB")))
            out["places"].append(dict(place, name=text()))
    elif p[0] == 3:
        out = dict(zip(("qnr", "done"), get("BB")), kind="gone")
    elif p[0] == 4:
        out = dict(zip(("answer", "qnr", "area", "x", "y", "end", "end_x", "end_y", "to_area", "transport", "tiles"), get("BBBHHBHHBBH")), kind="way")
        out["points"] = [get("HH") for _ in range(get("B"))]
    elif p[0] == 5:
        out = {"kind": "party", "qnr": get("B")}
        out["members"] = [dict(zip(("id", "flags", "have", "need"), get("IBHH"))) for _ in range(get("B"))]
    else:
        raise ValueError("EXT_SV_QUESTS of kind %d" % p[0])
    if pos != len(p):
        raise ValueError("EXT_SV_QUESTS with %d bytes, %d parsed" % (len(p), pos))
    return out


def parse_craft(p: bytes) -> dict:
    """EXT_SV_CRAFT: one message about the crafts (docs/protocol.md)."""
    def text(at):
        end = at + 1 + p[at]
        if end > len(p):
            raise ValueError("EXT_SV_CRAFT string past the end")
        return p[at + 1:end].decode("latin-1"), end

    if p[0] == 0:
        flags, mastery, changes, mining, dug, *bits = struct.unpack("<4BI3I", p[1:21])
        if len(p) != 37:
            raise ValueError("EXT_SV_CRAFT state of %d bytes" % len(p))
        return {"kind": "state", "on": flags & 1, "here": flags >> 1 & 1, "orbs": flags >> 2 & 1, "mastery": mastery, "changes": changes, "mining": mining, "dug": dug,
                "knows": {n for n in range(96) if bits[n // 32] >> n % 32 & 1} | {64 + n for n in range(16) if p[21 + n]}, "tiers": list(p[21:])}
    if p[0] == 1:
        recipes, at = {}, 2
        for _ in range(p[1]):
            nr, craft = p[at], p[at + 1]
            name, end = text(at + 13)
            recipes[nr] = (name, craft, p[at + 4:at + 13], int.from_bytes(p[at + 2:at + 4], "little"))
            at = end
        if at != len(p):
            raise ValueError("EXT_SV_CRAFT recipes: %d bytes, %d parsed" % (len(p), at))
        return {"kind": "recipes", "recipes": recipes}
    if p[0] == 2:
        skies = [struct.unpack_from("<HB6B", p, 4 + 9 * n) for n in range(p[3])]
        at, item = 4 + 9 * p[3], None
        if at < len(p):  # the piece of gear it would be
            sprite, level, classes, cnt = struct.unpack_from("<IBBB", p, at)
            at += 7
            item = {"sprite": sprite, "level": level, "class": classes, "mods": dict(struct.unpack_from("<bh", p, at + 3 * n) for n in range(cnt))}
            at += 3 * cnt
        if at != len(p):
            raise ValueError("EXT_SV_CRAFT preview of %d bytes" % len(p))
        return {"kind": "preview", "recipe": p[1], "tier": p[2], "skies": skies, "item": item}
    if p[0] == 3:
        return {"kind": "reply", "text": text(1)[0]}
    if p[0] == 4:
        cn, craft = struct.unpack("<HB", p[1:])
        return {"kind": "sign", "cn": cn, "craft": craft}
    if p[0] == 5:
        silver, hides, parts, essences, held, masters, room = struct.unpack_from("<IIIHBBB", p, 1)
        if len(p) != 45:
            raise ValueError("EXT_SV_CRAFT backpack of %d bytes" % len(p))
        return {"kind": "pack", "silver": silver, "hides": hides, "parts": parts, "essences": essences, "held": held, "masters": masters, "room": room, "flasks": list(p[18:21]), "have": [0, *p[21:]]}
    raise ValueError("EXT_SV_CRAFT of kind %d" % p[0])


def parse_dungeon(p: bytes) -> dict:
    """EXT_SV_DUNGEON: one message about the random dungeon we are in (docs/random-dungeons.md)."""
    pos = 1

    def get(fmt):
        nonlocal pos
        vals = struct.unpack_from("<" + fmt, p, pos)
        pos += struct.calcsize("<" + fmt)
        return vals if len(vals) > 1 else vals[0]

    def text():
        nonlocal pos
        n = get("B")
        pos += n
        if pos > len(p):
            raise ValueError("EXT_SV_DUNGEON string past the end")
        return p[pos - n:pos].decode("latin-1")

    if p[0] == 1:
        out = dict(zip(("number", "flags", "level", "left", "top", "width", "height", "players", "full"), get("IBBHHBBBB")), kind="start")
        out["type"] = text()
        out["version"] = get("B") if pos < len(p) else 1
    elif p[0] == 2:
        out = {"kind": "tiles", "tiles": {}}
        for _ in range(get("B")):
            y, x, n = get("BBB")
            bits = [get("B") for _ in range((n + 3) // 4)]
            for i in range(n):
                what = bits[i // 4] >> i % 4 * 2 & 3
                if what:
                    out["tiles"][x + i, y] = what
    elif p[0] == 3:
        out = {"kind": "marks", "marks": {}}
        for _ in range(get("B")):
            m = dict(zip(("id", "x", "y", "what", "flags"), get("BBBBB")))
            out["marks"][m["id"]] = dict(m, name=text())
    elif p[0] == 4:
        out = dict(zip(("state", "slain", "monsters", "pay", "closes", "left"), get("BHHBHB")), kind="state")
        if pos < len(p):  # from version 2 on
            out["bar"], out["boss"] = get("BB")
    elif p[0] == 5:
        out = {"kind": "end", "reason": get("B")}
    else:
        raise ValueError("EXT_SV_DUNGEON of kind %d" % p[0])
    if pos != len(p):
        raise ValueError("EXT_SV_DUNGEON with %d bytes, %d parsed" % (len(p), pos))
    return out


def parse_dialog(p: bytes) -> dict:
    """EXT_SV_DIALOG: a page of the dialogue window, or its end (docs/protocol.md)."""
    pos = 0

    def get(fmt):
        nonlocal pos
        vals = struct.unpack_from("<" + fmt, p, pos)
        pos += struct.calcsize("<" + fmt)
        return vals if len(vals) > 1 else vals[0]

    def text(fmt="B"):
        nonlocal pos
        n = get(fmt)
        pos += n
        if pos > len(p):
            raise ValueError("EXT_SV_DIALOG string past the end")
        return p[pos - n:pos].decode("latin-1")

    kind, wid = get("BI")
    if kind == 2:
        return {"kind": "close", "id": wid, "reason": get("B")}
    out = {"kind": "page", "id": wid, "page": get("H"), "cn": get("H"), "text": text("H"), "quests": [], "choices": []}
    for _ in range(get("B")):
        q = dict(zip(("qnr", "state", "minlevel", "maxlevel", "exp", "money", "have", "need"), get("BBBBIIBB")))
        q["title"], q["goal"], q["reward"] = text(), text(), text()
        out["quests"].append(q)
    for _ in range(get("B")):
        nr, type_ = get("BB")
        out["choices"].append({"nr": nr, "type": type_, "label": text()})
    if pos != len(p):
        raise ValueError("EXT_SV_DIALOG with %d bytes, %d parsed" % (len(p), pos))
    return out


def parse_area(p: bytes) -> dict:
    """EXT_SV_AREA payload: a kind byte, then for a hint the id, target
    area, mirror, server, port, arrival x/y and the 16-byte pass; for a
    cancel the hint id; for a depart the hint id and (newer servers) the
    arrival x/y and facing; for a viewer the arrival x/y. A newer hint also
    carries the exit, the seam offset dx/dy and flags (bit 0: paired)."""
    if not p or p[0] not in AREA_KINDS:
        raise ProtocolError("bad EXT_SV_AREA payload %r" % p[:8])
    kind = AREA_KINDS[p[0]]
    if kind == "hint":
        if len(p) < 35:
            raise ProtocolError("area hint too short: %d bytes" % len(p))
        hid, area, mirror, server, port, x, y = struct.unpack_from("<IHHIHHH", p, 1)
        m = {"kind": kind, "id": hid, "area": area, "mirror": mirror, "server": server, "port": port, "x": x, "y": y, "pass": bytes(p[19:35])}
        if len(p) >= 39:
            m["ex"], m["ey"] = struct.unpack_from("<HH", p, 35)
        if len(p) >= 44:
            m["dx"], m["dy"], m["flags"] = struct.unpack_from("<hhB", p, 39)
        if len(p) >= 53:
            m["box"], m["side"] = struct.unpack_from("<HHHH", p, 44), p[52]
        return m
    if kind == "viewer":
        x, y = struct.unpack_from("<HH", p, 1)
        return {"kind": kind, "x": x, "y": y}
    m = {"kind": kind, "id": struct.unpack_from("<I", p, 1)[0]}
    if kind == "depart" and len(p) >= 10:
        m["x"], m["y"], m["dir"] = struct.unpack_from("<HHB", p, 5)
    return m


def _party_member(p: bytes, at: int) -> dict:
    """One 18-byte member record of EXT_SV_PARTY."""
    f = struct.unpack_from("<IBHBBBBBBHHB", p, at)
    keys = ("id", "flags", "cn", "level", "class", "hp", "mana", "area", "mirror", "x", "y")
    m = dict(zip(keys, f))
    m["leader"], m["you"], m["online"] = bool(m["flags"] & 1), bool(m["flags"] & 2), bool(m["flags"] & 4)
    return m


def parse_trade(p: bytes) -> dict:
    """An EXT_SV_TRADE payload (docs/protocol.md, "Trade window")."""
    at = 1

    def get(fmt):
        nonlocal at
        vals = struct.unpack_from("<" + fmt, p, at)
        at += struct.calcsize("<" + fmt)
        return vals if len(vals) > 1 else vals[0]

    def text():
        nonlocal at
        size = get("B")
        at += size
        return p[at - size:at].decode("latin-1")

    kind = ("?", "invited", "invite_over", "state", "place", "end", "notice", "asked")[p[0]]
    m = {"kind": kind}
    if kind == "invited":
        m["id"], m["cn"], m["ticks"], m["level"] = get("IHHB")
        m["name"] = text()
    elif kind == "invite_over":
        m["id"], m["why"] = get("IB")
    elif kind == "state":
        m["trade"], m["rev"], m["stage"], m["flags"], m["lock"], m["cn"], m["id"], m["level"], m["cls"] = get("IIBBHHIBB")
        m["name"] = text()
        m["sides"] = [dict(zip(("ok", "gold", "mark"), get("BIH"))) for _ in range(2)]
    elif kind == "place":
        m["trade"], m["side"], m["place"], m["mark"], there = get("IBBHB")
        m["item"] = None
        if there:
            m["item"] = dict(zip(("slot", "sprite"), get("BI")))
            m["item"]["name"], m["item"]["desc"] = text(), text()
            m["item"]["lines"] = [(get("B"), text()) for _ in range(get("B"))]
    elif kind == "end":
        m["trade"], m["why"] = get("IB")
        m["text"] = text()
    elif kind == "notice":
        m["trade"] = get("I")
        m["text"] = text()
    elif kind == "asked":
        m["cn"], m["ticks"] = get("HH")
    if at != len(p):
        raise ValueError("EXT_SV_TRADE %s of %d bytes, read %d" % (kind, len(p), at))
    return m


def parse_party(p: bytes) -> dict:
    """EXT_SV_PARTY payload: kind roster (id 0: no party), update (only the
    members that changed) or invite."""
    kind = p[0]
    if kind == 1:
        party, most, count = struct.unpack_from("<IBB", p, 1)
        at, members = 7, []
        for _ in range(count):
            m = _party_member(p, at)
            n = p[at + 18]
            m["name"] = p[at + 19:at + 19 + n].decode("latin-1")
            at += 19 + n
            members.append(m)
        if at != len(p):
            raise ProtocolError("party roster has %d bytes, read %d" % (len(p), at))
        return {"kind": "roster", "id": party, "max": most, "members": members}
    if kind == 2:
        if len(p) != 2 + 18 * p[1]:
            raise ProtocolError("party update with %d members has %d bytes" % (p[1], len(p)))
        return {"kind": "update", "members": [_party_member(p, 2 + 18 * i) for i in range(p[1])]}
    if kind == 3:
        cid, seconds, n = struct.unpack_from("<IHB", p, 1)
        return {"kind": "invite", "id": cid, "seconds": seconds, "name": p[8:8 + n].decode("latin-1")}
    raise ProtocolError("bad EXT_SV_PARTY payload %r" % p[:8])


class ProtocolError(Exception):
    pass


class LoginRefused(Exception):
    pass


def parse_market(p: bytes) -> dict:
    """One EXT_SV_MARKET message (docs/marketplace.md)."""
    at = 1

    def get(fmt):
        nonlocal at
        v = struct.unpack_from("<" + fmt, p, at)
        at += struct.calcsize("<" + fmt)
        return v if len(v) > 1 else v[0]

    def text():
        nonlocal at
        n = p[at]
        at += 1 + n
        return p[at - n:at].decode("latin-1")

    def item():
        d = dict(sprite=get("I"), name=text())
        d["level"], d["cat"], cnt = get("BBB")
        d["lines"] = [(get("B"), text()) for _ in range(cnt)]
        return d

    def worth():
        return dict(zip(("suggested", "source", "cheapest", "offered", "sold", "merchants"), get("IBIIII")))

    kind = p[0]
    if kind == 0:
        d = dict(zip(("keeper", "cut", "places", "most"), get("HBBI")), name=text())
    elif kind == 1:
        d = dict(zip(("nr", "page", "more"), get("BBB")))
        d["lines"] = []
        for _ in range(get("B")):
            e = dict(key=get("16s"), **dict(zip(("piece", "price", "amount", "own"), get("IIII"))))
            d["lines"].append(dict(e, **item()))
    elif kind == 2:
        d = dict(key=get("16s"), piece=get("I"), stack=get("I"), **worth())
        d["steps"] = [get("II") for _ in range(get("B"))]
    elif kind == 3:
        d = dict(zip(("slot", "mark", "code"), get("BIB")))
        if d["code"]:
            d["why"] = text()
        else:
            d["units"], d["free"] = get("IB")
            d.update(worth())
            d.update(item())
    elif kind == 4:
        d = dict(offers=[dict(zip(("id", "price", "amount", "units"), get("IIII")), **item()) for _ in range(get("B"))])
        cnt, d["more"] = get("BB")
        d["waits"] = [dict(id=get("I"), source=get("B"), text=text(), num=get("I"), gold=get("q"), amount=get("I"), age=get("I"), sprite=get("I")) for _ in range(cnt)]
    elif kind == 5:
        d = dict(zip(("code", "number"), get("Bq")), text=text())
    elif kind == 6:
        d = dict(zip(("gold", "things"), get("qH")))
    else:
        d = {}
    if at != len(p):
        raise ValueError("EXT_SV_MARKET kind %d of %d bytes, read %d" % (kind, len(p), at))
    return d


def encode_password(name: bytes, password: bytes) -> bytes:
    pw = password.ljust(17, b"\x00")
    secret = _SECRET[name[1] % 4]
    return bytes(pw[i] ^ secret[i] ^ name[i % 3] for i in range(16))


def _decode_map_cmd(buf: bytes, p: int, last: int, tiles: list) -> tuple:
    """Apply an SV_MAP01/10/11 command at buf[p] to tiles (see sv_map01/10/11
    in the community client's protocol.c). Returns (length, tile index)."""
    b = buf[p]
    addr = b & 48
    if addr == 0:  # SV_MAPTHIS
        n, c = 1, last
    elif addr == 16:  # SV_MAPNEXT
        n, c = 1, last + 1
    elif addr == 32:  # SV_MAPOFF
        n, c = 2, last + buf[p + 1]
    else:
        n, c = 3, struct.unpack_from("<H", buf, p + 1)[0]
    if c < 0 or c >= len(tiles):
        raise ProtocolError("map command for tile %d of %d" % (c, len(tiles)))
    t = tiles[c]
    kind = b & 192
    if kind == 64:  # MAP01: effects
        n += 4 * bin(b & 15).count("1")
    elif kind == 128:  # MAP10: character
        if b & 1:
            t["csprite"], t["cn"] = struct.unpack_from("<IH", buf, p + n)
            n += 6
        if b & 2:
            t["action"] = buf[p + n]
            n += 3
        if b & 4:
            t["dir"] = buf[p + n]
            t["health"] = buf[p + n + 1]
            n += 4
        if b & 8:
            t["csprite"] = t["cn"] = t["action"] = t["health"] = t["dir"] = 0
    else:  # MAP11: ground/item/flags
        if b & 1:
            t["gsprite"] = struct.unpack_from("<I", buf, p + n)[0] & 0xFFFF
            n += 4
        if b & 2:
            n += 4
        if b & 4:
            isprite = struct.unpack_from("<I", buf, p + n)[0]
            n += 4
            if isprite & 0x80000000:
                n += 6
            t["isprite"] = isprite & 0x7FFFFFFF
        if b & 8:
            t["seen"] = buf[p + n] != 0  # the flags are 0 for a tile out of sight
            n += 2 if buf[p + n] else 1
    return n, c


def _empty_tile() -> dict:
    return {"gsprite": 0, "isprite": 0, "csprite": 0, "cn": 0, "action": 0, "health": 0, "dir": 0, "seen": False}


class Client:
    together = True  # read by whichever client is waiting, see _read_others()
    open_clients = weakref.WeakSet()
    others_read = 0.0

    def __init__(self, host: str, name: str, password: str, port: int = LOGIN_PORT, log=None, version: int = CLIENT_PROTOCOL_VERSION):
        self.host = host
        self.version = version
        self.port = port
        self.name = name.encode()
        self.password = password.encode()
        self.log = log or (lambda msg: None)
        self.sock = None
        self.area_changes = 0
        # Timing of the last mid-game area change, in ms after SV_SERVER
        # arrived (see _change_area()); None until one happened.
        self.area_timing = None
        self._area_t0 = None
        self._map_counts = None  # (ms, tiles with ground) per tick after SV_LOGINDONE
        self.keepalive = False  # send CL_TICKER before SV_LOGINDONE too (a viewer never gets one)
        self.ext_before_change = []  # self.ext as it was when the last area change began
        self.early = None  # (port, socket) of a login announced ahead
        self.reset_state()

    # ----- state -----

    def reset_state(self):
        self.inbuf = b""
        self.held = b""  # arrived while another client was waiting
        self.open_clients.add(self)
        self.zs = zlib.decompressobj()
        self.login_done = False
        self.tick = 0
        self.x = self.y = None
        self.mirror = None
        self.protocol = None
        self.gold = None
        self.exp = 0
        self.hp = None
        self.items = {}
        self.con_cnt = 0  # slots of the open body, chest or shop, 0: closed
        self._slots = {}  # slot -> sprite, see container
        self.citem = None  # item held on the mouse cursor: (sprite, flags) or None
        self.text = []
        self.exit_reason = None
        self.redirect_port = None
        self.dist = 40  # view distance; 25 for servers before protocol 3
        self.tiles = [_empty_tile() for _ in range((2 * self.dist + 1) ** 2)]
        self.names = {}  # cn -> (name, level) from SV_NAME
        self.mana = None
        self.effects = []  # types of the effects shown (SV_CEFFECT), in order
        self.values = {}  # value number -> bought value (SV_SETVAL1)
        self.totals = {}  # with gear, spells and attributes (SV_SETVAL0)
        self.ext = []  # SV_EXT messages as (sub-code, payload), oldest first

    # ----- connection -----

    def connect(self, timeout: float = 20.0):
        """Log in, following area-server redirects, until SV_LOGINDONE."""
        deadline = time.time() + timeout
        port = self.port
        self.hops = 0
        while True:
            self._open(port)
            while not self.login_done:
                if time.time() > deadline:
                    raise TimeoutError("no SV_LOGINDONE within %.0fs" % timeout)
                self.pump(0.2)
                if self.exit_reason is not None:
                    raise LoginRefused(self.exit_reason)
                if self.redirect_port:
                    break
            if self.login_done:
                self.port_now = port
                return
            port = self.redirect_port
            self.hops += 1
            self.log("redirected to area server on port %d" % port)
            self.close()

    def _open(self, port: int):
        self.reset_state()
        if self.early and self.early[0] == port:
            self.sock = self.early[1]
            self.early = None
        else:
            self.sock = socket.create_connection((self.host, port), timeout=10)
        self._mark("connected")
        self.sock.setblocking(False)
        info = b"\x00" * 12  # local ip, peer ip, unique id: informational only
        self.sock.sendall(
            self.name.ljust(40, b"\x00")[:40]
            + encode_password(self.name, self.password)
            + struct.pack("<I", 0x8FD46100 | self.version)
            + info
        )

    def announce(self, port: int):
        """Connect to an area ahead of an area change and hand in name and
        password; the login follows on this connection (_open())."""
        s = socket.create_connection((self.host, port), timeout=10)
        s.sendall(self.name.ljust(40, b"\x00")[:40] + encode_password(self.name, self.password) + struct.pack("<I", PRELOGIN_MAGIC | self.version) + b"\x00" * 12)
        self.early = (port, s)

    def _change_area(self):
        """The area server sent us to another area (a portal, a teleport,
        /goto): log in there, as the real client does on SV_SERVER."""
        port = self.redirect_port
        self.log("area change to port %d" % port)
        self.close()
        self._mark("closed")
        self.port = port
        self.connect()
        self.area_timing["hops"] = self.hops
        self.area_changes += 1

    def _mark(self, what: str):
        """Note when a step of a mid-game area change happened (the first
        time only: a redirect makes a second connect)."""
        if self._area_t0 is not None and what not in self.area_timing:
            self.area_timing[what] = round((time.time() - self._area_t0) * 1000)

    def _note_map(self):
        """After an area change, count the tiles with ground per tick for
        two seconds; the map is complete at the first tick that reaches
        the final count."""
        if self._map_counts is None:
            return
        ms = round((time.time() - self._area_t0) * 1000)
        self._map_counts.append((ms, sum(1 for t in self.tiles if t["gsprite"])))
        if len(self._map_counts) >= 48:
            best = max(n for _, n in self._map_counts)
            first = [ms for ms, n in self._map_counts if n > 0]
            self.area_timing["first_map"] = first[0] if first else None
            self.area_timing["map_full"] = next(ms for ms, n in self._map_counts if n == best)
            self.area_timing["map_full_tick"] = next(i for i, (_, n) in enumerate(self._map_counts) if n == best)
            self.area_timing["map_tiles"] = best
            self._map_counts = None

    def close(self):
        if self.sock:
            try:
                self.sock.close()
            finally:
                self.sock = None

    @property
    def connected(self) -> bool:
        return self.sock is not None

    # ----- receiving -----

    def pump(self, seconds: float):
        """Read and process server ticks for about `seconds`."""
        end = time.time() + seconds
        while self.sock and time.time() < end:
            self._read_others()
            try:
                data, self.held = self.held, b""
                data = data or self.sock.recv(65536)
            except BlockingIOError:
                time.sleep(0.01)
                continue
            except ConnectionError:
                data = b""
            if not data:
                self.log("server closed the connection")
                self.close()
                return
            self.inbuf += data
            self._drain()
            if self.login_done and self.redirect_port:
                self._change_area()
                end = max(end, time.time() + 1)

    def _read_others(self):
        """Take what the server sent to the other clients of this test, without
        looking at it: one that isn't read for some seconds fills the server's
        buffer (OBUFSIZE), and is cut off."""
        if not self.together or time.time() < Client.others_read + 0.2:
            return
        Client.others_read = time.time()
        for c in list(self.open_clients):
            if c is not self and c.together and c.sock:
                try:
                    c.held += c.sock.recv(65536)
                except OSError:
                    pass  # nothing there, or it finds out itself

    def _drain(self):
        while True:
            buf = self.inbuf
            if len(buf) < 1:
                return
            if buf[0] == 0xFF:
                if len(buf) < 4:
                    return
                size = 4 + ((buf[2] << 8) | buf[3])
                head, compressed = 4, False
            elif buf[0] & 0x40:
                size = 1 + (buf[0] & 0x3F)
                head, compressed = 1, bool(buf[0] & 0x80)
            else:
                if len(buf) < 2:
                    return
                size = 2 + (((buf[0] << 8) | buf[1]) & 0x3FFF)
                head, compressed = 2, bool(buf[0] & 0x80)
            if len(buf) < size:
                return
            body = buf[head:size]
            self.inbuf = buf[size:]
            if compressed:
                body = self.zs.decompress(body)
            self._process(body)
            if self.login_done:
                self._note_map()
            self.tick += 1
            # Keep-alive once a second, like the real client. The server
            # reads one command per player per tick, so one per tick would
            # queue every other command behind them.
            if (self.login_done or self.keepalive) and self.tick % 24 == 0:
                self.send(struct.pack("<BI", CL_TICKER, self.tick))

    def _process(self, buf: bytes):
        p = 0
        last = -1
        while p < len(buf):
            c = buf[p]
            if c & 192:
                n, last = _decode_map_cmd(buf, p, last, self.tiles)
                p += n
                continue
            if SV_SCROLL_UP <= c <= SV_SCROLL_RIGHTDOWN:
                self._scroll(c)
                p += 1
                continue
            if c in FIXED_LEN:
                n = FIXED_LEN[c]
                self._handle_fixed(c, buf, p)
            elif c == SV_TEXT:
                ln = struct.unpack_from("<H", buf, p + 1)[0]
                n = 3 + ln
                line = buf[p + 3:p + n].decode("latin-1")
                self.text.append(line)
                self.log("text: %s" % line)
            elif c == SV_EXIT:
                ln = buf[p + 1]
                n = 2 + ln
                self.exit_reason = buf[p + 2:p + n].decode("latin-1")
                self.log("server demands exit: %s" % self.exit_reason)
            elif c == SV_NAME:
                n = 13 + buf[p + 12]
                cn = struct.unpack_from("<H", buf, p + 1)[0]
                self.names[cn] = (buf[p + 13:p + n].decode("latin-1"), buf[p + 3])
            elif c == SV_CONNAME:
                n = 2 + buf[p + 1]
            elif c == SV_EXT:
                ln = struct.unpack_from("<H", buf, p + 2)[0]
                n = 4 + ln
                self.ext.append((buf[p + 1], bytes(buf[p + 4:p + n])))
            elif c == SV_CEFFECT:
                etype = struct.unpack_from("<i", buf, p + 6)[0]
                if etype not in CEFFECT_LEN:
                    raise ProtocolError("unknown effect type %d" % etype)
                self.effects.append(etype)
                n = 2 + CEFFECT_LEN[etype]
            else:
                raise ProtocolError("unknown server command %d at offset %d" % (c, p))
            p += n
        if p != len(buf):
            raise ProtocolError("tick parse overran by %d bytes" % (p - len(buf)))

    def _handle_fixed(self, c: int, buf: bytes, p: int):
        if c == SV_LOGINDONE:
            self.login_done = True
            if self._area_t0 is not None and "logindone" not in self.area_timing:
                self._mark("logindone")
                self._map_counts = []
        elif c == SV_ORIGIN:
            self.x, self.y = struct.unpack_from("<HH", buf, p + 1)
        elif c == SV_TICKER:
            self.tick = struct.unpack_from("<I", buf, p + 1)[0]
        elif c == SV_MIRROR:
            self.mirror = struct.unpack_from("<I", buf, p + 1)[0]
        elif c == SV_PROTOCOL:
            self.protocol = buf[p + 1]
            dist = 40 if self.protocol >= 3 else 25
            if dist != self.dist:
                self.dist = dist
                self.tiles = [_empty_tile() for _ in range((2 * dist + 1) ** 2)]
        elif c == SV_SETVAL0:
            self.totals[buf[p + 1]] = struct.unpack_from("<h", buf, p + 2)[0]
        elif c == SV_SETVAL1:
            self.values[buf[p + 1]] = struct.unpack_from("<h", buf, p + 2)[0]
        elif c == SV_GOLD:
            self.gold = struct.unpack_from("<I", buf, p + 1)[0]
        elif c == SV_EXP:
            self.exp = struct.unpack_from("<I", buf, p + 1)[0]
        elif c == SV_SETMANA:
            self.mana = struct.unpack_from("<H", buf, p + 1)[0]
        elif c == SV_SETHP:
            self.hp = struct.unpack_from("<h", buf, p + 1)[0]
        elif c == SV_SETITEM:
            slot = buf[p + 1]
            sprite, flags = struct.unpack_from("<II", buf, p + 2)
            if sprite:
                self.items[slot] = (sprite, flags)
            else:
                self.items.pop(slot, None)
        elif c == SV_CONTAINER:
            sprite = struct.unpack_from("<I", buf, p + 2)[0]
            if sprite:
                self._slots[buf[p + 1]] = sprite
            else:
                self._slots.pop(buf[p + 1], None)
        elif c == SV_CONCNT:
            self.con_cnt = buf[p + 1]
        elif c == SV_SETCITEM:
            sprite, flags = struct.unpack_from("<II", buf, p + 1)
            self.citem = (sprite, flags) if sprite else None
        elif c == SV_SERVER:
            if self.login_done:  # mid-game area change: time it
                # not at further redirects on the way there, which come with an empty list
                self.ext_before_change = list(self.ext)
                self._area_t0 = time.time()
                self.area_timing = {}
            self.redirect_port = struct.unpack_from("<H", buf, p + 5)[0]

    # ----- the map -----

    def _scroll(self, c: int):
        """Shift the map like memmove() in sv_scroll_* (the view moved one tile)."""
        w = 2 * self.dist + 1
        shift = {
            SV_SCROLL_RIGHT: 1, SV_SCROLL_LEFT: -1, SV_SCROLL_DOWN: w, SV_SCROLL_UP: -w,
            SV_SCROLL_RIGHTDOWN: w + 1, SV_SCROLL_LEFTUP: -w - 1,
            SV_SCROLL_LEFTDOWN: w - 1, SV_SCROLL_RIGHTUP: -w + 1,
        }[c]
        t = self.tiles
        if shift > 0:  # memmove(cmap, cmap + shift, ...): the tail stays as it was
            self.tiles = t[shift:] + t[len(t) - shift:]
        else:  # memmove(cmap - shift, cmap, ...): the head stays as it was
            self.tiles = t[:-shift] + t[:shift]
        self.tiles = [dict(x) for x in self.tiles]

    def tile(self, x: int, y: int):
        """What we know of world tile (x, y), or None outside the view."""
        if self.x is None:
            return None
        mx, my = x - self.x + self.dist, y - self.y + self.dist
        w = 2 * self.dist + 1
        if not (0 <= mx < w and 0 <= my < w):
            return None
        return self.tiles[mx + my * w]

    def intents(self) -> list:
        """EXT_SV_INTENT messages received so far, decoded, oldest first."""
        out = []
        for sub, data in self.ext:
            if sub != EXT_SV_INTENT:
                continue
            if len(data) < 12:  # a newer server may add fields at the end
                raise ValueError("EXT_SV_INTENT with length %d" % len(data))
            attacker, kind, danger, ticks, radius, target, x, y = struct.unpack_from("<HBBBBHHH", data)
            out.append({"attacker": attacker, "kind": INTENT_KINDS.get(kind, kind), "danger": danger, "ticks": ticks, "radius": radius, "target": target, "x": x, "y": y, "marks": self.marks(data[12:], x, y)})
        return out

    @staticmethod
    def marks(data, x, y) -> list:
        """The marked ground of a demon lord's attack behind the 12 bytes (src/lordattack.c)."""
        if not data:
            return []
        if len(data) < 1 + data[0] * 8:
            raise ValueError("EXT_SV_INTENT with %d marks in %d bytes" % (data[0], len(data)))
        out = []
        for n in range(data[0]):
            x1, y1, x2, y2, radius, ticks, stay, kind = struct.unpack_from("<bbbbBBBB", data, 1 + n * 8)
            out.append({"x1": x + x1, "y1": y + y1, "x2": x + x2, "y2": y + y2, "radius": radius, "ticks": ticks, "stay": stay, "kind": INTENT_KINDS.get(kind, kind)})
        return out

    def area_messages(self, ext=None) -> list:
        """EXT_SV_AREA messages received so far (or in ext), parsed, oldest first."""
        return [parse_area(p) for sub, p in (self.ext if ext is None else ext) if sub == EXT_SV_AREA]

    def area_hint(self):
        """The hint in force (the last one not cancelled), or None."""
        live = None
        for m in self.area_messages():
            if m["kind"] == "hint":
                live = m
            elif m["kind"] in ("cancel", "depart") and live and m["id"] == live["id"]:
                live = None
        return live

    def characters(self) -> list:
        """Characters in view: dicts with x, y, cn, name, level, sprite, health.
        The server doesn't clear a tile that goes out of sight, so who stood there before is no longer true."""
        out = []
        if self.x is None:
            return out
        w = 2 * self.dist + 1
        for i, t in enumerate(self.tiles):
            if t["csprite"] and t["seen"]:
                name, level = self.names.get(t["cn"], ("", 0))
                out.append({"x": i % w + self.x - self.dist, "y": i // w + self.y - self.dist, "cn": t["cn"], "name": name, "level": level, "sprite": t["csprite"], "health": t["health"], "action": t["action"]})
        return out

    def find_character(self, name: str):
        for c in self.characters():
            if c["name"].lower() == name.lower():
                return c
        return None

    # ----- sending -----

    def send(self, data: bytes):
        if self.sock:
            self.sock.sendall(data)

    def move(self, x: int, y: int):
        self.send(struct.pack("<BHH", CL_MOVE, x, y))

    def attack(self, cn: int):
        """Attack character cn (keeps attacking until it dies or we get another order)."""
        self.send(struct.pack("<BH", CL_KILL, cn))

    def heal(self, cn: int):
        """Cast Heal on character cn."""
        self.send(struct.pack("<BH", CL_HEAL, cn))

    def warcry(self):
        self.send(bytes([CL_WARCRY]))

    def fireball(self, x: int, y: int):
        """Throw a fireball at a tile."""
        self.send(struct.pack("<BHH", CL_FIREBALL, x, y))

    def send_ext(self, sub: int, payload: bytes = b""):
        """Send a CL_EXT message (protocol 4)."""
        if len(payload) > 250:
            raise ValueError("CL_EXT payload too long")
        self.send(struct.pack("<BBB", CL_EXT, sub, len(payload)) + payload)

    def ask_hitchance(self, cn: int):
        """Ask for our melee hit chance against character cn (EXT_CL_HITCHANCE)."""
        self.send_ext(EXT_CL_HITCHANCE, struct.pack("<H", cn))

    def hitchance(self, cn: int):
        """The latest EXT_SV_HITCHANCE answer for cn as a dict (shown, percent and the
        modifiers, see docs/protocol.md), or None if none arrived."""
        for sub, payload in reversed(self.ext):
            if sub != EXT_SV_HITCHANCE or len(payload) < 22:
                continue
            vals = struct.unpack_from("<HBB9h", payload)
            if vals[0] != cn:
                continue
            out = {"cn": vals[0], "shown": bool(vals[1] & 1), "percent": vals[2]}
            out.update(zip(HITCHANCE_FIELDS, vals[3:]))
            return out
        return None

    def worn(self, cn: int):
        """What character cn wears as {slot: sprite} from the latest EXT_SV_WORN, None if none arrived."""
        for sub, p in reversed(self.ext):
            if sub != EXT_SV_WORN or struct.unpack_from("<H", p)[0] != cn:
                continue
            slots = [n for n in range(16) if struct.unpack_from("<H", p, 2)[0] >> n & 1]
            if len(p) != 4 + 5 * len(slots):  # sprites, then an enchant byte each
                raise ValueError("EXT_SV_WORN with length %d for %d items" % (len(p), len(slots)))
            return dict(zip(slots, struct.unpack_from("<%dI" % len(slots), p, 4)))
        return None

    def pulse(self) -> tuple:
        """The newest EXT_SV_PULSE: does Pulse work here, would it slay somebody now, the characters in view weak enough. None before the first."""
        last = next((p for sub, p in reversed(self.ext) if sub == EXT_SV_PULSE), None)
        return last and (bool(last[0] & 1), bool(last[0] & 2), set(struct.unpack_from("<%dH" % (len(last) // 2), last, 1)))

    def combat(self) -> int:
        """Is our character in combat, so it doesn't regenerate: 0 no, 1 yes, 2 against players (EXT_SV_COMBAT)."""
        states = [p[0] for sub, p in self.ext if sub == EXT_SV_COMBAT]
        return states[-1] if states else 0

    @property
    def container(self) -> dict:
        """Slot -> sprite of the open body, chest or shop, {} if none is open. The server only sends the slots
        that differ from the last window, also when that one was closed in between, so they are kept."""
        return self._slots if self.con_cnt else {}

    def loot(self, kind: int, payload: bytes = b""):
        """EXT_CL_LOOT: 0 switches, 1 bodies near, 2 take, 3 take all, 4 look (docs/looting.md)."""
        self.send_ext(EXT_CL_LOOT, bytes([kind]) + payload)

    def loot_answers(self, kind: int) -> list:
        return [p[1:] for sub, p in self.ext if sub == EXT_SV_LOOT and p[0] == kind]

    def loot_shares(self) -> dict:
        """Our shares of the party's kills around us: {(x, y): 0 nothing left, 1 something, 2 only trash}."""
        last = next((p for sub, p in reversed(self.ext) if sub == EXT_SV_LOOTSHARE and p[0] == 0), b"\0\0")
        if len(last) != 2 + 5 * last[1]:
            raise ValueError("EXT_SV_LOOTSHARE of %d bytes for %d bodies" % (len(last), last[1]))
        return {(x, y): state for x, y, state in struct.iter_unpack("<HHB", last[2:])}

    def junk(self):
        """Throw the item on the cursor into the trash bin."""
        self.send(bytes([CL_JUNK_ITEM]))

    def look_inv(self, slot: int):
        """Ask for the description of inventory slot `slot`; it arrives as text."""
        self.send(bytes([CL_LOOK_INV, slot]))

    def use_inv(self, slot: int):
        """Use the item in inventory slot `slot` (on the one on the cursor, if there is one)."""
        self.send(bytes([CL_USE_INV, slot]))

    def recovery_list(self):
        """Ask what can be taken back (EXT_CL_RECOVERY 0, docs/recovery.md)."""
        self.send_ext(EXT_CL_RECOVERY, b"\0")

    def recovery_take(self, *ids):
        """Take the items with these ids back."""
        self.send_ext(EXT_CL_RECOVERY, struct.pack("<B%dI" % len(ids), 1, *ids))

    def recovery_lists(self) -> list:
        """The lists received so far as (seconds to wait, [(id, sprite, age, paid, worth, name)]), oldest first."""
        out = []
        for sub, p in self.ext:
            if sub != EXT_SV_RECOVERY or p[0] != 0:
                continue
            _, wait, _, count = struct.unpack_from("<BIBB", p)
            at, items = 7, []
            for _ in range(count):
                *fields, length = struct.unpack_from("<5IB", p, at)
                items.append((*fields, p[at + 21:at + 21 + length].decode("latin-1")))
                at += 21 + length
            if at != len(p):
                raise ValueError("EXT_SV_RECOVERY list of %d bytes, read %d" % (len(p), at))
            out.append((wait, items))
        return out

    def recovery_results(self) -> list:
        """The (code, count) of every answer to recovery_take()."""
        return [(p[1], p[2]) for sub, p in self.ext if sub == EXT_SV_RECOVERY and p[0] == 1]

    def armory(self, what: int, nr: int = 0, *more):
        """EXT_CL_ARMORY: 0 list, 1 give (nr: 1 for sure), 2 borrow, 3 return, 4 recall, 5 destroy, 6 look (docs/armory.md)."""
        self.send_ext(EXT_CL_ARMORY, bytes([what, nr]) if what < 2 else struct.pack("<BI", what, nr) + b"".join(struct.pack("<H", m) for m in more))

    def armory_lists(self) -> list:
        """The armory's lists so far as (state, rights, [dict]), oldest first."""
        out = []
        for sub, p in self.ext:
            if sub != EXT_SV_ARMORY or p[0] != 0:
                continue
            at, items = 6, []
            for _ in range(p[5]):
                nr, sprite, level, who, since = struct.unpack_from("<IIBBI", p, at)
                at += 14
                words = []
                for _ in range(3):
                    words.append(p[at + 1:at + 1 + p[at]].decode("latin-1"))
                    at += 1 + p[at]
                items.append(dict(nr=nr, sprite=sprite, level=level, who=who, since=since, name=words[0], stats=words[1], borrower=words[2]))
            if at != len(p):
                raise ValueError("EXT_SV_ARMORY list of %d bytes, read %d" % (len(p), at))
            out.append((p[1], p[2], items))
        return out

    def armory_says(self) -> list:
        """What the armory's window was told so far; None: the server asks whether the player is sure."""
        return [None if p[0] == 2 else p[1:].decode("latin-1") for sub, p in self.ext if sub == EXT_SV_ARMORY and p[0] in (1, 2)]

    def market(self, what: int, form: str = "", *values):
        """EXT_CL_MARKET (docs/marketplace.md)."""
        self.send_ext(EXT_CL_MARKET, struct.pack("<B" + form, what, *values))

    def market_answers(self, kind: int) -> list:
        """The market's messages of this kind, oldest first."""
        return [parse_market(p) for sub, p in self.ext if sub == EXT_SV_MARKET and p[0] == kind]
    def stash(self, what: int, form: str = "", *more):
        """EXT_CL_STASH: 0 we have the window, 1 cursor, 2 take, 3 put, 4 tab, 5 deposit, 6 withdraw, 7 look, 8 sort, 9 close (docs/stash.md)."""
        self.send_ext(EXT_CL_STASH, bytes([what]) + struct.pack("<" + form, *more))

    def stash_window(self) -> dict:
        """The stash as all EXT_SV_STASH so far show it: state, gold, usable, tabs [(may put in, colour, used, name)],
        items {(tab, place): (number, sprite, name, description)}, said [text]. State 0: closed."""
        now = {"state": 0, "gold": 0, "usable": 0, "tabs": [], "items": {}, "said": []}

        def text(at):
            return p[at + 1:at + 1 + p[at]].decode("latin-1"), at + 1 + p[at]

        for p in [p for sub, p in self.ext if sub == EXT_SV_STASH]:
            at = len(p)
            if p[0] == 1 and p[1] == 0:
                now.update(state=0, gold=0, usable=0, tabs=[], items={})
                at = 2
            elif p[0] == 1:
                now.update(state=p[1], usable=p[3], gold=struct.unpack_from("<I", p, 5)[0], tabs=[])
                at = 10
                for _ in range(p[9]):
                    name, end = text(at + 3)
                    now["tabs"].append((p[at], p[at + 1], p[at + 2], name))
                    at = end
            elif p[0] == 2:
                at = 3
                for _ in range(p[2]):
                    place, nr = struct.unpack_from("<BI", p, at)
                    at += 5
                    now["items"].pop((p[1], place), None)
                    if nr:
                        sprite = struct.unpack_from("<I", p, at)[0]
                        name, at = text(at + 4)
                        description, at = text(at)
                        now["items"][p[1], place] = (nr, sprite, name, description)
            else:
                now["said"].append(p[1:].decode("latin-1"))
            if at != len(p):
                raise ValueError("EXT_SV_STASH %d of %d bytes, read %d" % (p[0], len(p), at))
        return now

    def click_container(self, slot: int):
        """A place of the open container against the cursor."""
        self.send(bytes([CL_CONTAINER, slot]))

    def trade_say(self, kind: int, fmt: str = "", *vals):
        """EXT_CL_TRADE: 0 hello, 1 ask, 2 answer, and for the open trade 3 offer, 4 gold, 5 accept, 6 back, 7 confirm, 8 close, 9 look."""
        head = b"" if kind < 3 or kind == 10 else struct.pack("<I", self.trade().get("trade", 0))
        self.send_ext(EXT_CL_TRADE, bytes([kind]) + head + struct.pack("<" + fmt, *vals))

    def trade_messages(self, kind: str) -> list:
        return [m for m in (parse_trade(p) for sub, p in self.ext if sub == EXT_SV_TRADE) if m["kind"] == kind]

    def trade(self) -> dict:
        """The open trade as the messages tell it: the last state, and in "items" what each side offers by place ({}: none is open)."""
        now = {}
        for sub, p in self.ext:
            if sub != EXT_SV_TRADE:
                continue
            m = parse_trade(p)
            if m["kind"] == "state":
                items = now["items"] if now.get("trade") == m["trade"] else ({}, {})
                now = dict(m, items=items)
            elif m["kind"] == "place" and now:
                now["items"][m["side"]][m["place"]] = m["item"]
            elif m["kind"] == "end":
                now = {}
        return now and dict(now, items=[{k: v for k, v in side.items() if v} for side in now["items"]])

    def use(self, x: int, y: int):
        """Walk to (x, y) and use what is there."""
        self.send(struct.pack("<BHH", CL_USE, x, y))

    def take_fast(self, slot: int):
        """From the open container straight into the backpack."""
        self.send(bytes([CL_CONTAINER_FAST, slot]))

    def quest_messages(self, kind: str) -> list:
        """The EXT_SV_QUESTS messages of one kind received so far, parsed, oldest first."""
        return [m for m in (parse_quests(p) for sub, p in self.ext if sub == EXT_SV_QUESTS) if m["kind"] == kind]

    def options(self) -> dict:
        """The newest EXT_SV_OPTIONS: id -> (value, lowest, highest), None before the first."""
        newest = None
        for sub, p in self.ext:
            if sub != EXT_SV_OPTIONS:
                continue
            if len(p) != 1 + 8 * p[0]:
                raise ValueError("EXT_SV_OPTIONS with %d bytes for %d options" % (len(p), p[0]))
            newest = {}
            for n in range(p[0]):
                nr, kind, value, low, high = struct.unpack_from("<BBhhh", p, 1 + 8 * n)
                if nr in newest or kind > 1 or not low <= value <= high:
                    raise ValueError("EXT_SV_OPTIONS: %r" % ((nr, kind, value, low, high),))
                newest[nr] = (value, low, high)
        return newest

    def set_option(self, nr: int, value: int) -> None:
        self.send_ext(EXT_CL_OPTIONS, struct.pack("<BBh", 2, nr, value))

    def quest_step(self, qnr: int) -> dict:
        """The last thing we were told about an open quest ({}: nothing)."""
        return ([m for m in self.quest_messages("quest") if m["qnr"] == qnr] or [{}])[-1]

    def dungeon_messages(self) -> list:
        """EXT_SV_DUNGEON messages received so far, decoded, oldest first."""
        return [parse_dungeon(p) for sub, p in self.ext if sub == EXT_SV_DUNGEON]

    def ask_way(self, qnr: int = 255, timeout: float = 5):
        """The guide's answer: the way to the quest, 255: to the nearest one not hidden."""
        n = len(self.quest_messages("way"))
        self.send_ext(EXT_CL_QUESTS, bytes([4, qnr]))
        self.wait_for(lambda: len(self.quest_messages("way")) > n, timeout)
        return (self.quest_messages("way")[n:] or [None])[-1]

    def subscribe_dialog(self, features: int = 3):
        """Ask for markers (1) and dialogue windows (2)."""
        self.send_ext(EXT_CL_DIALOG, bytes([0, features]))

    def marker(self, cn: int) -> int:
        """The marker above character cn (0: none)."""
        for sub, p in reversed(self.ext):
            if sub == EXT_SV_MARKER and struct.unpack_from("<H", p)[0] == cn:
                return p[2]
        return 0

    def dialogs(self) -> list:
        """Every EXT_SV_DIALOG received so far, parsed, oldest first."""
        return [parse_dialog(p) for sub, p in self.ext if sub == EXT_SV_DIALOG]

    def _next_dialog(self, payload: bytes, timeout: float):
        n = len(self.dialogs())
        self.send_ext(EXT_CL_DIALOG, payload)
        self.wait_for(lambda: len(self.dialogs()) > n, timeout)
        return (self.dialogs()[n:] or [None])[-1]

    def open_dialog(self, cn: int, timeout: float = 5):
        """Click a character: the first page, or the close that answers it; None if nothing came."""
        return self._next_dialog(struct.pack("<BH", 1, cn), timeout)

    def choose(self, page: dict, label: str, timeout: float = 5):
        """Take the choice whose label contains the text."""
        for c in page["choices"]:
            if label in c["label"]:
                return self._next_dialog(struct.pack("<BIHB", 2, page["id"], page["page"], c["nr"]), timeout)
        raise ValueError("no choice %r in %r" % (label, page["choices"]))

    def give(self, cn: int):
        """Hand the item on the cursor to character cn (walks there)."""
        self.send(struct.pack("<BH", CL_GIVE, cn))

    def party(self):
        """Our party as {name: member}, roster and updates applied; {} if we
        have none, None if the server hasn't said yet."""
        members = None
        for sub, p in self.ext:
            if sub != EXT_SV_PARTY:
                continue
            m = parse_party(p)
            if m["kind"] == "roster":
                members = {x["name"]: x for x in m["members"]}
            elif m["kind"] == "update":
                for x in m["members"]:
                    next(o for o in members.values() if o["id"] == x["id"]).update(x)
        return members

    def party_invites(self) -> list:
        return [m for m in (parse_party(p) for sub, p in self.ext if sub == EXT_SV_PARTY) if m["kind"] == "invite"]

    def ask_item_impact(self, slot: int, tag: int = 0):
        """Ask what equipping the item in inventory slot `slot` (or
        ITEMIMPACT_CURSOR) would do (EXT_CL_ITEMIMPACT, docs/protocol.md)."""
        self.send_ext(EXT_CL_ITEMIMPACT, bytes([slot, tag]))

    def item_impacts(self) -> list:
        """Every EXT_SV_ITEMIMPACT answer received so far, parsed, oldest first."""
        return [parse_item_impact(p) for sub, p in self.ext if sub == EXT_SV_ITEMIMPACT]

    def take(self, x: int, y: int):
        self.send(struct.pack("<BHH", CL_TAKE, x, y))

    def swap(self, slot: int):
        """Swap inventory slot `slot` with the item on the cursor."""
        self.send(bytes([CL_SWAP, slot]))

    def drop(self, x: int, y: int):
        """Drop the cursor item onto map tile (x, y)."""
        self.send(struct.pack("<BHH", CL_DROP, x, y))

    def self_spell(self, code: int):
        """A spell without a target: CL_FLASH, CL_PULSE."""
        self.send(bytes([code]))

    def raise_value(self, v: int):
        """Spend experience on value number v (V_... in the server)."""
        self.send(struct.pack("<BH", CL_RAISE, v))

    def say(self, text: str):
        raw = text.encode("latin-1")[:254]
        self.send(bytes([CL_TEXT, len(raw) + 1]) + raw + b"\x00")

    def wait_for(self, predicate, timeout: float, step: float = 0.1) -> bool:
        end = time.time() + timeout
        while time.time() < end:
            if predicate():
                return True
            if not self.sock:
                return predicate()
            self.pump(step)
        return predicate()


class Viewer(Client):
    """A view-only connection to another area with a pre-connect pass
    (docs/protocol.md, "Area pre-connect"): the server streams the map
    around the pass's arrival spot and ignores everything we send but
    keep-alives. tick_times holds when each tick arrived."""

    together = False  # it has a thread of its own

    def __init__(self, host: str, port: int, name: str, pass_: bytes, log=None):
        super().__init__(host, name, "", port=port, log=log)
        self.pass_ = pass_
        self.keepalive = True
        self.tick_times = []
        self._stop = False
        self._thread = None

    def open(self):
        self.reset_state()
        self.sock = socket.create_connection((self.host, self.port), timeout=10)
        self.sock.setblocking(False)
        self.sock.sendall(self.name.ljust(40, b"\x00")[:40] + self.pass_.ljust(16, b"\x00")[:16] + struct.pack("<I", PRECONNECT_MAGIC | self.version) + b"\x00" * 12)

    def player_at(self, x: int, y: int):
        """Tell the view where the player is, in this area's coordinates."""
        self.send_ext(EXT_CL_AREA, struct.pack("<Bhh", 1, x, y))

    @property
    def accepted(self):
        return any(m["kind"] == "viewer" for m in self.area_messages())

    def _process(self, buf: bytes):
        self.tick_times.append(time.time())
        super()._process(buf)

    def run_in_background(self):
        """Keep reading in a thread until stop() (the main thread drives the player meanwhile)."""
        import threading

        def loop():
            while not self._stop and self.sock:
                self.pump(0.05)

        self._thread = threading.Thread(target=loop, daemon=True)
        self._thread.start()

    def stop(self):
        self._stop = True
        if self._thread:
            self._thread.join(2)
