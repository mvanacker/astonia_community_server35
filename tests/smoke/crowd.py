"""Many players at once in the fullest pentagram area (earth, 4), against a
running server.

Usage: python crowd.py HOST PASSWORD SECONDS NAME...

The NAMEs must be god characters. All of them play at the same time: go to a
pentagram, touch it, slay the group, go to the next. run.sh reads what a tick
costs meanwhile from the telemetry (ev=online).
"""
import re
import select
import sys
import time
from pathlib import Path

import astonia_client as ac

AREA = 4
LEVELS = range(12, 17)  # pentagrams with demons of level 29 to 38


def pentagrams():
    """(pentagram, floor beside it) for each. Many are in a wall with one way
    out: /goto onto the pentagram itself fails while a demon steps there, and
    from another area that ends the login."""
    fields = {}
    for part in (Path(__file__).parent / "../../zones/4/pents.map").read_text(encoding="latin-1").split('field="')[1:]:
        at, _, lines = part.partition('"')
        fields[tuple(int(n) for n in at.split(","))] = lines

    def floor(at):
        return at in fields and "flag=MF_MOVEBLOCK" not in fields[at] and "it=" not in fields[at]

    found = []
    for (x, y), lines in fields.items():
        level = re.search(r"it=pentlvl(\d+)", lines)
        if level and int(level[1]) in LEVELS:
            found.append(((x, y), next(at for at in ((x + 1, y), (x, y + 1), (x - 1, y), (x, y - 1)) if floor(at))))
    return found


def far(c, x, y):
    return max(abs(c["x"] - x), abs(c["y"] - y))


def play(c, spots, slain):
    """One player, a generator: yields the seconds he waits. The demons he
    fought until their life was gone are counted in slain[c]; exp would not
    tell, their skills put these players too far above the demons for any."""
    while True:
        for (x, y), beside in spots:
            c.say("/goto %d %d %d" % (*beside, AREA))
            yield 0.5
            c.use(x, y)
            yield 1.0
            leave = time.time() + 25
            while time.time() < leave:
                near = sorted((d for d in c.characters() if d["name"] == "Demon" and d["health"] and far(d, c.x, c.y) <= 7), key=lambda d: far(d, c.x, c.y))
                if not near:
                    break
                cn = near[0]["cn"]
                c.attack(cn)
                give_up = time.time() + 6
                health = near[0]["health"]
                while time.time() < give_up:
                    now = [d["health"] for d in c.characters() if d["cn"] == cn]
                    if not now or not now[0]:
                        slain[c] += bool(now) or health < 100  # dead before our eyes, or wounded and gone
                        break
                    health = now[0]
                    yield 0.25


def main():
    host, password, seconds, names = sys.argv[1], sys.argv[2], float(sys.argv[3]), sys.argv[4:]
    spots = pentagrams()
    players = []
    slain = {}
    for n, name in enumerate(names):
        c = ac.Client(host, name, password)
        c.connect(timeout=30)
        c.pump(0.3)
        c.say("/setlevel 35")
        for skill, value in (("Hitpoints", 60), ("Strength", 60), ("Agility", 60), ("Intuition", 60), ("Sword", 90), ("Attack", 90), ("Tactics", 50)):
            c.say("/setskill %s %s %d" % (name, skill, value))
        c.say("/create sword10q3")
        c.pump(0.7)
        c.swap(6)
        c.say("/immortal")
        c.say("/goto %d %d %d" % (*spots[n * len(spots) // len(names)][1], AREA))
        c.wait_for(lambda: c.area_changes and c.login_done, 30)
        c.pump(0.2)
        for _, other in players:  # who came before him must not lose his connection
            other.pump(0.02)
        # everybody starts somewhere else and goes round
        slain[c] = 0
        players.append((play(c, spots[n * len(spots) // len(names):] + spots[:n * len(spots) // len(names)], slain), c))
    print("    %d players are in area %d, %d pentagrams for them" % (len(players), AREA, len(spots)))

    wake = [0.0] * len(players)
    end = time.time() + seconds
    while time.time() < end:
        socks = {c.sock: c for _, c in players if c.connected}
        ready = select.select(list(socks), [], [], 0.05)[0]
        for s in ready:
            socks[s].pump(0.002)
        now = time.time()
        for n, (game, c) in enumerate(players):
            if c.connected and wake[n] <= now:
                wake[n] = now + next(game)

    lost = [names[n] for n, (_, c) in enumerate(players) if not c.connected]
    idle = [names[n] for n, (_, c) in enumerate(players) if not slain[c]]
    print("    demons slain by each: %s" % " ".join(str(slain[c]) for _, c in players))
    for _, c in players:
        if c.connected:
            c.say("/logout")
            c.pump(0.05)
            c.close()
    if lost or idle:
        print("FAIL lost their connection: %s, slew nobody: %s" % (lost, idle))
        sys.exit(1)
    print("PASS %d players slew demons for %d seconds" % (len(players), seconds))


if __name__ == "__main__":
    main()
