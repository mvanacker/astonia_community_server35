#!/usr/bin/env python3
"""Every text quoted in docs/story-texts.md stands word for word in the source,
and every book of Exkordon's library with a text of ours is in the document."""
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
doc = (root / "docs/story-texts.md").read_text(encoding="utf-8")
source = {p: p.read_text(encoding="latin-1") for p in (root / "src").glob("*.c")}
quotes = re.findall(r"^> (.+)$", doc, re.M)
bad = 0

for quote in quotes:
    if not any('"%s"' % quote in text for text in source.values()):
        print("FAIL not in src/: %s" % quote)
        bad += 1
    if len(quote) > 230 or not quote.isascii():
        print("FAIL too long or with a character the font lacks: %s" % quote)
        bad += 1

books = re.findall(r'            name = "([^"]*)";\n            text = "([^"]*)";', source[root / "src/exkordon.c"])
for title, text in books:
    if "Adygalah" not in title and "> " + text not in doc:
        print("FAIL not in docs/story-texts.md: %s" % title)
        bad += 1

print("%d texts, %d books, %d failed" % (len(quotes), len(books), bad))
sys.exit(bad > 0 or len(quotes) < 30 or len(books) < 25)
