#!/usr/bin/env python3
"""No two names in src/item_id.h share a number, or one quest takes another's
item."""
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
text = (root / "src/item_id.h").read_text(encoding="latin-1")
names = {}
bad = 0
for name, dev, nr in re.findall(r"#define\s+(IID_\w+)\s+MAKE_ITEMID\((\w+),\s*(0x[0-9A-Fa-f]+)\)", text):
    key = (dev, int(nr, 16))
    if key in names:
        print("FAIL %s and %s are both %s 0x%X" % (names[key], name, *key))
        bad += 1
    names[key] = name

print("%d item IDs, %d failed" % (len(names), bad))
sys.exit(bad > 0 or len(names) < 200)
