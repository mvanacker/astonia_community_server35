"""Measure how long a click-to-walk takes, against a running server.

Usage: python measure_move.py HOST NAME PASSWORD [steps]

For each step it waits a random moment (so clicks land at random points
in the server's tick cycle), sends a one-tile move and times how long it
takes until the server reports the new position. The walk itself takes
a fixed number of ticks (10 for a new character at normal speed); the
rest is delay before the step starts plus tick alignment and network.
"""
import random
import statistics
import sys
import time

import astonia_client as ac

TICK_MS = 1000 / 24
WALK_TICKS = 10  # speed(0, normal, 8) in tool.c: 8 / 0.75


def main():
    host, name, password = sys.argv[1:4]
    steps = int(sys.argv[4]) if len(sys.argv) > 4 else 40
    c = ac.Client(host, name, password)
    ticks = [0]
    orig = c._process

    def counting(buf):  # count server ticks as they arrive
        ticks[0] += 1
        orig(buf)

    c._process = counting
    c.connect(timeout=30)
    c.pump(1.0)
    x0, y0 = c.x, c.y
    times = []
    tick_counts = []
    dirs = []
    for i in range(steps):
        c.pump(random.uniform(0.3, 0.6))  # settle, random phase
        target = x0 + 1 if c.x == x0 else x0
        t0 = time.perf_counter()
        k0 = ticks[0]
        dirs.append("east" if target > c.x else "west")
        c.move(target, y0)
        while c.x != target:
            c.pump(0.001)
            if time.perf_counter() - t0 > 5:
                sys.exit("no step within 5 s")
        times.append((time.perf_counter() - t0) * 1000)
        tick_counts.append(ticks[0] - k0)
    c.say("/logout")
    c.pump(1.0)

    walk = WALK_TICKS * TICK_MS
    extra = [t - walk for t in times]
    print("click to new position, %d steps (ms): min %.0f  median %.0f  max %.0f" % (len(times), min(times), statistics.median(times), max(times)))
    print("of which the walk itself: %.0f ms (%d ticks)" % (walk, WALK_TICKS))
    print("delay on top of the walk (ms): min %.0f  median %.0f  max %.0f" % (min(extra), statistics.median(extra), max(extra)))
    print("server ticks from click to new position: min %d  median %d  max %d" % (min(tick_counts), statistics.median(tick_counts), max(tick_counts)))
    for d in ("east", "west"):
        t = [ti for ti, di in zip(times, dirs) if di == d]
        k = [ki for ki, di in zip(tick_counts, dirs) if di == d]
        print("  %s: median %.0f ms, %d ticks" % (d, statistics.median(t), statistics.median(k)))


if __name__ == "__main__":
    main()
