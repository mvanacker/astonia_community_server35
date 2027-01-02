"""End-to-end smoke test for the Astonia 3.5 server.

Needs a freshly started server with a new character (run.sh sets both up).
Logs in through the real network protocol and checks that a player can
log in, walk, drop and pick up an item, log out, and that the database
keeps those changes across logins.

Usage: python smoke_test.py [host] [character] [password]
"""

import os
import re
from pathlib import Path
import subprocess
import sys
import zlib
import struct
import time

import astonia_client as ac

DX_RIGHT, DX_LEFT = 1, 5  # src/direction.h

HOST = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
NAME = sys.argv[2] if len(sys.argv) > 2 else "Smoketest"
PASSWORD = sys.argv[3] if len(sys.argv) > 3 else "smokepass1"

BACKPACK_FIRST_SLOT = 30
failures = 0


def log(msg):
    print("    " + msg, flush=True)


def check(cond, what):
    global failures
    print(("PASS " if cond else "FAIL ") + what, flush=True)
    if not cond:
        failures += 1
    return cond


def require(cond, what):
    if not check(cond, what):
        print("Stopping: later steps depend on this one.")
        sys.exit(1)


def login():
    c = ac.Client(HOST, NAME, PASSWORD, log=log)
    c.connect(timeout=30)
    c.pump(1.0)  # let the initial inventory and map arrive
    return c


def logout(c):
    c.say("/logout")
    c.wait_for(lambda: c.exit_reason is not None or not c.connected, 5)
    reason = c.exit_reason
    c.close()
    time.sleep(1.0)  # give the area server time to write the character
    return reason


def walk(c, x, y):
    c.move(x, y)
    return c.wait_for(lambda: (c.x, c.y) == (x, y), 10)


def db_value(sql):
    out = subprocess.run(os.environ["SMOKE_DB_CMD"].split() + ["-N", "-e", sql], check=True, capture_output=True, text=True)
    return out.stdout.strip()


def worn_items():
    """What other players wear (EXT_SV_WORN, src/worn_net.c): one character
    watches another put a breastplate on and take it off again."""
    watcher = login()
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    g.say("/goto %d %d 1" % (watcher.x + 2, watcher.y))
    g.pump(1.0)

    def both(cond, timeout=5):
        end = time.time() + timeout
        while time.time() < end:
            g.pump(0.05)
            watcher.pump(0.05)
            if cond():
                return True
        return False

    seen = lambda: watcher.find_character("Godtest")
    if not check(both(lambda: seen() and watcher.worn(seen()["cn"]) is not None), "sees Godtest arrive, with what they wear (at %s, watcher %s)" % ((g.x, g.y), (watcher.x, watcher.y))):
        return
    cn = seen()["cn"]
    before = watcher.worn(cn)
    log("Godtest wears %r" % before)
    told = {struct.unpack_from("<H", p)[0] for sub, p in watcher.ext if sub == ac.EXT_SV_WORN}
    check(cn in told and len(told) <= 2, "only players' gear is sent (Godtest and ourselves), not NPCs' (told %r)" % told)

    g.say("/create armor10q1")
    both(lambda: g.citem is not None)
    plate = g.citem[0] if g.citem else None
    g.swap(4)  # WN_BODY
    check(plate and both(lambda: watcher.worn(cn).get(4) == plate), "sees the breastplate go on (sprite %r, worn %r)" % (plate, watcher.worn(cn)))
    n = len(watcher.ext)
    both(lambda: False, 1.0)
    check(not [1 for sub, _ in watcher.ext[n:] if sub == ac.EXT_SV_WORN], "nothing is sent while the gear stays the same")
    g.swap(4)
    check(both(lambda: watcher.worn(cn) == before), "sees it come off again (worn %r)" % watcher.worn(cn))
    logout(g)
    logout(watcher)


def earrings():
    """Earrings took the place of capes (src/earrings.c, docs/earrings.md): a
    worn cape in a save of before is a pair of earrings at the next login."""
    EARRINGS, SPRITE, V_ARMOR = 2, 10335, 7  # server.h, earrings.h
    armor = lambda: g.totals.get(V_ARMOR, 0)  # with gear; values has only what was bought
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    if g.citem:  # worn_items() leaves its breastplate on the cursor
        g.swap(free_slot(g))
        g.pump(0.5)
    check(g.values.get(13) and not g.values.get(14), "Hand to Hand is no skill of players (Dagger %r, Hand to Hand %r)" % (g.values.get(13), g.values.get(14)))  # V_DAGGER, V_HAND
    if EARRINGS in g.items:  # those he started with: bound to him, so into the backpack
        g.swap(EARRINGS)
        g.wait_for(lambda: g.citem is not None, 5)
        g.swap(free_slot(g))
        g.wait_for(lambda: g.citem is None and EARRINGS not in g.items, 5)
    g.pump(0.5)  # the new totals
    bare = armor()
    g.say("/create copper_earrings")
    g.wait_for(lambda: g.citem is not None, 5)
    g.swap(EARRINGS)
    check(g.wait_for(lambda: g.items.get(EARRINGS, (0,))[0] == SPRITE and armor() > bare, 5), "earrings go where the cloak was (%r, armor %r to %r)" % (g.items.get(EARRINGS), bare, armor()))
    worn = armor()
    logout(g)

    if os.environ.get("SMOKE_DB_CMD"):
        end = time.time() + 20
        while db_value("select current_area from chars where name='Godtest'") != "0" and time.time() < end:
            time.sleep(0.5)
        data = bytes.fromhex(db_value("select hex(item) from chars where name='Godtest'"))
        if data[:4] == struct.pack("<I", 0x84736251):  # compressed by the server
            data = zlib.decompressobj().decompress(data[12:])
        size, new, old = 252, (b"Earrings", b"A pair of copper earrings."), (b"Cape", b"A blue cape.")  # SAVE_ITEM_SIZE
        item = next((data[n:n + size] for n in range(0, len(data), size) if data[n + 8:n + 17] == new[0] + b"\0"), b"")
        sprites = [struct.pack("<i", n) for n in (SPRITE, 50125)]
        check(item.count(sprites[0]) == 1 and item[48:].startswith(new[1] + b"\0"), "the save has the earrings")
        if item:
            cape = item[:8] + old[0].ljust(40, b"\0") + old[1].ljust(80, b"\0") + item[128:].replace(*sprites)
            data = data.replace(item, cape)
            z = zlib.compressobj(1)
            packed = z.compress(data) + z.flush(zlib.Z_SYNC_FLUSH)
            blob = struct.pack("<III", 0x84736251, len(data), len(packed)) + packed
            db_value("update chars set save_version=4, item=X'%s' where name='Godtest'" % blob.hex())

    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    check(g.items.get(EARRINGS, (0,))[0] == SPRITE and armor() == worn, "the cape of an old save is a worn pair of earrings, with its armor (%r, armor %r)" % (g.items.get(EARRINGS), armor()))
    n = len(g.text)
    g.look_inv(EARRINGS)
    check(g.wait_for(lambda: any("A pair of copper earrings." in t for t in g.text[n:]), 5), "and is called that (%r)" % g.text[n:])
    g.swap(EARRINGS)
    g.wait_for(lambda: g.citem is not None, 5)
    check(EARRINGS not in g.items and drop_beside(g), "they come off again")  # not the bin: recovery() counts what is in it
    logout(g)


def old_mission(name, points, level, total, left):
    """Give a logged-out character the save of a 3.5 server: a Second Lieutenant's
    military record with a running mission (save version 1, src/save.c)."""
    rank_id, military_id = 0x81000029, 0x81000047  # DRD_RANK_PPD, DRD_MILITARY_PPD
    blob = bytes.fromhex(db_value("select hex(ppd) from chars where name='%s'" % name))
    data = zlib.decompressobj().decompress(blob[12:]) if blob else b""
    keep, pos = b"", 0
    while pos < len(data):
        ID, size = struct.unpack_from("<II", data, pos)
        if ID not in (rank_id, military_id):
            keep += data[pos:pos + 8 + size]
        pos += 8 + size
    missions = [1, left, level, 10, total * level] * 7  # type, still to slay, level, points, exp
    military = struct.pack("<43i", 2, points, 0, 0, *missions, 4, 1, 0, 0)
    data = keep + struct.pack("<III", rank_id, 4, 5) + struct.pack("<II", military_id, len(military)) + military
    z = zlib.compressobj(1)
    packed = z.compress(data) + z.flush(zlib.Z_SYNC_FLUSH)
    blob = struct.pack("<III", 0x84736251, len(data), len(packed)) + packed
    db_value("update chars set save_version=1, ppd=X'%s' where name='%s'" % (blob.hex(), name))


def class_picks():
    """The class picks (src/classpick.c, docs/classes.md), which are off
    unless switched on: a new warrior chooses, fights with Charge and
    Whirlwind, changes one at the trainer, plants a standard; a new mage casts
    Frostbolt; an old character keeps everything; and with the switch off
    again nothing is lost."""
    V_WARCRY, V_WHIRLWIND, V_CHARGE, V_BANNER, V_FREEZE, V_FIRE = 20, 41, 42, 43, 29, 32

    def enter(name):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        return c

    def leave(c):
        """From a blue square, for elsewhere he stays in the world for a while and the next login finds him as he was."""
        c.say("/goto 126 179 1")
        c.pump(1.0)
        check("blue square" not in str(logout(c)) and not any("not on a blue square" in x for x in c.text[-3:]), "leaves from a blue square")

    def state(c):
        """(flags, {skill: raised if chosen else None}) from the latest EXT_SV_CLASS 1"""
        got = [p for sub, p in c.ext if sub == ac.EXT_SV_CLASS and p[0] == 1]
        if not got: return None
        p = got[-1]
        return p[1], {p[6 + 6 * n]: p[9 + 6 * n] if p[8 + 6 * n] else None for n in range(p[5])}

    def seen(c, what):
        """[(character, value, ticks, number)] of the EXT_SV_CLASS 3 about this"""
        return [struct.unpack_from("<HBHI", p, 2) for sub, p in c.ext if sub == ac.EXT_SV_CLASS and p[0] == 3 and p[1] == what]

    def hears(c, what, timeout=5):
        return c.wait_for(lambda: any(what in t for t in c.text), timeout)

    def sees(c, what, timeout=10):
        """Every message may come a moment after the one before it, so nothing is looked at only once."""
        return c.wait_for(lambda: bool(what()), timeout)

    def number(c, name):
        c.wait_for(lambda: c.find_character(name), 10)
        return (c.find_character(name) or {"cn": 0})["cn"]

    def ask(c, words, answer, what):
        c.text.clear()
        c.say(words)
        return check(hears(c, answer), "%s (%r)" % (what, c.text[-3:]))

    def bears(c, cn=None):
        return [x for x in c.characters() if x["name"] == "Baby Bear" and x["health"] and cn in (None, x["cn"])]

    def beside(c, x):
        c.say("/goto %d %d" % (x["x"], x["y"]))
        c.pump(0.5)

    def bear(c, unhurt=True, limit=60):
        """Goes beside a Baby Bear, one that isn't hurt yet; its number."""
        good = [x for x in bears(c) if x["health"] == 100 or not unhurt]
        if not good:
            c.say("/goto %d %d 1" % FIELD)
            c.wait_for(lambda: c.login_done and (c.x, c.y) == FIELD, 30)
            quiet(c, "on", "hits")
            cn = call(c, "south_wood_baby_bear", FIELD[0] + 2, FIELD[1])
            c.wait_for(lambda: bears(c, cn), 10)
            good = bears(c, cn)
        if good: beside(c, good[0])
        return good[0]["cn"] if good else None

    def again(c, act, done, limit=60, each=2.5):
        """Bears walk about and trees stand in the way, so one try proves nothing: acts until it is done or the time is up."""
        end = time.time() + limit
        while time.time() < end:
            act()
            if c.wait_for(done, each): return True
        return False

    def hurts(c, words, skill, mark, cn, what):
        """Does it hurt character cn? Typed first, which goes to whoever is nearest, then aimed at cn, from beside him.
        He may also strike back at the bear by himself, so what the skill leaves on it (mark, EXT_SV_CLASS 3) has to come too.
        If that blow kills it first, the next bear is the one; returns which it was."""
        said = []
        def left(): return next((x["health"] for x in bears(c, cn)), 0)
        def act():
            if not said:
                said.append(words)
                return c.say(words)
            nonlocal cn
            if not bears(c, cn): cn = bear(c, limit=20) or cn
            for x in bears(c, cn): beside(c, x)
            c.send_ext(ac.EXT_CL_CLASS, struct.pack("<BBH", 4, skill, cn))
        check(again(c, act, lambda: left() < 100 and [1 for s in seen(c, mark) if s[0] == cn]), "%s (health %s, %r)" % (what, left(), c.text[-3:]))
        return cn

    g = enter("Godtest")
    check(state(g) is None, "no word about class picks while they are off")
    g.say("/goto 132 172 3")
    g.wait_for(lambda: g.login_done and (g.x, g.y) == (132, 172), 30)
    g.pump(1.0)
    ask(g, "/classpicks on", "Class picks are on in area 3", "a god switches the class picks on in Aston")  # each area has its own switch; AS35_CLASS_PICKS sets them all
    g.say("/goto 126 179 1")
    g.wait_for(lambda: g.login_done and (g.x, g.y) == (126, 179), 30)
    g.pump(1.0)
    ask(g, "/classpicks on", "Class picks are on in area 1", "and in Cameron")
    before = dict(g.values)
    logout(g)
    g = enter("Godtest")
    check(sees(g, lambda: state(g) and state(g)[0] == 3 and None not in state(g)[1].values()), "an old character keeps every skill of the class (%r)" % (state(g),))
    check(sees(g, lambda: all(g.values.get(v) == before.get(v) for v in range(41))), "with the same values")
    logout(g)

    p = enter("Picktest")
    check(hears(p, "Thou mayest choose a warrior skill: Warcry, Whirlwind, Charge, Battle Standard"), "a new warrior is asked to choose (%r)" % p.text[-3:])
    check(sees(p, lambda: state(p) == (1, {V_WARCRY: None, V_WHIRLWIND: None, V_CHARGE: None, V_BANNER: None}) and not p.values.get(V_WARCRY)), "and knows none of the four (%r)" % (state(p),))
    ask(p, "/class pick charge", "Thou hast learned Charge", "picks Charge")
    p.send_ext(ac.EXT_CL_CLASS, bytes([2, V_WHIRLWIND]))
    check(hears(p, "The second choice comes at level 10"), "not a second one yet (%r)" % p.text[-3:])
    p.say("/exp 30000")
    check(hears(p, "Thou mayest choose a warrior skill: Warcry, Whirlwind, Battle Standard"), "level 10 brings the second choice (%r)" % p.text[-3:])
    ask(p, "/class pick whirlwind", "Thou hast learned Whirlwind", "picks Whirlwind")
    ask(p, "/class raise charge 9", "Charge is 10 now", "raises Charge")
    p.send(struct.pack("<BH", ac.CL_RAISE, V_WARCRY))
    p.pump(1.0)
    check(sees(p, lambda: p.values.get(V_CHARGE) == 10) and not p.values.get(V_WARCRY), "a skill not chosen can't be raised")

    cn = bear(p)
    if check(cn, "goes to a Baby Bear"):
        p.ext.clear()
        cn = hurts(p, "/charge", V_CHARGE, 1, cn, "Charge hits it")
        check(sees(p, lambda: [1 for sub, d in p.ext if sub == ac.EXT_SV_CLASS and d[0] == 2 and struct.unpack_from("<H", d, 2)[0] > 0]), "and has to wait before the next one")
        me = number(p, "Picktest")
        check(sees(p, lambda: [1 for s in seen(p, V_CHARGE) if s[0] == me and s[2] > 0 and s[3] == cn]), "clients are told of the charge (%r)" % seen(p, V_CHARGE))
        check(sees(p, lambda: [1 for s in seen(p, 1) if s[0] == cn and s[2] > 0]), "and that the bear can't be stunned again yet (%r)" % seen(p, 1))
    me = number(p, "Picktest")
    p.ext.clear()
    turns = lambda: [s[1] for s in seen(p, V_WHIRLWIND) if s[0] == me]
    acts = []
    def spun():
        acts.append((p.find_character("Picktest") or {}).get("action"))
        return len(turns()) >= 2 and 6 in acts
    again(p, lambda: p.say("/whirlwind"), spun)
    check(turns()[:2] == [2, 1], "Whirlwind spins, and clients are told of both turns (%r)" % turns())
    check(6 in acts, "which older clients see as a blow (%r)" % sorted(set(acts), key=str))

    p.say("/goto 132 172 3")
    p.wait_for(lambda: p.login_done and (p.x, p.y) == (132, 172), 30)
    p.pump(1.0)
    p.wait_for(lambda: p.combat() == 0, 15)  # Maren wants him calm
    ask(p, "change charge to fireball", "not a skill thy class can choose", "Maren refuses a mage's skill")
    exp = p.values.get(V_CHARGE)
    ask(p, "change charge to battle standard", "forgotten Charge and learned Battle Standard", "Maren changes Charge")
    check(p.wait_for(lambda: p.values.get(V_CHARGE) == 0 and p.values.get(V_BANNER) == exp, 5), "the experience goes along (Standard %s)" % p.values.get(V_BANNER))
    p.say("/classpicks off")
    p.say("/goto 126 179 1")
    p.wait_for(lambda: p.login_done and (p.x, p.y) == (126, 179), 30)
    p.pump(1.0)
    if check(bear(p, unhurt=False), "goes to the bears again"):
        p.ext.clear()
        check(again(p, lambda: p.say("/standard"), lambda: p.find_character("Battle Standard")), "plants a standard (%r)" % p.text[-3:])
        check(p.wait_for(lambda: [1 for sub, d in p.ext if sub == ac.EXT_SV_CLASS and d[0] == 2 and d[1] > 0], 10), "and is stronger beside it")
        it = number(p, "Battle Standard")
        check(it and sees(p, lambda: [1 for s in seen(p, V_BANNER) if s[0] == it and s[1] == 3 and s[3] == 1]), "clients are told how far it reaches and that it helps him (%r)" % seen(p, V_BANNER)[-2:])
    leave(p)
    p = enter("Picktest")
    check(sees(p, lambda: state(p) == (1, {V_WARCRY: None, V_WHIRLWIND: 1, V_CHARGE: None, V_BANNER: exp})), "the choice survives a new login (%r)" % (state(p),))
    leave(p)

    m = enter("Bolttest")
    check(hears(m, "Thou mayest choose a mage skill: Lightning, Fire, Freeze, Heal"), "a new mage is asked to choose (%r)" % m.text[-3:])
    ask(m, "/class pick freeze", "Thou hast learned Freeze", "picks Freeze")
    check(sees(m, lambda: m.values.get(44) == 1), "and has Pulse as well, a basic skill like Bless (%r)" % m.values.get(44))
    m.say("/setskill Bolttest Freeze 60")
    m.say("/setskill Bolttest Mana 60")  # for more than one bolt
    m.say("/immortal")
    cn = bear(m)
    if check(cn, "goes to a Baby Bear"):
        m.ext.clear()
        cn = hurts(m, "/frostbolt", V_FREEZE, 2, cn, "a Frostbolt hits it")
        check(sees(m, lambda: {s[3] > 0 for s in seen(m, V_FREEZE)} == {False, True}), "clients are told which effect is a Frostbolt (%r)" % seen(m, V_FREEZE))
        check(sees(m, lambda: [1 for s in seen(m, 2) if s[0] == cn and s[1] == 1]), "and that it slows (%r)" % seen(m, 2))
    leave(m)

    p = enter("Picktest")
    ask(p, "/classpicks off", "Class picks are off in area 1", "switched off again")
    leave(p)
    p = enter("Picktest")
    check(sees(p, lambda: p.values.get(V_WARCRY) == 1) and state(p) is None and not p.values.get(V_WHIRLWIND) and not p.values.get(V_BANNER), "with the switch off the warrior is one of 3.5: Warcry %s, Whirlwind %s, Standard %s" % tuple(p.values.get(v) for v in (V_WARCRY, V_WHIRLWIND, V_BANNER)))
    leave(p)


def demons_at(c, x, y, size=3, level=None, sprite=None):
    """The living demons this near to a pentagram, by character number."""
    return {d["cn"]: d for d in c.characters() if d["name"] in ("Demon", "Hell Demon") and d["health"] and max(abs(d["x"] - x), abs(d["y"] - y)) <= size
            and level in (None, d["level"]) and sprite in (None, d["sprite"])}


def pentagram_at(area, name, x, y):
    """The pentagram nearest to a tile, from the area's map file."""
    fields = (Path(__file__).parent / ("../../zones/%d/%s" % (area, name))).read_text(encoding="latin-1").split('field="')[1:]
    found = [tuple(map(int, re.match(r"(\d+),(\d+)", f).groups())) for f in fields if re.search(r"it=pentlvl\d", f)]
    return min(found, key=lambda at: max(abs(at[0] - x), abs(at[1] - y)))


FIELD = (113, 64)  # open ground in the woods of Cameron, 14 tiles wide: a fight here has nothing in its way
HALL = (227, 99)  # the same in the earth pentagrams, 12 tiles wide
FIRE_HALL = (119, 94)  # and in those of fire, 11 tiles wide


def quiet(c, *orders):
    """What a test god may do on a test server (src/quiet.h, docs/quiet.md): "on" sends every monster of the area away until "off",
    so nobody is there but whom the test calls. Returns the last answer."""
    answer = None
    for order in orders:
        told = len(c.text)
        c.say("/quiet " + order)
        said = lambda: next((t for t in c.text[told:] if t.startswith("Quiet: ")), None)
        c.wait_for(said, 15)
        answer = said()
        require(answer and "no room" not in answer and "there is no" not in answer, "/quiet %s (%r)" % (order, answer))
    return answer


def call(c, template, x, y):
    """A monster of this area on this tile; its character number."""
    return int(re.search(r"number (\d+)", quiet(c, "call %s %d %d" % (template, x, y))).group(1))


