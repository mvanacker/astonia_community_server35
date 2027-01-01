"""The zone files' maps for questway_test.c: questway_maps.py FILE writes for each area
its number (int), 65536 bytes (0 free, 1 blocked, 2 a door with a key), the number
of these doors (int) and x, y, key of each (three ints).

It also checks that src/questway_data.c still fits the zone files and the steps, and
that every place of a step exists and can be reached (tools/quests)."""

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "quests"))

import places  # noqa: E402
import ways  # noqa: E402

bad = places.check()
world = ways.World()
if ways.OUT.read_text(encoding="latin-1") != ways.generate(world):
    bad.append("src/questway_data.c is old, run: python tools/quests/ways.py")
if bad:
    print("\n".join(bad))
    sys.exit(1)

with open(sys.argv[1], "wb") as out:
    for nr, area in sorted(world.areas.items()):
        out.write(struct.pack("<i", nr))
        out.write(bytes(1 if b == 3 else b for b in area.block))
        out.write(struct.pack("<i", len(area.doors)))
        for (x, y), key in sorted(area.doors.items()):
            out.write(struct.pack("<iiI", x, y, key))
