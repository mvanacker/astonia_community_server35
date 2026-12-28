"""Measure how long a mid-game area change takes, against a running server.

Usage: python measure_area.py HOST NAME PASSWORD [changes]

NAME must be a god character (it uses /goto). It bounces between area 1
(Cameron) and area 3 (Aston) and prints, per step, the milliseconds after
SV_SERVER at which the old socket was closed, the new one connected, the
new area sent SV_LOGINDONE, the first map data arrived and the map was
complete (astonia_client.py _change_area()), then the medians.
"""
import statistics
import sys

import astonia_client as ac

KEYS = ["closed", "connected", "logindone", "first_map", "map_full", "map_full_tick", "hops"]


def main():
    host, name, password = sys.argv[1:4]
    changes = int(sys.argv[4]) if len(sys.argv) > 4 else 10
    c = ac.Client(host, name, password)
    c.connect(timeout=30)
    c.pump(1.0)
    targets = [("3", 132, 172), ("1", c.x, c.y)]  # Aston, and back to where we started (Cameron)
    rows = []
    for i in range(changes):
        area, x, y = targets[i % 2]
        before = c.area_changes
        c.say("/goto %d %d %s" % (x, y, area))
        if not c.wait_for(lambda: c.area_changes > before and "map_full" in (c.area_timing or {}), 15):
            print("step %d: no area change (timing %r)" % (i, c.area_timing))
            continue
        t = dict(c.area_timing)
        rows.append(t)
        print("step %2d -> area %s: %s" % (i, area, "  ".join("%s=%s" % (k, t.get(k)) for k in KEYS)))
        c.pump(0.5)
    if rows:
        print("median: " + "  ".join("%s=%s" % (k, statistics.median(r[k] for r in rows if r.get(k) is not None)) for k in KEYS))
    c.say("/logout")
    c.pump(1.0)


if __name__ == "__main__":
    main()
