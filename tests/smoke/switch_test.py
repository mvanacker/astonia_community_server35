"""The switch of docs/skill-limit.md on a world that was played without it: what a
character had before is there afterwards, stones and orbs are converted, he can
raise further, and nothing is lost when it is switched off again.

Usage: python switch_test.py HOST PASSWORD before|on|off
run.sh calls it three times and restarts the area servers in between. Switchtest
must be a god character that has never played.
"""
import struct
import sys
import time

import astonia_client as ac

HOST, PASSWORD, PART = sys.argv[1:4]
V_ATTACK, GOLD = 18, 30
failures = []


def check(ok, what):
    print(("PASS " if ok else "FAIL ") + what)
    if not ok: failures.append(what)
    return ok


g = ac.Client(HOST, "Switchtest", PASSWORD)
g.connect(timeout=30)
g.pump(2.0)


def ask(act, wait=1.5):
    """What the server says to it."""
    g.pump(0.3)
    g.text.clear()
    act()
    g.pump(wait)
    return " | ".join(g.text)


def pack(what, *more):
    """/create, and into the first free place from 60 on, away from what a new character has"""
    g.say("/create " + what)
    g.wait_for(lambda: g.citem is not None, 5)
    for line in more: g.say(line)
    g.pump(0.5)
    slot = next(n for n in range(60, 70) if n not in g.items)
    g.swap(slot)
    g.wait_for(lambda: g.citem is None and slot in g.items, 5)
    return slot


def raised(times=3):
    """Attack after asking for more that often"""
    for _ in range(times): g.send(struct.pack("<BH", ac.CL_RAISE, V_ATTACK))
    g.pump(1.5)
    return g.values.get(V_ATTACK)


def market(kind, what, form="", *values):
    """The keeper's answer of this kind (docs/marketplace.md)"""
    g.pump(0.4)
    n = len(g.market_answers(kind))
    g.market(what, form, *values)
    g.wait_for(lambda: len(g.market_answers(kind)) > n, 8)
    return (g.market_answers(kind)[n:] or [{}])[-1]


def at_market():
    g.say("/goto 140 118 1")
    g.wait_for(lambda: g.login_done and abs(g.x - 140) + abs(g.y - 118) <= 4, 30)
    g.market(0, "B", 1)
    g.pump(0.5)
    g.say("market")
    g.wait_for(lambda: g.market_answers(0), 8)
    return check(len(g.market_answers(0)) > 0, "at a market keeper")


limits = [struct.unpack_from("<HH", p) for sub, p in g.ext if sub == ac.EXT_SV_LIMITS]
if PART == "before":
    g.say("/setlevel 90")
    g.say("/setskill Switchtest Attack 99")
    g.pump(1.0)
    check(limits[-1:] == [(100, 20)], "off: the client is told 100 and +20 (%r)" % limits)
    check(raised() == 100, "off: Attack ends at 100 (%r)" % g.values.get(V_ATTACK))
    check([pack("alc_stone1"), pack("alc_stone3"), pack("orb1000"), pack("plain_gold_ring", "/itemmod 0 Attack 20")] == [60, 61, 62, 63], "two stones, an orb and a ring at +20 in the backpack (%r)" % sorted(g.items))
    said = ask(lambda: g.look_inv(61))
    check("Complexity" in said, "off: a stone has a complexity (%r)" % said)
    slot = pack("alc_stone1")
    if at_market():
        quote = market(3, 3, "B", slot)
        sold = market(5, 6, "BIII", slot, quote.get("mark", 0), 1, 5000000)
        check(sold.get("code") == 4, "off: a stone is offered at the market (%r, %r)" % (quote, sold))
elif PART == "on":
    check(limits[-1:] == [(120, 0)], "on: the client is told 120 and no end (%r)" % limits)
    said = ask(lambda: g.say("/nolimit off"))
    check("can't be switched off" in said, "on: a god can't switch it off where the config has it on (%r)" % said)
    check(g.values.get(V_ATTACK) == 100, "on: what was raised is there (%r)" % g.values.get(V_ATTACK))
    for slot, name, want in ((60, "the earth stone", "Strength: 100"), (61, "the ice stone", "Strength: 500"), (62, "the orb", "Strength: 1,"), (63, "the ring", "base: +20")):
        said = ask(lambda: g.look_inv(slot))
        check(want in said and "Complexity" not in said, "on: %s has come along (%r)" % (name, said))
    check(raised(25) == 120, "on: Attack goes to 120 and no further (%r)" % g.values.get(V_ATTACK))
    g.say("/limitless Switchtest")
    g.pump(1.0)
    limits = [struct.unpack_from("<HH", p) for sub, p in g.ext if sub == ac.EXT_SV_LIMITS]
    check(limits[-1:] == [(0, 0)] and raised(1) == 121, "on: and beyond for who has his limit lifted (%r, %r)" % (limits, g.values.get(V_ATTACK)))
    if at_market():
        offers = market(4, 4).get("offers", [])
        check(len(offers) == 1 and "Strength: 100" in str(offers), "on: the stone at the market is a new one (%r)" % offers)
        before = len([n for n in g.items if n >= 30])
        for o in offers: market(5, 7, "I", o["id"])
        taken = market(5, 8, "I", 0)
        g.pump(1.0)
        check(taken.get("code") == 6 and len([n for n in g.items if n >= 30]) == before + 1, "on: and comes back from there (%r)" % taken)
    g.say("/limitless Switchtest")
    ask(lambda: g.use_inv(62))
    said = ask(lambda: g.use_inv(62))
    check("New Strength" in said and 60 not in g.items and 61 not in g.items, "on: the stones go into the orb (%r)" % said)
else:
    check(limits[-1:] == [(100, 20)], "off again: 100 and +20 (%r)" % limits)
    check(raised() == 121, "off again: what was raised stays, and goes no further (%r)" % g.values.get(V_ATTACK))
    check(62 in g.items and 63 in g.items, "off again: orb and ring are there (%r)" % sorted(g.items))

if PART != "before": print("    " + ask(lambda: g.look_inv(63)))
g.say("/goto 126 179 1")
g.wait_for(lambda: g.login_done and abs(g.x - 126) + abs(g.y - 179) <= 2, 30)
g.say("/logout")
g.wait_for(lambda: g.exit_reason is not None or not g.connected, 5)
g.close()
time.sleep(1.0)  # for the area server to write him
sys.exit(1 if failures else 0)