def quiet_area(area, *orders):
    """The same for an area in which the players of a test are no gods, or aren't yet: Godtest goes there, says it and leaves."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    x, y = {1: (126, 179), 3: (170, 181)}[area]
    g.say("/goto %d %d %d" % (x, y, area))
    g.wait_for(lambda: g.login_done and abs(g.x - x) + abs(g.y - y) <= 2, 30)
    quiet(g, *orders)
    g.say("/goto 126 179 1")
    g.wait_for(lambda: g.login_done and abs(g.x - 126) + abs(g.y - 179) <= 2, 30)
    logout(g)


def quiet_village():
    """Cameron without monsters for the rest of this group: who needs one calls it."""
    quiet_area(1, "on")


def invisible(c, on):
    """A god is seen by nobody, or by everybody again; the command itself only turns it over."""
    for _ in range(2):
        told = len(c.text)
        c.say("/invisible")
        c.wait_for(lambda: any("Invisible is" in t for t in c.text[told:]), 5)
        if any("Invisible is " + ("on" if on else "off") in t for t in c.text[told:]):
            return True
    return False


def call_group(c, x, y, group, level, size, wait=None, beside=None):
    """A god beside the pentagram at (x, y) touches it, and it calls this group of the table in src/demonkind.c, so many demons of
    this level (0: as rolled), in place of the one that is there ("/pents group"). He had better be invisible: a demon that hits him
    on the way makes him hit back instead. wait: how to wait for a condition, for more than one client. Only those the server names
    are returned, by character number: others may stand there or come by. beside: (x, y, area) of the floor beside it, where he goes
    again if somebody stood in his way."""
    came = lambda: [t for t in c.text[told:] if "The pentagram calls the group" in t]
    wait = wait or c.wait_for
    c.say("/pents group %d %d" % (group, level))
    for _ in range(3):
        told = len(c.text)
        c.use(x, y)
        if wait(came, 6):
            break
        log("nothing came at (%d, %d), he stands at (%s, %s)" % (x, y, c.x, c.y))
        if beside:
            c.say("/goto %d %d %d" % beside)
            wait(lambda: False, 1)
    numbers = {int(n) for n in re.findall(r"\d+", came()[-1].split(":")[-1])} if came() else set()
    group = lambda: {cn: d for cn, d in demons_at(c, x, y, 40, level or None).items() if cn in numbers}
    wait(lambda: len(group()) >= size, 5)  # their names come one after the other
    c.say("/pents group 0")
    return group()


def missions():
    """The governor's missions (src/military.c, src/mission.c): one from a 3.5
    save goes on and is ended early for its share, then a new one is taken by
    typing it, gains a demon in the pentagram area and is ended early too."""
    if not os.environ.get("SMOKE_DB_CMD"):
        return
    # the same work by two ranks (docs/missions.md): with next to no points a demon pays its level, rank 10 by its rank
    old_mission("Godtest", points=1, level=40, total=150, left=120)
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)

    def goto(x, y, area):
        g.say("/goto %d %d %d" % (x, y, area))
        g.wait_for(lambda: abs(g.x - x) + abs(g.y - y) <= 4 and g.login_done, 30)
        g.pump(1.0)

    def hears(what, timeout=10):
        return g.wait_for(lambda: any(what in t for t in g.text), timeout)

    def ask(words, answer):
        g.text.clear()
        g.say(words)
        return check(hears(answer), "governor, '%s': '%s' (got %r)" % (words, answer, g.text[-3:]))

    goto(169, 174, 3)
    require(g.find_character("Governor") is not None, "sees the governor of Aston (at %s)" % ((g.x, g.y),))
    ask("end", "30 of 150 demons slain: that is 1200 experience and 2 military points")
    goto(126, 179, 1)
    logout(g)
    end = time.time() + 20
    while db_value("select current_area from chars where name='Godtest'") != "0" and time.time() < end:  # his save would overwrite it
        time.sleep(0.5)
    old_mission("Godtest", points=1000, level=40, total=150, left=120)
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    goto(169, 174, 3)
    ask("hear", "slay 150 level 40 demons in the Pentagram Quest. You have slain 30, 120 to go")
    exp = g.exp
    ask("end", "30 of 150 demons slain: that is 15187 experience and 2 military points")
    check(hears("promoted to Second Lieutenant"), "points from the old save give the rank they are worth")
    check(g.wait_for(lambda: g.exp == exp + 15187, 5), "the share is paid (exp %s -> %s)" % (exp, g.exp))
    ask("end", "you did not take any")

    ask("mission", "a level 40 demon at your rank, and 13 military points for a hundred")
    ask("level 102", "I can only send you against demons from level")
    ask("75", "I don't have a mission for 75 demons")
    ask("50 level 20", "slay 50 level 20 demons in the Pentagram Quest. You have slain 0, 50 to go")
    ask("mission", "You already have a mission")

    def group_of_three():
        """Three small level 20 demons called by one pentagram (src/demonkind.h) count as one, when the last of them dies."""
        demons = lambda: [c for c in g.characters() if c["name"] == "Demon" and c["health"]]
        for x, y in ((175, 69), (132, 77), (132, 113)) * 2:  # no other pentagram within 7 tiles, and whoever walks by has gone the second time
            goto(x, y, 4)
            quiet(g, "on", "hold", "hits")
            g.send_ext(ac.EXT_CL_KINDS, b"\x01")
            g.pump(0.3)
            group = call_group(g, x, y, 1, 20, 3)
            others = set(demons_at(g, x, y)) - set(group)
            log("pentagram at %d,%d: %d demons of level 20, %d others" % (x, y, len(group), len(others)))
            if len(group) != 3 or others or [c for c in group.values() if c["sprite"] != 700]:
                continue
            place = {c["cn"]: (c["x"], c["y"]) for c in demons() if c["cn"] in group}

            def alive():
                """Those of the three in view. The next demon to appear may get a dead one's number: it stands elsewhere."""
                for c in demons():
                    if c["cn"] in place:
                        px, py = place[c["cn"]]
                        if max(abs(c["x"] - px), abs(c["y"] - py)) > 2:
                            del place[c["cn"]]
                        else:
                            place[c["cn"]] = (c["x"], c["y"])
                return sorted(set(place) & {c["cn"] for c in demons()})

            end = time.time() + 90
            gone = 0
            while not counted() and time.time() < end and gone < 15:
                cn = (alive() or [0])[0]
                gone = 0 if cn else gone + 1
                if cn:
                    g.attack(cn)
                    g.wait_for(lambda: counted() or cn not in alive(), 15)
                else:
                    g.pump(0.2)  # none in view
            g.wait_for(lambda: not alive(), 3)  # the last one takes a moment to fall
            left = alive()
            check(counted() and not left and not any("48 to go" in t for t in g.text), "three small demons of one pentagram count as one, with the last of them (still alive then: %r)" % left)
            return
        check(False, "a pentagram calls the three small level 20 demons it is told to")

    # one level 20 demon (the level fits a character of 10 to 30) in Earth Pents; whatever else comes along is slain too
    g.say("/immortal")
    g.text.clear()
    counted = lambda: any("Mission kill, 49 to go" in t for t in g.text)
    g.say("/invisible")  # or demons come running, and those he hits back at count as well
    check(hears("Invisible is on"), "Godtest is invisible")
    group_of_three()
    g.say("/invisible")
    check(hears("Invisible is off"), "and visible again")
    end = time.time() + 240
    while not counted() and time.time() < end:
        for x, y in ((153, 70), (174, 70), (142, 77), (131, 78), (188, 81), (163, 82), (170, 83), (183, 90)):
            goto(x, y, 4)
            near = [c for c in g.characters() if c["name"] == "Demon" and max(abs(c["x"] - g.x), abs(c["y"] - g.y)) <= 8]
            near.sort(key=lambda c: c["level"] != 20)
            if near:
                cn = near[0]["cn"]
                g.attack(cn)
                g.wait_for(lambda: counted() or not [c for c in g.characters() if c["cn"] == cn and c["health"]], 40)
                g.pump(0.5)
            if counted() or time.time() > end:
                break
    check(counted(), "a level 20 demon counts for the mission (got %r)" % g.text[-5:])
    quiet(g, "off")
    g.say("/immortal")

    goto(169, 174, 3)
    ask("progress", "You have slain 1, 49 to go")
    ask("failed", "1 of 50 demons slain: that is 506 experience and 0 military points")
    ask("100 level 20", "slay 100 level 20 demons in the Pentagram Quest. You have slain 0, 100 to go")
    ask("end", "You haven't slain a single one of them")

    # silver counts only when it comes out of a wall of that part of the Mine; 1 wall in 15 has any, so not every run finds some
    ask("silver", "I need silver, Godtest, dug by yourself in the level")
    ask("level 90", "You can dig in these parts of the Mine for me")
    ask("75 silver level 20", "I don't have a mission for 75 units of silver")
    ask("300 silver level 20", "dig 300 units of silver in the level 20 part of the Mine. You have dug 0, 300 to go")
    goto(234, 202, 12)
    g.say("/immortal")
    g.text.clear()
    found = lambda: any("You found" in t and "Silver" in t for t in g.text)

    def put_down():  # what came out of a wall is on the cursor and stops the digging; destroying it would fill the recovery list
        free = [(abs(x - g.x) + abs(y - g.y), x, y) for x in range(g.x - 4, g.x + 5) for y in range(g.y - 4, g.y + 5)
                if (g.tile(x, y) or {}).get("gsprite") and not g.tile(x, y)["isprite"] and not g.tile(x, y)["cn"] and (x, y) != (g.x, g.y)]
        for _, x, y in sorted(free)[:8]:
            g.drop(x, y)
            if g.wait_for(lambda: g.citem is None, 3):
                return True
        return g.citem is None

    opened, end = 0, time.time() + 150
    while not found() and time.time() < end:
        if g.citem is not None and not put_down():  # gold
            break
        golem = g.find_character("Silver Golem")
        if golem:
            g.attack(golem["cn"])
            g.pump(1.0)
            continue
        walls = [(abs(x - g.x) + abs(y - g.y), x, y) for x in range(g.x - 8, g.x + 9) for y in range(g.y - 8, g.y + 9)
                 if (g.tile(x, y) or {}).get("isprite") in range(15070, 15094)]
        if not walls:
            break
        _, x, y = min(walls)
        g.use(x, y)
        if g.wait_for(lambda: found() or not g.tile(x, y) or not g.tile(x, y)["isprite"], 6):
            opened += 1
    g.pump(0.5)
    check(opened > 2 or found(), "walls of the Mine can be dug away (%d)" % opened)
    dug = [int(t.split("Mission silver: ")[1].split()[0]) for t in g.text if "Mission silver: " in t]
    if found():
        check(dug and 6 <= dug[0] <= 18, "silver from the wall counts for the mission (got %r)" % g.text[-5:])
    else:
        log("no silver in %d walls, counting it was not tried" % opened)
    check(put_down(), "the hand is empty again (holds %r)" % (g.citem,))
    g.say("/immortal")
    goto(169, 174, 3)
    if dug:
        ask("end", "%d of 300 units of silver dug: that is %d experience and 0 military points" % (dug[0], (dug[0] * 50625 + 225) // 300))  # 75 hundredths are left of the demons' pay
    else:
        ask("end", "You haven't dug any of it")

    # the same by the choices of the dialogue window alone (docs/dialogue.md): every word he marks fits
    gov = g.find_character("Governor")["cn"]
    g.subscribe_dialog()
    check(g.wait_for(lambda: g.marker(gov) == 5, 5), "the governor's marker without a mission (%d)" % g.marker(gov))
    page = g.open_dialog(gov)

    def pick(word, text, *choices):
        nonlocal page
        page = page and page["kind"] == "page" and g.choose(page, word)
        labels = [c["label"] for c in page["choices"]] if page and page["kind"] == "page" else []
        check(labels == list(choices) and text in page["text"], "governor's window, '%s': %s (got %r)" % (word, ", ".join(choices), page))

    if check(page and page["kind"] == "page" and [c["label"] for c in page["choices"]] == ["Mission", "Farewell."], "the governor has a window (%r)" % page):
        pick("Mission", "8 military points for a hundred" if not dug else "8 military points for 300", *(["How many", "Level", "Silver"] if not dug else ["How much", "Level", "Demons"]), "Farewell.")
        if dug:
            pick("Demons", "8 military points for a hundred", "How many", "Level", "Silver", "Farewell.")
        pick("Level", "demons from level 20 to 40", "Very easy", "Normal", "Hard", "Insane")
        pick("Hard", "for a level 30 demon", "How many", "Level", "Silver", "Farewell.")
        pick("How many", "How many level 30 demons", "50", "100", "200", "400")
        pick("200", "slay 200 level 30 demons", "End", "Farewell.")
        check(g.wait_for(lambda: g.marker(gov) == 3, 5), "his marker says a mission runs (%d)" % g.marker(gov))
        pick("End", "slain a single one", "Mission", "Farewell.")
        pick("Mission", "10 military points for a hundred", "How many", "Level", "Silver", "Farewell.")
        pick("Silver", "dug by yourself in the level 20 part", "How much", "Level", "Demons", "Farewell.")
        pick("Level", "parts of the Mine", "Level 20", "Level 30", "Level 40", "Farewell.")
        pick("Level 40", "level 40 part of the Mine", "How much", "Level", "Demons", "Farewell.")
        pick("How much", "from the level 40 part", "300", "600", "1200", "2400")
        pick("1200", "dig 1200 units of silver", "End", "Farewell.")
        pick("End", "dug any of it", "Mission", "Farewell.")
        page = g.choose(page, "Farewell")
        check(page and page["kind"] == "close", "farewell closes it")

    # not to Maren: Carlos next to her would put a key in his hand
    goto(126, 179, 1)
    check(g.citem is None, "nothing is in his hand (%r)" % (g.citem,))
    logout(g)


def regeneration():
    """Regeneration out of combat (src/regen.h): hp come back while walking,
    but not while a wolf is after us; EXT_SV_COMBAT says which it is."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)

    def pace(seconds, home):
        """Walk to and fro without a rest, to another side if the way is blocked; returns the hp at the start and the end, and the steps.
        Each order waits until the last walk has ended: run.sh fails on orders that had to wait for a step."""
        hp, steps, at, end, order = g.hp, 0, (g.x, g.y), time.time() + seconds, 0
        sides = ((2, 0), (0, 0), (-2, 0), (0, 0), (0, 2), (0, 0), (0, -2), (0, 0))
        while time.time() < end:
            dx, dy = sides[order % len(sides)]
            goal, moved, order = (home[0] + dx, home[1] + dy), time.time(), order + 1
            if at == goal: continue
            g.move(*goal)
            while at != goal and time.time() < moved + 1.6:  # no step for so long: something is in the way
                g.pump(0.05)
                if (g.x, g.y) != at:
                    steps, at, moved = steps + 1, (g.x, g.y), time.time()
            g.pump(0.15)
        return hp, g.hp, steps

    g.say("/setskill Godtest Hitpoints 200")  # raises the maximum only: now there is something to regenerate
    home = (g.x, g.y)
    check(g.wait_for(lambda: g.combat() == 0, 10), "out of combat a few seconds after logging in")
    hp, after, steps = pace(5, home)
    check(steps >= 6 and after >= hp + 5, "regenerates while walking (hp %s -> %s in 5 s and %d steps)" % (hp, after, steps))

    g.say("/immortal")
    g.pump(0.3)
    # Godtest hits back by itself and may kill the wolf, which rightly ends the fight: then the next wolf gets its turn
    for _ in range(5):
        g.say("/goto %d %d" % FIELD)
        g.wait_for(lambda: (g.x, g.y) == FIELD, 10)
        quiet(g, "on")
        call(g, "south_wood_wolf", FIELD[0] + 2, FIELD[1])
        g.pump(1.0)
        home = (g.x, g.y)
        if not check(g.wait_for(lambda: g.combat() == 1, 10), "a wolf comes: in combat"): break
        g.pump(0.3)
        n = len(g.ext)
        hp, after, steps = pace(12, home)
        if g.combat() == 1 and not [1 for sub, _ in g.ext[n:] if sub == ac.EXT_SV_COMBAT]: break
        log("the fight ended before the 12 s were over")
        g.say("/goto 126 179")  # run.sh leaves out the walks before this jump: whoever is hit hits back, and the next walk waits
        g.pump(0.5)
    check(steps >= 3 and after <= hp and g.combat() == 1, "walks and doesn't regenerate while it is after us (hp %s -> %s in 12 s and %d steps)" % (hp, after, steps))

    g.say("/goto 126 179")
    left = time.time()  # in combat until now (last check); how long it lasts depends on when the wolf last hit
    check(g.wait_for(lambda: g.combat() == 0, 8), "out of combat again after getting away (%.1f s)" % (time.time() - left))
    hp = g.hp
    check(g.wait_for(lambda: g.hp > hp, 3), "and regenerating (hp %s -> %s)" % (hp, g.hp))
    g.say("/immortal")
    g.pump(0.3)
    logout(g)


def looting(g):
    """Area looting, auto looting and trash (src/looting.c) on Baby Bears,
    which carry a small tooth: trash if one says so."""
    def switches(flags):
        g.ext.clear()
        g.loot(0, bytes([flags]))
        return g.wait_for(lambda: g.loot_answers(0) == [bytes([flags, ac.LOOT_ALL])], 5)

    def fight(cn):
        """Attacks until it is gone, returns where it was last. It takes as
        long as it takes: only when nobody around loses life for 30 seconds
        (or after 5 minutes) it returns None."""
        at, life = None, None
        start = changed = ordered = time.time()
        g.attack(cn)
        while True:
            now = [c for c in g.characters() if c["cn"] == cn]
            if not now:
                return at
            at = (now[0]["x"], now[0]["y"])
            around = sorted((c["cn"], c["health"]) for c in near((now[0]["name"],), 8))
            if around != life:
                life, changed = around, time.time()
            if time.time() - changed > 30 or time.time() - start > 300:
                print("    no end to the fight with %d at %s after %d s: he is at %s with %s hp, around him (number, life in %%) %r" % (cn, at, time.time() - start, (g.x, g.y), g.hp, around))
                return None
            if time.time() - ordered > 2:  # the server forgets the order when somebody else is in the way
                ordered = time.time()
                if ordered - changed > 10:  # no way leads there from here, or somebody keeps him busy
                    g.say("/goto %d %d" % at)
                    g.pump(0.5)
                g.attack(cn)
            g.pump(0.2)

    def near(names, tiles):
        return [c for c in g.characters() if c["name"] in names and max(abs(c["x"] - g.x), abs(c["y"] - g.y)) <= tiles]

    def bear():
        """Kills one, returns where its body lies."""
        g.say("/goto %d %d" % FIELD)
        g.wait_for(lambda: max(abs(g.x - FIELD[0]), abs(g.y - FIELD[1])) <= 2, 10)
        cn = call(g, "south_wood_baby_bear", g.x + 2, g.y)
        g.wait_for(lambda: [c for c in near(("Baby Bear",), 4) if c["cn"] == cn], 10)
        found = [c for c in near(("Baby Bear",), 4) if c["cn"] == cn]
        if not check(found, "a Baby Bear beside him (at %s)" % ((g.x, g.y),)):
            return None
        at = fight(found[0]["cn"])
        check(at, "kills it at %s" % (at,))
        # others come running, and whoever is hit fights back and lets go of the body
        for _ in range(6):
            g.pump(1.0)
            more = near(("Baby Bear", "Mama Bear", "Wolf"), 8)
            if not more:
                break
            fight(more[0]["cn"])
        return at

    def open_body(at):
        """Clicks the body, again when somebody hits him on the way and he fights back instead. It may lie a tile beside
        where its owner was last seen."""
        for _ in range(4):
            tiles = [(x, y) for y in range(at[1] - 2, at[1] + 3) for x in range(at[0] - 2, at[0] + 3) if (g.tile(x, y) or {}).get("isprite", 0) >= 100000]
            g.use(*min(tiles or [at], key=lambda t: max(abs(t[0] - at[0]), abs(t[1] - at[1]))))
            if g.wait_for(lambda: g.container, 5):
                return True
            log("no window yet: he is at %s, the body at %s, bodies %r, near him %r" % ((g.x, g.y), at, tiles, [(c["name"], c["x"], c["y"]) for c in near(("Baby Bear", "Mama Bear", "Wolf"), 8)]))
        return False

    def said(words, since):
        return any(words in t for t in g.text[since:])

    g.say("/immortal")
    g.say("/setskill Godtest Sword 60")
    g.say("/setskill Godtest Attack 60")
    g.loot(0)
    check(g.wait_for(lambda: g.loot_answers(0) == [bytes([ac.LOOT_AREA, ac.LOOT_ALL])], 5), "a new character has area looting and nothing else (%r)" % g.loot_answers(0))

    # trash stays on the body, then without the switch it is taken
    check(switches(ac.LOOT_AREA | ac.LOOT_JUNK), "the server keeps the looting switches")
    at = bear()
    if at:
        check(open_body(at), "opens the body (%r)" % g.container)
        bag, n = dict(g.items), len(g.text)
        g.loot(3)
        g.pump(1.0)
        check(g.container and not said("Tooth", n), "take all leaves the tooth on the body")
        switches(ac.LOOT_AREA)
        g.loot(3)
        check(g.wait_for(lambda: said("Tooth", n), 5), "take all takes it when it isn't trash (%r)" % g.text[n:])
        check(g.wait_for(lambda: len(g.items) > len(bag), 5), "into the backpack")

    # one item put straight into the backpack, as older clients do
    switches(ac.LOOT_JUNK | ac.LOOT_AUTO | ac.LOOT_DESTROY)
    n = len(g.text)
    bag = dict(g.items)
    if bear():
        check(g.wait_for(lambda: said("Destroyed: Tooth", n), 5), "auto looting destroys the tooth as trash (%r)" % g.text[n:])
        g.pump(0.5)
        check(g.items == bag, "and it isn't in the backpack")
    switches(ac.LOOT_JUNK | ac.LOOT_DESTROY)
    at = bear()
    if at:
        open_body(at)
        bag, n = dict(g.items), len(g.text)
        for slot in list(g.container):
            g.take_fast(slot)
        check(g.wait_for(lambda: len(g.items) > len(bag), 5) and not said("Destroyed", n), "without auto looting a tooth picked up is kept (%r)" % g.text[n:])

    # nothing to click
    switches(ac.LOOT_AUTO)
    n = len(g.text)
    bag = dict(g.items)
    if bear():
        check(g.wait_for(lambda: said("Tooth", n) and len(g.items) > len(bag), 5), "auto looting picks the tooth up (%r)" % g.text[n:])
        check(g.loot_answers(3), "and says from where (%r)" % g.loot_answers(3))
    next_body(g, near, fight, switches)
    g.say("/goto 126 179 1")  # away from the bodies, whatever became of the fight; fight_and_loot() looks for this switch in Aston
    g.wait_for(lambda: abs(g.x - 126) + abs(g.y - 179) <= 4, 10)
    switches(ac.LOOT_AUTO)
    g.say("/immortal")


def helps(helper, name):
    """Whoever only stands by must have helped his party in the last 2 minutes
    (docs/groups.md): he heals a member, which changes nothing else."""
    helper.heal(((helper.party() or {}).get(name) or {}).get("cn", 0))


def free_slot(c, need=1):
    """An empty place in the backpack, when it has so many. In a full one (what monsters leave
    varies from run to run) something it holds most of, teeth or stones, is
    dropped on the ground. What is on the cursor stays there."""
    bag = range(BACKPACK_FIRST_SLOT, 70)
    free = lambda: [s for s in bag if s not in c.items]
    empty = lambda: free()[0] if len(free()) >= need else None
    if empty() is not None:
        return empty()
    full = [s for s in bag if s in c.items]
    sprites = [c.items[s][0] for s in full]
    for slot in sorted(full, key=lambda s: (sprites.count(c.items[s][0]), s), reverse=True)[:4 + need]:
        held = c.citem
        c.swap(slot)
        c.pump(0.5)
        dropped = drop_beside(c)
        if not dropped and c.citem and c.citem != held:  # things lie all around him already
            c.junk()
            dropped = c.wait_for(lambda: c.citem is None, 3)
        c.pump(0.5)
        if held or not dropped:  # back onto the cursor, or into its place
            c.swap(slot)
            c.pump(0.5)
        if empty() is not None:
            log("the backpack of %s was full, dropped one from slot %d" % (c.name.decode(), slot))
            return empty()
    require(False, "room in the backpack of %s" % c.name.decode())


def empty_backpack(c):
    """Destroys all there is in it, for a step that needs room: gifts, teeth and stones of the steps before fill it."""
    quiet(c, "empty")
    check(c.wait_for(lambda: not c.citem and not [s for s in c.items if s >= BACKPACK_FIRST_SLOT], 5), "the backpack of %s is empty" % c.name.decode())


def drop_beside(c, others=()):
    """Drops the item on the cursor onto a free tile next to c, returns which one or None."""
    for dx, dy in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        x, y = c.x + dx, c.y + dy
        t = c.tile(x, y) or {}
        if not t.get("gsprite") or t["isprite"] or t["cn"]:
            continue
        c.drop(x, y)
        end = time.time() + 3
        while time.time() < end:
            for o in (c, *others):
                o.pump(0.03)
            if c.citem is None:
                return x, y
    return None


def binding():
    """Gear bound to an account (src/bond.c, docs/binding.md): a ring goes
    from hand to hand until Fighttest enhances it. From then on another
    player can't be given it, can't pick it up and can't wear it, while
    another character of the same account can."""
    def enter(name):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(0.5)
        return c

    god, a, alt, other = everybody = [enter(n) for n in ("Godtest", "Fighttest", "Healtest", "Othertest")]

    def until(cond, timeout=8):
        end = time.time() + timeout
        while time.time() < end:
            for c in everybody:
                if c.connected:
                    c.pump(0.03)
            if cond():
                return True
        return bool(cond())

    def said(c, words, since=0):
        return until(lambda: any(words in t for t in c.text[since:]), 5)

    def give(giver, taker, name, works=True):
        until(lambda: giver.find_character(name), 5)
        who = giver.find_character(name)
        if not who:
            return False
        giver.give(who["cn"])
        if not works:
            until(lambda: False, 3)
            return giver.citem is not None and taker.citem is None
        return until(lambda: giver.citem is None and taker.citem is not None)

    def blue(c, x, y):  # where one can log out; walks only from standing still
        until(lambda: False, 1.0)
        c.move(x, y)
        return until(lambda: (c.x, c.y) == (x, y))

    def leave(c):
        c.say("/logout")
        until(lambda: not c.connected or c.exit_reason is not None)
        c.close()
        time.sleep(1.0)

    # all in one place, whatever they did before
    for n, c in enumerate(everybody):
        god.say("/summon %s" % ("Fighttest", "Healtest", "Othertest")[n - 1] if n else "/goto 126 182 1")
        until(lambda: False, 1.0)
    for c in everybody:
        if c.citem:
            c.swap(free_slot(c))
    until(lambda: all(c.citem is None for c in everybody))

    god.say("/create plain_gold_ring")
    until(lambda: god.citem is not None)
    n = len(god.text)
    god.say("/itemmod 0 Strength 2")
    said(god, "Base Value", n)
    check(give(god, a, "Fighttest"), "an unbound ring can be given away")
    check(give(a, other, "Othertest") and give(other, a, "Fighttest"), "to another player and back")

    # the orb: the first use only tells what will happen
    ring = free_slot(a)
    a.swap(ring)
    until(lambda: a.citem is None)
    god.say("/create orb100000")
    until(lambda: god.citem is not None)
    check(give(god, a, "Fighttest"), "gets an orb")
    orb = free_slot(a)
    a.swap(orb)
    until(lambda: a.citem is None)
    a.swap(ring)
    until(lambda: a.citem is not None)
    n = len(a.text)
    a.use_inv(orb)
    check(said(a, "will bind the", n) and not any("Strength +3" in t for t in a.text[n:]), "the orb asks before it binds (%r)" % a.text[n:])
    check(give(a, other, "Othertest") and give(other, a, "Fighttest"), "having been asked binds nothing")
    n = len(a.text)
    a.use_inv(orb)
    check(said(a, "Strength +3", n) and said(a, "Bound to your account", n), "used again it enhances and binds (%r)" % a.text[n:])
    n = len(a.text)
    a.use_inv(orb)
    check(said(a, "Strength +4", n) and not any("will bind" in t for t in a.text[n:]), "the next time it doesn't ask")

    n = len(a.text)
    check(give(a, other, "Othertest", works=False) and said(a, "is bound to your account", n), "it can't be given to another player any more (%r)" % a.text[n:])
    check(give(a, alt, "Healtest") and give(alt, a, "Fighttest"), "but to one's own character and back")

    # on the ground, between them
    until(lambda: False, 1.0)
    at = drop_beside(a, (god, alt, other))
    if not check(at, "it can be dropped (from %s)" % ((a.x, a.y),)):
        return
    x, y = at
    until(lambda: False, 1.0)
    n = len(other.text)
    other.take(x, y)
    check(said(other, "is bound to another account", n) and other.citem is None, "another player can't pick it up (%r)" % other.text[n:])
    alt.take(x, y)
    check(until(lambda: alt.citem is not None), "one's own character can")
    slot = free_slot(alt)
    alt.swap(slot)
    until(lambda: alt.citem is None)
    blue(alt, 125, 178)
    leave(alt)
    alt = everybody[2] = enter("Healtest")
    n = len(alt.text)
    alt.look_inv(slot)
    check(said(alt, "Strength +4", n) and said(alt, "Bound to your account", n), "after a new login it is still bound (%r)" % alt.text[n:])

    # staff can put things right
    alt.swap(slot)
    until(lambda: alt.citem is not None)
    check(give(alt, god, "Godtest") and give(god, other, "Othertest"), "a god can hand it to another account")
    slot = free_slot(other)
    other.swap(slot)
    until(lambda: other.citem is None)
    n = len(other.text)
    other.look_inv(slot)
    check(said(other, "Bound to your account", n), "which it is bound to then (%r)" % other.text[n:])

    for c, x, y in ((god, 127, 180), (a, 127, 178), (alt, 125, 178), (other, 125, 180)):
        blue(c, x, y)
    for c in everybody:
        leave(c)


def crafts():
    """Crafts (docs/crafts.md), switched on for this area only: recipes from a
    book and a professor's price list, a masterwork sword out of silver, the
    mastery of the account, and that all of it is still there after a login."""
    SWORD, FLASH = 64 + 4, 0
    g = None

    def enter():
        c = ac.Client(HOST, "Godtest", PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        c.send_ext(ac.EXT_CL_CRAFT, b"\0\1")
        return c

    def messages(kind):
        return [m for m in (ac.parse_craft(p) for sub, p in g.ext if sub == ac.EXT_SV_CRAFT) if m["kind"] == kind]

    def state():
        return (messages("state") or [{"on": None, "here": None, "knows": set(), "mastery": None}])[-1]

    def craft(words, answer):
        """What the window sends. The answer comes as a reply message."""
        n = len(messages("reply"))
        g.send_ext(ac.EXT_CL_CRAFT, b"\1" + words.encode())
        g.wait_for(lambda: any(answer in m["text"] for m in messages("reply")[n:]), 5)
        said = [m["text"] for m in messages("reply")[n:]]
        return check(any(answer in t for t in said), "/craft %s: %r" % (words, said))

    def create(name, count=1):
        slot = None
        for _ in range(count):
            if g.citem:
                g.swap(free_slot(g))
                g.wait_for(lambda: g.citem is None, 5)
            g.say("/create " + name)
            g.wait_for(lambda: g.citem is not None, 5)
            slot = free_slot(g)
            g.swap(slot)
            g.wait_for(lambda: g.citem is None and slot in g.items, 5)
        return slot

    def bin_it(slot):
        """Into the trash bin, which refuses dear things: those stay."""
        g.swap(slot)
        g.wait_for(lambda: g.citem is not None, 2)
        g.junk()
        if not g.wait_for(lambda: g.citem is None, 2):
            g.swap(slot)
            g.wait_for(lambda: g.citem is None, 2)

    g = enter()
    bag = range(BACKPACK_FIRST_SLOT, 70)
    for slot in sorted(bag, key=lambda s: -sum(i[0] == g.items.get(s, (None,))[0] for i in g.items.values())):  # the tests before this fill his backpack: what he has most of goes
        if sum(s not in g.items for s in bag) >= 8:
            break
        if slot in g.items:
            bin_it(slot)
    had = set(g.items)
    check(g.wait_for(lambda: messages("recipes") and messages("state"), 5) and not state()["on"], "crafts are off until somebody switches them on")
    g.say("/crafts on")
    g.wait_for(lambda: state()["on"], 10)
    g.send_ext(ac.EXT_CL_CRAFT, b"\1")  # as the window does when it opens: fetches what the account knows from another character of it
    check(g.wait_for(lambda: state()["on"] and state()["here"] and any("Mining: " in t for t in g.text), 10), "crafts are on and the account's knowledge is here (%r)" % state())
    recipes = messages("recipes")[-1]["recipes"]
    check(recipes.get(SWORD, ("",))[0] == "Sword" and len(recipes) > 40 and not any("Claw" in r[0] or "Glove" in r[0] for r in recipes.values()), "%d recipes to know" % len(recipes))

    create("silver1000")
    if SWORD not in state()["knows"]:
        craft("sword 1", "dost not know")
    flowers = recipes[FLASH][2]
    check(FLASH in state()["knows"] or not any(flowers), "the flowers of a potion he doesn't know are not told (%r)" % flowers)
    g.send_ext(ac.EXT_CL_CRAFT, b"\0\3")  # the window is open
    check(g.wait_for(lambda: messages("pack"), 5) and messages("pack")[-1]["silver"] >= 1000, "the window hears what lies in the backpack (%r)" % messages("pack")[-1:])
    g.send_ext(ac.EXT_CL_CRAFT, b"\1show #%d 3" % SWORD)
    check(g.wait_for(lambda: messages("preview"), 5) and (messages("preview")[-1]["item"] or {"mods": {}})["mods"].get(8), "and what a sword would be (%r)" % messages("preview")[-1:])
    slot = create("sword1q3")
    g.swap(slot)  # study works on what the hand holds
    g.wait_for(lambda: g.citem is not None, 5)
    check(g.wait_for(lambda: messages("pack")[-1]["held"] == SWORD, 5), "it knows that the hand holds something to study")
    craft("study", "")
    check(g.wait_for(lambda: SWORD in state()["knows"], 5), "he learns the sword by studying one")
    if state()["tiers"][SWORD - 64] == 1:
        craft("sword 2", "up to tier 1")
    if g.citem:
        g.swap(free_slot(g))
        g.pump(0.5)

    before = set(g.items)
    silver = messages("pack")[-1]["silver"]
    craft("#%d 1 x2" % SWORD, "")
    check(g.wait_for(lambda: messages("pack")[-1]["silver"] == silver - 400, 5), "and that 400 silver are gone (%r)" % messages("pack")[-1])
    check(g.wait_for(lambda: len(set(g.items) - before) == 2, 5), "1000 silver make two swords of tier 1 (%r)" % sorted(set(g.items) - before))
    for s in sorted(set(g.items) - before)[:1]:
        n = len(g.text)
        g.look_inv(s)
        check(g.wait_for(lambda: any("Forged by Godtest" in t for t in g.text[n:]), 5), "signed by the smith (%r)" % g.text[n:])

    book = create("craft_book")
    g.use_inv(book)
    check(g.wait_for(lambda: FLASH in state()["knows"] and book not in g.items, 5), "a book teaches %s and is gone" % recipes[FLASH][0])
    check(g.wait_for(lambda: any(messages("recipes")[-1]["recipes"][FLASH][2]), 5), "now its flowers are told")

    me = g.find_character("Godtest")
    if me and me["level"] < 20:
        craft("mastery smith", "level 20")
        g.say("/setlevel 20")
        g.wait_for(lambda: (g.find_character("Godtest") or me)["level"] >= 20, 5)
    craft("mastery smith", "again")
    if state()["mastery"] == 0:
        craft("mastery smith", "")
    check(g.wait_for(lambda: state()["mastery"] == 2, 5), "a master smith (%r)" % state())
    craft("orb parry into immunity", "Nobody knows")
    knows = state()["knows"]

    logout(g)
    g = enter()
    check(g.wait_for(lambda: state()["here"], 10) and state()["knows"] == knows and state()["mastery"] == 2, "all of it is there after a login (%r)" % state())
    check(g.wait_for(lambda: any(m["craft"] == 2 for m in messages("sign")), 5), "his sign is over his head (%r)" % messages("sign"))
    for slot in sorted(set(g.items) - had):  # and leaves as much room as there was
        bin_it(slot)
    g.say("/crafts off")
    check(g.wait_for(lambda: not state()["on"], 5), "crafts are off again")
    logout(g)


def force_weld():
    """Brundar, the smith in Aston (src/gearsmith.c, docs/forceweld.md): moves
    a stat between two rings and unbinds the result again. An offer is
    forgotten by logging out, and doesn't hold for other items."""
    KEEP, DONOR = 30, 31  # the first two places of the backpack

    def enter():
        g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
        g.connect(timeout=30)
        g.pump(1.0)
        return g

    def ask(words):
        n = len(g.text)
        g.say(words)
        answers = lambda: [t for t in g.text[n:] if "Brundar" in t and "Greetings" not in t]
        g.wait_for(answers, 5)
        return " ".join(answers())

    def look(slot):
        n = len(g.text)
        g.look_inv(slot)
        g.wait_for(lambda: len(g.text) > n, 3)
        g.pump(0.3)
        return " ".join(g.text[n:])

    def empty_hand():  # Carlos nearby hands out a key
        if g.citem:
            stow(free_slot(g))

    def create(name):
        empty_hand()
        g.say("/create " + name)
        return g.wait_for(lambda: g.citem is not None, 5)

    def stow(slot):
        """The cursor into this slot, and what was there somewhere else."""
        had = slot in g.items
        g.swap(slot)
        if had:
            g.pump(0.5)
            g.swap(free_slot(g))
        return g.wait_for(lambda: g.citem is None, 5)

    def ring(slot, stat, plus):
        create("plain_gold_ring")
        g.say("/itemmod 0 %s %d" % (stat, plus))
        g.pump(0.5)
        stow(slot)

    g = enter()
    g.say("/goto 132 171 3")
    if not check(g.wait_for(lambda: g.login_done and (g.x, g.y) == (132, 171), 30), "in Aston for the smith (at %s)" % ((g.x, g.y),)):
        return
    g.pump(1.0)
    smith = g.find_character("Brundar")
    check(smith is not None, "Brundar is there (%r)" % (smith,))
    if g.citem:
        stow(free_slot(g))

    empty_backpack(g)  # also of a demon lord's essence: the smith would count it, too

    # two essences, put together
    pile = next(s for s in range(DONOR + 1, 110) if s not in g.items)
    create("essence")
    stow(pile)
    create("essence")
    g.use_inv(pile)
    check(g.wait_for(lambda: g.citem is None, 5) and "2 Demon Essences" in look(pile), "two essences make one stack (%r)" % g.text[-3:])

    ring(KEEP, "Attack", 3)
    ring(DONOR, "Parry", 3)
    said = ask("weld")
    check("weld Parry" in said.replace("\xb0c4", ""), "he says what he can do (%r)" % said)
    said = ask("weld parry")
    check("Attack +3, Parry +3" in said and "1 Demon Essence, you have 2" in said, "and shows it beforehand (%r)" % said)

    # in the middle of it: to another area, out of the game and back
    g.say("/goto 126 179 1")
    g.wait_for(lambda: g.login_done and abs(g.x - 126) + abs(g.y - 179) <= 2, 30)
    g.pump(1.0)
    logout(g)
    g = enter()
    g.say("/goto 132 171 3")
    g.wait_for(lambda: g.find_character("Brundar") is not None and pile in g.items, 30)
    g.pump(1.0)
    said = ask("confirm weld")
    check("Tell me first" in said and DONOR in g.items and "2 Demon Essences" in look(pile), "nothing was done, and the offer is gone (%r)" % said)

    # another ring in the donor's place
    ask("weld parry")
    ring(DONOR, "Parry", 3)
    said = ask("confirm weld")
    check("not the items" in said and DONOR in g.items, "the offer doesn't hold for another ring (%r)" % said)

    ask("weld parry")
    said = ask("confirm weld")
    check("It is done" in said and g.wait_for(lambda: DONOR not in g.items, 5), "the weld uses up the second ring (%r)" % said)
    said = look(KEEP)
    check("Attack +3" in said and "Parry +3" in said and "Bound to your account" in said, "both stats on one ring, bound (%r)" % said)
    check("1 Demon Essence." in look(pile), "for one essence (%r)" % g.text[-3:])
    check("Tell me first" in ask("confirm weld"), "and only once")

    said = ask("unbind")
    check("Attack +2, Parry +2" in said, "what unbinding costs (%r)" % said)
    said = ask("confirm unbind")
    check("It is done" in said and g.wait_for(lambda: pile not in g.items, 5), "unbound, for the last essence (%r)" % said)
    said = look(KEEP)
    check("Attack +2" in said and "Bound to" not in said, "weaker and free again (%r)" % said)

    # an orb of one skill (docs/skillorbs.md): refuses what has it, shows the result, then does it
    def use_orb(wait=1.5):
        g.pump(wait)
        n = len(g.text)
        g.use_inv(pile)
        g.wait_for(lambda: len(g.text) > n, 3)
        g.pump(0.3)
        return " ".join(g.text[n:])

    create("skillorb")
    stow(pile)
    check("Adds +1 Parry to an item without it" in look(pile), "an Orb of Parry (%r)" % g.text[-3:])
    g.swap(KEEP)
    g.wait_for(lambda: g.citem is not None, 5)
    said = use_orb()
    check("has Parry already" in said and pile in g.items, "not where there is Parry (%r)" % said)
    stow(free_slot(g))
    create("plain_gold_ring")
    g.say("/itemmod 0 Attack 3")
    said = use_orb()
    check("enhanced too far" in said and pile in g.items, "nor on a ring that is above +1 (%r)" % said)
    g.say("/itemmod 0 Attack 1")
    said = use_orb()
    check("Attack +1, Parry +1" in said and "bound to your account" in said and pile in g.items, "the orb shows the ring first (%r)" % said)
    said = use_orb()
    check("Attack +1" in said and "Parry +1" in said and g.wait_for(lambda: pile not in g.items, 5), "then it is used up for it (%r)" % said)
    stow(KEEP)
    check("Parry +1" in look(KEEP) and "Bound to your account" in look(KEEP), "a new stat on the ring, bound (%r)" % g.text[-5:])

    g.say("/goto 126 179 1")
    g.wait_for(lambda: g.login_done and abs(g.x - 126) + abs(g.y - 179) <= 2, 30)
    logout(g)


def gear_caps():
    """In the labyrinth and the random dungeons a worn item gives no more than
    what is reasonable there (src/gearcap.c): a ring with Attack +8 counts in
    full in Cameron, as +4 in the first part of the labyrinth and in a
    dungeon of level 10, and in full again outside."""
    V_ATTACK, LEFT_RING = 18, 11

    def enter(name):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        return c

    god, c = enter("Godtest"), enter("Othertest")
    god.say("/god Othertest")
    god.wait_for(lambda: any("Othertest" in t for t in god.text), 10)
    logout(god)

    c.pump(1.0)
    c.say("/setlevel 25")
    c.say("/setskill Othertest Attack 40")
    c.pump(1.0)
    if c.citem:
        c.swap(free_slot(c))
        c.pump(0.5)
    if LEFT_RING in c.items:
        c.swap(LEFT_RING)
        c.wait_for(lambda: c.citem is not None, 5)
        c.swap(free_slot(c))
        c.wait_for(lambda: c.citem is None, 5)
    bare = c.totals.get(V_ATTACK)
    c.say("/create plain_gold_ring")
    c.wait_for(lambda: c.citem is not None, 5)
    c.say("/itemmod 0 Attack 8")
    c.pump(0.5)
    c.swap(LEFT_RING)
    more = lambda: c.totals.get(V_ATTACK, 0) - bare
    if not check(c.wait_for(lambda: more() >= 8, 5), "the ring gives its full bonus outside (Attack %s, %s without)" % (c.totals.get(V_ATTACK), bare)):
        return
    full = more()

    def go(x, y, area):
        c.say("/goto %d %d %d" % (x, y, area))
        return c.wait_for(lambda: c.login_done and abs(c.x - x) + abs(c.y - y) <= 4, 30)

    check(go(27, 242, 22) and c.wait_for(lambda: more() == 4, 5), "+4 in the first part of the labyrinth (%s)" % more())
    check(any("no item gives more than +4" in t for t in c.text), "and says so (%r)" % c.text[-3:])
    check(go(247, 247, 14) and c.wait_for(lambda: more() == full, 5), "in full again at the entrance of the dungeons (%s)" % more())
    c.pump(1.0)
    at = (c.x, c.y)
    c.say("create 10")
    check(c.wait_for(lambda: abs(c.x - at[0]) + abs(c.y - at[1]) > 20, 15), "a dungeon of level 10 (at %s)" % ((c.x, c.y),))
    check(c.wait_for(lambda: more() == 4, 5), "+4 in there (%s)" % more())
    check(go(126, 179, 1) and c.wait_for(lambda: more() == full, 5), "in full again in Cameron (%s)" % more())
    logout(c)


def dungeons():
    """Random dungeons (src/dungeonlive.c, docs/random-dungeons.md): a party
    opens one, its member enters, both come and go. In no tick is a client
    in a dungeon without having its map, or outside with one. What is paid
    and when: tests/unit/dungeonlive_test.c."""
    class Explorer(ac.Client):
        def __init__(self, *args, **kw):
            self.map, self.wrong, self.seen = None, [], 0
            super().__init__(*args, **kw)

        def _process(self, buf):
            before = len(self.ext)
            super()._process(buf)
            for sub, p in self.ext[before:] if len(self.ext) > before else []:
                if sub != ac.EXT_SV_DUNGEON:
                    continue
                m = ac.parse_dungeon(p)
                if m["kind"] == "start":
                    self.map = dict(m, tiles={})
                elif m["kind"] == "tiles":
                    self.map["tiles"].update(m["tiles"])
                elif m["kind"] == "end":
                    self.map = None
                elif self.map is not None:
                    self.map[m["kind"]] = m
            if not self.login_done or self.redirect_port or not self.x or not self.in_area_14:
                return
            inside = self.x < 240 and self.y < 240
            if inside != (self.map is not None) or inside and (self.x - self.map["left"], self.y - self.map["top"]) not in self.map["tiles"]:
                self.wrong.append((self.tick, self.x, self.y, self.map and len(self.map["tiles"])))
            self.seen += inside

        in_area_14 = False

    def enter(name):
        c = Explorer(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        return c

    def until(cond, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            for c in both:
                if c.connected:
                    c.pump(0.03)
            if cond():
                return True
        return bool(cond())

    def heard(c, text):
        return any(text in t for t in c.text)

    def goto(c, x, y):
        c.say("/goto %d %d 14" % (x, y))
        return until(lambda: c.login_done and abs(c.x - x) + abs(c.y - y) <= 6, 30)

    a, b = both = [enter("Godtest"), enter("Typetest")]  # both gods; Othertest still has the one of gear_caps() open
    for c, x in ((a, 248), (b, 251)):
        check(goto(c, x, 247), "at the Apprentice (%s)" % ((c.x, c.y),))
        c.in_area_14 = True
    def immortal(c, on):  # a toggle that stays on across logins
        for _ in range(2):
            del c.text[:]
            c.say("/immortal")
            until(lambda: heard(c, "Immortal is o"))
            if heard(c, "Immortal is " + ("on" if on else "off")):
                return

    for c in both:
        immortal(c, True)
    a.say("/party leave")  # a party left over from a run that failed
    b.say("/party leave")
    until(lambda: not a.party() and not b.party())
    a.say("/invite Typetest")
    until(lambda: b.party_invites())
    b.say("/accept")
    check(until(lambda: len(a.party() or {}) == 2), "a party of two (%s)" % a.party())

    a.say("create 10")
    if not check(until(lambda: a.map is not None and "state" in a.map), "a dungeon opens, with its map (%r)" % a.text[-2:]):
        return
    d = a.map
    check((d["level"], d["players"], d["full"], d["version"]) == (10, 2, 60, 2) and d["type"] in ("Crypt", "Mine", "Robbers' Den"), "level 10 for two (%s)" % {k: d[k] for k in ("level", "players", "type", "full", "version")})
    check(0 < len(d["tiles"]) < d["width"] * d["height"], "%d tiles of %d are explored" % (len(d["tiles"]), d["width"] * d["height"]))
    check([m["what"] for m in d["marks"]["marks"].values()][:1] == [6], "the entrance is marked (%s)" % d["marks"])
    check(d["state"]["state"] == 0 and d["state"]["slain"] == 0 and d["state"]["monsters"] >= 60 and (d["state"]["bar"], d["state"]["boss"]) == (0, 0), "nothing slain yet, and the boss's door is sealed (%s)" % d["state"])

    b.say("create 10")
    check(until(lambda: heard(b, "must die")), "the other can't open a second one (%r)" % b.text[-2:])
    b.say("enter")
    check(until(lambda: b.map is not None) and b.map["number"] == d["number"], "but enters this one")
    check(set(b.map["tiles"]) >= set(d["tiles"]), "and knows what his party has explored")

    b.say("/goto 250 250 14")
    check(until(lambda: b.map is None and b.x > 240), "out again, and the map is gone")
    b.say("enter")
    check(until(lambda: b.map is not None), "and in again")

    # cut off in there: the next login starts with the map
    b.close()
    b.map = None
    b.connect(timeout=30)
    check(until(lambda: b.map is not None and b.map["tiles"]), "a login inside brings the map (at %s)" % ((b.x, b.y),))

    until(lambda: False, 2)
    both_seen = min(c.seen for c in both)
    check(both_seen > 20 and not a.wrong and not b.wrong, "never in there without the map, never outside with it (%d ticks, %s, %s)" % (both_seen, a.wrong[:3], b.wrong[:3]))
    b.say("/party leave")
    for c in both:
        c.in_area_14 = False
        immortal(c, False)
        c.say("/goto 126 179 1")
        until(lambda: c.login_done and abs(c.x - 126) + abs(c.y - 179) <= 4, 30)
        logout(c)


def armory():
    """The clan armory (src/armory.c, docs/armory.md): Godtest gives a ring to
    clan 1, Othertest borrows it and can do nothing with it but wear it. When
    the loan is over his copy goes, also one from an old save, which is what
    a server crash would bring back."""
    if not os.environ.get("SMOKE_DB_CMD"):
        print("SKIP clan armory: needs a clan, which only run.sh can make")
        return
    # a new database has no clans; the areas read them every 10 seconds
    db_value("update clans set data=concat('Smoketesters', repeat(char(0), 60000)) where ID=1")
    time.sleep(12)

    def enter(name, x, y):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        c.say("/goto %d %d 1" % (x, y))
        c.wait_for(lambda: c.login_done and abs(c.x - x) + abs(c.y - y) <= 1, 30)
        c.pump(0.5)
        if c.citem:
            c.swap(free_slot(c))
            c.pump(0.5)
        return c

    def ask(c, words, answer):
        """One command that needs the database, a second apart at least."""
        for x in (god, other):
            if x.connected:
                x.pump(0.6)
        n = len(c.text)
        c.say("/armory " + words)
        c.wait_for(lambda: any(answer in t for t in c.text[n:]), 8)
        return " / ".join(c.text[n:])

    god, other = enter("Godtest", 126, 178), enter("Othertest", 126, 180)
    for c in (god, other):
        c.say("/joinclan 1")
        c.pump(0.5)

    god.say("/create plain_gold_ring")
    god.wait_for(lambda: god.citem is not None, 5)
    god.say("/itemmod 0 Attack 3")
    god.pump(0.5)
    said = ask(god, "give", "give confirm")
    check("the clan's for good" in said and god.citem is not None, "giving something away needs a confirmation (%r)" % said)
    said = ask(god, "give confirm", "in the armory")
    nr = re.search(r"It is #(\d+) in the armory", said)
    if not check(nr and god.citem is None, "the clan has the ring (%r)" % said):
        return
    nr = int(nr.group(1))
    said = ask(other, "", "places are taken")
    check(re.search(r"#%d: Ring \(Attack \+3\), level \d+, free\." % nr, said), "it is on the list (%r)" % said)

    before = dict(other.items)
    borrowed = lambda: [s for s in other.items if s not in before]
    said = ask(other, "borrow %d" % nr, "You borrow")
    if not check(other.wait_for(lambda: len(borrowed()) == 1, 5), "a member borrows it (%r)" % said):
        return
    slot = borrowed()[0]
    check("isn't free" in ask(god, "borrow %d" % nr, "isn't free"), "nobody else can have it now")

    other.swap(slot)
    other.wait_for(lambda: other.citem is not None, 5)
    check(drop_beside(other, (god,)) is None and other.citem is not None, "it can't be dropped")
    other.junk()
    other.pump(1.0)
    check(other.citem is not None, "nor thrown away")
    who = other.find_character("Godtest")
    if check(who is not None, "Othertest sees Godtest"):
        n = len(other.text)
        other.give(who["cn"])
        check(other.wait_for(lambda: any("belongs to your clan's armory" in t for t in other.text[n:]), 8) and other.citem is not None, "nor given to anybody, not even staff (%r)" % other.text[n:])
    other.pump(1.0)
    other.move(126, 180)
    other.pump(1.5)
    other.swap(slot)
    other.wait_for(lambda: other.citem is None, 5)

    logout(other)
    # what a server that crashes later would go back to
    db_value("drop table if exists smoke_old_save; create table smoke_old_save select ID,chr,item from chars where name='Othertest'")
    other = enter("Othertest", 126, 180)
    other.pump(2.0)
    check(slot in other.items, "it is still there after a new login")

    said = ask(god, "recall %d" % nr, "is back in the armory")
    check("is back in the armory" in said and other.wait_for(lambda: slot not in other.items, 10), "called back, it leaves his backpack (%r)" % said)

    logout(other)
    end = time.time() + 20
    while db_value("select current_area from chars where name='Othertest'") != "0" and time.time() < end:
        time.sleep(0.5)
    db_value("update chars c join smoke_old_save s on s.ID=c.ID set c.chr=s.chr, c.item=s.item; drop table smoke_old_save")
    other = ac.Client(HOST, "Othertest", PASSWORD, log=log)
    other.connect(timeout=30)
    check(other.wait_for(lambda: any("went back to the clan's armory" in t for t in other.text), 10) and slot not in other.items, "a copy from an old save is worthless (%r)" % other.text[-3:])
    said = ask(god, "", "places are taken")
    check(re.search(r"#%d: Ring \(Attack \+3\), level \d+, free\." % nr, said), "and the clan still has the one ring (%r)" % said)

    ask(other, "borrow %d" % nr, "You borrow")
    check(other.wait_for(lambda: slot in other.items, 5), "borrowed again")
    said = ask(other, "return %d" % nr, "is back in the armory")
    check("is back in the armory" in said and slot not in other.items, "handed back (%r)" % said)

    # out of the clan, out of its gear
    ask(other, "borrow %d" % nr, "You borrow")
    other.wait_for(lambda: slot in other.items, 5)
    other.say("/joinclan 0")
    other.pump(1.0)
    logout(other)
    other = enter("Othertest", 126, 180)
    check(other.wait_for(lambda: slot not in other.items and any("went back" in t for t in other.text), 10), "whoever leaves the clan loses it (%r)" % other.text[-3:])

    ask(god, "destroy %d" % nr, "for good")
    said = ask(god, "destroy %d" % nr, "gone for good")
    check("gone for good" in said, "the leader throws it away (%r)" % said)
    god.say("/joinclan 0")
    god.pump(0.5)
    logout(god)
    logout(other)


def armory_window():
    """The same armory as the client's window sees it (EXT_CL_ARMORY, docs/armory.md)."""
    if not os.environ.get("SMOKE_DB_CMD"):
        print("SKIP armory window: needs a clan, which only run.sh can make")
        return

    def enter(name, x, y):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        c.say("/goto %d %d 1" % (x, y))
        c.wait_for(lambda: c.login_done and abs(c.x - x) + abs(c.y - y) <= 1, 30)
        c.pump(0.5)
        if c.citem:
            c.swap(free_slot(c))
            c.pump(0.5)
        return c

    def ask(c, *what):
        """Returns what the window is told next; c.armory_lists() has the list that follows."""
        for x in (god, other):
            x.pump(0.6)
        said, lists = len(c.armory_says()), len(c.armory_lists())
        c.armory(*what)
        c.wait_for(lambda: len(c.armory_says()) > said, 8)
        said = (c.armory_says()[said:] or ["nothing"])[0]
        if said is not None:
            c.wait_for(lambda: len(c.armory_lists()) > lists, 5)
        return said

    def shown(c):
        """The item in a new list, as a dict."""
        c.pump(1.1)
        lists = len(c.armory_lists())
        c.armory(0)
        c.wait_for(lambda: len(c.armory_lists()) > lists, 5)
        return next((i for i in c.armory_lists()[-1][2] if i["nr"] == nr), {})

    god, other = enter("Godtest", 126, 178), enter("Othertest", 126, 180)
    nr = 0
    god.armory(0)
    check(god.wait_for(lambda: god.armory_lists(), 5) and god.armory_lists()[-1][0] == 1, "without a clan there is no armory")
    check(ask(god, 1, 0) == "You are not in a clan.", "and nothing to give it to")
    for c in (god, other):
        c.say("/joinclan 1")
        c.pump(0.5)

    check("cursor" in ask(god, 1, 0), "nothing on the cursor, nothing to give")
    god.say("/create plain_gold_ring")
    god.wait_for(lambda: god.citem is not None, 5)
    god.say("/itemmod 0 Attack 3")
    god.pump(0.5)
    text = len(god.text)
    check(ask(god, 1, 0) is None and god.citem is not None, "the window asks first")
    said = ask(god, 1, 1)
    found = re.search(r"#(\d+) in the armory", said or "")
    if not check(found and god.citem is None, "the clan has it (%r)" % said):
        return
    nr = int(found.group(1))
    check(not any("armory" in t for t in god.text[text:]), "the chat stays quiet (%r)" % god.text[text:])
    item = shown(other)
    check(item.get("name") == "Ring" and item["stats"] == "Attack +3" and item["who"] == 0 and item["sprite"], "the list shows it (%r)" % item)

    n = len(other.text)
    other.armory(6, nr, 7)
    other.wait_for(lambda: any("Base Value" in t for t in other.text[n:]), 5)
    check(any("ITEMDESC5007" in t for t in other.text[n:]) and any("Attack +3" in t for t in other.text[n:]), "and describes it (%r)" % other.text[n:])

    other.say("/goto 126 186 1")
    other.pump(1.0)
    if check("blue square" in ask(other, 2, nr), "not away from a blue square"):
        other.say("/goto 126 180 1")
        other.pump(1.0)
    check("You borrow" in ask(other, 2, nr), "borrowed")
    mine, lent = other.armory_lists()[-1][2], shown(god)
    check(any(i["nr"] == nr and i["who"] == 1 for i in mine) and lent.get("who") == 2 and lent["borrower"] == "Othertest", "one sees it is his, the other who has it (%r, %r)" % (mine, lent))
    check("isn't free" in ask(god, 2, nr), "no second one")
    check("back in the armory" in ask(other, 3, nr), "given back")
    check("isn't in" in ask(god, 5, 999999) and "gone for good" in ask(god, 5, nr) and not shown(god), "the leader throws it away, asked by his client")
    for c in (god, other):
        c.say("/joinclan 0")
        c.pump(0.5)
        logout(c)


def parties():
    """Parties (src/party.c, docs/groups.md): invite, decline, accept, share
    a kill with a member who does nothing but stand there, talk, change area,
    drop the connection and come back, hand over the lead, kick and leave."""
    def enter(name, version=ac.CLIENT_PROTOCOL_VERSION):
        c = ac.Client(HOST, name, PASSWORD, log=log, version=version)
        c.connect(timeout=30)
        return c

    god, a, b = enter("Godtest"), enter("Fighttest"), enter("Healtest")
    old = enter("Oldtest", ac.CLIENT_PROTOCOL_VERSION - 1)  # a client that knows nothing of parties
    everybody = [god, a, b, old]

    def until(cond, timeout=8):
        end = time.time() + timeout
        while time.time() < end:
            for c in everybody:
                if c.connected:
                    c.pump(0.03)
            if cond():
                return True
        return bool(cond())

    def heard(c, text):
        return any(text in t for t in c.text)

    def names(c):
        return sorted(c.party() or {})

    check(until(lambda: a.party() == {} and b.party() == {}), "after login the client is told it has no party")
    a.say("/p hello")
    check(until(lambda: heard(a, "You are not in a party.")), "no party, no party chat")

    # an invitation, declined; asking again right away is refused
    a.say("/invite Healtest")
    check(until(lambda: heard(b, "invites you to a party")), "Healtest hears of the invitation")
    check(until(lambda: b.party_invites()) and b.party_invites()[-1]["name"] == "Fighttest", "and the client gets it too (%r)" % b.party_invites())
    b.say("/decline")
    check(until(lambda: heard(a, "declined your invitation")), "Fighttest hears the no")
    a.say("/invite Healtest")
    check(until(lambda: heard(a, "declined a moment ago")), "asking again right away is refused")
    b.say("/accept")
    check(until(lambda: heard(b, "no invitation to accept")), "a declined invitation can't be accepted")

    # ignored players can't invite; the other way round works
    b.say("/ignore Oldtest")
    until(lambda: heard(b, "Added to ignore list"))
    old.say("/invite Healtest")
    check(until(lambda: heard(old, "Healtest is not listening")) and not any(i["name"] == "Oldtest" for i in b.party_invites()), "an ignored player's invitation doesn't arrive")
    b.say("/invite Fighttest")
    until(lambda: heard(a, "invites you to a party"))
    a.say("/accept")
    check(until(lambda: names(a) == names(b) == ["Fighttest", "Healtest"]), "accepting makes a party (%r, %r)" % (names(a), names(b)))
    check(b.party()["Healtest"]["leader"] and not a.party()["Fighttest"]["leader"], "the one who invited leads")

    a.say("/p ready?")
    check(until(lambda: heard(b, "ready?")) and not heard(god, "ready?") and not heard(old, "ready?"), "party chat reaches the party and nobody else")

    # a member without the new client
    a.say("/invite Oldtest")
    check(until(lambda: heard(a, "Only the party's leader can invite")), "only the leader invites")
    b.say("/party invite Oldtest")
    until(lambda: heard(old, "invites you to a party"))
    old.say("/accept Healtest")
    check(until(lambda: len(names(a)) == len(names(b)) == 3) and not old.ext, "a protocol 3 client joins and gets no SV_EXT")
    old.text.clear()
    old.say("/party")
    check(until(lambda: heard(old, "Fighttest, level")), "/party lists the members (%r)" % old.text[-4:])

    # a kill: Fighttest fights, Healtest stands beside, Oldtest is far away.
    # By day (at night one sees too little), and again if the Wolf walked off
    god.say("/dlight 255")  # by_the_clock() ends it
    for skill, value in (("Attack", 25), ("Sword", 25), ("Parry", 25)):
        god.say("/setskill Fighttest %s %d" % (skill, value))
        until(lambda: False, 0.3)
    god.say("/setskill Healtest Heal 10")
    for attempt in range(4):
        god.say("/goto %d %d" % FIELD)
        until(lambda: (god.x, god.y) == FIELD, 5)
        quiet(god, "on")
        cn = call(god, "south_wood_wolf", FIELD[0] + 3, FIELD[1])
        god.say("/summon Healtest")
        until(lambda: False, 0.5)
        god.say("/summon Fighttest")
        until(lambda: False, 1.0)
        god.say("/goto 126 179 1")  # or he hits back and counts as one more fighter
        until(lambda: abs(god.x - 126) + abs(god.y - 179) <= 3)  # somebody may stand there
        exp = {c: c.exp for c in everybody}
        wolf = next((c for c in a.characters() if c["name"] == "Wolf"), None)
        if wolf:
            break
    check(wolf is not None, "Fighttest is beside the Wolf (at %s)" % ((a.x, a.y),))
    if wolf:
        helps(b, "Fighttest")
        until(lambda: False, 1.0)
        a.attack(wolf["cn"])
        check(until(lambda: a.exp > exp[a] and b.exp > exp[b], 40), "the kill gives exp to both (fighter +%d, supporter +%d, Wolf level %d)" % (a.exp - exp[a], b.exp - exp[b], wolf["level"]))
        check(old.exp == exp[old] and god.exp == exp[god], "and to nobody far away or outside the party (%r)" % {c.name.decode(): c.exp - exp[c] for c in everybody})

    # another area: still in the party, hp still known, no position
    god.say("/goto 8 22 1")
    until(lambda: (god.x, god.y) == (8, 22))
    god.say("/summon Healtest")
    until(lambda: b.x is not None and abs(b.x - 8) < 4 and abs(b.y - 22) < 4)
    b.move(4, 22)
    check(until(lambda: b.area_changes == 1, 30), "Healtest walks to Aston")
    check(until(lambda: b.party() and names(b) == ["Fighttest", "Healtest", "Oldtest"], 10), "after an area change the party is still there (%r)" % names(b))
    check(until(lambda: a.party()["Healtest"]["area"] == 3 and a.party()["Healtest"]["online"], 15), "Fighttest sees Healtest in area 3 (%r)" % a.party()["Healtest"])
    check(a.party()["Healtest"]["hp"] > 0 and a.party()["Healtest"]["x"] == 0 and a.party()["Healtest"]["cn"] == 0, "with hp but without a position")
    check(until(lambda: b.party()["Fighttest"]["area"] == 1 and b.party()["Fighttest"]["online"], 15), "and the other way round (%r)" % b.party()["Fighttest"])
    b.text.clear()
    a.say("/p over there?")
    check(until(lambda: heard(b, "over there?")), "party chat crosses areas")

    # a lost connection: still a member, offline, and back again
    b.close()
    check(until(lambda: not a.party()["Healtest"]["online"], 45), "a member who lost the connection shows as offline")
    everybody.remove(b)
    b = enter("Healtest")
    everybody.append(b)
    check(until(lambda: names(b) == ["Fighttest", "Healtest", "Oldtest"], 10) and b.party()["Healtest"]["leader"], "back in the game, back in the party, still the leader")

    # the lead, kicking, leaving, the end
    b.say("/party leader Fighttest")
    check(until(lambda: a.party()["Fighttest"]["leader"] and b.party()["Fighttest"]["leader"], 10), "the lead can be handed over, across areas")
    a.say("/party kick Oldtest")
    check(until(lambda: heard(old, "You were removed from the party")) and until(lambda: names(b) == ["Fighttest", "Healtest"]), "the leader can remove a member")

    # the arena in Aston: a warcry spares the member while there is someone
    # else to fight, and hits when the two are alone (a duel)
    god.say("/setskill Fighttest Warcry 40")
    god.say("/goto 8 22 1")
    until(lambda: (god.x, god.y) == (8, 22))
    god.say("/summon Fighttest")
    until(lambda: abs(a.x - 8) < 4 and abs(a.y - 22) < 4)
    a.move(4, 22)
    until(lambda: a.area_changes == 1, 30)
    god.say("/goto 198 224 3")
    until(lambda: god.area_changes == 2, 30)
    for name in ("Fighttest", "Healtest"):
        god.say("/summon %s" % name)
        until(lambda: False, 1.0)
    cry = "You hear Fighttest's warcry"
    a.warcry()
    check(until(lambda: heard(god, cry)) and not until(lambda: heard(b, cry), 1.0), "in the arena a warcry hits the stranger and spares the party (at %s, %s, %s)" % ((god.x, god.y), (a.x, a.y), (b.x, b.y)))
    god.say("/goto 132 172 3")
    until(lambda: (god.x, god.y) == (132, 172))
    until(lambda: False, 5.0)  # endurance
    a.warcry()
    check(until(lambda: heard(b, cry)), "alone in the arena the two can duel")

    a.say("/party leave")
    check(until(lambda: a.party() == {} and b.party() == {}, 10) and heard(b, "the party is over"), "when only one is left the party is over")
    if os.environ.get("SMOKE_DB_CMD"):
        check(db_value("select count(*) from party") == "0" and db_value("select count(*) from party_member") == "0", "and gone from the database")
    # anybody who logs out off a blue square stays in the game for minutes
    god.say("/goto 170 181 3")
    until(lambda: (god.x, god.y) == (170, 181))
    for name in ("Fighttest", "Healtest"):
        god.say("/summon %s" % name)
        until(lambda: False, 0.5)
    for c in everybody:
        c.say("/logout")
    until(lambda: False, 2.0)
    for c in everybody:
        c.close()


def infrared(g, on):
    for _ in range(2):  # a toggle
        told = len(g.text)
        g.say("/infrared")
        g.wait_for(lambda: any("Infrared is" in t for t in g.text[told:]), 5)
        if any("Infrared is %s" % ("on" if on else "off") in t for t in g.text[told:]):
            return


def lord_is_big(g, lord):
    """A fireball aimed a tile beside the lord hits his 3x3 body (src/lordbody.h);
    tests/unit/lordbody_test.c has all the other spells, walls and edges."""
    x, y = HALL
    had = {v: g.values.get(v, 0) for v in (2, 32)}  # Mana and Fire
    for skill, value in (("Mana", 60), ("Fire", 60)):
        g.say("/setskill Godtest %s %d" % (skill, value))
    check(g.wait_for(lambda: (g.mana or 0) >= 12, 60), "he has mana (%r)" % g.mana)  # with /lords plain the lord gives some every 9 seconds
    quiet(g, "hold")
    quiet(g, "put %d %d %d" % (lord()["cn"] if lord() else 0, x + 3, y))  # first, or he may stand where the other goes
    g.say("/goto %d %d" % (x - 4, y))
    check(g.wait_for(lambda: (g.x, g.y) == (x - 4, y), 10), "stands in the hall (at %s)" % ((g.x, g.y),))
    check(g.wait_for(lambda: lord() and (lord()["x"], lord()["y"]) == (x + 3, y), 10), "and the lord 7 tiles from him (%r)" % lord())
    was = lord()["health"] if lord() else 0
    g.fireball(x + 3, y + 1)
    check(g.wait_for(lambda: lord() and lord()["health"] < was, 10), "a fireball beside his centre hits the lord (health %d to %r)" % (was, lord() and lord()["health"]))
    quiet(g, "go")
    g.say("/setskill Godtest Mana %d" % had[2])
    g.say("/setskill Godtest Fire %d" % had[32])


def mission_lord():
    """The last demon of a mission brings the demon lord (src/missionlord.c): he
    comes to the player, marks the ground he stands on, and pays when slain."""
    if not os.environ.get("SMOKE_DB_CMD"):
        return
    old_mission("Godtest", points=1000, level=20, total=50, left=1)
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    g.say("/immortal")

    def goto(x, y, area):
        g.say("/goto %d %d %d" % (x, y, area))
        g.wait_for(lambda: abs(g.x - x) + abs(g.y - y) <= 4 and g.login_done, 30)
        g.pump(1.0)

    heard = lambda what: any(what in t for t in g.text)
    alive = lambda cn: [c for c in g.characters() if c["cn"] == cn and c["health"]]
    lord = lambda: next((c for c in g.characters() if c["name"] == "Earth Demon Lord"), None)

    g.say("/invisible")
    check(g.wait_for(lambda: heard("Invisible is on"), 5), "is invisible")
    infrared(g, True)  # he hasn't lit his torch: demons and their lord are out of his sight a few steps away
    x, y = 175, 69
    goto(x, y, 4)
    quiet(g, "on", "hold", "hits")
    group = call_group(g, x, y, 1, 20, 3)
    check(len(group) >= 3, "three level 20 demons come (%d)" % len(group))
    end = time.time() + 120
    tried = []
    while not heard("You solved your mission") and time.time() < end:  # a group counts with its last
        near = demons_at(g, g.x, g.y, 10, 20)
        if near:
            cn = min(near, key=lambda n: (tried.count(n), n))  # one may stand behind a wall
            tried.append(cn)
            g.attack(cn)
            g.wait_for(lambda: heard("You solved your mission") or not alive(cn), 20)
        g.pump(0.3)
    quiet(g, "go")
    goto(*HALL, 4)  # where nothing stands between them
    g.say("/invisible")  # his lord has to see him
    require(heard("You solved your mission"), "the last demon of the mission is slain (got %r)" % g.text[-5:])
    check(g.wait_for(lambda: heard("A lord of the demons has come for you"), 15), "his lord comes (got %r)" % g.text[-5:])
    # he may appear behind a wall, and tries again beside the player after 8 seconds out of sight (LORD_LOST)
    require(g.wait_for(lambda: lord() is not None, 40), "and is seen: %r" % g.characters())
    cn = lord()["cn"]
    check(lord()["level"] == 20, "a lord of the mission's level (%s)" % lord()["level"])
    check(lord()["sprite"] == 27, "3.5's demon for a client that doesn't know him (%s)" % lord()["sprite"])
    for says, sprite in ((b"\x01", 27), (b"\x02", 709)):  # clients from before the lords' sprites say 1
        g.send_ext(ac.EXT_CL_KINDS, says)
        g.wait_for(lambda: lord() and lord()["sprite"] == sprite, 5)
        check(lord() and lord()["sprite"] == sprite, "a client that says %d sees him as %d" % (says[0], sprite))

    marked = lambda: [i for i in g.intents() if i["attacker"] == cn and i["marks"]]
    require(g.wait_for(marked, 30), "he marks the ground")
    i = marked()[0]
    check(i["kind"] == "earth rain" and i["ticks"] == 48 and i["danger"] == 2, "the first bytes say it to old clients too: %r" % i)
    check(i["marks"][0] == {"x1": i["x"], "y1": i["y"], "x2": i["x"], "y2": i["y"], "radius": 1, "ticks": 48, "stay": 96, "kind": "earth rain"}, "acid rain where the player stands: %r" % i["marks"])

    g.say("/lords plain")
    check(g.wait_for(lambda: heard("Demon lords here only strike"), 5), "a god can turn his big attacks off")
    before = len(marked())
    started = time.time()
    lord_is_big(g, lord)
    g.pump(max(0, started + 10 - time.time()))  # he marks every 7 seconds (LORD_PAUSE)
    check(len(marked()) == before, "then he marks nothing (%d -> %d)" % (before, len(marked())))
    g.say("/lords mark")
    check(g.wait_for(lambda: heard("Demon lords here mark the ground"), 5), "and on again")

    exp = g.exp
    end = time.time() + 180
    while not heard("You have slain the demon lord") and time.time() < end:
        if lord():
            g.attack(lord()["cn"])
        g.wait_for(lambda: heard("You have slain the demon lord"), 3)
    require(heard("You have slain the demon lord"), "the lord is slain (got %r)" % g.text[-5:])
    bodies = lambda: [t for y in range(g.y - 20, g.y + 21) for x in range(g.x - 20, g.x + 21) for t in [g.tile(x, y)] if t and t["isprite"] // 1000 == 809]
    check(g.wait_for(bodies, 10), "and lies there as a lord, not as an ordinary demon")
    paid = next(t for t in g.text if "You have slain the demon lord" in t)
    check("That is 1569 experience" in paid or "That is 1570 experience" in paid, "6.2%% of what the mission pays: %r" % paid)
    check(g.wait_for(lambda: g.exp >= exp + 1569, 5), "and it is paid (exp %s -> %s)" % (exp, g.exp))

    quiet(g, "off")
    infrared(g, False)
    g.say("/immortal")
    goto(169, 174, 3)  # he pays as soon as he sees him
    check(g.wait_for(lambda: heard("25386 experience"), 10), "the governor pays the mission, by rank (got %r)" % g.text[-3:])
    g.close()


def tunnel_closed():
    """The Long Tunnel (area 33) is gone: whoever was saved in it, even by a crash, comes back in the hut in the swamp, where
    its sign and shaft only tell what happened (docs/long_tunnel.md)."""
    if not os.environ.get("SMOKE_DB_CMD"):
        return
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)  # mission_lord() only hung up, so he still stands in Aston
    g.connect(timeout=30)
    g.say("/goto 126 179 1")
    g.wait_for(lambda: g.login_done and abs(g.x - 126) + abs(g.y - 179) <= 4, 30)
    logout(g)
    gone, end = lambda: db_value("select current_area from chars where name='Godtest'") == "0", time.time() + 20
    while not gone() and time.time() < end:
        time.sleep(0.5)
    require(gone(), "Godtest has left the game")
    db_value("update chars set allowed_area=33, current_area=33, current_mirror=1 where name='Godtest'")
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    require(g.login_done and abs(g.x - 225) + abs(g.y - 61) <= 6, "a character saved in the tunnel stands in the hut (%s)" % ((g.x, g.y),))
    check(db_value("select allowed_area, current_area from chars where name='Godtest'").split() == ["15", "15"], "and belongs to the swamp")
    for x, y, what in ((225, 59, "choked with broken rock"), (223, 60, "the roof came down")):
        g.text.clear()
        g.use(x, y)
        check(g.wait_for(lambda: any(what in t for t in g.text), 10), "using %d,%d says '%s' (got %r)" % (x, y, what, g.text[-3:]))
    g.pump(1.0)
    check(g.login_done and abs(g.x - 225) + abs(g.y - 61) <= 6, "and leads nowhere")
    g.say("/goto 126 179 1")
    g.wait_for(lambda: g.login_done and abs(g.x - 126) + abs(g.y - 179) <= 4, 30)
    logout(g)


def party_missions():
    """A governor's mission in a party: Fighttest and Healtest fight two groups
    of demons, and each counts for both missions by 250 of 400 parts: one demon
    after the second. Who counts is in killshare_test.c, the parts are in
    mission_test.c."""
    if not os.environ.get("SMOKE_DB_CMD"):
        return
    # the server saves a character when it leaves the game, over whatever is written here before
    gone, end = lambda: db_value("select count(*) from chars where name in ('Fighttest','Healtest') and current_area<>0") == "0", time.time() + 20
    while not gone() and time.time() < end:
        time.sleep(0.5)
    if not check(gone(), "Fighttest and Healtest have left the game"):
        return
    old_mission("Fighttest", points=0, level=11, total=20, left=8)
    old_mission("Healtest", points=0, level=11, total=20, left=8)
    god, a, b = clients = [ac.Client(HOST, name, PASSWORD, log=log) for name in ("Godtest", "Fighttest", "Healtest")]
    for c in clients:
        c.connect(timeout=30)

    def until(cond, timeout=8):
        end = time.time() + timeout
        while time.time() < end and not cond():
            for c in clients:
                c.pump(0.03)
        return bool(cond())

    def heard(c, text):
        return sum(text in t for t in c.text)

    # both may go where they like and can't die, for as long as this takes
    for name in ("Fighttest", "Healtest"):
        god.say("/god " + name)  # takes a moment for somebody in another area
        check(until(lambda: heard(god, "Set %s god to on" % name) or heard(god, "Set flag on %s to on" % name), 20), "%s may use god commands" % name)
    until(lambda: False, 0.5)
    for c in (a, b):
        c.say("/immortal")
        until(lambda: heard(c, "Immortal is o"))
        if heard(c, "Immortal is off"):
            c.say("/immortal")
    for skill in ("Sword", "Attack"):  # not more: a fighter 10 levels above the demon leaves nothing for the party
        a.say("/setskill Fighttest %s 25" % skill)
        until(lambda: False, 0.3)
    a.say("/create sword5q3")
    until(lambda: a.citem)
    a.swap(6)  # right hand
    check(until(lambda: 6 in a.items), "Fighttest has a sword (%r)" % (a.items.get(6),))
    b.say("/invite Fighttest")
    until(lambda: a.party_invites())
    a.say("/accept")
    check(until(lambda: len(a.party() or {}) == len(b.party() or {}) == 2), "Healtest and Fighttest are in a party again")

    # far above the demons: no exp for him any more, but a mission counts whatever the level
    a.say("/setlevel 35")
    check(until(lambda: (a.party() or {}).get("Fighttest", {}).get("level") == 35, 10), "Fighttest is level 35 (%r)" % a.party())

    for c in (a, b):  # or demons of other pentagrams come running, and count as well
        c.say("/invisible")
        check(until(lambda: heard(c, "Invisible is on")), "is invisible")
    earlier = {a: [], b: []}  # what they were told before their last change of area, which empties their text
    counted = lambda c, left: sum("Mission kill, %d to go" % left in t for t in earlier[c] + c.text)
    kills = lambda: (counted(a, 7), counted(b, 7))
    level = 11
    for nr in (1, 2):
        # by way of Cameron: far from the demons of the last one
        until(lambda: False, 0.5)
        for c in (a, b):
            earlier[c] += c.text
            c.text.clear()
            c.say("/goto 126 179 1")
        until(lambda: all(c.login_done and abs(c.x - 126) + abs(c.y - 179) <= 6 for c in (a, b)), 30)
        until(lambda: False, 0.5)
        for x, y in ((166, 5), (175, 59), (171, 20), (188, 26)):  # far from the demons that stand about on their own; one from next door may still come by
            for c in (a, b):
                c.say("/goto %d %d 4" % beside_pentagram(4, "pents.map", x, y))
            until(lambda: all(c.login_done and abs(c.x - x) + abs(c.y - y) <= 6 for c in (a, b)), 30)
            a.say("/pents party 0")  # one group is what this counts
            until(lambda: False, 0.5)
            quiet(a, "on", "hold", "hits")
            group = call_group(a, x, y, 1, level, 3, until)
            if len(group) == 3:
                break
        check(len(group) == 3, "three level %d demons come (%r)" % (level, sorted(group.values(), key=lambda c: c["cn"])))

        def together():
            """Who is more than 8 tiles from where the last of a group dies gets no share (KILLSHARE_RANGE), and demons walk about."""
            if max(abs(a.x - b.x), abs(a.y - b.y)) > 2:
                b.say("/goto %d %d" % (a.x, a.y))
                until(lambda: max(abs(a.x - b.x), abs(a.y - b.y)) <= 2, 1)

        end = time.time() + 90
        left = lambda: sorted(set(group) & set(demons_at(a, a.x, a.y, 40, level)))  # nobody else: he would count as well
        gone = 0
        while time.time() < end and gone < 3:
            cn = (left() or [0])[0]
            gone = 0 if cn else gone + 1
            if cn:
                b.attack(cn)
                if len(left()) == 1:  # she must have struck before the last one falls, and he struck the others
                    for _ in range(16):
                        if max(abs(a.x - b.x), abs(a.y - b.y)) > 2:  # he comes along, or he is too far off for his part
                            a.say("/goto %d %d" % (b.x, b.y))
                        if until(lambda: cn not in left() or any((c["x"], c["y"]) == (b.x, b.y) and c["action"] in (4, 5, 6) for c in b.characters()), 0.5):
                            break
                    until(lambda: cn not in left(), 1)
                a.attack(cn)
            for _ in range(10 if cn else 1):
                together()
                if until(lambda: cn and cn not in left(), 0.5):
                    break
        check(not left(), "group %d of level %d demons is slain" % (nr, level))
        until(lambda: kills() == (1, 1), 2 if nr == 2 else 1)
        check(kills() == ((0, 0) if nr == 1 else (1, 1)), "%s (kills of Fighttest, Healtest: %r)" % ("the first is a part of a demon for each" if nr == 1 else "with the second it is one for each", kills()))
    until(lambda: False, 0.5)
    check(not counted(a, 6) and not counted(b, 6), "and no more")

    quiet(a, "off")
    for c in (a, b):
        c.say("/immortal")
        c.say("/invisible")
    a.say("/party leave")
    until(lambda: a.party() == {})
    for c in (b, a):
        c.say("/goto 126 179 1")  # a blue square
        until(lambda: c.login_done and abs(c.x - 126) + abs(c.y - 179) <= 2, 30)
        c.say("/god " + c.name.decode())
    until(lambda: False, 0.5)
    for c in clients:
        c.say("/logout")
    until(lambda: False, 1.0)
    for c in clients:
        c.close()


def party_pents():
    """More demons for a party (src/demonkind.h, src/pents.c): Fighttest and
    Healtest touch a pentagram that calls three small demons, and it calls two
    more groups for them at once, unless
    they haven't fought for 30 seconds or it is switched off. The numbers are in
    tests/unit/pents_test.c and tools/builds/partymore.py."""
    god, a, b = clients = [ac.Client(HOST, name, PASSWORD, log=log) for name in ("Godtest", "Fighttest", "Healtest")]
    for c in clients:
        c.connect(timeout=30)

    def until(cond, timeout=8):
        end = time.time() + timeout
        while time.time() < end and not cond():
            for c in clients:
                c.pump(0.03)
        return bool(cond())

    def heard(c, text):
        return sum(text in t for t in c.text)

    for name in ("Fighttest", "Healtest"):
        god.say("/god " + name)
        check(until(lambda: heard(god, "Set %s god to on" % name) or heard(god, "Set flag on %s to on" % name), 20), "%s may use god commands" % name)
    until(lambda: False, 0.5)
    for c in clients:
        c.text.clear()
        c.say("/immortal")
        until(lambda: heard(c, "Immortal is o"))
        if heard(c, "Immortal is off"):
            c.say("/immortal")
        c.say("/invisible")  # nobody is fought here, they only count
        check(until(lambda: heard(c, "Invisible is o")) and not heard(c, "Invisible is off"), "is invisible")
    for c in (a, b):
        c.say("/setlevel 20")
    b.say("/invite Fighttest")
    until(lambda: a.party_invites())
    a.say("/accept")
    check(until(lambda: len(a.party() or {}) == len(b.party() or {}) == 2), "Healtest and Fighttest are in a party")

    x, y = 175, 69  # no other pentagram within 7 tiles
    spot = beside_pentagram(4, "pents.map", x, y)

    def go(c, at, area):
        c.say("/goto %d %d %d" % (*at, area))
        return until(lambda: c.login_done and c.x is not None and max(abs(c.x - at[0]), abs(c.y - at[1])) <= 4, 30)

    def arrive():
        """By way of Cameron: whoever arrives in an area counts as fighting for a while."""
        for c in (a, b):
            go(c, (126, 179), 1)
        check(go(a, spot, 4) and go(b, spot, 4), "both are at the pentagram")
        until(lambda: False, 4)  # the area reads from the database who is in which party

    def called(more):
        """How many demons stand there once Fighttest has touched it."""
        group = set(call_group(a, x, y, 1, 20, 3, until))
        here = lambda: group | set(demons_at(a, x, y, 40, 20))
        until(lambda: more and len(here()) >= 3 + more, 5 if more else 1)
        return len(here())

    arrive()
    quiet(a, "on", "hold")
    a.say("/pents party 1")  # party_missions() switched it off
    check(until(lambda: heard(a, "call more demons for parties")), "/pents party 1")
    n = called(6)
    check(n == 9, "two who fight together: three groups of three (%d demons)" % n)
    a.say("/pents party 0")
    check(until(lambda: heard(a, "no more demons for parties")), "/pents party 0")
    n = called(0)
    check(n == 3, "then it is one group (%d demons)" % n)
    a.text.clear()
    a.say("/pents party 1")
    check(until(lambda: heard(a, "call more demons for parties")), "/pents party 1 again")
    arrive()
    until(lambda: False, 31)
    n = called(0)
    check(n == 3, "one for a party that hasn't fought for half a minute (%d demons)" % n)
    quiet(a, "off")

    a.say("/party leave")
    until(lambda: a.party() == {})
    for c in clients:
        c.say("/invisible")
        c.say("/immortal")
    for c in (b, a):
        go(c, (126, 179), 1)  # a blue square
        c.say("/god " + c.name.decode())
    until(lambda: False, 0.5)
    for c in clients:
        c.say("/logout")
    until(lambda: False, 1.0)
    for c in clients:
        c.close()


def group_loot():
    """Group loot (src/lootshare.c, docs/looting.md): Fighttest kills a Thief
    Guard, who always has a sword, armor, a helmet and 7 silver, with Healtest
    beside him in his party, and later on his own. The rules and the odds are
    in tests/unit/lootshare_test.c."""
    god, a, b = clients = [ac.Client(HOST, name, PASSWORD, log=log) for name in ("Godtest", "Fighttest", "Healtest")]
    for c in clients:
        c.connect(timeout=30)

    def until(cond, timeout=8):
        end = time.time() + timeout
        while time.time() < end and not cond():
            for c in clients:
                c.pump(0.03)
        return bool(cond())

    def heard(c, text):
        return any(text in t for t in c.text)

    def silver(c):
        return c.gold or 0  # the server says nothing until there is some

    def beside(c, x, y, area=1):
        c.say("/goto %d %d %d" % (x, y, area))
        return until(lambda: c.login_done and c.x is not None and max(abs(c.x - x), abs(c.y - y)) <= 3, 30)

    def slay(*fighters):
        """A guard's death; returns where his body lies."""
        guard = None
        for c in fighters:
            c.say("/goto %d %d 1" % FIELD)
        until(lambda: all(c.login_done and max(abs(c.x - FIELD[0]), abs(c.y - FIELD[1])) <= 2 for c in fighters), 30)
        quiet(a, "on", "hits")
        cn = call(a, "city_thief_guard", a.x, a.y + 2)
        until(lambda: [c for c in a.characters() if c["cn"] == cn], 10)
        guard = next((c for c in a.characters() if c["cn"] == cn), None)
        if not check(guard, "beside a Thief Guard (at %s)" % ((a.x, a.y),)):
            return None
        for c in fighters:  # more than 10 levels above the guard means no exp and no share, and the next exp gives back the level his skills are worth
            c.say("/setlevel 12")
        until(lambda: False, 0.3)
        if len(fighters) > 1:
            helps(b, "Fighttest")
            until(lambda: False, 1.0)
        at, end, tick = (guard["x"], guard["y"]), time.time() + 60, 0
        while time.time() < end:
            now = next((c for c in a.characters() if c["cn"] == guard["cn"]), None)
            if not now:
                break
            at = (now["x"], now["y"])
            if tick % 20 == 0:
                a.attack(guard["cn"])
            tick += 1
            until(lambda: False, 0.1)
        until(lambda: False, 1.0)  # whoever was hit has stopped fighting
        return at if check(time.time() < end, "the guard (level %d) dies at %s" % (guard["level"], at)) else None

    def opens(c, at):
        """How many things c finds in the body there, 0 if he can't open it."""
        c.text.clear()
        c.use(*at)
        until(lambda: not c.con_cnt, 3)  # a click closes the window that is open
        until(lambda: c.container or heard(c, "denied") or heard(c, "nothing for you"), 8)
        until(lambda: False, 0.3)
        return len(c.container)

    for name in ("Fighttest", "Healtest"):
        god.say("/god " + name)
        check(until(lambda: heard(god, "Set %s god to on" % name) or heard(god, "Set flag on %s to on" % name), 20), "%s may use god commands" % name)
    until(lambda: False, 0.5)
    for c in (a, b):
        c.say("/immortal")
        until(lambda: heard(c, "Immortal is o"))
        if heard(c, "Immortal is off"):
            c.say("/immortal")
        c.loot(0, bytes([ac.LOOT_AREA]))
    b.say("/invite Fighttest")
    until(lambda: a.party_invites())
    a.say("/accept")
    check(until(lambda: len(a.party() or {}) == len(b.party() or {}) == 2), "Healtest and Fighttest are in a party")

    # Healtest has auto looting on: he gets his share and only that
    b.loot(0, bytes([ac.LOOT_AUTO]))
    gold = silver(b)
    at = slay(a, b)
    if at:
        beside(b, *at)
        check(until(lambda: silver(b) == gold + 6), "auto looting takes Healtest's share (%d -> %d silver)" % (gold, silver(b)))
        gold = silver(a)
        check(until(lambda: a.loot_shares().get(at) == 1, 3) and opens(a, at) >= 1, "and leaves Fighttest's (%r)" % a.loot_shares())
        a.loot(3)
        check(until(lambda: silver(a) == gold + 6), "who takes it himself (%d -> %d)" % (gold, silver(a)))
    b.loot(0, bytes([ac.LOOT_AREA]))

    at = slay(a, b)
    if at:
        beside(god, *at)
        check(until(lambda: a.loot_shares().get(at) == b.loot_shares().get(at) == 1, 3), "both are told that there is something for them at %s (%r, %r)" % (at, a.loot_shares(), b.loot_shares()))
        check(not god.loot_shares(), "a stranger isn't (%r)" % god.loot_shares())
        n, m = opens(a, at), opens(b, at)
        check(1 <= n <= 4 and 1 <= m <= 4 and a.container, "both open the body, each finds money and what his dice gave him of sword, armor and helmet (%d and %d things)" % (n, m))
        check(opens(god, at) == 0 and heard(god, "Permission denied"), "a stranger may not open it")
        gold, bag, theirs = silver(b), len(b.items), dict(a.container)
        b.loot(3)
        check(until(lambda: silver(b) == gold + 6 and len(b.items) == bag + m - 1), "Healtest takes everything: 6 silver, 90%% of 7, and his gear (%d -> %d silver, %d -> %d things)" % (gold, silver(b), bag, len(b.items)))
        check(until(lambda: not b.con_cnt) and until(lambda: b.loot_shares().get(at) == 0), "the window closes, nothing is left for Healtest (%r)" % b.loot_shares())
        check(a.container == theirs, "Fighttest's window still shows all of his share")
        check(opens(b, at) == 0 and heard(b, "nothing for you"), "Healtest can't open it a second time (%r)" % b.text[-2:])
        # what is his stays his: without the party, and with the other one gone to another area
        b.say("/party leave")
        until(lambda: a.party() == {})
        beside(b, 132, 172, 3)
        until(lambda: False, 5.0)  # an empty body would vanish in this time
        gold, bag = silver(a), len(a.items)
        check(a.loot_shares().get(at) == 1 and opens(a, at) == n, "the party is over, Healtest in Aston: Fighttest's share still lies there")
        a.loot(3)
        check(until(lambda: silver(a) == gold + 6 and len(a.items) == bag + n - 1), "and he takes it (%d -> %d silver)" % (gold, silver(a)))
        check(until(lambda: at not in a.loot_shares(), 8), "then the body goes (%r)" % a.loot_shares())

    # on his own everything is as it always was
    at = slay(a)
    if at:
        beside(b, *at)
        check(not a.loot_shares() and not b.loot_shares(), "a kill without a party has no shares")
        check(opens(b, at) == 0 and heard(b, "Permission denied"), "only the killer may open the body")
        n, gold = opens(a, at), silver(a)
        a.loot(3)
        check(n >= 4 and until(lambda: silver(a) == gold + 7), "and finds the whole 7 silver (%d things, %d -> %d)" % (n, gold, silver(a)))

    for c in (b, a):
        c.say("/immortal")
        beside(c, 126, 179)  # a blue square
        c.say("/god " + c.name.decode())
    beside(god, 126, 179)
    until(lambda: False, 0.5)
    for c in clients:
        c.say("/logout")
    until(lambda: False, 1.0)
    for c in clients:
        c.close()


def next_body(g, near, fight, switches):
    """With area looting the window stays open while a body in reach has
    something in it, also after the emptied body it was opened on is gone
    (that takes up to 5 seconds)."""
    switches(ac.LOOT_AREA)
    quiet(g, "hold")  # so the bodies lie where they stood, round him
    knights = [call(g, "mad_knight", g.x + dx, g.y + dy) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))]  # always have armor and a sword
    for cn in knights:
        if [c for c in near(("Mad Knight",), 8) if c["cn"] == cn]:  # a blow at one may have slain the next
            check(fight(cn), "a Mad Knight dies")
    bodies = lambda: [(x, y) for y in range(g.y - 3, g.y + 4) for x in range(g.x - 3, g.x + 4) if (g.tile(x, y) or {}).get("isprite", 0) >= 100000]
    g.wait_for(lambda: len(bodies()) >= 4, 5)
    lie = bodies()
    if not check(len(lie) > 1, "several bodies lie together (%r)" % lie):
        return

    def others():
        """How much lies in the other open bodies."""
        last = (g.loot_answers(2) or [b"\0"])[-1]
        n, at = 0, 1
        for _ in range(last[0]):
            n += last[at + 4]
            at += 5 + 5 * last[at + 4]
        return n

    g.ext.clear()
    g.use(*lie[-1])
    check(g.wait_for(lambda: g.container and others(), 10), "their bodies open together (%r, %d things in the others)" % (g.container, others()))
    left = len(g.container) + others()
    for _ in range(min(3, len(lie) - 1)):  # not all: 40 things fit into the backpack
        for slot in list(g.container):
            g.take_fast(slot)
            left -= 1
        if not check(g.wait_for(lambda: g.container and len(g.container) + others() == left, 10), "the opened body is empty, the window goes on with the next and still has the other %d things (%r, %d in the others)" % (left, g.container, others())):
            break
    g.loot(0, bytes([0]))
    check(g.wait_for(lambda: not g.con_cnt, 5), "without area looting there is no next body, the window closes")


def meet_lydia(name):
    """Log in one of the test's god characters and walk up to Lydia (area 1)."""
    c = ac.Client(HOST, name, PASSWORD, log=log)
    c.connect(timeout=30)
    c.pump(1.0)
    c.say("/create treasure_11")  # her potion, on the cursor
    check(c.wait_for(lambda: c.citem is not None, 5), "%s has the potion" % name)
    c.say("/goto 103 129")
    check(c.wait_for(lambda: c.find_character("Lydia") is not None, 10), "%s sees Lydia" % name)
    return c, (c.find_character("Lydia") or {"cn": 0})["cn"]


def dialogue():
    """Lydia's quest (docs/dialogue.md) twice: only through the window's
    choices, and only by typing and handing over, which gets no window or
    marker messages at all."""
    said = lambda c, text: any(text in line for line in c.text)
    chatter = lambda c: [sub for sub, _ in c.ext if sub in (ac.EXT_SV_MARKER, ac.EXT_SV_DIALOG)]

    c, lydia = meet_lydia("Dialogtest")
    c.subscribe_dialog()
    check(c.wait_for(lambda: c.marker(lydia) == 2, 5), "Lydia's marker says the potion can be handed in (%d)" % c.marker(lydia))
    page = c.open_dialog(lydia)
    if check(page and page["kind"] == "page", "clicking Lydia opens a window (%r)" % page):
        check("my head" in page["text"] and "fled west" in page["text"], "with her whole briefing")
        check(page["quests"] and page["quests"][0]["title"] == "Lydia's Potion" and page["quests"][0]["have"] == 1, "and the quest: %r" % page["quests"])
        page = c.choose(page, "Hand over the potion")
        check(page and page["kind"] == "page" and "feels so much better" in page["text"], "handing in gets her thanks (%r)" % page)
        check(said(c, "feels so much better"), "which she also says aloud")
        check(c.wait_for(lambda: c.marker(lydia) == 0, 5), "her marker goes (%d)" % c.marker(lydia))
        page = c.choose(page, "Farewell")
        check(page and page["kind"] == "close" and page["reason"] == 5, "farewell closes the window")
        page = c.open_dialog(lydia)
        if check(page and page["kind"] == "page", "it opens again"):
            c.say("/goto 125 150")
            check(c.wait_for(lambda: c.dialogs()[-1]["kind"] == "close", 5), "leaving closes the window (%r)" % c.dialogs()[-1])
    check(c.open_dialog(60000)["reason"] == 8, "nobody there: no window")
    logout(c)

    c, lydia = meet_lydia("Typetest")
    check(c.wait_for(lambda: said(c, "fled west"), 60), "Lydia tells her story line by line")
    c.text.clear()
    c.say("Lydia, repeat")
    check(c.wait_for(lambda: said(c, "horrible headache"), 20), "and again when asked to repeat")
    c.give(lydia)
    check(c.wait_for(lambda: said(c, "feels so much better"), 20), "takes the potion")
    check(c.wait_for(lambda: said(c, "Quest done: Lydia's Potion. You received "), 5), "and the reward is told")
    check(not chatter(c), "a client that didn't subscribe gets no markers or windows (%r)" % chatter(c))
    logout(c)


def quest_log():
    """The quest log's messages (docs/questlog.md) through the first quest, from James to Lydia."""
    spoke = lambda c: [sub for sub, _ in c.ext if sub == ac.EXT_SV_QUESTS]
    place = lambda c: [(p["area"], p["x"], p["y"], p["radius"]) for p in c.quest_step(0).get("places", [])]

    c = ac.Client(HOST, "Questtest", PASSWORD, log=log)
    c.connect(timeout=30)
    c.pump(2.0)
    check(not spoke(c), "no quest log messages before the client asks")
    c.send_ext(ac.EXT_CL_QUESTS, bytes([1, 1]))
    check(c.wait_for(lambda: c.quest_messages("start"), 5) and not c.quest_messages("start")[0]["guide"], "asking for it starts the quest log, the guide is off")
    c.say("/goto 124 181")
    check(c.wait_for(lambda: c.quest_step(0), 60), "James's quest comes into the log")
    step = c.quest_step(0)
    check("ask how she is" in step.get("text", "") and step["name"] == "Lydia's Potion" and place(c) == [(1, 100, 129, 0)], "its first step is a visit to Lydia (%r)" % step)
    way = c.ask_way()
    check(way and way["answer"] == 0 and way["qnr"] == 0 and way["points"], "there is a way to her (%r)" % way)
    if way and way["points"]:
        check(way["end"] == 0 and max(abs(way["points"][-1][0] - 100), abs(way["points"][-1][1] - 129)) <= 1, "it ends beside her")

    c.say("/goto 103 129")
    check(c.wait_for(lambda: "thieves" in c.quest_step(0).get("text", ""), 60), "she wants her potion back (%r)" % c.quest_step(0))
    check(place(c) == [(1, 82, 156, 14)], "the thieves are marked with a circle (%r)" % place(c))
    c.say("/create treasure_11")
    check(c.wait_for(lambda: c.quest_step(0).get("flags", 0) & 1, 5) and place(c) == [(1, 100, 129, 0)], "with the potion he can hand it in (%r)" % c.quest_step(0))
    c.send_ext(ac.EXT_CL_QUESTS, bytes([2, 0, 1]))
    c.send_ext(ac.EXT_CL_QUESTS, bytes([3, 1]))
    check(c.wait_for(lambda: c.quest_step(0)["flags"] & 2, 5), "he hides the quest")
    way = c.ask_way()
    check(way and way["answer"] == 4, "the guide has nothing left to lead to (%r)" % way)
    c.pump(1.5)
    way = c.ask_way(0)
    check(way and way["answer"] in (0, 1) and way["qnr"] == 0, "unless he asks for the hidden quest (%r)" % way)
    lydia = (c.find_character("Lydia") or {"cn": 0})["cn"]
    c.give(lydia)
    check(c.wait_for(lambda: {"kind": "gone", "qnr": 0, "done": 1} in c.quest_messages("gone"), 20), "handed in, it leaves the log")
    logout(c)

    time.sleep(2.0)
    c = ac.Client(HOST, "Questtest", PASSWORD, log=log)
    c.connect(timeout=30)
    c.pump(2.0)
    c.send_ext(ac.EXT_CL_QUESTS, bytes([1, 1]))
    check(c.wait_for(lambda: c.quest_messages("start"), 5) and c.quest_messages("start")[0]["guide"] == 1, "the next login remembers that the guide is on")
    c.pump(1.5)
    check(not c.quest_step(0), "and the quest is not in the log")
    logout(c)


def first_hour():
    """What helps a newcomer (docs/starter-gear.md): hints, each once, the word
    from Aston at level 8 and the blue square beside the road there."""
    hints = lambda c, words: [t for t in c.text if t.startswith("#") and words in t]

    def enter():
        c = ac.Client(HOST, "Hinttest", PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        c.send_ext(ac.EXT_CL_QUESTS, bytes([1, 1]))
        return c

    c = enter()
    check(c.wait_for(lambda: hints(c, "Welcome to Astonia 4, Hinttest"), 30), "a newcomer is welcomed (%r)" % c.text[-5:])
    c.pump(7.0)  # none comes within five seconds of another, and he has killed both by then
    c.say("/goto 79 161")
    check(c.wait_for(lambda: hints(c, "two at once"), 30), "two thieves close together bring the hint about it (%r)" % c.text[-5:])

    c.say("/exp Hinttest %d" % (8 ** 4 - c.exp))
    c.pump(0.5)
    c.say("/goto 131 91")
    check(c.wait_for(lambda: "Aston" in c.quest_step(10).get("text", ""), 60), "Logain sends him to Aston at level 8 (%r)" % c.quest_step(10))
    check([(p["area"], p["x"], p["y"]) for p in c.quest_step(10).get("places", [])] == [(3, 212, 240)], "the mark is on Seymour (%r)" % c.quest_step(10))
    way = c.ask_way(10)
    check(way and way["answer"] == 0 and way["points"], "and there is a way to him from the tavern (%r)" % way)

    quiet_area(1, "on")  # the wolves beside the road
    c.say("/goto 87 36")
    check(c.wait_for(lambda: (c.x, c.y) == (87, 36), 10), "beside the road to Aston (%r,%r)" % (c.x, c.y))
    check(walk(c, 83, 36) and c.wait_for(lambda: any("Rest area reached" in t for t in c.text), 5), "a blue square lies there (%r)" % c.text[-5:])
    shown = [t for t in c.text if t.startswith("#") and not t[1:2].isdigit()]
    check(len(shown) == len(set(shown)), "no hint came twice (%r)" % shown)
    check(logout(c) is not None, "and he can log out on it")

    c = enter()
    c.pump(15.0)
    check((c.x, c.y) == (83, 36), "he comes back there (%r,%r)" % (c.x, c.y))
    check(not hints(c, "Welcome"), "the welcome does not come again")
    logout(c)
    quiet_area(1, "off")


def imperial_vault():
    """The three quests of the Imperial Vault (docs/vault.md), one inside the other, unseen by the guards but for the officer with the key."""
    c = ac.Client(HOST, "Vaulttest", PASSWORD, log=log)
    c.connect(timeout=30)
    c.pump(1.0)

    def ask():  # every area server wants to be asked again
        c.subscribe_dialog()
        c.send_ext(ac.EXT_CL_QUESTS, bytes([1, 1]))

    def goto(x, y):
        c.say("/goto %d %d" % (x, y))
        return check(c.wait_for(lambda: max(abs(c.x - x), abs(c.y - y)) <= 2, 10), "stands at %d,%d (%r,%r)" % (x, y, c.x, c.y))

    def search(x, y, text):
        """Use something until it says so: the way there can take a moment."""
        c.text.clear()
        c.use(x, y)
        return check(c.wait_for(lambda: any(text in line for line in c.text), 10), "%d,%d: %s (%r)" % (x, y, text, c.text[-3:]))

    def talk(name, text, label=None):
        c.wait_for(lambda: c.find_character(name), 10)
        c.say("/invisible")  # off: he doesn't talk to somebody he can't see
        c.pump(0.5)
        page = c.open_dialog((c.find_character(name) or {"cn": 0})["cn"])
        if label and page and page["kind"] == "page":
            page = c.choose(page, label)
        check(page and text in page.get("text", ""), "%s: %s (%r)" % (name, text, page))
        c.say("/invisible")

    def step(qnr, text, area, x, y):
        said = lambda: text in c.quest_step(qnr).get("text", "") and (area, x, y) in [(p["area"], p["x"], p["y"]) for p in c.quest_step(qnr)["places"]]
        check(c.wait_for(said, 5), "quest %d: %s (%r)" % (qnr, text, c.quest_step(qnr)))

    c.say("/setlevel 26")
    c.say("/invisible")
    c.say("/infrared")
    c.say("/goto 129 172 3")
    check(c.wait_for(lambda: c.find_character("Carlos"), 20), "sees Carlos")
    ask()
    talk("Carlos", "Please report to Rouven")
    step(61, "Talk to Rouven", 26, 67, 225)
    c.say("/invisible")  # who stays hears him begin with the staff, and who leaves then must still be able to hand over the scroll
    check(c.wait_for(lambda: any("I have another mission for thee" in t for t in c.text), 30), "Carlos goes on with his other quest")
    c.say("/invisible")
    goto(142, 172)
    c.use(142, 171)
    check(c.wait_for(lambda: c.find_character("Rouven"), 20), "the stairs next door lead to Rouven")
    ask()
    goto(67, 227)
    talk("Rouven", "through the left door")
    step(62, "armory", 26, 60, 146)
    goto(25, 145)
    c.move(23, 145)
    check(c.wait_for(lambda: max(abs(c.x - 113), abs(c.y - 149)) <= 2, 10), "behind the armory it goes into the tunnel (%r,%r)" % (c.x, c.y))
    goto(53, 148)
    search(53, 146, "report back to Rouven")
    step(62, "Tell Rouven", 26, 67, 225)
    goto(67, 227)
    talk("Rouven", "chronicles of Seyan I")
    step(63, "archives", 26, 98, 170)
    goto(98, 158)
    search(98, 156, "you find the Journal of Seyan I")
    search(98, 156, "nothing of interest")
    goto(67, 227)
    talk("Rouven", "Take this key", "Hand over the journal")
    step(61, "officer", 26, 67, 176)
    c.swap(next(n for n in range(30, 110) if n not in c.items))  # the key is in his hand, and only an empty one takes things from a body
    check(c.wait_for(lambda: c.citem is None, 5), "puts the key away (%r)" % (c.citem,))
    goto(67, 211)
    c.use(67, 209)
    c.pump(2.0)
    c.move(67, 206)
    check(c.wait_for(lambda: c.y <= 207, 5), "Rouven's key opens the treasury (%r,%r)" % (c.x, c.y))
    goto(67, 179)
    officer = c.find_character("Vault Officer")
    if check(officer, "the officer is there"):
        c.say("/setskill Vaulttest Attack 200")
        c.say("/setskill Vaulttest Hand 200")
        c.say("/setskill Vaulttest Strength 200")
        body = (0, 0)
        for _ in range(60):
            now = c.find_character("Vault Officer")
            if not now:
                break
            body = (now["x"], now["y"])
            c.attack(now["cn"])
            c.say("/heal")
            c.pump(0.5)
        check(not c.find_character("Vault Officer"), "he dies at %r" % (body,))
        c.use(*body)
        check(c.wait_for(lambda: c.container, 10), "his body opens")
        for slot in list(c.container):
            c.take_fast(slot)
            c.pump(0.3)
    step(61, "shelves in the emperor's own vault", 26, 62, 188)
    goto(67, 186)
    c.use(67, 187)
    c.pump(2.0)
    c.move(67, 189)
    check(c.wait_for(lambda: c.y >= 188, 5), "the officer's key opens the emperor's vault (%r,%r)" % (c.x, c.y))
    search(62, 188, "you find the Magic Ritual")
    c.say("/goto 129 172 3")
    check(c.wait_for(lambda: c.find_character("Carlos"), 20), "back to Carlos")
    ask()
    c.text.clear()
    talk("Carlos", "emperor's name", "Hand over the scroll")
    check(c.wait_for(lambda: any("The Imperial Vault. You received " in line for line in c.text), 5), "and is paid (%r)" % c.text[-3:])
    logout(c)


def dialogues_elsewhere():
    """The window in Exkordon, the forest and the nomad plains: papers handed
    in one by one, a book in the library, a word that is a choice, an NPC
    that shares its driver."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)

    slot = next(n for n in range(30, 70) if n not in g.items)
    held = g.citem is not None
    if held:  # left over from the tests before: the papers need his hand
        g.swap(slot)
        check(g.wait_for(lambda: g.citem is None, 5), "his hand is empty (%r)" % (g.citem,))

    def visit(name, x, y, area, night=None):
        changes = g.area_changes
        g.say("/goto %d %d %d" % (x, y, area))
        g.wait_for(lambda: g.area_changes > changes and g.login_done and g.find_character(name) is not None, 10 if night else 30)
        if night and not g.find_character(name):  # he has gone home
            g.say("/goto %d %d" % night)
            g.wait_for(lambda: g.find_character(name) is not None, 10)
        npc = g.find_character(name)
        check(npc is not None, "sees %s (at %s)" % (name, (g.x, g.y)))
        g.subscribe_dialog()
        return (npc or {"cn": 0})["cn"]

    sanwyn = visit("Sanwyn", 54, 112, 17)
    check(g.wait_for(lambda: g.marker(sanwyn) == 1, 5), "Sanwyn has a quest (%d)" % g.marker(sanwyn))
    page = g.open_dialog(sanwyn)
    if check(page and page["kind"] == "page" and page["quests"] and page["quests"][0]["need"] == 3, "her window (%r)" % page):
        for nr, label in enumerate(("first", "second", "third"), 1):
            check(g.citem is None, "nothing in his hand before paper %d (%r)" % (nr, g.citem))
            g.say("/create palace_note%d" % nr)
            check(g.wait_for(lambda: g.citem is not None, 5), "a paper from the palace")
            page = g.open_dialog(sanwyn)
            labels = [c["label"] for c in page["choices"]] if page and page["kind"] == "page" else []
            if not check(any(label in t for t in labels), "she takes the %s paper (%r)" % (label, labels)):
                break
            page = g.choose(page, label)
            check(g.wait_for(lambda: g.citem is None, 5), "and has it now")
        check(page and page["kind"] == "page" and "Dirty hands indeed" in page["text"], "the third paper finishes her quest (%r)" % page)

    # a book in the library has a text (docs/story-texts.md)
    g.say("/goto 6 63")
    check(g.wait_for(lambda: (g.x, g.y) == (6, 63), 10), "in the library of Exkordon (at %s)" % ((g.x, g.y),))
    g.text.clear()
    g.use(5, 63)
    check(g.wait_for(lambda: any(" by " in t or "Anonymous" in t for t in g.text), 5) and not any("After reading the title" in t for t in g.text), "a book to read (%r)" % g.text[-2:])
    g.pump(1.0)

    william = visit("William", 183, 126, 16, (176, 121))
    for _ in range(10):  # morning and evening he is on his way between his hut and the fire
        page = g.open_dialog(william)
        if not page or page["kind"] != "close" or page["reason"] not in (1, 2):
            break
        log("William has gone on (%r), after him" % page)
        g.say("/goto William")
        g.pump(0.5)
    if check(page and page["kind"] == "page" and page["quests"] and page["quests"][0]["need"] == 21, "William tells of the bears (%r)" % page):
        page = g.choose(page, "Imp")
        check(page and page["kind"] == "page" and page["text"], "and of the imp, by a choice (%r)" % page)
        # he stays while his window is open, wherever he should be at this hour (dlg_holds(), src/dialogue.c)
        at = lambda: next(((c["x"], c["y"]) for c in g.characters() if c["cn"] == william), None)
        infrared(g, True)  # it may be night
        spot = None
        for dx, dy in ((0, 2), (2, 0), (0, -2), (-2, 0), (2, 2), (-2, 2), (2, -2), (-2, -2)):  # the first with room for him and no wall between
            told = len(g.text)
            g.say("/quiet put %d %d %d" % (william, g.x + dx, g.y + dy))
            g.wait_for(lambda: any(t.startswith("Quiet: ") for t in g.text[told:]), 10)
            if any("stands at" in t for t in g.text[told:]) and g.wait_for(lambda: at() == (g.x + dx, g.y + dy), 2):
                spot = (g.x + dx, g.y + dy)
                break
        check(spot, "William is somewhere else (at %r)" % (at(),))
        g.pump(5.0)
        check(at() == spot, "he stays while they talk (at %r)" % (at(),))
        if page:
            g.choose(page, "Farewell")
        check(g.wait_for(lambda: at() != spot, 45), "and goes to his place when they have finished (at %r)" % (at(),))
        infrared(g, False)
    check(g.wait_for(lambda: g.marker(william) == 3, 5), "then he waits (%d)" % g.marker(william))

    kalanur = visit("Kalanur", 230, 236, 19)
    page = g.open_dialog(kalanur)
    check(page and page["kind"] == "page" and page["quests"] and page["quests"][0]["need"] == 100 and any("Llakal Sla" in c["label"] for c in page["choices"]), "Kalanur wants salt (%r)" % page)

    changes = g.area_changes
    g.say("/goto 126 179 1")
    check(g.wait_for(lambda: g.area_changes > changes and g.login_done, 30), "back in Cameron")
    g.pump(1.0)
    if held:
        g.swap(slot)
        check(g.wait_for(lambda: g.citem is not None, 5), "and holds what he held before")
    logout(g)


def recovery():
    """Item recovery (src/recovery.c, docs/recovery.md): three swords go into
    the trash bin, an enhanced one among them, survive a new login, come back exactly as they were, and
    a second recovery is refused."""
    def enter():
        g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
        g.connect(timeout=30)
        g.pump(1.0)
        return g

    def describe(slot):
        n = len(g.text)
        g.look_inv(slot)
        g.wait_for(lambda: any(t.endswith("c5.") for t in g.text[n:]), 5)  # its last line
        return [t for t in g.text[n:] if "ITEMDESC" not in t]

    def destroy(name, strength=0):
        """Creates an item and bins it. Returns its sprite and description."""
        slot = free_slot(g)
        g.say("/create " + name)
        g.wait_for(lambda: g.citem is not None, 5)
        if strength:
            n = len(g.text)
            g.say("/itemmod 2 Strength %d" % strength)
            g.wait_for(lambda: any("Base Value" in t for t in g.text[n:]), 5)
        g.swap(slot)
        g.wait_for(lambda: slot in g.items, 5)
        sprite, text = g.items[slot][0], describe(slot)
        g.swap(slot)
        g.wait_for(lambda: g.citem is not None and slot not in g.items, 5)
        g.junk()
        check(g.wait_for(lambda: g.citem is None, 5), "%s goes into the trash bin" % name)
        return sprite, text

    def said(words, since):
        return g.wait_for(lambda: any(words in t for t in g.text[since:]), 5)

    g = enter()
    if g.citem:  # worn_items() leaves its breastplate on the cursor
        g.junk()
        g.wait_for(lambda: g.citem is None, 5)
        g.pump(0.5)
    empty_backpack(g)  # three come back at once
    bag, gold = dict(g.items), g.gold
    cheap = destroy("sword1q3")
    n = len(g.text)
    dear = destroy("sword10q3")
    check(said("/recover", n), "the bin says how to get it back (%r)" % g.text[n:])
    # money can't be recovered, so the bin doesn't take much of it
    n = len(g.text)
    g.say("/gold 30")
    g.wait_for(lambda: g.citem is not None, 5)
    g.junk()
    check(said("could not be recovered", n) and g.citem is not None, "the bin refuses 30 gold (%r)" % g.text[n:])
    slot = free_slot(g)
    g.swap(slot)  # goes into the purse
    g.wait_for(lambda: g.citem is None, 5)
    destroy("sword1q1")
    best = destroy("sword1q1", 5)
    check(any("Strength" in t and "+5" in t for t in best[1]) and any("Base Value: 412" in t for t in best[1]), "one was enhanced and worth far more than 25G (%r)" % best[1])
    logout(g)

    g = enter()
    check(g.items == bag, "all are gone from the inventory after a new login")
    check(g.wait_for(lambda: g.gold is not None and gold is not None and g.gold == gold + 738 + 227 + 13 + 835, 5), "the bin paid for all four, at most 8G 35S each (gold %s -> %s)" % (gold, g.gold))
    g.recovery_list()
    check(g.wait_for(lambda: g.recovery_lists(), 5), "answers EXT_CL_RECOVERY with a list")
    wait, items = g.recovery_lists()[-1] if g.recovery_lists() else (None, [])
    check(wait == 0 and [(i[1], i[3]) for i in items] == [(best[0], 835), (dear[0], 738), (cheap[0], 227)], "it has the enhanced sword first, then the dearer one, and not the plain iron one (%r)" % ((wait, items),))
    g.recovery_take(999999)
    check(g.wait_for(lambda: g.recovery_results() == [(3, 1)], 5), "an item that isn't in the list is refused (%r)" % g.recovery_results())

    n = len(g.text)
    g.say("/recover")
    check(said("1: ", n) and said("3: ", n) and not any("4: " in t for t in g.text[n:]), "/recover lists three items (%r)" % g.text[n:])
    n = len(g.text)
    g.say("/recover take 1-3")
    check(said("Recovered 3 items", n) and g.wait_for(lambda: len(g.items) == len(bag) + 3, 5), "/recover take brings all three back (%r)" % g.text[n:])
    new = sorted(s for s in g.items if s not in bag)
    check([(g.items[s][0], describe(s)) for s in new] == [best, dear, cheap], "with the same looks and stats")
    check(g.wait_for(lambda: g.gold == gold + 13, 5), "and what the bin paid for them is returned (gold %s)" % g.gold)

    # used up for 30 days, also after a new login
    destroy("sword2q3")
    logout(g)
    g = enter()
    check(len(g.items) == len(bag) + 3, "all three are still there after a new login")
    g.recovery_list()
    g.wait_for(lambda: g.recovery_lists(), 5)
    wait, items = g.recovery_lists()[-1] if g.recovery_lists() else (0, [])
    check(29 * 86400 < wait <= 30 * 86400 and len(items) == 1, "the next recovery is 30 days away, the list holds only the new item (%r)" % ((wait, items),))
    if items:
        g.recovery_take(items[0][0])
        check(g.wait_for(lambda: g.recovery_results() == [(2, 1)], 5), "a second recovery is refused (%r)" % g.recovery_results())
    n = len(g.text)
    g.say("/recover")
    said("again in", n)
    g.say("/recover take 1")
    check(said("again in 30 days", n), "in the chat, too (%r)" % g.text[n:])
    g.pump(0.5)
    check(len(g.items) == len(bag) + 3, "and nothing comes back")
    logout(g)


def beside_pentagram(area, name, x, y):
    """Floor beside the pentagram at (x, y). Many are in a wall with one way
    out: /goto onto the pentagram itself fails while a demon steps there, and
    from another area that ends the login."""
    return next(at for at in ((x + 1, y), (x, y + 1), (x - 1, y), (x, y - 1)) if not not_floor(area, name, [at]))


def not_floor(area, name, spots):
    """Those of the spots where nobody can stand by the zone file: a wall, or
    something lies there. /goto then needs luck to find room beside it."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "zones", str(area), name)
    with open(path, encoding="latin-1") as f:
        fields = {part.split('"', 1)[0]: part.splitlines()[1:] for part in f.read().split('field="')[1:]}
    free = lambda lines: lines is not None and not any(line.strip() == "flag=MF_MOVEBLOCK" or line.startswith("it=") for line in lines)
    return [spot for spot in spots if not free(fields.get("%d,%d" % spot))]


def demon_kinds():
    """The kinds of demons in the earth pentagrams (src/demonkind.h): old
    clients see 3.5's demon, a client that says so the three kinds; a big one
    announces its heavy blow, and a caster's fireball hurts from a distance."""
    small, big, caster = 700, 701, 702
    # floor beside some pentagrams of level 2 (demons of level 9 and 10), zones/4/pents.map
    spots = [(92, 11), (109, 11), (67, 15), (77, 15), (107, 18), (67, 17), (122, 18), (82, 18), (91, 24), (100, 24), (107, 24), (115, 25), (74, 29), (82, 30),
             (101, 31), (113, 31), (105, 36), (70, 38), (95, 38), (87, 40), (100, 41), (119, 43), (65, 46), (71, 47), (118, 49), (72, 49), (89, 52), (110, 56)]
    blocked = not_floor(4, "pents.map", spots)
    if not check(not blocked, "every spot of this test is free floor, no wall and no pentagram (not: %r)" % blocked):
        return
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    # monsters run from somebody much stronger, and the level follows from the skills raised so far
    for skill, value in (("Hitpoints", 40), ("Sword", 1), ("Attack", 1)):
        g.say("/setskill Godtest %s %d" % (skill, value))
    g.say("/setlevel 12")
    g.say("/heal")
    g.pump(0.5)

    dist = lambda c: max(abs(c["x"] - g.x), abs(c["y"] - g.y))
    demons = lambda: [c for c in g.characters() if c["name"] == "Demon"]

    def visit(spot):
        g.say("/goto %d %d 4" % spot)
        return g.wait_for(lambda: dist({"x": spot[0], "y": spot[1]}) <= 3 and g.login_done, 30)

    if not check(visit(spots[0]), "goes to the earth pentagrams (at %s)" % ((g.x, g.y),)):
        g.close()
        return
    quiet(g, "on")  # only those he calls
    old = set()
    for group, spot in enumerate(spots[1:4], 1):
        visit(spot)
        g.say("/pents group %d" % group)
        g.use(*pentagram_at(4, "pents.map", *spot))
        g.wait_for(demons, 10)
        g.pump(0.5)
        old |= {c["sprite"] for c in demons()}
    check(old == {27}, "a client that doesn't know the kinds sees 3.5's demon (sprites %s)" % sorted(old))

    g.send_ext(ac.EXT_CL_KINDS, b"\x01")
    g.pump(1.0)
    seen, blow, ball, end, n = {}, None, None, time.time() + 240, 0
    while time.time() < end and not (blow and len(seen) == 3):
        visit(spots[n % len(spots)])
        g.say("/pents group %d" % (2 if blow else 2 + n % 2))  # 2: two small ones and a caster, 3: a big and a small one
        n += 1
        g.say("/heal")
        g.send_ext(ac.EXT_CL_KINDS, b"\x01")  # again: whoever died has logged in anew
        g.pump(0.3)
        g.use(*pentagram_at(4, "pents.map", *spots[(n - 1) % len(spots)]))
        came, stay = time.time(), 2
        while time.time() < min(came + stay, end):
            before = len(g.intents())
            g.pump(0.1)
            here = demons()
            for c in here:
                seen.setdefault(c["sprite"], c["level"])
            if not blow and any(dist(c) < 10 and c["sprite"] == big for c in here): stay = 12  # to see him at work
            blow = blow or next((i for i in g.intents()[before:] if i["kind"] == "heavy blow"), None)

    # Whoever stands beside him hits him too, and nobody could say whose hit it was. So he slays all but the casters
    # around him first, unseen; then they see him, and what he loses while nobody is beside him came from a distance.
    # Quickly, for others keep coming: strong. A kill gives him the level his skills are worth, and demons don't fight
    # who is more than 13 levels above them, so he is level 22 again before they see him.
    for skill in ("Sword", "Attack"):
        g.say("/setskill Godtest %s 100" % skill)
    quiet(g, "hits")
    end = time.time() + 480  # most runs need a quarter of it
    while time.time() < end and not ball:
        spot = spots[n % len(spots)]
        n += 1
        invisible(g, True)
        visit(spot)
        g.send_ext(ac.EXT_CL_KINDS, b"\x01")
        call_group(g, *pentagram_at(4, "pents.map", *spot), 2, 0, 3)
        others = lambda far: sorted((c for c in demons() if c["health"] and c["sprite"] != caster and dist(c) <= far), key=dist)
        stay = min(end, time.time() + 40)
        while time.time() < stay and not ball:
            invisible(g, True)
            while others(8) and time.time() < stay:
                cn = others(8)[0]["cn"]
                g.attack(cn)
                g.wait_for(lambda: cn not in [c["cn"] for c in others(12)], 5)
            g.say("/heal")
            g.pump(0.3)
            if not [c for c in demons() if c["sprite"] == caster and c["health"]]: break
            g.say("/setlevel 22")
            invisible(g, False)
            cast, since, seen_until = 0, time.time(), min(stay, time.time() + 10)
            while time.time() < seen_until and not ball and not others(2):
                hp, area = g.hp, g.area_changes
                g.pump(0.1)
                if any(c["sprite"] == caster and c["action"] in (10, 11) and dist(c) > 1 for c in demons()): cast = time.time()
                if g.hp < hp and g.area_changes == area and time.time() - cast < 2 and not any(dist(c) < 2 for c in demons()): ball = hp - g.hp
            log("seen for %.1f seconds, last throw %.1f seconds ago, %d hp, lost %r; demons (kind, distance, action): %r" % (
                time.time() - since, min(99, time.time() - cast), g.hp, ball, [(c["sprite"], dist(c), c["action"]) for c in demons() if dist(c) < 12]))
    invisible(g, False)
    quiet(g, "off")
    g.say("/pents group 0")
    me = g.find_character("Godtest")
    log("kinds seen (sprite: level): %r after %d pentagrams, we are level %s with %s hp" % (seen, n, me and me["level"], g.hp))
    check(set(seen) == {small, big, caster}, "a client that knows the kinds meets small, big and casting demons (%r)" % seen)
    check(blow and blow["ticks"] >= 36 and blow["radius"] == 1 and blow["x"] and blow["y"], "a big one announces its heavy blow at a tile in time (%r)" % blow)
    check(ball, "a caster's fireball hurts from a distance (%r hp)" % ball)
    for skill in ("Sword", "Attack"):
        g.say("/setskill Godtest %s 1" % skill)
    g.say("/setlevel 12")  # as he was for the next test
    g.say("/goto 128 179 1")
    g.wait_for(lambda: (g.x, g.y) == (128, 179) and g.login_done, 30)
    logout(g)


def dense_pents():
    """Groups at the pentagrams (src/demonkind.h, src/pents.c): they come on
    free tiles near the pentagram, never where the player stands, /pents
    changes to 3.5's one demon and back without a restart, and a crowd is
    pulled together. The swings per demon with either rule and the tick times
    are in the telemetry, which run.sh reads."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    # a warrior for the level 39 and 40 demons, with a sword of 104 points
    for skill, value in (("Hitpoints", 60), ("Strength", 60), ("Agility", 60), ("Intuition", 60), ("Sword", 90), ("Attack", 90), ("Tactics", 50)):
        g.say("/setskill Godtest %s %d" % (skill, value))
        g.pump(0.1)
    if g.citem is not None:  # what he dug out of the Mine
        g.swap(next(n for n in range(BACKPACK_FIRST_SLOT, 110) if n not in g.items))
        g.wait_for(lambda: g.citem is None, 5)
    g.say("/create sword10q3")
    g.wait_for(lambda: g.citem is not None, 5)
    sword = g.citem and g.citem[0]
    g.swap(6)
    check(g.wait_for(lambda: g.items.get(6) and g.items[6][0] == sword, 5), "wields a sword of the tenth tier (%r)" % (g.items.get(6),))
    g.say("/heal")
    g.text.clear()
    g.say("/immortal")
    g.wait_for(lambda: any("Immortal is" in t for t in g.text), 5)
    if any("Immortal is off" in t for t in g.text):
        g.say("/immortal")

    spots = [(55, 6), (32, 10), (19, 12), (17, 16), (10, 19), (43, 21), (12, 24), (26, 30), (9, 32), (14, 34), (51, 39), (22, 41), (11, 46), (44, 47), (14, 52), (46, 55), (30, 58)]
    far = lambda c, x, y: max(abs(c["x"] - x), abs(c["y"] - y))
    demons = lambda x, y, size: [c for c in g.characters() if c["name"] == "Demon" and c["health"] and far(c, x, y) <= size]

    def visit(x, y):
        g.say("/goto %d %d 7" % beside_pentagram(7, "fire_pents.map", x, y))
        return g.wait_for(lambda: far({"x": x, "y": y}, g.x, g.y) <= 4 and g.login_done, 30)

    def rules(name):
        g.text.clear()
        g.say("/pents " + name)
        return g.wait_for(lambda: any("Pentagrams here are %s" % name in t for t in g.text), 5)

    def hunt(seconds, enough=lambda: False):
        """Goes from pentagram to pentagram, uses it and slays whoever is near. The most demons in view at once."""
        end, n, most = time.time() + seconds, 0, 0
        while time.time() < end and not enough():
            x, y = spots[n % len(spots)]
            n += 1
            visit(x, y)
            g.pump(0.2)
            g.use(x, y)
            g.pump(1.0)
            stay = min(end, time.time() + 25)
            while time.time() < stay:
                near = sorted(demons(g.x, g.y, 7), key=lambda c: far(c, g.x, g.y))
                most = max(most, len(demons(g.x, g.y, 40)))
                if not near:
                    break
                cn = near[0]["cn"]
                g.attack(cn)
                g.wait_for(lambda: not [c for c in g.characters() if c["cn"] == cn and c["health"]], 6)
        return most

    if not check(visit(*spots[0]), "goes to the fire pentagrams (at %s)" % ((g.x, g.y),)):
        g.close()
        return
    exp = g.exp
    quiet(g, "on")
    g.say("/pents group 1")  # three small ones
    most = hunt(30)
    check(g.exp > exp and most >= 3, "slays groups at the fire pentagrams (%d exp, up to %d demons in view)" % (g.exp - exp, most))

    # those that come when he touches the pentagram
    g.text.clear()
    g.say("/invisible")  # nobody else comes along
    check(g.wait_for(lambda: any("Invisible is on" in t for t in g.text), 5), "is invisible")
    g.send_ext(ac.EXT_CL_KINDS, b"\x01")
    quiet(g, "hold")
    sizes, wrong = [], []
    for x, y in spots[:6]:
        visit(x, y)
        g.pump(0.3)
        new = call_group(g, x, y, 1, 0, 3, beside=(*beside_pentagram(7, "fire_pents.map", x, y), 7)).values()
        sizes.append(len(new))
        wrong += [(c["x"], c["y"]) for c in new if (c["x"], c["y"]) == (g.x, g.y)]
    check(min(sizes) >= 3 and not wrong, "touched pentagrams call groups of three, nobody on top of him (sizes %r, wrong %r)" % (sizes, wrong))
    g.say("/invisible")
    quiet(g, "off")

    if check(rules("old"), "/pents old (%r)" % g.text[-2:]):
        g.pump(8.0)
        g.send_ext(ac.EXT_CL_KINDS, b"\x01")
        exp = g.exp
        hunt(45)
        if g.exp == exp:  # a 3.5 demon takes about 20 seconds: usually two in this time, now and then none
            hunt(180, lambda: g.exp > exp)
        check(g.exp > exp, "slays 3.5's demons after the switch (%d exp)" % (g.exp - exp))
        # demons follow him for 20 tiles, from a dozen pentagrams: count away from where the hunt ended, and not next door each time
        far_off, seen, groups = [(g.x, g.y)], [], set()
        for x, y in spots:
            if far({"x": x, "y": y}, *far_off[0]) <= 20 or any(far({"x": x, "y": y}, *spot) <= 12 for spot in far_off[1:]):
                continue
            far_off.append((x, y))
            visit(x, y)
            g.pump(0.3)
            seen.append(len(demons(x, y, 2)))
            # at the pentagram: the demons that stand about on their own keep their kind; the map may show who was in view before
            kinds = lambda: {(c["x"], c["y"], c["sprite"]) for c in demons(x, y, 3) if c["sprite"] in range(700, 709)}
            g.wait_for(lambda: not kinds(), 5)
            groups |= kinds()
        check(not groups, "nobody of the groups is left after /pents old (%r)" % sorted(groups))
        check(seen and max(seen) <= 2, "one demon to a pentagram (at the pentagrams: %r)" % seen)
        check(rules("dense"), "/pents dense")
    g.say("/immortal")
    g.pump(0.3)
    g.say("/goto 128 179 1")
    g.wait_for(lambda: (g.x, g.y) == (128, 179) and g.login_done, 30)
    logout(g)


def piercing():
    """A player's Frostbolt and lightning ball go through a demon and hurt the one
    behind it (shot_ends() in src/effect.c; directions, walls and players are in
    tests/unit/piercing_test.c). The two stand 4 tiles apart: neither the bolt's
    aura nor lightning would reach the second if the shot ended at the first."""
    V_FREEZE = 29
    m = ac.Client(HOST, "Pulsetest", PASSWORD, log=log)
    m.connect(timeout=30)
    m.pump(1.0)
    for skill, value in (("Mana", 100), ("Wisdom", 60), ("Intuition", 60), ("Lightning", 60), ("Freeze", 60)):
        m.say("/setskill Pulsetest %s %d" % (skill, value))
        m.pump(0.1)
    check(m.wait_for(lambda: (m.mana or 0) >= 30, 120), "a mage with mana (%r)" % m.mana)
    x, y = FIRE_HALL
    m.say("/goto %d %d 7" % (x - 4, y))
    require(m.wait_for(lambda: m.login_done and (m.x, m.y) == (x - 4, y), 30), "in the fire pentagrams (at %s)" % ((m.x, m.y),))
    invisible(m, True)
    infrared(m, True)  # no light down here but what somebody carries
    m.say("/classpicks on")  # for the bolt
    quiet(m, "on", "hold")
    a, b = (call(m, "penter34", at, y) for at in (x, x + 4))
    at = lambda cn: next((c for c in m.characters() if c["cn"] == cn), None)
    check(m.wait_for(lambda: at(a) and at(b), 10), "two demons stand in a line, 4 and 8 tiles from him (%r, %r)" % (at(a), at(b)))
    for what, shoot in (("a Frostbolt", lambda: m.send_ext(ac.EXT_CL_CLASS, struct.pack("<BBH", 4, V_FREEZE, b))), ("and so does a lightning ball", lambda: m.send(struct.pack("<BHH", ac.CL_BALL, x + 4, y)))):
        was = [at(cn)["health"] for cn in (a, b)]
        shoot()
        hurt = m.wait_for(lambda: all(at(cn) and at(cn)["health"] < health for cn, health in zip((a, b), was)), 10)
        check(hurt, "%s goes through a demon and hits the one behind it (health %r to %r)" % (what, was, [at(cn) and at(cn)["health"] for cn in (a, b)]))
        m.pump(1.5)  # until that shot is over
    quiet(m, "off")
    m.say("/classpicks off")
    invisible(m, False)
    m.say("/goto 126 179 1")
    m.wait_for(lambda: m.login_done and (m.x, m.y) == (126, 179), 30)
    logout(m)


def pulse():
    """Pulse (src/pulse.h): every mage has it, also one made before it came
    back; outside dense pentagrams it is refused and costs nothing; in them it
    slays weakened demons near the mage and their life becomes his mana."""
    V_PULSE = 44

    def enter():
        m = ac.Client(HOST, "Pulsetest", PASSWORD, log=log)
        m.connect(timeout=30)
        m.pump(1.0)
        return m

    m = enter()
    check(m.values.get(V_PULSE) == 1, "a new mage has Pulse 1 (%r)" % m.values.get(V_PULSE))
    m.say("/setskill Pulsetest Pulse 0")
    check(m.wait_for(lambda: m.values.get(V_PULSE) == 0, 5), "a mage without Pulse")
    logout(m)
    m = enter()
    check(m.values.get(V_PULSE) == 1, "gets it at the next login (%r)" % m.values.get(V_PULSE))

    # his first exp gives him the level these are worth, and the level 39 demons run from whoever is more than 13 levels above them
    for skill, value in (("Mana", 85), ("Wisdom", 45), ("Intuition", 50), ("Lightning", 45), ("Pulse", 110)):
        m.say("/setskill Pulsetest %s %d" % (skill, value))
        m.pump(0.1)
    m.say("/heal")
    m.pump(0.5)
    full = m.mana

    def told(text):
        return any(text in t for t in m.text)

    m.text.clear()
    m.self_spell(ac.CL_PULSE)
    check(m.wait_for(lambda: told("Pulse works only on pentagram demons"), 5) and m.mana >= full, "Pulse is refused in Cameron and costs nothing (mana %s of %s)" % (m.mana, full))
    check(m.wait_for(lambda: m.mana >= 75, 120), "a mage at rest has his mana back (%s)" % m.mana)  # /heal gives none
    m.say("/immortal")
    m.wait_for(lambda: told("Immortal is"), 5)
    if told("Immortal is off"):
        m.say("/immortal")
    potions = []  # nobody gets mana back in a fight, and the demons never leave him alone
    for _ in range(3):
        slot = free_slot(m)
        m.say("/create mana_potion3")
        m.pump(0.3)
        m.swap(slot)
        if m.wait_for(lambda: slot in m.items, 5):
            potions.append(slot)
    check(len(potions) == 3, "he has potions with him")

    spots = [(55, 6), (32, 10), (19, 12), (17, 16), (10, 19), (43, 21), (12, 24), (26, 30), (9, 32), (14, 34), (51, 39), (22, 41)]
    far = lambda c: max(abs(c["x"] - m.x), abs(c["y"] - m.y))
    demons = lambda size: [c for c in m.characters() if c["name"] == "Demon" and c["health"] and far(c) <= size]
    # He casts only when the server says that it would slay somebody: one that finds nobody weak enough does nothing and costs
    # as much, a few of them and he has no mana left to fight with.
    tooearly = casts = gains = drunk = returned = byitself = 0
    seen = set()
    exp, end, n = m.exp, time.time() + 400, 0  # most runs need under 2 minutes
    m.say("/goto %d %d 7" % beside_pentagram(7, "fire_pents.map", *spots[0]))
    m.wait_for(lambda: m.login_done and max(abs(m.x - spots[0][0]), abs(m.y - spots[0][1])) <= 4, 30)
    quiet(m, "on")  # only those he calls
    while time.time() < end and not byitself:
        x, y = spots[n % len(spots)]
        n += 1
        m.say("/goto %d %d 7" % beside_pentagram(7, "fire_pents.map", x, y))
        if not m.wait_for(lambda: max(abs(m.x - x), abs(m.y - y)) <= 4 and m.login_done, 30):
            log("no room at the pentagram at %d, %d" % (x, y))
            continue
        m.say("/pents group 1")  # three small ones at each pentagram he touches in this area
        m.pump(0.3)
        m.use(x, y)
        m.pump(1.0)
        m.say("/heal")
        flash, stay = 0, min(end, time.time() + 20)
        while time.time() < stay:
            near = sorted(demons(7), key=far)
            if not near:
                break
            if m.mana < 30 and potions:
                m.use_inv(potions.pop())
                m.wait_for(lambda: m.mana >= 30, 2)
                drunk += 1
            works, now, slays = m.pulse() or (False, False, set())
            weak = [c for c in demons(2) if c["cn"] in slays]
            cost = m.totals.get(V_PULSE, 0) / 8
            if works and not now and not tooearly and far(near[0]) <= 2:
                tooearly = 1
                before = m.mana
                m.text.clear()
                m.self_spell(ac.CL_PULSE)
                check(m.wait_for(lambda: told("Nobody near you is weak enough"), 3) and m.mana < before, "a Pulse too early tells him so, and costs its mana (%s to %s)" % (before, m.mana))
            if gains >= 3:  # the last one is for /autopulse, which casts as soon as it would slay one
                if 21 in m.effects:
                    byitself = 1
                    break
            elif now and weak and m.mana >= cost + 6:  # and enough for the next Flash
                before, m.effects[:] = m.mana, []
                m.self_spell(ac.CL_PULSE)
                m.wait_for(lambda: 21 in m.effects, 2)
                m.pump(0.3)
                casts += 1
                seen |= set(m.effects) & {21, 22}
                if 22 in m.effects and not [c for c in demons(3) if c["cn"] in {w["cn"] for w in weak}]:
                    gains += 1
                    returned = max(returned, m.mana - before + cost)
                    log("Pulse on %d weak ones: mana %s to %s" % (len(weak), before, m.mana))
                    if gains == 3:
                        m.say("/autopulse")
                        m.pump(0.5)
                        m.effects[:] = []
                continue
            if time.time() > flash:  # lightning wears them down slowly
                m.self_spell(ac.CL_FLASH)
                flash = time.time() + 5
            elif far(near[0]) > 1:
                m.attack(near[0]["cn"])
            m.pump(0.2)
    m.say("/autopulse")
    m.say("/pents group 0")
    quiet(m, "off")
    me = m.find_character("Pulsetest")
    log("he is level %s after %d pentagrams and %d potions, mana %s" % (me and me["level"], n, drunk, m.mana))
    check(gains >= 3 and seen == {21, 22}, "Pulse slays weakened demons (%d times in %d casts, effects %r)" % (gains, casts, sorted(seen)))
    check(byitself, "with /autopulse it is cast by itself")
    check(tooearly, "the server said that nobody was weak enough at first")
    check(returned >= 3, "their life becomes his mana (up to %.0f)" % returned)
    check(m.exp > exp, "and brings their exp (%d)" % (m.exp - exp))

    m.text.clear()
    m.say("/pents old")
    m.wait_for(lambda: told("Pentagrams here are old"), 5)
    m.text.clear()
    m.self_spell(ac.CL_PULSE)
    check(m.wait_for(lambda: told("Pulse works only on pentagram demons"), 5), "and is refused with /pents old")
    m.say("/pents dense")
    m.say("/immortal")
    m.pump(0.3)
    m.say("/goto 128 179 1")
    m.wait_for(lambda: (m.x, m.y) == (128, 179) and m.login_done, 30)
    logout(m)


def lose_connection():
    """Somebody whose connection drops away from a blue square stays in the
    game for 5 minutes. He is saved at once, and then in turn like everybody
    (backup_players(), docs/saves.md). Keeps what come_back() needs, which
    looks at the rest a few minutes and tests later."""
    global gone
    gone = None
    if not (os.environ.get("SMOKE_LOG_CMD") and os.environ.get("SMOKE_DB_CMD")):
        return
    saved = lambda: db_value("select md5(concat(chr,item,ppd)) from chars where name='Othertest'")
    c = ac.Client(HOST, "Othertest", PASSWORD, log=log)
    c.connect(timeout=30)
    c.pump(1.0)
    c.say("/goto 104 129 1")
    c.wait_for(lambda: c.login_done and abs(c.x - 104) + abs(c.y - 129) <= 3, 30)
    n = len(c.text)
    c.say("/logout")  # harmless here, and tells whether it is
    require(c.wait_for(lambda: any("not on a blue square" in t for t in c.text[n:]), 5), "Othertest is away from a blue square, at %s (%r)" % ((c.x, c.y), c.text[n:]))
    c.pump(7.0)  # a login counts as a save, and after a new one there is no other for 5 seconds
    before, at = saved(), (c.x, c.y)
    c.close()
    dropped = time.time()
    while saved() == before and time.time() < dropped + 15:
        time.sleep(0.5)
    check(saved() != before, "whoever loses his connection is saved at once (%.1f s)" % (time.time() - dropped))
    check(db_value("select current_area from chars where name='Othertest'") == "1", "and is still in the game")
    gone = dropped, at


def come_back():
    if not gone:
        return
    dropped, at = gone
    time.sleep(max(0, dropped + 185 - time.time()))  # well over the 2 minutes in which he must have had his turn
    c = ac.Client(HOST, "Othertest", PASSWORD, log=log)
    c.connect(timeout=30)
    c.pump(1.0)
    back = time.time()
    if back - dropped < 280:  # LAGOUT_TIME
        check(abs(c.x - at[0]) + abs(c.y - at[1]) <= 6, "he comes back to where he was (%s, was %s)" % ((c.x, c.y), at))

    def waits(since):
        """The longest wait for a save in area 1, by minute."""
        server = subprocess.run(os.environ["SMOKE_LOG_CMD"].split(), check=True, capture_output=True, text=True, errors="replace").stdout
        lines = [dict(kv.split("=", 1) for kv in line.split("TEL ")[1].split()) for line in server.splitlines() if " ev=saves " in line]
        return [int(kv["oldest_s"]) for kv in lines if kv["a"] == "1" and int(kv["t"]) > since]

    # if he had been left out while nobody was connected, the first line after his return would have it
    while not waits(back) and time.time() < back + 70:
        c.pump(3.0)
    check(waits(back) and max(waits(dropped)) <= 125, "and was saved in turn while he was gone for %d s (longest waits in seconds, by minute: %r, since he is back: %r)" % (back - dropped, waits(dropped), waits(back)))
    c.say("/goto 126 179 1")
    c.wait_for(lambda: abs(c.x - 126) + abs(c.y - 179) <= 2, 10)
    logout(c)


def death():
    """A death that costs experience (death_loss() in src/combat.c): Godtest
    without a save, mortal and weak, among the demons of the fire pentagrams.
    What he has less must be what the deathloss line of the telemetry says."""
    if not os.environ.get("SMOKE_LOG_CMD"):
        return
    lines = []  # he wakes up in another area, and the client forgets its text and exp on the way

    def note(line):
        lines.append(line)
        log(line)

    died = lambda: any("Thou died" in line for line in lines)
    g = ac.Client(HOST, "Godtest", PASSWORD, log=note)
    g.connect(timeout=30)
    g.pump(1.0)
    heard = lambda what: any(what in t for t in g.text)
    g.text.clear()
    g.say("/immortal")
    g.wait_for(lambda: heard("Immortal is"), 5)
    if heard("Immortal is on"):
        g.say("/immortal")
    for skill in ("Hitpoints", "Parry", "Sword", "Attack"):
        g.say("/setskill Godtest %s 10" % skill)
        g.pump(0.1)

    spots, end, n, had = [(55, 6), (32, 10), (19, 12), (17, 16), (10, 19), (43, 21), (12, 24), (26, 30)], time.time() + 180, 0, 0
    lines.clear()
    while not died() and time.time() < end:
        x, y = spots[n % len(spots)]
        n += 1
        g.say("/goto %d %d 7" % beside_pentagram(7, "fire_pents.map", x, y))
        g.wait_for(lambda: died() or (abs(g.x - x) + abs(g.y - y) <= 8 and g.login_done), 30)
        g.say("/saves 0")  # a new level brings one
        g.use(x, y)
        stay = time.time() + 15
        while not died() and time.time() < stay:
            had = max(had, g.exp)  # he may slay somebody first
            g.pump(0.1)
    if check(any("Thou died and lost some experience points" in line for line in lines), "dies in the pentagrams and loses experience (%r)" % lines[-3:]):
        g.wait_for(lambda: g.login_done and 0 < g.exp < had, 30)
        g.pump(1.0)
        server = subprocess.run(os.environ["SMOKE_LOG_CMD"].split(), check=True, capture_output=True, text=True, errors="replace").stdout
        told = [dict(kv.split("=", 1) for kv in line.split(" ev=deathloss ")[1].split()) for line in server.splitlines() if " ev=deathloss " in line]
        print("    the telemetry of his death: %r" % told)
        check(told and int(told[-1]["loss"]) == had - g.exp > 0, "as much as the telemetry says (%d -> %d)" % (had, g.exp))
        check(told and float(told[-1]["mins"]) > 0 and int(told[-1]["lvl"]) >= 10, "with his level and the minutes it costs him")
    g.say("/goto 128 179 1")
    g.wait_for(lambda: (g.x, g.y) == (128, 179) and g.login_done, 30)
    logout(g)


def hardcore():
    """Hardcore characters (src/hardcore.h, docs/hardcore.md), which are off
    unless switched on: a new character chooses it, answers twice, is still
    one after a new login, and a death at level 50 costs him 500,000 exp."""
    def enter(name):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        return c

    def ask(c, words, answer, what):
        c.text.clear()
        c.say(words)
        return check(c.wait_for(lambda: any(answer in t for t in c.text), 5), "%s (%r)" % (what, c.text[-3:]))

    g = enter("Godtest")
    g.say("/goto 128 179 1")
    g.wait_for(lambda: g.login_done and (g.x, g.y) == (128, 179), 30)
    g.pump(1.0)
    ask(g, "/hardcore switch", "Hardcore characters are off in area 1", "nobody is hardcore unless the server says so")
    ask(g, "/hardcore switch on", "Hardcore characters are on in area 1", "a god switches it on in Cameron")  # AS35_HARDCORE sets all areas

    h = enter("Hardtest")
    check(h.wait_for(lambda: any("New characters may choose it" in t for t in h.text), 5), "a new character hears of it")
    ask(h, "/hardcore join", "/hardcore yes", "is asked once")
    ask(h, "/hardcore yes", "/hardcore sure", "and twice")
    ask(h, "/hardcore sure", "Thou art a hardcore character now", "becomes hardcore")
    logout(h)
    h = enter("Hardtest")
    ask(h, "/hardcore", "Thou art a hardcore character", "is still one after a new login")
    ask(g, "/who", "Hardtest (W1, hardcore)", "others see it in /who")

    ask(g, "/exp Hardtest 6250000", "Gave Hardtest", "level 50 for him")
    check(h.wait_for(lambda: h.exp >= 6250000 and any("get no saves" in t for t in h.text), 10), "new levels bring no saves (exp %s)" % h.exp)
    invisible(g, True)
    had, end, refused = h.exp, time.time() + 90, False
    died = lambda: any("Thou died" in t for t in h.text)
    while not died() and time.time() < end:
        g.say("/goto %d %d" % FIELD)
        g.wait_for(lambda: (g.x, g.y) == FIELD, 10)
        quiet(g, "on", "hold")  # until all have come
        g.say("/summon Hardtest")
        g.pump(0.5)
        for dx, dy in ((3, 0), (-3, 0), (0, 3), (0, -3), (3, 3), (-3, -3)):
            call(g, "mad_knight", FIELD[0] + dx, FIELD[1] + dy)
        quiet(g, "go")
        if not refused:
            h.say("/hardcore leave")
            refused = h.wait_for(lambda: any("blue square" in t for t in h.text), 3)
        stay = time.time() + 20
        while not died() and time.time() < stay:
            g.pump(0.1)
            had = max(had, h.exp)  # he may slay somebody first
            h.pump(0.1)
    if check(died(), "dies among the Mad Knights (%r)" % h.text[-3:]):
        check(h.wait_for(lambda: h.exp == had - 500000, 10), "which costs 25 times as much as usual (%d -> %d)" % (had, h.exp))
    quiet(g, "on")  # the knights leave
    check(refused and not any("/hardcore yes" in t for t in h.text), "can't leave hardcore among them, and is told where he can")
    h.text.clear()
    # Death ends the fight, but a knight who still looks for him brings it back a moment later, for up to 30 seconds after he lost sight (REGEN_CHASE_UNSEEN).
    # So one answer that he may go says nothing about the next: he starts over until all three get through.
    end, left = time.time() + 90, False
    while not left and time.time() < end:
        for word, answer in (("leave", "/hardcore yes"), ("yes", "/hardcore sure"), ("sure", "Thou art a normal character now")):
            h.text.clear()
            h.say("/hardcore " + word)
            left = h.wait_for(lambda: any(answer in t or "in combat" in t for t in h.text), 5) and any(answer in t for t in h.text)
            if not left:
                h.pump(2.0)
                break
    check(left, "on the blue square where he wakes he is asked twice and leaves for good, once the fight is over (%r)" % h.text[-3:])
    logout(h)
    invisible(g, False)
    ask(g, "/hardcore switch off", "Hardcore characters are off in area 1", "switched off again")
    g.say("/goto 126 179")
    g.wait_for(lambda: (g.x, g.y) == (126, 179), 10)
    logout(g)


def daylight(level):
    """Pin the daylight in Aston and Cameron (0: back to the game clock).
    How many tiles are lit follows the clock, a day lasts 2 hours, and
    preconnect() counts tiles: at night it failed."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    for x, y, area in ((132, 172, 3), (128, 179, 1)):
        g.say("/goto %d %d %d" % (x, y, area))
        g.wait_for(lambda: (g.x, g.y) == (x, y) and g.login_done, 30)
        g.pump(0.5)
        g.say("/dlight %d" % level)
        g.pump(0.5)
    logout(g)


def border():
    """What makes a paired border invisible (docs/protocol.md, "Area
    pre-connect"): the land across is hinted before it comes into view, the
    view's eye follows the player along the passage and never leaves it, a
    login announced ahead is quick and lands without a detour, and a player
    who was out of combat arrives out of combat."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    g.say("/goto 48 23 1")
    require(g.wait_for(lambda: (g.x, g.y) == (48, 23) and g.login_done, 30), "goes 44 tiles east of the border to Aston (at %s)" % ((g.x, g.y),))
    ok = g.wait_for(lambda: (g.area_hint() or {}).get("flags", 0) == 3, 15)
    hint = g.area_hint() or {}
    check(ok and hint.get("area") == 3 and hint.get("box") == (2, 19, 4, 27) and hint.get("side") == 1, "the border is hinted before it comes into view, with its passage 2,19 to 4,27 in the west (got %r)" % ({k: hint.get(k) for k in ("area", "box", "side", "flags")},))
    if not ok:
        g.close()
        return
    v = ac.Viewer(HOST, hint["port"], "Godtest", hint["pass"], log=log)
    v.open()
    require(v.wait_for(lambda: v.accepted, 10), "the view opens")
    for says, at, what in (((48, 27), (251, 245), "level with the player"), ((48, 60), (251, 245), "at the end of the passage when he is further along"), ((-150, 21), (249, 239), "no deeper than the passage whatever he says")):
        v.player_at(says[0] + 247, says[1] + 218)
        check(v.wait_for(lambda: (v.x, v.y) == at, 5), "the view's eye stands %s (at %s)" % (what, (v.x, v.y)))
    v.player_at(8 + 247, 22 + 218)
    require(invisible(g, True), "nobody can see him")  # a wolf or bear that found him would keep him in combat
    g.say("/goto 8 22 1")
    g.wait_for(lambda: (g.x, g.y) == (8, 22), 10)
    require(v.wait_for(lambda: (v.x, v.y) == (251, 240), 5), "and back at his row")
    check(g.wait_for(lambda: g.combat() == 0, 15), "he is out of combat before he leaves (state %r)" % g.combat())
    g.announce(hint["port"])
    g.pump(1.0)
    check(db_value("select current_area from chars where name='Godtest'") == "1" if os.environ.get("SMOKE_DB_CMD") else True, "a login announced ahead changes nothing yet")
    g.move(4, 22)
    ok = g.wait_for(lambda: g.area_changes == 1 and g.login_done and (g.x, g.y) == (251, 240), 30)
    t = g.area_timing or {}
    check(ok and g.hops == 0, "he walks over, straight into Aston (at %s, %d detours)" % ((g.x, g.y), g.hops))
    print("    announced login: %s ms from SV_SERVER to SV_LOGINDONE" % t.get("logindone"))
    g.pump(1.0)
    check(g.combat() == 0, "he arrives out of combat, as he left (state %r)" % g.combat())
    back = g.area_hint() or {}
    check(back.get("area") == 1 and back.get("flags") == 3 and back.get("side") == 2, "and is hinted the way back at once (got %r)" % ({k: back.get(k) for k in ("area", "flags", "side")},))
    v.close()
    invisible(g, False)
    logout(g)


def open_borders():
    """The other places where two areas meet on open ground, at their
    borders or inland: each side hints the other with a mirrored passage, a
    walk goes over to the mirrored spot, and who stands on the area's own
    land past an inland passage gets no view across."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    for _ in range(2):  # it toggles
        g.say("/immortal")
        g.pump(0.6)
        if any("Immortal is on" in str(t) for t in g.text[-3:]):
            break

    def hinted(area, box, side):
        def right():
            h = g.area_hint() or {}
            return h.get("area") == area and h.get("flags") == 3 and h.get("box") == box and h.get("side") == side
        ok = g.wait_for(right, 20)
        h = g.area_hint() or {}
        check(ok, "area %s is hinted across the passage %s (got %r)" % (area, box, {k: h.get(k) for k in ("area", "box", "side", "flags")}))
        return ok

    for here, start, box, side, trap, there, back, back_side, off in (
            (3, (196, 88), (194, 85, 197, 85), 3, (196, 85), 15, (251, 253, 254, 253), 4, (57, 168)),
            (15, (184, 9), (184, 4, 185, 4), 3, (184, 4), 16, (247, 254, 248, 254), 4, (63, 250)),
            (17, (5, 124), (1, 123, 1, 125), 1, (1, 124), 19, (253, 251, 253, 253), 2, (252, 128)),
            (17, (94, 133), (83, 139, 103, 139), 4, (92, 139), 16, (110, 1, 130, 1), 3, (27, -138)),
            (10, (222, 70), (218, 63, 218, 69), 1, (218, 66), 11, (240, 236, 240, 242), 2, (22, 173))):
        if here == 10:  # an ice demon there may freeze him beside the border and stand in his way
            g.say("/invisible")
            g.pump(0.6)
            check(any("Invisible is on" in t for t in g.text[-5:]), "no ice demon sees him (got %r)" % g.text[-3:])
        g.say("/goto %d %d %d" % (start + (here,)))
        if not g.wait_for(lambda: (g.x, g.y) == start and g.login_done, 30):
            check(False, "goes to %s in area %d (at %s)" % (start, here, (g.x, g.y)))
            continue
        if not hinted(there, box, side):
            continue
        at = (trap[0] + off[0], trap[1] + off[1])
        changes = g.area_changes
        for _ in range(10):  # an ice demon's freeze ends a walk: click again, but only on this side
            if g.area_changes == changes:
                g.move(*trap)
            ok = g.wait_for(lambda: g.login_done and (g.x, g.y) == at, 3)
            if ok:
                break
        check(ok, "from area %d he walks straight on into area %d (at %s, not %s)" % (here, there, (g.x, g.y), at))
        if ok:
            hinted(here, back, back_side)
    g.say("/invisible")
    g.say("/goto 192 50 3")
    g.wait_for(lambda: (g.x, g.y) == (192, 50) and g.login_done, 30)
    g.pump(3.0)
    check((g.area_hint() or {}).get("area") != 15, "in the field behind Aston's swamp road there is no swamp (hint %r)" % (g.area_hint(),))
    g.say("/immortal")
    g.pump(0.5)
    logout(g)


def preconnect():
    """Area pre-connect (src/preconnect.c, docs/protocol.md): near the step
    trap from Cameron to Aston the server hints the exit with a pass; a
    viewer with that pass sees Aston around the arrival spot without a
    character appearing there; a reused or forged pass is refused; using
    the exit lands at the arrival spot, and the view stays live until the
    real map is there. The Cameron/Aston passage is a paired edge exit:
    one seam offset from both sides, arriving on the mirrored spot (Cameron
    4,22 is Aston 251,240) facing the way the player walked, and walking
    back lands on the mirrored spot again."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    g.say("/goto 8 22 1")
    require(g.wait_for(lambda: (g.x, g.y) == (8, 22) and g.login_done, 30), "goes to Cameron next to the exit to Aston (at %s)" % ((g.x, g.y),))
    check(g.wait_for(lambda: g.area_hint() is not None, 5), "the server hints the exit nearby (EXT_SV_AREA)")
    # the pairing needs Aston's exits in the database: a hint issued before that is renewed
    g.wait_for(lambda: (g.area_hint() or {}).get("flags", 0) & 1, 15)
    hint = g.area_hint()
    if not hint:
        g.close()
        return
    log("hint: %s" % {k: v for k, v in hint.items() if k != "pass"})
    # the nearest of Cameron's traps at x 4 (19-26 tie at 4 tiles), its spot mirrored into Aston
    hx, hy = hint["x"], hint["y"]
    check(hint.get("ex") == 4 and 19 <= (hint.get("ey") or 0) <= 26 and (hint.get("dx"), hint.get("dy"), hint.get("flags")) == (247, 218, 3), "the hint is for a paired trap at x 4 with seam offset 247,218 (got %r)" % ({k: hint.get(k) for k in ("ex", "ey", "dx", "dy", "flags")},))
    check(hint["area"] == 3 and (hx, hy) == (hint.get("ex", 0) + 247, hint.get("ey", 0) + 218), "the hint leads to Aston at the trap's mirrored spot (got area %d at %d,%d)" % (hint["area"], hx, hy))

    db = bool(os.environ.get("SMOKE_DB_CMD"))
    v = ac.Viewer(HOST, hint["port"], "Godtest", hint["pass"], log=log)
    v.open()
    require(v.wait_for(lambda: v.accepted or v.exit_reason is not None, 10) and v.accepted, "a viewer with the pass is accepted by Aston (exit: %r)" % v.exit_reason)
    v.wait_for(lambda: sum(1 for t in v.tiles if t["gsprite"]) > 500, 5)
    ground = sum(1 for t in v.tiles if t["gsprite"])
    check((v.x, v.y) == (hx, hy) and ground > 500, "the viewer gets the map around the arrival spot (centre %s, %d tiles with ground)" % ((v.x, v.y), ground))
    seen = sorted(set(c["name"] or "?" for c in v.characters()))
    log("the viewer sees: %s" % ", ".join(seen))
    check(not v.find_character("Godtest") and not any((c["x"], c["y"]) == (hx, hy) for c in v.characters()), "no character stands on the arrival spot or carries our name in Aston")
    if db:
        check(db_value("select current_area from chars where name='Godtest'") == "1", "the database still has Godtest in Cameron")
    before = len(v.text)
    v.pump(2.0)
    check(v.connected and v.exit_reason is None and len(v.tick_times) > 30, "the view keeps streaming (%d ticks)" % len(v.tick_times))
    v.say("/goto 1 1 1")
    v.move(250, 241)
    v.pump(1.0)
    check(v.connected and (v.x, v.y) == (hx, hy) and len(v.text) == before, "the view ignores commands and moves")

    def refused(name, pass_):
        r = ac.Viewer(HOST, hint["port"], name, pass_, log=log)
        r.open()
        r.wait_for(lambda: r.exit_reason is not None or r.accepted, 10)
        r.close()
        return r.exit_reason if not r.accepted else None

    reason = refused("Godtest", hint["pass"])
    check(reason is not None and "refused" in reason, "the same pass is refused a second time (got: %r)" % reason)
    reason = refused("Godtest", b"abcdefgh12345678")
    check(reason is not None and "refused" in reason, "a forged pass is refused (got: %r)" % reason)
    reason = refused("Smoketest", b"ABCDEFGH'2345678")
    check(reason is not None and "refused" in reason, "a malformed pass is refused (got: %r)" % reason)
    check(v.connected and v.exit_reason is None, "the first view is still open")

    # step through, walking west: the real login lands on the mirrored spot
    # (Aston's own trap, which must not fire), facing west, and the view
    # shows Aston (live) until the real map is complete
    v.run_in_background()
    g.move(4, 22)
    ok = g.wait_for(lambda: g.area_changes == 1 and g.login_done and (g.x, g.y) == (251, 240), 30)
    check(ok, "walking onto the paired exit lands in Aston on the mirrored spot 251,240 (at %s)" % ((g.x, g.y),))
    departs = [m for m in g.area_messages(g.ext_before_change) if m["kind"] == "depart"]
    check(bool(departs) and departs[-1]["id"] == hint["id"], "the server marked this change as the hinted exit before SV_SERVER (got %r)" % departs)
    check(bool(departs) and (departs[-1].get("x"), departs[-1].get("y"), departs[-1].get("dir")) == (251, 240, DX_LEFT), "the depart names the arrival 251,240 and the facing west (got %r)" % departs)
    g.pump(0.5)
    me = g.tile(g.x, g.y) or {}
    check(g.area_changes == 1 and me.get("dir") == DX_LEFT, "in Aston the character still faces west and stays (dir %r, %d area changes)" % (me.get("dir"), g.area_changes))
    g.wait_for(lambda: "map_full" in (g.area_timing or {}), 5)
    v.stop()
    there = v.find_character("Godtest")
    check(ok and there and v.worn(there["cn"]) is not None, "the view shows Godtest arrive, with what they wear (%r)" % (there and v.worn(there["cn"]),))
    t = g.area_timing or {}
    if ok:
        same = total = 0
        for dy in range(-10, 11):
            for dx in range(-10, 11):
                a, b = v.tile(251 + dx, 240 + dy), g.tile(251 + dx, 240 + dy)
                if a and b and (a["gsprite"] or b["gsprite"]):
                    total += 1
                    same += a["gsprite"] == b["gsprite"]
        check(total > 100 and same == total, "the view and the real map agree around the arrival spot (%d of %d tiles)" % (same, total))
    if t.get("map_full") is not None and v.tick_times:
        t0 = g._area_t0
        switch = t0 + t["map_full"] / 1000.0
        times = [x for x in v.tick_times if t0 - 1.0 <= x <= switch] + [switch]
        pause = max(b - a for a, b in zip(times, times[1:])) * 1000 if len(times) > 1 else None
        print("    pre-connect area change (ms after SV_SERVER): %s" % ", ".join("%s=%s" % kv for kv in t.items()))
        print("    the client shows the live view for %d ms, then the real map; longest pause between map updates across the switch: %d ms (one tick is 42 ms); without pre-connect it freezes for this long plus 3 ticks and a 300 ms fade" % (t["map_full"], pause))
        check(pause is not None and pause < 500, "the view stays live up to the switch (longest pause %d ms)" % pause)
    v.close()

    # and back: one step west off the trap, one step east onto Aston's trap
    # at 251,240 lands on its mirror, Cameron 4,22, facing east
    if ok:
        g.move(250, 240)
        g.wait_for(lambda: (g.x, g.y) == (250, 240), 10)
        g.pump(0.3)
        g.move(251, 240)
        back = g.wait_for(lambda: g.area_changes == 2 and g.login_done and (g.x, g.y) == (4, 22), 30)
        g.pump(0.5)
        me = g.tile(g.x, g.y) or {}
        check(back and me.get("dir") == DX_RIGHT, "walking back east lands in Cameron on the mirrored spot 4,22 facing east (at %s, dir %r)" % ((g.x, g.y), me.get("dir")))
    logout(g)


def hell():
    """Hell (zones/27, docs/hell.md): in by the door in Brannington and out again, a mission for a Hell demon and the lord it
    brings, a pentagram lit, and a boss behind the door that opens for 30 seconds after a solve."""
    if not os.environ.get("SMOKE_DB_CMD"):
        return
    gone = lambda: db_value("select current_area from chars where name='Godtest'") == "0"
    if not gone():  # death() leaves him off the blue squares, so he is still in the game and his save would overwrite the mission
        g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
        g.connect(timeout=30)
        g.pump(1.0)
        g.say("/goto 126 179 1")
        g.wait_for(lambda: (g.x, g.y) == (126, 179) and g.login_done, 30)
        g.pump(0.5)
        logout(g)
        end = time.time() + 20
        while not gone() and time.time() < end:
            time.sleep(0.5)
    require(gone(), "Godtest has left the game")
    old_mission("Godtest", points=1000, level=104, total=50, left=1)
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    heard = lambda what: any(what in t for t in g.text)
    alive = lambda cn: [c for c in g.characters() if c["cn"] == cn and c["health"]]
    near = lambda x, y, size=1: max(abs(g.x - x), abs(g.y - y)) <= size

    def goto(x, y, area, size=4):
        g.say("/goto %d %d %d" % (x, y, area))
        there = g.wait_for(lambda: g.login_done and near(x, y, size), 30)
        g.pump(0.5)
        return there

    def through(door, x, y, size=2):
        changes = g.area_changes
        g.use(*door)
        return g.wait_for(lambda: g.area_changes > changes and g.login_done and near(x, y, size), 30)

    def strong(value):
        """His fighting skills; above 110 he is over the level for these pentagrams, and /setlevel can't hold him."""
        for skill in ("Intuition", "Agility", "Strength", "Sword", "Attack", "Tactics"):
            g.say("/setskill Godtest %s %d" % (skill, value))
        g.say("/setlevel 110")
        g.pump(0.5)

    g.say("/setskill Godtest Hitpoints 100")
    strong(110)
    g.say("/immortal")
    g.wait_for(lambda: heard("Immortal is"), 5)
    if heard("Immortal is off"):
        g.say("/immortal")

    g.say("/infrared")  # Hell is dark: others would be seen from the next tile only
    door = (223, 173)  # zones/29/wrforesttown.map
    goto(door[0], door[1] + 1, 29)
    check(through(door, 53, 3), "the door in Brannington leads to Hell (at %s)" % ((g.x, g.y),))
    check(through((53, 2), 216, 164, 4), "and the one beside the way in leads back (at %s)" % ((g.x, g.y),))
    goto(door[0], door[1] + 1, 29)
    require(through(door, 53, 3), "in again (at %s)" % ((g.x, g.y),))

    # a group of level 104, as three kinds of clients see it, and the last demon of a mission
    invisible(g, True)
    quiet(g, "on 26 51 2", "hold", "hits")  # all but the boss of the first section
    pent = next(iter(hell_pentagrams(1)))
    goto(*beside_pentagram(27, "hell_pents.map", *pent), 27)
    group = call_group(g, *pent, 1, 104, 3, beside=(*beside_pentagram(27, "hell_pents.map", *pent), 27))
    check(len(group) == 3 and {c["name"] for c in group.values()} == {"Hell Demon"}, "a pentagram of Hell calls three Hell Demons of level 104 (%r)" % group)
    check(heard("Pentagram, value 24"), "and is lit: %r" % [t for t in g.text if "Pentagram, value" in t][-1:])
    for says, sprite in ((None, 361), (b"\x02", 703), (b"\x03", 712)):
        if says: g.send_ext(ac.EXT_CL_KINDS, says)
        seen = lambda: {c["sprite"] for c in g.characters() if c["cn"] in group and c["health"]}
        check(g.wait_for(lambda: seen() == {sprite}, 5), "a client that says %r sees them as %d (%r)" % (says, sprite, seen()))
    strong(250)  # or this takes minutes
    end, left = time.time() + 180, list(group)
    while not heard("You solved your mission") and time.time() < end and left:
        cn = left.pop(0)
        if alive(cn):
            g.attack(cn)
            if not g.wait_for(lambda: heard("You solved your mission") or not alive(cn), 20):
                left.append(cn)  # another one stands in the way
        elif time.time() < end - 150:
            left.append(cn)  # out of sight for now
        g.pump(0.3)
    quiet(g, "go")
    goto(26, 90, 27)  # open ground
    invisible(g, False)  # his lord has to see him
    require(heard("You solved your mission"), "a level 104 demon counts for the mission (got %r)" % g.text[-5:])

    lord = lambda: next((c for c in g.characters() if c["name"] == "Hell Demon Lord"), None)
    if check(g.wait_for(lambda: lord() is not None, 60), "the lord of Hell comes"):
        check(lord()["level"] == 104 and lord()["sprite"] == 715, "of the mission's level, with his own sprite (%r)" % lord())
        marked = lambda: [i for i in g.intents() if i["marks"] and {"fireball", "lightning ball"} <= {m["kind"] for m in i["marks"]}]
        check(g.wait_for(marked, 40), "and marks the ground for fire and lightning in one attack (%r)" % g.intents()[-1:])
        end = time.time() + 240
        while not heard("You have slain the demon lord") and time.time() < end:
            if lord():
                g.attack(lord()["cn"])
            g.wait_for(lambda: heard("You have slain the demon lord"), 3)
        check(heard("You have slain the demon lord"), "he is slain (got %r)" % g.text[-5:])

    # the boss of the first section: shut before a solve, open after it, out at any time
    invisible(g, True)
    strong(110)
    bossdoor = (26, 54)

    def use_door(answer):
        """It opens only from the tile before it."""
        goto(26, 55, 27, 0)
        g.use(*bossdoor)
        return g.wait_for(answer, 10)

    quiet(g, "on 26 51 2", "hold")
    check(use_door(lambda: heard("accessible directly after a solve")), "his door is shut (at %s)" % ((g.x, g.y),))
    inside = lambda: near(26, 51, 2)
    lit, end = 0, time.time() + 150
    for spot in hell_pentagrams(1) + hell_pentagrams(2) + hell_pentagrams(3):
        if heard("solved the pentagram quest") or time.time() > end:
            break
        goto(*beside_pentagram(27, "hell_pents.map", *spot), 27, 2)
        told = len(g.text)
        g.use(*spot)
        lit += g.wait_for(lambda: any("Pentagram, value" in t or "solved the" in t for t in g.text[told:]), 4)
    if check(heard("Godtest solved the pentagram quest"), "he solves the pentagrams of Hell (%d lit)" % lit):
        # open for 30 seconds: for players plenty, each section has pentagrams within 7 steps of its door
        check(use_door(inside), "then the door lets him in (at %s)" % ((g.x, g.y),))
        boss = lambda: next((c for c in g.characters() if c["name"] == "Hell Demon" and c["level"] == 104 and max(abs(c["x"] - 26), abs(c["y"] - 51)) <= 3), None)
        check(g.wait_for(lambda: boss() and boss()["sprite"] == 713, 10), "where a big one waits (%r)" % boss())
        quiet(g, "on")  # the big one may stand right before the door
        g.use(*bossdoor)
        check(g.wait_for(lambda: g.y >= 55, 10), "and out again (at %s)" % ((g.x, g.y),))

    quiet(g, "off")
    goto(169, 174, 3)
    invisible(g, False)  # the governor answers nobody he can't see
    g.wait_for(lambda: heard("50 of 50 demons slain"), 5)  # he pays the mission first
    g.text.clear()
    g.say("50 level 118")
    check(g.wait_for(lambda: heard("slay 50 level 118 demons"), 10), "the governor sends a level 110 against demons of level 118 (got %r)" % g.text[-3:])
    g.say("end")
    g.pump(1.0)
    g.say("/infrared")
    g.say("/immortal")
    for skill in ("Hitpoints", "Intuition", "Agility", "Strength", "Sword", "Attack", "Tactics", "Parry"):
        g.say("/setskill Godtest %s 10" % skill)
    g.say("/setlevel 30")
    g.say("/goto 128 179 1")
    g.wait_for(lambda: (g.x, g.y) == (128, 179) and g.login_done, 30)
    logout(g)


def hell_pentagrams(section):
    """Where the pentagrams of a section of Hell are, 1 for the demons of level 103 and 104."""
    fields = (Path(__file__).parent / "../../zones/27/hell_pents.map").read_text(encoding="latin-1").split('field="')[1:]
    return [tuple(map(int, re.match(r"(\d+),(\d+)", f).groups())) for f in fields if "it=hell_pentlvl%d" % section in f]


def crash():
    """Exchanges and a crash (src/exchange.c, docs/saves.md): the god gives
    Fighttest gold and a sword and logs out, then the area server is killed
    on the spot. Nothing may be there twice or be gone after it is back."""
    if not os.environ.get("SMOKE_SERVER_CMD"):
        return
    names = ("Godtest", "Fighttest")

    def enter(name, wait=30):
        end = time.time() + wait
        while True:  # the server may still be starting
            c = ac.Client(HOST, name, PASSWORD, log=log)
            try:
                c.connect(timeout=15)
                c.pump(1.5)
                return c
            except (ac.LoginRefused, ac.ProtocolError, TimeoutError, OSError):
                c.close()
                if time.time() > end:
                    raise
                time.sleep(2)

    def until(cond, timeout=8):
        end = time.time() + timeout
        while time.time() < end and not cond():
            for c in both:
                c.pump(0.05)
        return bool(cond())

    def hold(c):
        """Empties the cursor into the backpack."""
        if c.citem:
            c.swap(next(s for s in range(BACKPACK_FIRST_SLOT, 70) if s not in c.items))
            until(lambda: c.citem is None)

    def make_room(c):
        """Throws things away until three places are free: a backpack may be full of loot by now."""
        full = lambda: [s for s in range(BACKPACK_FIRST_SLOT, 70) if s in c.items]
        for slot in full()[::-1]:
            if len(full()) <= 70 - BACKPACK_FIRST_SLOT - 3:
                break
            if not c.citem:
                c.swap(slot)
                until(lambda: c.citem is not None)
            c.junk()
            if not until(lambda: c.citem is None, 3):
                c.swap(slot)  # some things can't be thrown away
                until(lambda: c.citem is None)
        require(len(full()) < 70 - BACKPACK_FIRST_SLOT, "%s has room in his backpack (%d things)" % (c.name.decode(), len(full())))

    def things(c):
        return sorted(i[0] for s, i in c.items.items() if s < 12 or s >= BACKPACK_FIRST_SLOT) + ([c.citem[0]] if c.citem else [])

    def purse(c):
        return c.gold or 0  # an empty one isn't sent at login

    both = god, a = [enter(n) for n in names]
    area = db_value("select current_area from chars where name='Fighttest'")
    god.say("/goto %d %d %s" % (a.x + 1, a.y, area))
    until(lambda: god.find_character("Fighttest") and a.find_character("Godtest"), 15)
    for c in both:
        make_room(c)
        hold(c)
    god.say("/ggold 50")
    god.say("/create sword1q3")
    until(lambda: god.citem is not None)
    sword = god.citem[0]
    hold(god)
    until(lambda: False, 1.5)
    items, gold = sorted(things(god) + things(a)), purse(god) + purse(a)
    his = purse(a)

    god.say("/gold 20")
    until(lambda: god.citem is not None)
    cn = god.find_character("Fighttest")["cn"]
    god.give(cn)
    require(until(lambda: a.citem is not None), "the god hands over 20 gold")
    hold(a)
    check(until(lambda: purse(a) == his + 2000), "it goes into the other purse (%s -> %s)" % (his, purse(a)))
    god.swap(next(s for s, i in god.items.items() if s >= BACKPACK_FIRST_SLOT and i[0] == sword))
    until(lambda: god.citem is not None)
    god.give(cn)
    require(until(lambda: a.citem is not None and god.citem is None), "and a sword")
    # only from a blue square: elsewhere he stays in the game for a while, unsaved, and both would come back without the gift
    x, y = next(at for at in ((126, 179), (127, 179)) if at != (a.x, a.y))
    god.say("/goto %d %d %s" % (x, y, area))
    until(lambda: god.login_done and (god.x, god.y) == (x, y), 15)
    reason = logout(god)
    require(reason == "Logout upon player request.", "the god logs out at %s (got: %r)" % ((god.x, god.y), reason))

    server = os.environ["SMOKE_SERVER_CMD"].split()
    subprocess.run(server + ["pkill", "-KILL", "-f", "server35 -a +%s " % area], check=True)  # it writes its own title, "-a  1"
    a.wait_for(lambda: not a.connected, 10)
    a.close()
    subprocess.run(server + ["sh", "-c", "nohup ./server35 -a %s -e >/proc/1/fd/1 2>&1 &" % area], check=True)
    time.sleep(5)

    both = god, a = [enter(n, 90) for n in names]
    until(lambda: False, 1)
    after = sorted(things(god) + things(a))
    check(after == items, "after a crash of area %s every item is there once (%d, were %d)" % (area, len(after), len(items)))
    check(purse(god) + purse(a) == gold, "and all the gold (%s, was %s)" % (purse(god) + purse(a), gold))
    check(purse(a) == his + 2000 and a.citem is not None and a.citem[0] == sword, "Fighttest has what he was given, although only the god had logged out")
    for c in both:
        logout(c)


def basics():
    """A new character logs in, walks, drops a thing and has everything saved;
    who may not log in is refused; the grave keeper."""
    # 1. Log in
    c = login()
    require(c.login_done, "login completes (SV_LOGINDONE)")
    check(c.protocol == ac.CLIENT_PROTOCOL_VERSION, "server agrees on protocol version %d" % ac.CLIENT_PROTOCOL_VERSION)
    require(c.x is not None, "server reports the character's position")
    check(c.hp is not None and c.hp > 0, "character has hit points")
    spawn = (c.x, c.y)
    log("spawned at %s" % (spawn,))

    backpack = sorted(s for s in c.items if s >= BACKPACK_FIRST_SLOT)
    require(backpack, "new character has items in the backpack")
    slot = backpack[0]
    item = c.items[slot]

    # 2. Walk away and back
    away = (spawn[0] + 3, spawn[1])
    check(walk(c, *away), "walks 3 tiles east to %s" % (away,))
    require(walk(c, *spawn), "walks back to the spawn tile")

    # 3. Drop an item next to the spawn tile
    drop_at = (spawn[0] + 1, spawn[1])
    c.swap(slot)
    require(c.wait_for(lambda: c.citem == item and slot not in c.items, 5), "takes backpack item from slot %d onto the cursor" % slot)
    c.drop(*drop_at)
    require(c.wait_for(lambda: c.citem is None, 5), "drops the item on %s" % (drop_at,))
    inventory_after_drop = dict(c.items)

    # 4. Log out on the spawn tile (a rest area) and back in: the drop must be saved
    reason = logout(c)
    require(reason == "Logout upon player request.", "logs out on the spawn tile (got: %r)" % reason)

    c = login()
    require(c.login_done, "logs back in")
    check((c.x, c.y) == spawn, "is still on the spawn tile after logging in again")
    check(slot not in c.items, "dropped item is still gone from slot %d" % slot)
    check(c.items == inventory_after_drop, "whole inventory matches what it was at logout (%d items)" % len(inventory_after_drop))

    # 5. Pick the item up again and put it back
    c.take(*drop_at)
    require(c.wait_for(lambda: c.citem == item, 5), "picks the item up from the floor")
    c.swap(slot)
    require(c.wait_for(lambda: c.items.get(slot) == item and c.citem is None, 5), "puts it back in slot %d" % slot)
    inventory_full = dict(c.items)

    reason = logout(c)
    require(reason == "Logout upon player request.", "logs out again")

    # 6. Log in once more: the item must be back
    c = login()
    require(c.login_done, "logs in a third time")
    check(c.items.get(slot) == item, "item is back in slot %d after logging in again" % slot)
    check(c.items == inventory_full, "whole inventory matches what it was at logout (%d items)" % len(inventory_full))
    logout(c)

    # 7. A name with a quote (SQL injection attempt) must not log anyone in.
    # The server rejects non-letter names before the query; this guards both.
    evil = ac.Client(HOST, NAME + "' or name='" + NAME, PASSWORD, log=log)
    try:
        evil.connect(timeout=15)
        refused = not evil.login_done
    except (ac.LoginRefused, TimeoutError):
        refused = True
    check(refused, "login with an SQL-injection name is refused")

    # 8. A client older than the server's minimum protocol version is refused
    old = ac.Client(HOST, NAME, PASSWORD, log=log, version=2)
    try:
        old.connect(timeout=15)
        reason = None
    except ac.LoginRefused as e:
        reason = str(e)
    except TimeoutError:
        reason = None
    check(reason is not None and "too old" in reason, "client with protocol version 2 is refused as too old (got: %r)" % reason)

    # 8b. The client one protocol version older still logs in and plays
    # (docs/protocol.md); the current one negotiates the latest version
    prev = ac.Client(HOST, NAME, PASSWORD, log=log, version=ac.CLIENT_PROTOCOL_VERSION - 1)
    prev.connect(timeout=30)
    prev.pump(1.0)
    check(prev.login_done and prev.protocol == ac.CLIENT_PROTOCOL_VERSION - 1 and not prev.ext, "a protocol %d client still logs in, gets version %s and no SV_EXT" % (ac.CLIENT_PROTOCOL_VERSION - 1, prev.protocol))
    prev.close()

    # 9. Saves carry a format version: a row written by a newer server, or
    # a character blob of the wrong size, is refused with a clear message
    # instead of being loaded. Uses a second character (run.sh creates it),
    # so Smoketest stays usable after the run.
    if os.environ.get("SMOKE_DB_CMD"):
        broken = "Savetest"
        first = ac.Client(HOST, broken, PASSWORD, log=log)
        first.connect(timeout=30)
        first.say("/logout")
        first.pump(2.0)
        first.close()

        def refused_with(sql):
            subprocess.run(os.environ["SMOKE_DB_CMD"].split() + ["-e", sql], check=True)
            try:
                c = ac.Client(HOST, broken, PASSWORD, log=log)
                c.connect(timeout=15)
                c.close()
                return None
            except ac.LoginRefused as e:
                return str(e)
            except TimeoutError:
                return None

        reason = refused_with("update chars set save_version=99 where name='%s'" % broken)
        check(reason is not None and "saved data" in reason, "character saved by a newer server version is refused (got: %r)" % reason)
        reason = refused_with("update chars set save_version=1, chr=substring(chr,1,500) where name='%s'" % broken)
        check(reason is not None and "saved data" in reason, "character with a truncated save is refused (got: %r)" % reason)

    # 10. The grave keeper: items kept from a decayed body (graves table)
    # go to the depot at the next login, with a message. The item is a real
    # one, the first item of Smoketest's saved inventory.
    if os.environ.get("SMOKE_DB_CMD"):
        def db(sql):
            out = subprocess.run(os.environ["SMOKE_DB_CMD"].split() + ["-N", "-e", sql], check=True, capture_output=True, text=True)
            return out.stdout.strip()

        blob = bytes.fromhex(db("select hex(item) from chars where name='%s'" % NAME))
        if blob[:4] == struct.pack("<I", 0x84736251):  # compressed by the server
            blob = zlib.decompressobj().decompress(blob[12:])
        item = blob[:252]  # SAVE_ITEM_SIZE
        db("insert into graves (cID,created,save_version,item) values ((select ID from chars where name='%s'),0,1,X'%s')" % (NAME, item.hex()))

        c = ac.Client(HOST, NAME, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(2.0)
        note = [t for t in c.text if "grave keeper" in t]
        check(bool(note), "grave keeper reports the item at login (got: %r)" % (note[:1],))
        check(db("select count(*) from graves") == "0", "grave item moved out of the graves table")
        c.say("/logout")
        c.pump(2.0)
        c.close()


def fight_and_loot():
    """The map, raising a skill, item impact, the Wolf, looting, a mid-game
    area change, Maren (cheap respec) and a /goto into a wall."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.5)
    me = g.find_character("Godtest")
    check(me is not None and (me["x"], me["y"]) == (g.x, g.y), "the map shows our own character on our tile (got %r at %s)" % (me, (g.x, g.y)))
    check(g.tile(g.x, g.y) is not None and g.tile(g.x, g.y)["gsprite"] != 0, "the map has ground under us")
    log("characters in view: %s" % ", ".join(sorted(set(ch["name"] or "?" for ch in g.characters()))))
    start = (g.x, g.y)
    walk(g, g.x + 2, g.y)
    g.pump(0.5)
    me = g.find_character("Godtest")
    check((g.x, g.y) != start and me is not None and (me["x"], me["y"]) == (g.x, g.y), "after walking the map has scrolled with us (at %s, map says %r)" % ((g.x, g.y), me))

    # protocol 4: the envelope is negotiated, and an unknown CL_EXT sub-code
    # is skipped without trouble (src/ext.c)
    check(g.protocol == ac.CLIENT_PROTOCOL_VERSION, "negotiates protocol %d (got %s)" % (ac.CLIENT_PROTOCOL_VERSION, g.protocol))
    g.send_ext(250, b"hello")
    g.pump(0.5)
    check(g.connected, "an unknown CL_EXT sub-code is ignored")

    V_SWORD = 16
    g.say("/exp 200000")
    g.say("/ggold 50")
    g.pump(1.0)
    sword = g.values.get(V_SWORD, 0)
    for _ in range(3):
        g.raise_value(V_SWORD)
        g.pump(0.3)
    check(g.wait_for(lambda: g.values.get(V_SWORD, 0) == sword + 3, 5), "raises Sword three times (%d -> %d)" % (sword, g.values.get(V_SWORD, 0)))

    # item impact (EXT_CL_ITEMIMPACT / EXT_SV_ITEMIMPACT): a weak and a
    # strictly better sword on the cursor, then the better one from the backpack
    def impact(slot, tag):
        g.ask_item_impact(slot, tag)
        if not g.wait_for(lambda: any(r["tag"] == tag for r in g.item_impacts()), 5):
            return None
        return [r for r in g.item_impacts() if r["tag"] == tag][-1]

    g.say("/create sword1q1")
    g.wait_for(lambda: g.citem is not None, 5)
    weak = impact(ac.ITEMIMPACT_CURSOR, 1)
    check(weak is not None and weak["status"] in (0, 1) and [r["situation"] for r in weak["rows"]] == [1, 2, 3], "item impact answers for the cursor item with three situations (got %r)" % (weak,))
    weak_slot = free_slot(g)
    g.swap(weak_slot)
    g.wait_for(lambda: g.citem is None, 5)
    g.say("/create sword10q3")
    g.wait_for(lambda: g.citem is not None, 5)
    strong = impact(ac.ITEMIMPACT_CURSOR, 2)
    if weak and strong:
        w, s = weak["rows"][0], strong["rows"][0]
        log("1 target: sword1q1 %d -> %d, sword10q3 %d -> %d (dealt, 1000 = 1 HP/s)" % (w["dealt_now"], w["dealt_new"], s["dealt_now"], s["dealt_new"]))
        check(s["dealt_new"] > w["dealt_new"] > 0 and s["dealt_now"] == w["dealt_now"], "a strictly better sword shows more damage dealt (%d > %d)" % (s["dealt_new"], w["dealt_new"]))
        check(all(r["taken_now"] == r["dealt_now"] for r in strong["rows"] if r["situation"] == 3), "against a copy of yourself, damage dealt equals damage taken")
    strong_slot = free_slot(g)
    g.swap(strong_slot)
    g.wait_for(lambda: g.citem is None, 5)
    pack = impact(strong_slot, 3)
    check(pack is not None and strong is not None and pack["rows"] == strong["rows"], "the same sword asked for by backpack slot gives the same numbers")
    empty = impact(free_slot(g), 4)
    check(empty is not None and empty["status"] == 3 and not empty["rows"], "an empty slot answers 'empty' (got %r)" % (empty,))

    # a fight runs the hit rolls (fair randomness bags, src/luck.c); the
    # village is a peace zone, so go to the Wolf in the woods, by day: at
    # night one doesn't see far enough to find the animals
    g.say("/dlight 255")  # until by_the_clock()
    quiet(g, "on")
    g.say("/goto %d %d" % FIELD)
    g.wait_for(lambda: (g.x, g.y) == FIELD, 10)
    call(g, "south_wood_wolf", FIELD[0] + 2, FIELD[1])
    wolf = lambda: [c for c in g.characters() if c["name"] == "Wolf" and max(abs(c["x"] - g.x), abs(c["y"] - g.y)) <= 3]
    g.wait_for(wolf, 10)
    wolves = wolf()
    check(len(wolves) == 1, "meets a Wolf in the woods (at %s, wolves near: %r)" % ((g.x, g.y), wolves))
    if wolves:
        wcn = wolves[0]["cn"]

        # protocol 4: the melee hit chance against the Wolf (src/hitchance.c);
        # the modifiers add up to the difference, the percent is in 9..89
        g.ask_hitchance(wcn)
        check(g.wait_for(lambda: g.hitchance(wcn) is not None, 5), "answers EXT_CL_HITCHANCE for the Wolf")
        hc = g.hitchance(wcn) or {}
        parts = sum(hc.get(k, 0) for k in ("position", "dark_you", "dark_them", "terrain_you", "terrain_them", "demon"))
        check(hc.get("shown") and 9 <= hc.get("percent", -1) <= 89 and hc.get("offense", 0) > 0 and hc["offense"] - hc["defense"] + parts == hc["diff"], "a sane hit chance against the Wolf (%r)" % hc)
        n = len(g.ext)
        g.ask_hitchance((g.find_character("Godtest") or {"cn": 0})["cn"])
        g.pump(0.5)
        check(not any(sub == ac.EXT_SV_HITCHANCE for sub, _ in g.ext[n:]), "no hit chance against yourself")

        def wolf_health():
            for c in g.characters():
                if c["cn"] == wcn:
                    return c["health"]
            return 0  # gone: killed

        me = g.find_character("Godtest")
        quiet(g, "hits")
        g.ext.clear()
        g.attack(wcn)
        check(g.wait_for(lambda: wolf_health() < 100, 20), "attacking the Wolf hurts or kills it (health %d%%)" % wolf_health())
        g.pump(1.0)

        # enemy intent (src/intent.c): plain melee is never telegraphed, so
        # the Wolf biting back sends no intent
        g.pump(2.0)
        check(not [i for i in g.intents() if i["attacker"] == wcn], "the Wolf's bites are not telegraphed (intents: %r)" % g.intents()[-3:])

    quiet(g, "on")  # the wolf leaves, if he lives
    looting(g)
    quiet(g, "off")

    port = g.port_now
    g.say("/goto 132 172 3")
    check(g.wait_for(lambda: g.area_changes == 1 and g.login_done and (g.x, g.y) == (132, 172), 30), "follows the area change to Aston (port %s -> %s, at %s)" % (port, g.port_now, (g.x, g.y)))
    g.pump(1.0)
    maren = g.find_character("Maren")
    check(maren is not None and (maren["x"], maren["y"]) == (133, 172), "sees Maren on the map in Aston (got %r)" % (maren,))
    # how long the area change took, from SV_SERVER to the full map in Aston
    # (astonia_client.py _change_area()); the bound is generous so a slow CI
    # machine doesn't fail it, the numbers are for reading
    g.wait_for(lambda: "map_full" in g.area_timing, 5)
    t = g.area_timing
    print("    area change timing (ms after SV_SERVER): %s" % ", ".join("%s=%s" % kv for kv in t.items()))
    check(t.get("map_full") is not None and t["map_full"] < 5000, "the area change shows the full Aston map within 5 s (%s ms)" % t.get("map_full"))

    g.loot(0)
    check(g.wait_for(lambda: g.loot_answers(0) and g.loot_answers(0)[-1] == bytes([ac.LOOT_AUTO, ac.LOOT_ALL]), 5), "the looting switches came along to Aston")

    gold = g.gold
    sword = g.values.get(V_SWORD, 0)
    g.text.clear()
    g.say("unlearn sword")
    check(g.wait_for(lambda: any("Thy Sword is %d now" % (sword - 1) in t for t in g.text), 5), "Maren lowers Sword when asked (text: %r)" % g.text[-3:])
    check(g.wait_for(lambda: g.values.get(V_SWORD) == sword - 1 and g.gold is not None and gold - g.gold > 0, 5), "Sword drops to %d and the fee is paid (gold %s -> %s)" % (sword - 1, gold, g.gold))
    logout(g)

    # a god's /goto into a wall (area 1 at 1,1) must not lock the character
    # out: the failed login sends it back to its rest point (tick_login())
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.pump(1.0)
    g.say("/goto 1 1 1")
    try:
        g.wait_for(lambda: not g.connected, 15)
    except (ac.LoginRefused, TimeoutError, OSError):
        pass
    g.close()
    time.sleep(2.0)  # the area server writes the character back
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    try:
        g.connect(timeout=30)
        g.pump(1.0)
        check(g.login_done and (g.x, g.y) != (1, 1), "after a /goto into a wall the character logs in again at its rest point (at %s)" % ((g.x, g.y),))
        logout(g)
    except ac.LoginRefused as e:
        check(False, "after a /goto into a wall the character logs in again (refused: %s)" % e)


def grown_up():
    """What the group "play" leaves behind and the other groups build on:
    Godtest with exp, gold, a trained sword arm and auto looting, and
    Othertest as a god of level 25 (run.sh makes him a plain new player)."""
    god, other = clients = [ac.Client(HOST, name, PASSWORD, log=log) for name in ("Godtest", "Othertest")]
    for c in clients:
        c.connect(timeout=30)
        c.pump(1.0)
    god.say("/exp 200000")
    god.say("/ggold 50")
    for skill in ("Sword", "Attack"):
        god.say("/setskill Godtest %s 60" % skill)
    god.loot(0, bytes([ac.LOOT_AUTO]))
    god.say("/god Othertest")
    check(god.wait_for(lambda: any("Othertest" in t and "to on" in t for t in god.text), 10), "Othertest may use god commands (%r)" % god.text[-3:])
    check(god.wait_for(lambda: god.exp >= 200000 and god.values.get(16) == 60, 5), "Godtest has exp and can fight (exp %s, Sword %s)" % (god.exp, god.values.get(16)))
    other.pump(1.0)
    other.say("/setlevel 25")
    other.say("/setskill Othertest Attack 40")
    other.pump(1.0)
    for c in clients:
        logout(c)


def trading():
    """The trade window (src/trade.c, docs/trade.md): Godtest and Othertest trade,
    change something at the last moment, and end a trade in every way two clients
    can. All the time their things are counted."""
    def enter(name, x, y):
        for again in range(5):
            c = ac.Client(HOST, name, PASSWORD, log=log)
            try:
                c.connect(timeout=30)
                break
            except ac.LoginRefused as e:  # whoever comes back in the very moment the server lets him go is told to try again
                if "try again" not in str(e) or again == 4:
                    raise
                time.sleep(1.0)
        c.pump(1.0)
        c.say("/goto %d %d 1" % (x, y))
        c.wait_for(lambda: c.login_done and abs(c.x - x) + abs(c.y - y) <= 2, 30)
        if c.citem:
            c.swap(free_slot(c))
        c.trade_say(0, "B", 1)
        return c

    god, other = clients = [enter("Godtest", 125, 180), enter("Othertest", 127, 180)]

    def until(cond, timeout=5):
        end = time.time() + timeout
        while time.time() < end and not cond():
            for c in clients:
                c.pump(0.03)
        return bool(cond())

    def heard(c, text):
        return any(text in t for t in c.text)

    def make(c, what, attack=0):
        """A new item in the backpack: its slot."""
        slot = free_slot(c)
        c.say("/create " + what)
        until(lambda: c.citem is not None)
        if attack:
            c.say("/itemmod 0 Attack %d" % attack)
            until(lambda: False, 0.5)
        c.swap(slot)
        until(lambda: slot in c.items and c.citem is None)
        return slot

    def things():
        """Everything both have: sprites of the backpacks, and the gold."""
        return sorted(v[0] for c in (god, other) for k, v in c.items.items() if k >= BACKPACK_FIRST_SLOT), (god.gold or 0) + (other.gold or 0)

    def ask(a, b):
        """Invites until it may: after a login one counts as fighting for a while, and there are 5 seconds between two."""
        end = time.time() + 40
        while time.time() < end:
            n = len(b.trade_messages("invited"))
            who = a.find_character(b.name.decode())
            if who:
                a.trade_say(1, "H", who["cn"])
            if until(lambda: len(b.trade_messages("invited")) > n, 1.5):
                return b.trade_messages("invited")[-1]
        log("no invitation: %r" % a.text[-3:])
        return None

    def start(a, b):
        found = ask(a, b)
        if found:
            b.trade_say(2, "IB", found["id"], 1)
        return until(lambda: a.trade() and b.trade() and a.trade()["trade"] == b.trade()["trade"])

    def offer(c, slot, on=1):
        c.trade_say(3, "BB", slot, on)

    def press(c, kind):
        """Accept (5) or confirm (7) what he sees."""
        c.trade_say(kind, "I", c.trade().get("rev", 0))

    def both_press(kind):
        until(lambda: False, 3.3)  # locked that long
        for c in (god, other):
            press(c, kind)

    until(lambda: False, 1.0)
    ring, sword = make(god, "plain_gold_ring", 3), make(other, "plain_gold_ring", 4)
    spare = make(god, "torch")
    god.say("/ggold 20")
    until(lambda: False, 1.0)
    had = things()
    purses = god.gold or 0, other.gold or 0

    # asking
    check(god.trade_messages("asked") and other.trade_messages("asked"), "the server says that it has the trade window")
    other.trade_say(0, "B", 0)  # as a client without the window
    until(lambda: False, 5.0)
    who = god.find_character("Othertest")
    god.trade_say(1, "H", who["cn"])
    check(until(lambda: heard(god, "no trade window") or heard(god, "fighting")) and not other.trade_messages("invited"), "a client without the window isn't asked (%r)" % god.text[-2:])
    other.trade_say(0, "B", 1)
    invited = ask(god, other)
    if not check(invited and invited["name"] == "Godtest", "the other gets an invitation (%r)" % (invited,)):
        return
    other.trade_say(2, "IB", invited["id"], 0)
    check(until(lambda: heard(god, "doesn't want to trade")) and not god.trade() and not other.trade(), "and can say no")
    check(start(other, god), "asked by the other, he says yes: both have the window")

    # the first screen
    offer(god, ring)
    god.trade_say(4, "I", 500)
    offer(other, sword)
    until(lambda: len(other.trade()["items"][1]) == 1 and len(god.trade()["items"][1]) == 1 and other.trade()["sides"][1]["gold"] == 500)
    seen = other.trade()["items"][1].get(0) or {}
    check(seen.get("name") == "Ring" and (1, "Attack +3") in seen.get("lines", ()) and other.trade()["sides"][1]["gold"] == 500, "each sees what the other offers (%r)" % seen)
    check((1, "Attack +4") in god.trade()["items"][1][0]["lines"], "with all bonuses")
    other.trade_say(9, "BB", 1, 0)
    check(until(lambda: any("ITEMDESC6012" in t for t in other.text) and any("Base Value" in t for t in other.text)), "and can read the full description (%r)" % other.text[-4:])
    god.swap(ring)
    god.use_inv(ring)
    until(lambda: False, 0.7)
    check(god.citem is None and ring in god.items and heard(god, "is on offer"), "what is on offer stays where it is")
    press(other, 5)
    until(lambda: False, 0.5)
    check(not other.trade()["sides"][0]["ok"], "nobody accepts within 3 seconds of a change")

    # the last moment
    until(lambda: False, 3.0)
    press(other, 5)
    check(until(lambda: god.trade()["sides"][1]["ok"]), "then he can")
    old = other.trade()["rev"]
    offer(god, ring, 0)
    offer(god, spare)
    check(until(lambda: not other.trade()["sides"][0]["ok"] and [i["name"] for i in other.trade()["items"][1].values()] == ["Torch"]), "something else on offer: nobody has accepted any more (%r)" % other.trade())
    check(other.trade()["flags"] & 4, "and he is warned")
    until(lambda: False, 3.3)
    other.trade_say(5, "I", old)
    until(lambda: False, 0.5)
    check(not other.trade()["sides"][0]["ok"], "a click on what was there before counts for nothing")
    offer(god, spare, 0)
    offer(god, ring)
    until(lambda: False, 0.5)
    both_press(5)
    check(until(lambda: god.trade().get("stage") == other.trade().get("stage") == 2), "both accept: the second screen")
    offer(god, ring, 0)
    god.trade_say(4, "I", 1)
    until(lambda: False, 0.5)
    check(other.trade()["sides"][1]["gold"] == 500 and [i["name"] for i in other.trade()["items"][1].values()] == ["Ring"], "on which nothing changes")
    until(lambda: False, 3.0)
    press(other, 7)
    until(lambda: god.trade()["sides"][1]["ok"])
    god.trade_say(6)
    check(until(lambda: other.trade().get("stage") == 1 and not other.trade()["sides"][0]["ok"]), "back leads to the first one, and nothing is agreed")
    check(things() == had and (god.gold or 0, other.gold or 0) == purses, "nothing has changed hands so far")

    # the exchange
    both_press(5)
    until(lambda: god.trade().get("stage") == 2)
    both_press(7)
    check(until(lambda: not god.trade() and not other.trade()) and god.trade_messages("end")[-1]["why"] == other.trade_messages("end")[-1]["why"] == 1, "both confirm: done (%r)" % god.trade_messages("end")[-1:])
    until(lambda: False, 0.5)
    check((god.gold or 0, other.gold or 0) == (purses[0] - 500, purses[1] + 500) and things() == had, "the gold is paid, and nothing is doubled or lost (%r, %r)" % (purses, (god.gold or 0, other.gold or 0)))
    check(heard(other, "Godtest gave you the Ring"), "the chat says what he got")

    def ring_of(c, attack):
        """The slot of the ring with this bonus."""
        for slot, (sprite, _) in sorted(c.items.items()):
            if slot < BACKPACK_FIRST_SLOT:
                continue
            n = len(c.text)
            c.look_inv(slot)
            until(lambda: any("Base Value" in t for t in c.text[n:]), 1)
            if any("Attack +%d" % attack in t for t in c.text[n:]):
                return slot
        return None

    check(ring_of(god, 4) and ring_of(other, 3) and not ring_of(god, 3) and not ring_of(other, 4), "each has the other's ring")

    # every other end
    def both_sure():
        slot = ring_of(god, 4)
        if not slot or not start(god, other):
            return False
        offer(god, slot)
        other.trade_say(4, "I", 100)
        until(lambda: len(other.trade()["items"][1]) == 1)
        both_press(5)
        until(lambda: god.trade().get("stage") == 2)
        until(lambda: False, 3.3)
        press(other, 7)
        return until(lambda: god.trade().get("sides") and god.trade()["sides"][1]["ok"])

    had = things()
    check(both_sure(), "once more, up to the last click")
    other.trade_say(8)
    check(until(lambda: not god.trade() and not other.trade()) and god.trade_messages("end")[-1]["why"] == 3, "closing ends it")
    check(both_sure(), "and again")
    other.move(127, 186)
    check(until(lambda: not god.trade() and not other.trade()) and god.trade_messages("end")[-1]["why"] == 4, "walking away ends it")
    check(things() == had, "nothing is doubled or lost (%r, %r)" % (had, things()))
    until(lambda: (other.x, other.y) == (127, 186))  # run.sh counts how long a walk waits for its first step, and one in the middle of a step does
    until(lambda: False, 0.5)
    other.move(127, 180)
    until(lambda: (other.x, other.y) == (127, 180))
    check(both_sure(), "and again")
    other.say("/goto 132 172 3")
    check(until(lambda: not god.trade(), 20) and god.trade_messages("end")[-1]["why"] == 7, "going to another area ends it")
    until(lambda: other.area_changes >= 1 and other.login_done, 30)
    until(lambda: False, 1.0)
    check(things() == had and not other.trade(), "nothing is doubled or lost")
    other.say("/goto 127 180 1")
    until(lambda: other.area_changes >= 2 and other.login_done, 30)
    until(lambda: False, 1.0)
    other.trade_say(0, "B", 1)
    check(both_sure(), "and again")
    other.close()
    clients.remove(other)
    check(until(lambda: not god.trade(), 20) and god.trade_messages("end")[-1]["why"] == 7, "a lost connection ends it")
    press(god, 7)
    other = enter("Othertest", 127, 180)
    clients.append(other)
    until(lambda: False, 1.0)
    check(things() == had, "and when he is back nothing is doubled or lost")

    # a present
    slot = ring_of(god, 4)
    if check(slot and start(god, other), "a last one"):
        offer(god, slot)
        until(lambda: len(other.trade()["items"][1]) == 1)
        check(god.trade()["flags"] & 1 and other.trade()["flags"] & 2, "who gets nothing is warned")
        both_press(5)
        until(lambda: god.trade().get("stage") == 2)
        both_press(7)
        until(lambda: not god.trade())
    for c in (god, other):
        logout(c)
    god, other = clients = [enter("Godtest", 125, 180), enter("Othertest", 127, 180)]
    until(lambda: False, 1.0)
    check(things() == had and ring_of(other, 4) and ring_of(other, 3), "after a logout both have what they agreed to")
    for c in (god, other):
        logout(c)


def starter_gear():
    """Gear for new characters (src/starter.h, docs/starter-gear.md): a new
    warrior, mage and Seyan'Du start with a full set, wear what comes at
    levels 3, 5, 10, 15 and 20, and get nothing twice."""
    RINGS, CLOTHES, WEAPON = {0, 9, 11}, {1, 2, 3, 4, 5, 7, 8, 10}, 6  # WN_ in src/server.h
    V_ATTACK, V_PARRY, V_MAGICSHIELD, V_FLASH = 18, 19, 30, 31

    def enter(name):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        return c

    worn = lambda c: {s: i[0] for s, i in c.items.items() if s < 12}
    gifts = lambda c: sum("sends thee gifts" in t for t in c.text)

    god = enter("Godtest")
    for name, skill in (("Newwarrior", (V_ATTACK, V_PARRY)), ("Newmage", (V_FLASH, V_MAGICSHIELD)), ("Newseyan", (V_ATTACK, V_PARRY))):
        c = enter(name)
        check(set(worn(c)) == CLOTHES | {WEAPON}, "%s starts with a full set, rings and amulet come later (wears %r)" % (name, sorted(worn(c))))
        start = worn(c)
        c.pump(2.0)
        check(not gifts(c), "%s gets nothing more at once" % name)

        exp = c.exp
        for nr, level in enumerate((3, 5, 10, 15, 20), 1):
            before = worn(c)
            god.say("/exp %s %d" % (name, level ** 4 - exp))
            exp = level ** 4
            god.pump(0.2)
            check(c.wait_for(lambda: gifts(c) == nr, 15), "%s gets his gift at level %d (exp %s, %r)" % (name, level, c.exp, c.text[-3:]))
            c.pump(0.5)
            check(set(worn(c)) == CLOTHES | {WEAPON} | RINGS, "and wears something everywhere (%r)" % sorted(worn(c)))
            bonus = [c.totals.get(v, 0) for v in skill]
            log("%s at level %d: totals of %r are %r, %d things in the backpack" % (name, level, skill, bonus, sum(s >= BACKPACK_FIRST_SLOT for s in c.items)))
            if level == 5:
                changed = {s for s in before if worn(c).get(s) != before[s]}
                check(changed == ({WEAPON} if name == "Newmage" else {1, 3, 4, 6, 7}), "steel at level 5 (%r)" % sorted(changed))
        check(worn(c)[8] == start[8], "the torch is still there")

        n = len(c.text)
        c.look_inv(9)
        check(c.wait_for(lambda: any("Bound to your account" in t for t in c.text[n:]) and any("a gift of Ishtar" in t for t in c.text[n:]), 5), "the ring is bound and says where it is from (%r)" % c.text[n:])

        had = dict(c.items)
        logout(c)
        c = enter(name)
        god.say("/exp %s %d" % (name, 21 ** 4 - exp))
        god.pump(0.2)
        c.wait_for(lambda: c.exp >= 21 ** 4, 10)
        c.pump(3.0)
        check(not gifts(c) and c.items == had, "%s gets nothing twice after a new login and at level 21" % name)
        logout(c)
    logout(god)


def player_options():
    """What a player can switch (src/options.h, docs/protocol.md "Options"), by
    his client and by command, and gifts of Ishtar: off, on again, enhanced
    and then his own."""
    GIFTS, HINTS, MAXLAG, LIFE, PULSE, BLESS, FOLLOW = 1, 2, 3, 4, 10, 11, 14
    RING = 9  # with Attack

    def enter(name):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        return c

    god, c = enter("Godtest"), enter("Opttest")
    gifts = lambda: sum("sends thee gifts" in t for t in c.text)
    value = lambda nr: (c.options() or {}).get(nr, (None,))[0]
    lists = lambda: sum(sub == ac.EXT_SV_OPTIONS for sub, _ in c.ext)

    def both(cond, timeout=10):
        end = time.time() + timeout
        while time.time() < end and not cond():
            god.pump(0.03)
            c.pump(0.03)
        return bool(cond())

    def put(nr, v):
        """Set one and wait for the answer."""
        n = lists()
        c.set_option(nr, v)
        both(lambda: lists() > n, 5)
        return value(nr)

    def level(n):
        god.say("/exp Opttest %d" % (n ** 4 - c.exp))
        return both(lambda: c.exp >= n ** 4)

    def look(slot):
        n = len(c.text)
        c.look_inv(slot)
        both(lambda: len(c.text) > n, 3)
        both(lambda: False, 0.3)
        return " ".join(c.text[n:])

    both(lambda: False, 1.5)
    check(c.options() is None, "nobody hears of options who didn't ask")
    c.send_ext(ac.EXT_CL_OPTIONS, bytes([1]))
    check(both(lambda: c.options() is not None, 5), "the options come when asked for")
    have = c.options() or {}
    check({GIFTS, HINTS, LIFE, FOLLOW} <= set(have) and all(have[n][0] == 1 for n in (GIFTS, HINTS, LIFE, FOLLOW)), "gifts, hints, potions and following are on (%r)" % have)
    check(have.get(MAXLAG) == (10, 3, 20), "ten seconds of lag, 3 to 20 allowed (%r)" % (have.get(MAXLAG),))
    check(PULSE not in have and BLESS not in have, "no spells for a warrior")

    check(put(LIFE, 0) == 0 and put(FOLLOW, 0) == 0 and put(MAXLAG, 15) == 15, "three of them set (%r)" % c.options())
    c.say("/status")
    check(both(lambda: any("/NOLIFE]: On" in t for t in c.text) and any("/NOMOVE]: Yes" in t for t in c.text) and any("/MAXLAG]: 15" in t for t in c.text), 5), "and /status agrees")
    check(put(MAXLAG, 99) == 15 and put(MAXLAG, -1) == 15 and put(LIFE, 2) == 0 and put(PULSE, 1) is None and put(200, 1) is None, "nonsense is answered with what is (%r)" % c.options())
    c.send_ext(ac.EXT_CL_OPTIONS, b"")
    c.send_ext(ac.EXT_CL_OPTIONS, bytes([2, LIFE]))
    c.send_ext(ac.EXT_CL_OPTIONS, bytes([77, 1, 1, 1]))
    c.say("/nolife")
    check(both(lambda: value(LIFE) == 1, 5), "a typed command reaches the client by itself")

    check(put(GIFTS, 0) == 0, "gifts off")
    level(5)
    both(lambda: False, 4)
    check(not gifts(), "then none come at level 5")
    logout(c)
    c = enter("Opttest")
    c.send_ext(ac.EXT_CL_OPTIONS, bytes([1]))
    check(both(lambda: value(GIFTS) == 0, 5) and value(MAXLAG) == 15 and value(FOLLOW) == 0, "a new login keeps them (%r)" % c.options())
    c.say("/gifts on")
    check(both(lambda: gifts() == 1, 15) and value(GIFTS) == 1, "on again brings one")
    both(lambda: False, 1.5)
    check(gifts() == 1 and any("/gifts off" in t for t in c.text), "only one, and says how to switch it off")
    check("Attack +2" in look(RING) and "no merchant pays" in look(RING) and "Base Value" not in look(RING), "it is the newest, and worth nothing (%r)" % look(RING))

    # an orb: from then on it is his own
    god.say("/goto %d %d 1" % (c.x, c.y))
    both(lambda: god.find_character("Opttest"), 5)
    god.say("/create orb100000")
    both(lambda: god.citem is not None)
    who = god.find_character("Opttest")
    if who:
        god.give(who["cn"])
    if not check(both(lambda: c.citem is not None), "gets an orb"):
        return
    orb = free_slot(c)
    c.swap(orb)
    both(lambda: c.citem is None)
    c.swap(RING)
    both(lambda: c.citem is not None)
    n = len(c.text)
    c.use_inv(orb)
    check(both(lambda: any("Attack +3" in t for t in c.text[n:]), 5), "a gift can be enhanced (%r)" % c.text[n:])
    c.swap(RING)
    both(lambda: c.citem is None)
    check("Base Value" not in look(RING), "and is still worth nothing (%r)" % look(RING))

    level(10)
    check(both(lambda: gifts() == 2, 15), "the next gift comes")
    both(lambda: False, 1.0)
    check("Attack +3" in look(RING) and "a gift of Ishtar" not in look(RING), "and leaves the ring he enhanced on his finger (%r)" % look(RING))
    other = [look(s) for s in (11, 0)]
    check(all("+3" in t and "a gift of Ishtar" in t for t in other), "the others are replaced (%r)" % other)
    given = lambda plus: any("Attack +%d" % plus in t and "a gift of Ishtar" in t for t in [look(s) for s in sorted(c.items) if s >= BACKPACK_FIRST_SLOT])
    check(not given(3), "a ring no better than his is not given")
    level(15)
    check(both(lambda: gifts() == 3, 15), "and the one after that")
    both(lambda: False, 1.0)
    check("Attack +3" in look(RING) and given(4), "a better ring goes into the backpack, his own stays on")
    logout(c)
    logout(god)


def stash():
    """The depot and bank of an account (src/stash.c, docs/stash.md), used by
    Godtest and Typetest at once: a depot from before is moved, both take the
    same thing in the same moment, in one area and in two, and there is
    always one of it."""
    if not os.environ.get("SMOKE_DB_CMD"):
        print("SKIP stash: needs the database, which only run.sh can reach")
        return
    RING = "smoke test ring"  # the description, so nothing else is counted
    CAMERON, ASTON = (139, 101), (124, 188)  # depots of the account

    def offline(name):
        end = time.time() + 30
        while db_value("select current_area from chars where name='%s'" % name) != "0" and time.time() < end:
            time.sleep(0.5)

    def leave(c, name):
        """From a blue square: elsewhere he stays in the world for a while, and the stash with him."""
        c.say("/goto 126 179 1")
        c.wait_for(lambda: c.login_done and abs(c.x - 126) + abs(c.y - 179) <= 2, 30)
        c.pump(1.0)
        logout(c)
        offline(name)

    def unpacked(sql):
        data = bytes.fromhex(db_value(sql))
        return zlib.decompressobj().decompress(data[12:]) if data[:4] == struct.pack("<I", 0x84736251) else data

    def enter(name, at, area, knows):
        c = ac.Client(HOST, name, PASSWORD, log=log)
        c.connect(timeout=30)
        c.pump(1.0)
        go(c, at, area)
        if c.citem:
            c.swap(free_slot(c))
            c.pump(0.5)
        if knows:
            c.stash(0)
        return c

    def go(c, at, area):
        c.say("/goto %d %d %d" % (at[0], at[1] + 1, area))
        c.wait_for(lambda: c.login_done and abs(c.x - at[0]) + abs(c.y - at[1]) <= 3, 30)
        c.pump(1.0)

    def both(cond, timeout=8):
        end = time.time() + timeout
        while time.time() < end:
            for c in (a, b):
                if c.connected:
                    c.pump(0.03)
            if cond():
                return True
        return False

    def rings(c):
        """places of the backpack with the ring"""
        return [s for s in c.items if s >= BACKPACK_FIRST_SLOT and s not in had[c] and c.items[s][0] == sprite]

    def places(c):
        return [(at, i) for at, i in sorted(c.stash_window()["items"].items()) if i[3].startswith(RING)]

    def one(c, text):
        n = len(c.text)
        c.say(text)
        both(lambda: len(c.text) > n, 8)
        both(lambda: False, 0.5)
        return " / ".join(c.text[n:])

    # a depot as 3.5 kept it: a ring in the 4th and in the last place, 700 gold
    a = enter("Godtest", CAMERON, 1, False)
    a.say("/create plain_gold_ring")
    a.wait_for(lambda: a.citem is not None, 5)
    sprite = a.citem[0]
    at = free_slot(a)
    a.swap(at)
    a.wait_for(lambda: a.citem is None, 5)
    a.pump(1.0)
    leave(a, "Godtest")
    data = unpacked("select hex(item) from chars where name='Godtest'")
    size = 252
    item = next((data[n:n + size] for n in range(0, len(data), size) if struct.pack("<i", sprite) in data[n + 128:n + size] and data[n + 8:n + 12] == b"Ring"), None)
    if not check(item, "the save has the ring"):
        return
    item = item[:48] + RING.encode().ljust(80, b"\0") + item[128:]
    places_35 = bytearray(120 * size)
    for n in (3, 119):
        places_35[n * size:(n + 1) * size] = item
    old = struct.pack("<IIIiii10i", 1, 1, 1, 70000, 0, 0, *[0] * 10) + bytes(places_35)
    z = zlib.compressobj(1)
    packed = z.compress(old) + z.flush(zlib.Z_SYNC_FLUSH)
    blob = struct.pack("<III", 0x84736251, len(old), len(packed)) + packed
    gold = int(db_value("select ifnull(sum(gold),0) from depot where ID=1")) + 70000
    check(db_value("select count(*) from depot where ID=1 and area>0") == "0", "nobody has the stash while nobody of the account is there")
    db_value("insert into depot (ID,area,mirror,cID,data) values (1,-1,-1,-1,X'%s') on duplicate key update data=values(data)" % blob.hex())

    a = enter("Godtest", CAMERON, 1, True)
    b = enter("Typetest", (CAMERON[0] + 1, CAMERON[1]), 1, False)
    had = {c: [s for s in c.items] for c in (a, b)}
    a.use(*CAMERON)
    if not check(both(lambda: a.stash_window()["state"] == 2 and len(places(a)) == 2), "the window opens with both rings of the old depot (%r)" % (a.stash_window()["tabs"],)):
        return
    w = a.stash_window()
    check(w["usable"] == 4 and len(w["tabs"]) == 4 and w["gold"] == gold, "4 tabs and the gold (%d of %d)" % (w["gold"], gold))
    check([p for p, _ in places(a)] == [(0, 3), (1, 59)], "each in its place (%r)" % places(a))
    check(db_value("select count(*) from depot where ID=1 and data is null and version=2") == "1" and int(db_value("select count(*) from depot_old where ID=1")) >= 1, "the old one is moved, with a copy")
    b.use(*CAMERON)
    check(both(lambda: b.con_cnt == 120 and b.container.get(3) == sprite and b.container.get(119) == sprite), "an older client sees the first two tabs as its depot (%d, %r)" % (b.con_cnt, b.container))

    # both want the same ring in the same moment
    wrong = []
    for n in range(6):
        nr = a.stash_window()["items"][0, 3][0]
        first, second = (lambda: a.stash(2, "BBI", 0, 3, nr)), (lambda: b.take_fast(3))
        if n % 2:
            first, second = second, first
        first(), second()
        both(lambda: rings(a) or rings(b), 5)
        both(lambda: False, 0.7)
        if len(rings(a)) + len(rings(b)) != 1 or len(places(a)) != 1:
            wrong.append((rings(a), rings(b), places(a)))
            break
        if rings(a):
            a.stash(3, "BBB", rings(a)[0], 0, 3)
        else:
            b.swap(rings(b)[0])
            both(lambda: b.citem is not None, 5)
            b.click_container(3)
        both(lambda: len(places(a)) == 2 and not rings(a) and not rings(b) and b.citem is None, 5)
    check(not wrong, "both take it at once, one gets it (%r)" % wrong)
    check(len(places(a)) == 2, "and it is back in its place (%r)" % places(a))

    # tabs
    a.stash(4, "BB", 3, 5)
    a.send_ext(ac.EXT_CL_STASH, bytes([4, 3, 5]) + b"Rings \x01and more")
    check(both(lambda: len(a.stash_window()["tabs"]) == 4 and a.stash_window()["tabs"][3][1:] == (5, 0, "Rings and more")), "a tab gets a name and a colour (%r)" % a.stash_window()["tabs"][3:])
    nr = a.stash_window()["items"][0, 3][0]
    a.stash(1, "BBI", 0, 3, nr)
    both(lambda: a.citem is not None, 5)
    a.stash(1, "BBI", 3, 17, 0)
    check(both(lambda: a.citem is None and (3, 17) in a.stash_window()["items"], 5), "an item goes into a chosen place of the last tab (%r)" % places(a))
    a.stash(8, "B", 3)
    check(both(lambda: (3, 0) in a.stash_window()["items"] and (3, 17) not in a.stash_window()["items"], 5), "sorted, it lies in the first")
    a.stash(2, "BBI", 3, 0, 12345)
    check(both(lambda: "This place has just changed." in a.stash_window()["said"], 5) and not rings(a), "a click meant for something else moves nothing")
    n = len(a.ext)
    a.stash(7, "BBIH", 3, 0, a.stash_window()["items"][3, 0][0], 7)
    check(both(lambda: len(a.ext) > n or any(RING in t for t in a.text), 5), "it can be looked at")

    # gold, by number and with the banker
    purse = a.gold
    a.stash(6, "I", 50000)
    check(both(lambda: a.gold == purse + 50000 and a.stash_window()["gold"] == gold - 50000, 5), "takes out 500 gold (%r)" % a.gold)
    a.stash(6, "I", gold)
    check(both(lambda: "There is not that much gold in your account." in a.stash_window()["said"], 5) and a.gold == purse + 50000, "but no more than there is")
    a.stash(5, "I", 12345)
    check(both(lambda: a.gold == purse + 37655 and a.stash_window()["gold"] == gold - 37655, 5), "pays in 123 gold and 45 silver")
    a.say("/goto 142 102 1")
    check(both(lambda: a.stash_window()["state"] == 0, 5), "the window closes when he walks away")
    both(lambda: False, 1.0)
    said = one(a, "balance")
    both(lambda: any("gold in thine account" in t for t in a.text[-5:]), 10)
    told = [int(re.sub(r"\D", "", t.split("Thou hast")[1].split("gold")[0])) for t in a.text if "gold in thine account" in t and "Thou hast" in t]
    check(told and told[-1] == (gold - 37655) // 100, "the banker knows the same account (%r, %r)" % (told, said))
    a.say("deposit 76")
    check(both(lambda: a.gold == purse + 30055, 10), "and takes money (%r)" % a.gold)
    a.say("withdraw 76")
    check(both(lambda: a.gold == purse + 37655, 10), "and gives it back (%r)" % a.gold)

    # one in Cameron, one in Aston
    leave(b, "Typetest")
    b = enter("Typetest", ASTON, 3, True)
    had[b] = [s for s in b.items]
    go(a, CAMERON, 1)
    a.stash(0)
    a.use(*CAMERON)
    check(both(lambda: a.stash_window()["state"] == 2 and len(places(a)) == 2), "Cameron has it")
    started = time.time()
    b.use(*ASTON)
    check(both(lambda: b.stash_window()["state"] == 2 and len(places(b)) == 2, 10), "Aston gets it, without anybody logging out (%.1f s, %r)" % (time.time() - started, b.stash_window()["tabs"]))
    check(both(lambda: a.stash_window()["state"] == 3, 5), "the window in Cameron says that it is used elsewhere (%r)" % a.stash_window()["state"])
    wrong = []
    for n in range(6):
        # the one who last had it knows where it lies; the other sees what was there
        at, i = places(b if n % 2 else a)[0]
        for c in (a, b) if n % 2 else (b, a):
            c.stash(2, "BBI", at[0], at[1], i[0])
        both(lambda: rings(a) or rings(b), 10)
        both(lambda: False, 2.0)
        if len(rings(a)) + len(rings(b)) != 1:
            wrong.append((n, rings(a), rings(b), a.stash_window()["said"][-2:], b.stash_window()["said"][-2:]))
            break
        c = a if rings(a) else b
        c.stash(3, "BBB", rings(c)[0], at[0], at[1])
        both(lambda: not rings(c) and c.stash_window()["state"] == 2 and len(places(c)) == 2, 10)
        other = b if c is a else a
        other.stash(8, "B", 3)  # does nothing but fetch it, so both know the same again
        both(lambda: other.stash_window()["state"] == 2 and len(places(other)) == 2, 10)
    check(not wrong, "both take it at once in two areas, one gets it (%r)" % wrong)

    # bought tabs
    said = one(a, "/stashtabs Typetest 2")
    check("2 bought tabs, 6 in all" in said or both(lambda: any("2 bought tabs, 6 in all" in t for t in a.text), 5), "a god adds two tabs (%r)" % said)
    both(lambda: False, 1.0)
    a.stash(8, "B", 3)
    check(both(lambda: a.stash_window()["state"] == 2 and a.stash_window()["usable"] == 6, 10), "they are there at once (%r)" % a.stash_window()["usable"])
    at, i = places(a)[0]
    a.stash(1, "BBI", at[0], at[1], i[0])
    both(lambda: a.citem is not None, 5)
    a.stash(1, "BBI", 5, 2, 0)
    check(both(lambda: a.citem is None and (5, 2) in a.stash_window()["items"], 5), "the last one takes an item")
    one(a, "/stashtabs Typetest 0")
    both(lambda: False, 1.0)
    a.stash(8, "B", 3)
    check(both(lambda: a.stash_window()["usable"] == 4 and len(a.stash_window()["tabs"]) == 6, 10) and a.stash_window()["tabs"][5][0] == 0, "without them what lies there stays in sight (%r)" % a.stash_window()["tabs"])
    a.stash(1, "BBI", 5, 2, a.stash_window()["items"][5, 2][0])
    check(both(lambda: a.citem is not None and len(a.stash_window()["tabs"]) == 4, 5), "and can be taken out")
    a.stash(1, "BBI", 5, 2, 0)
    both(lambda: False, 0.7)
    check(a.citem is not None, "but not put back")
    a.stash(1, "BBI", 0, 0, 0)
    both(lambda: a.citem is None, 5)
    left = a.stash_window()["gold"]
    had[a] = had[b] = []

    # everybody goes: nobody has it, and the database has all of it once
    leave(a, "Godtest")
    leave(b, "Typetest")
    check(db_value("select area from depot where ID=1") == "-1", "the last one leaves the stash free")
    check(db_value("select gold from depot where ID=1") == str(left) == str(gold - 37655), "the gold is right (%r)" % left)
    cnt = 0
    for tab in db_value("select tab from stash_tab where ID=1").split():
        cnt += unpacked("select hex(items) from stash_tab where ID=1 and tab=%s" % tab).count(RING.encode())
    carried = sum(unpacked("select hex(item) from chars where name='%s'" % name).count(RING.encode()) for name in ("Godtest", "Typetest"))
    check((cnt, carried) == (2, 0), "and both rings are in it (%d, %d carried)" % (cnt, carried))


def by_day():
    daylight(255)


def no_limit():
    """Without the limit on skills and items (src/nolimit.h, docs/skill-limit.md),
    which is off unless switched on: the client is told, and magic stones have
    a strength only and go into an orb all at once."""
    g = ac.Client(HOST, "Godtest", PASSWORD, log=log)
    g.connect(timeout=30)
    g.say("/goto 126 179 1")
    g.wait_for(lambda: g.login_done and (g.x, g.y) == (126, 179), 30)
    g.pump(1.0)
    limits = lambda: [struct.unpack_from("<HH", p) for sub, p in g.ext if sub == ac.EXT_SV_LIMITS]
    check(limits() and limits()[-1] == (100, 20), "the client is told that skills end at 100 and items at +20 (%r)" % limits())

    def pack(what):
        g.say("/create " + what)
        g.wait_for(lambda: g.citem is not None, 5)
        slot = next(n for n in range(30, 70) if n not in g.items)
        g.swap(slot)
        g.wait_for(lambda: g.citem is None and slot in g.items, 5)
        return slot

    def after(act, answer, what):
        g.text.clear()
        act()
        return check(g.wait_for(lambda: any(answer in t for t in g.text), 5), "%s (%r)" % (what, g.text[-4:]))

    if g.citem is not None:
        g.junk()
        g.wait_for(lambda: g.citem is None, 5)
    after(lambda: g.say("/nolimit on"), "Skills go to 120 here in area 1", "a god switches the new limits on in Cameron")  # AS35_NO_SKILL_LIMIT does in all areas
    check(g.wait_for(lambda: limits()[-1] == (120, 0), 5), "and the client hears of it (%r)" % limits())
    orb, earth, ice = pack("orb1000"), pack("alc_stone1"), pack("alc_stone3")
    after(lambda: g.look_inv(ice), "Strength: 500", "an ice stone has 500 strength")
    check(not any("Complexity" in t for t in g.text), "and nothing else")
    after(lambda: g.use_inv(orb), "magic stones in your backpack", "the orb used with an empty hand asks")
    check(earth in g.items and ice in g.items, "and takes nothing yet")
    after(lambda: g.use_inv(orb), "New Strength", "used again it takes them all")
    check(g.wait_for(lambda: earth not in g.items and ice not in g.items, 5), "and they are gone")
    g.swap(orb)
    g.wait_for(lambda: g.citem is not None, 5)
    g.junk()
    g.wait_for(lambda: g.citem is None, 5)

    # an orb of one skill on a ring that is above +1 (docs/skillorbs.md): magic stones pay the difference
    parry = pack("skillorb")
    g.say("/create plain_gold_ring")
    g.wait_for(lambda: g.citem is not None, 5)
    after(lambda: g.say("/itemmod 0 Attack 2"), "Attack +2", "a ring at +2")  # before the orb is used on it
    after(lambda: g.use_inv(parry), "takes 2,250 strength", "a stat on a ring at +2 has its price")
    check(any("3 Hell Stones" in t for t in g.text) and parry in g.items, "in stones of each kind, and the orb stays (%r)" % g.text[-3:])
    stow = next(n for n in range(30, 70) if n not in g.items)
    g.swap(stow)
    g.wait_for(lambda: stow in g.items, 5)
    hell = [pack("alc_stone4") for _ in range(4)]
    g.swap(stow)
    g.wait_for(lambda: g.citem is not None, 5)
    after(lambda: g.use_inv(parry), "backpack: 3 Hell Stones", "with four in the backpack it would take three")
    check(any("Attack +2, Parry +2" in t for t in g.text) and all(n in g.items for n in hell), "and is shown first (%r)" % g.text[-3:])
    g.pump(1.5)
    g.use_inv(parry)
    check(g.wait_for(lambda: parry not in g.items and sum(n in g.items for n in hell) == 1, 5), "then the orb and three stones are gone")
    g.junk()
    g.wait_for(lambda: g.citem is None, 5)
    g.swap(next(n for n in hell if n in g.items))
    g.wait_for(lambda: g.citem is not None, 5)
    g.junk()
    after(lambda: g.say("/nolimit off"), "Skills go to 100 here in area 1", "switched back")
    check(g.wait_for(lambda: limits()[-1] == (100, 20), 5), "which the client hears, too")
    logout(g)


def by_the_clock():
    daylight(0)


# Every check is in one of these groups, in this order; CI plays each on a server of its own, run.sh alone plays all of them on one.
# A group needs nothing another one did, except what grown_up() does; within a group a check may build on those before it.
# tests/unit/smoke_groups_test.py fails when a check is in none. README.md says more.
def market():
    """The market (src/market.c, docs/marketplace.md) with three players:
    Godtest sells, Othertest and Markettest buy, in the end both the last one
    of something at the same moment. At every step all goods and all gold are
    counted: in the purses and backpacks, on offer, waiting to be picked up,
    and what the market kept."""
    names = ("Godtest", "Othertest", "Markettest")
    clients = [ac.Client(HOST, name, PASSWORD, log=log) for name in names]
    seller, one, two = clients

    def until(cond, timeout=8):
        end = time.time() + timeout
        while time.time() < end:
            for c in clients:
                if c.connected:
                    c.pump(0.05)
            if cond():
                return True
        return False

    def go(c, x, y, area):
        c.say("/goto %d %d %d" % (x, y, area))
        return until(lambda: c.login_done and c.x is not None and abs(c.x - x) + abs(c.y - y) <= 4, 30)

    def talk(c):
        """To the keeper. The client tells in every area that it has the window."""
        c.market(0, "B", 1)
        n = len(c.market_answers(0))
        for _ in range(3):
            c.say("market")
            if until(lambda: len(c.market_answers(0)) > n, 4):
                return c.market_answers(0)[-1]
        return None

    def ask(c, kind, what, form="", *values):
        n = len(c.market_answers(kind))
        c.market(what, form, *values)
        return c.market_answers(kind)[-1] if until(lambda: len(c.market_answers(kind)) > n) else {}

    def result(c, what, form, *values):
        until(lambda: False, 0.4)
        return ask(c, 5, what, form, *values)

    def quote(c, slot):
        return ask(c, 3, 3, "B", slot)

    def slots(c, sprite):
        return [s for s in range(30, 70) if c.items.get(s, (0,))[0] == sprite]

    def units(c, sprite):
        found = slots(c, sprite)
        return quote(c, found[0]).get("units", -1000000) if found else 0

    def lines(c, text):
        return ask(c, 1, 1, "BBBBHBHBBB%ds" % len(text), 7, 0, 1, 0, 0, 255, 0, 0, 255, len(text), text.encode()).get("lines", [])

    def made(c, name):
        """The slot and sprite of something new in the backpack."""
        c.say("/create " + name)
        until(lambda: c.citem is not None)
        slot, sprite = free_slot(c), c.citem[0]
        c.swap(slot)
        until(lambda: c.citem is None)
        return slot, sprite

    for c in clients:
        c.connect(timeout=30)
    until(lambda: all(c.login_done and c.x is not None for c in clients), 15)
    for n, c in enumerate(clients):
        if not check(go(c, 140 + n, 118, 1), "%s is at the market in Cameron (%s, %s)" % (names[n], c.x, c.y)):
            return
        empty_backpack(c)
        purse = c.gold or 0
        c.say("/ggold 1000")
        until(lambda: (c.gold or 0) >= purse + 100000)
    quiet(seller, "on")  # nobody walks in and hits somebody while they trade
    opened = [talk(c) for c in clients]
    if not check(all(opened) and opened[0]["cut"] == 5, "the keeper opens his books (%r)" % opened[0]):
        return
    check(seller.market_answers(6), "and says what waits")

    # 300 units of silver in three stacks
    for _ in range(3):
        slot, silver = made(seller, "silver100")
    was_silver = [units(c, silver) for c in clients]
    was_gold = [c.gold or 0 for c in clients]

    def counted(what):
        for _ in range(8):  # what was done a moment ago may not be written yet
            sums = db_value("select ifnull((select sum(gold) from pickup),0),ifnull((select sum(cut) from market_sale),0),ifnull((select sum(amount) from market_offer where name='Silver'),0),ifnull((select sum(amount) from pickup where text='Silver'),0)").split()
            waits, cut, offered, back = [int(n) for n in sums]
            gold = sum(c.gold or 0 for c in clients) + waits + cut
            now = sum(units(c, silver) for c in clients) + offered + back
            if (gold, now) == (sum(was_gold), sum(was_silver)):
                break
            until(lambda: False, 0.5)
        check((gold, now) == (sum(was_gold), sum(was_silver)), "%s: all gold and silver is there (%d of %d, %d of %d)" % (what, gold, sum(was_gold), now, sum(was_silver)))

    q = quote(seller, slot)
    check(q.get("units", 0) >= 300 and q["code"] == 0 and q["name"] == "Silver", "all his silver can be sold at once (%r)" % q)
    said = result(seller, 6, "BIII", slot, q["mark"], 100, 60)
    check(said.get("code") == 4, "100 units are on offer (%r)" % said)
    slot = slots(seller, silver)[0]
    said = result(seller, 6, "BIII", slot, quote(seller, slot)["mark"], 150, 50)
    check(said.get("code") == 4, "and 150 cheaper ones (%r)" % said)
    counted("offered")

    found = lines(one, "silv")
    if not check(len(found) == 1 and found[0]["amount"] == 250 and found[0]["price"] == 50, "one line with both offers (%r)" % found):
        return
    key = found[0]["key"]
    own = lines(seller, "silv")
    check(own and own[0]["amount"] == 0 and own[0]["own"] == 250, "the seller sees they are his own (%r)" % own)
    ladder = ask(one, 2, 2, "I16s", 0, key)
    check(ladder.get("steps") == [(50, 150), (60, 100)], "what any number costs (%r)" % ladder)

    # the seller is somewhere else when it is sold
    check(go(seller, 126, 179, 3), "Godtest is in Aston")
    quiet(seller, "on")
    seller.text.clear()
    said = result(one, 5, "I16sII", 0, key, 200, 10499)
    check(said.get("code") == 2 and said["number"] == 10500, "not for less than it costs (%r)" % said)
    gold = one.gold
    said = result(one, 5, "I16sII", 0, key, 200, 10500)
    check(said.get("code") == 1 and until(lambda: one.gold == gold - 10500), "200 units from both offers (%r, gold %s -> %s)" % (said, gold, one.gold))
    check(until(lambda: units(one, silver) == was_silver[1] + 200), "are in his backpack")
    check(until(lambda: any("Sold at the market: 150 Silver" in t for t in seller.text) and any("Sold at the market: 50 Silver" in t for t in seller.text)), "the seller is told in another town (%r)" % seller.text[-4:])

    # the last one, and two who want it
    quiet(seller, "off")
    check(go(seller, 140, 118, 1) and talk(seller), "Godtest is back")
    counted("sold")
    slot, potion = made(seller, "healing_potion1")
    q = quote(seller, slot)
    check(any("hitpoints" in t for _, t in q.get("lines", [])), "a potion says what it does (%r)" % q)
    said = result(seller, 6, "BIII", slot, q["mark"], 1, 2000)
    check(said.get("code") == 4, "one potion is on offer (%r)" % said)
    found = [l for l in lines(one, q["name"]) if l["price"] == 2000]
    if check(len(found) == 1, "the potion is there (%r)" % found):
        purse = [one.gold, two.gold]
        have = [len(slots(one, potion)), len(slots(two, potion))]
        before = [len(one.market_answers(5)), len(two.market_answers(5))]
        for c in (one, two):
            c.market(5, "I16sII", 0, found[0]["key"], 1, 2000)
        until(lambda: len(one.market_answers(5)) > before[0] and len(two.market_answers(5)) > before[1])
        until(lambda: False, 1.5)
        codes = [one.market_answers(5)[-1], two.market_answers(5)[-1]]
        check(sorted(c["code"] for c in codes) == [1, 3], "one gets it, the other is told (%r)" % codes)
        paid = [purse[0] - one.gold, purse[1] - two.gold]
        got = [len(slots(one, potion)) - have[0], len(slots(two, potion)) - have[1]]
        check(sorted(paid) == [0, 2000] and got == [p // 2000 for p in paid], "who has it has paid, and nobody else (%r, %r)" % (paid, got))
    counted("the last one")

    # taken back, and all picked up
    mine = ask(seller, 4, 4)
    check([(o["amount"], o["units"]) for o in mine.get("offers", [])] == [(50, 100)], "50 of 100 are still on offer (%r)" % mine.get("offers"))
    check(sorted(w["gold"] for w in mine.get("waits", [])) == [1900, 2850, 7125], "his gold waits, less the cut (%r)" % mine.get("waits"))
    said = result(seller, 7, "I", mine["offers"][0]["id"])
    check(said.get("code") == 5, "the rest is taken back (%r)" % said)
    gold, had = seller.gold, units(seller, silver)
    said = result(seller, 8, "I", 0)
    check(said.get("code") == 6 and said["number"] == 11875 and until(lambda: seller.gold == gold + 11875), "he picks up his gold (%r)" % said)
    check(until(lambda: units(seller, silver) == had + 50), "and the silver")
    counted("picked up")
    check(db_value("select count(*) from pickup") == "0" and db_value("select count(*) from market_offer") == "0", "nothing is left at the market")

    # a locked account sells nothing until it is open again, and staff can take an offer away
    slot = slots(seller, silver)[0]
    said = result(seller, 6, "BIII", slot, quote(seller, slot)["mark"], 20, 70)
    offers = lambda: [l for l in lines(one, "Silver") if l["price"] == 70]
    check(said.get("code") == 4 and len(offers()) == 1, "20 silver on offer (%r)" % said)
    account = "where ID=(select sID from chars where name='%s')" % names[0]
    db_value("update account set banned='Y' " + account)
    check(not offers(), "his account is locked: nobody sees it")
    db_value("update account set banned='N' " + account)
    check(len(offers()) == 1, "it is open again, and so is the offer")
    number = db_value("select ID from market_offer")
    one.say("/marketoffers " + names[0])
    check(until(lambda: any("Offer %s: 20 Silver for 0.70G" % number in t for t in one.text)), "staff can look up his offers (%r)" % one.text[-3:])
    one.say("/marketremove " + number)
    check(until(lambda: db_value("select count(*) from market_offer") == "0") and not offers(), "and take one off the market (%r)" % one.text[-3:])
    had = units(seller, silver)
    check(result(seller, 8, "I", 0).get("code") == 6 and until(lambda: units(seller, silver) == had + 20), "he gets his goods back")
    counted("removed")

    # not for sale
    slot, _ = made(seller, "torch")
    seller.use_inv(slot)
    until(lambda: False, 1.0)
    q = quote(seller, slot)
    check(q.get("code"), "a burning torch is refused (%r)" % q)

    quiet(seller, "off")
    purse = [c.gold for c in clients]
    for c in clients:
        go(c, 126, 179, 1)
        logout(c)
    again = login_as("Othertest")
    check(again.gold == purse[1], "he has what he had after a new login (%s, %s)" % (again.gold, purse[1]))
    logout(again)


def login_as(name):
    c = ac.Client(HOST, name, PASSWORD, log=log)
    c.connect(timeout=30)
    c.pump(1.5)
    return c


GROUPS = {
    "play": (basics, fight_and_loot, missions, mission_lord, tunnel_closed, worn_items, earrings, dialogue, quest_log, first_hour, imperial_vault, dialogues_elsewhere, recovery, binding, crafts, force_weld, gear_caps, dungeons, armory, armory_window, stash, market),
    # lose_connection() a few minutes before come_back()
    "together": (grown_up, quiet_village, parties, party_missions, party_pents, group_loot, by_day, regeneration, lose_connection, preconnect, border, open_borders, class_picks, hardcore, trading, no_limit, by_the_clock, come_back),
    # dense_pents() late: Godtest is of a high level afterwards, which death() needs; crash() last, for it takes an area server down
    "pentagrams": (grown_up, quiet_village, starter_gear, player_options, demon_kinds, pulse, piercing, dense_pents, death, hell, crash),
}


def main(names):
    print("Astonia smoke test against %s as %s: %s" % (HOST, NAME, ", ".join(names)))
    for name in names:
        for step in GROUPS[name]:
            if step is grown_up and "play" in names:
                continue
            started = time.time()
            step()
            print("    %s: %s took %d s" % (name, step.__name__, time.time() - started))

    print()
    if failures:
        print("SMOKE TEST FAILED: %d check(s) failed" % failures)
        sys.exit(1)
    print("SMOKE TEST PASSED")


if __name__ == "__main__":
    try:
        main(os.environ.get("SMOKE_GROUPS", " ".join(GROUPS)).split())
    except (ac.ProtocolError, ac.LoginRefused, TimeoutError, OSError) as e:
        print("FAIL %s: %s" % (type(e).__name__, e))
        sys.exit(1)
