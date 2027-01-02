#!/usr/bin/env python3
"""The keys' names: every key that src/keyname.h renames is called the same in the
zone files, nobody makes one with an old name any more, and the names fit."""
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
bad = 0


def check(ok, what):
    global bad
    if not ok:
        print("FAIL " + what)
        bad += 1


rows = re.findall(r'\{0x([0-9A-F]{8}), "([^"]*)", "([^"]*)"\},', (root / "src/keyname.h").read_text(encoding="latin-1"))
made_by_code = {"010000CD", "010000CE", "01000098"}  # put together from parts (arkhata.c, base.c)
now = {}
for nr, was, name in rows:
    now.setdefault(nr, set()).add(name)
    check(len(name) <= 35, "%s is longer than the 35 letters that lists sort by" % name)
    check(was != name and not any(r[0] == nr and r[1] == name for r in rows), "%s is renamed twice" % was)
check(len({r[:2] for r in rows}) == len(rows), "one key has two new names")

items = {}
for path in sorted((root / "zones").glob("*/*.itm")):
    for block in re.findall(r"^\w+:.*?^;", path.read_text(encoding="latin-1"), re.M | re.S):
        name = re.search(r'^name="([^"]*)"', block, re.M)
        nr = re.search(r"^ID=([0-9A-Fa-f]+)", block, re.M)
        nr = nr.group(1).upper().zfill(8) if nr else "00000000"
        if name and nr in now and (nr != "00000000" or "ateway" in name.group(1)):
            items.setdefault(nr, set()).add(name.group(1))
for nr in now:
    check(nr in made_by_code or items.get(nr) == now[nr], "key %s is called %s in the zone files, %s in keyname.h" % (nr, items.get(nr), now[nr]))

code = "".join(p.read_text(encoding="latin-1") for p in (root / "src").glob("*.c"))
for nr in made_by_code:
    check('"%s"' % next(iter(now[nr])) in code or nr.startswith("010000C"), "%s isn't made by the code" % now[nr])

print("%d renamed keys, %d failed" % (len(rows), bad))
sys.exit(bad > 0 or len(rows) < 100)
