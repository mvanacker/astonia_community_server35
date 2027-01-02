"""Players, kills and cut connections for market.sh, and the count at the end.

Usage: python market_stress.py HOST PASSWORD SECONDS [SEED]
"""
import collections
import os
import random
import subprocess
import sys
import threading
import time

import astonia_client as ac

HOST, PASSWORD, SECONDS = sys.argv[1], sys.argv[2], float(sys.argv[3])
SEED = int(sys.argv[4]) if len(sys.argv) > 4 and sys.argv[4] else int(time.time())
NAMES = ["Markta", "Marktb", "Marktc", "Marktd", "Markte", "Marktf"]
PLACES = {1: (140, 118), 3: (135, 184), 29: (231, 211)}  # beside a market keeper
SILVER = 1000  # units for everybody
COMPOSE = os.environ["STRESS_COMPOSE"].split()
failures = []
did, answers, spent = collections.Counter(), collections.Counter(), collections.Counter()


def check(ok, what):
    print(("PASS " if ok else "FAIL ") + what, flush=True)
    if not ok:
        failures.append(what)
    return ok


def run(service, *command, detach=False):
    return subprocess.run(COMPOSE + ["exec"] + (["-d"] if detach else ["-T"]) + [service] + list(command), capture_output=True, text=True).stdout


def sql(query):
    return run("db", "mariadb", "-uroot", "-pastonia", "merc35", "-N", "-e", query).strip()


def process(area):
    """What pgrep finds the server of an area by: it writes the number with spaces before it. Not the shell around it."""
    return "^(\\./)?server35 -a +%d -" % area


def servers(area):
    return len(run("server", "pgrep", "-f", process(area)).split())


def crashed():
    """Servers that are gone, or went down though nobody killed them."""
    logs = run("server", "sh", "-c", "cat /tmp/area*.log 2>/dev/null") + subprocess.run(COMPOSE + ["logs", "server"], capture_output=True, text=True, errors="replace").stdout
    signs = [line.strip()[-160:] for line in logs.splitlines() if any(s in line for s in ("Segmentation fault", "Aborted", "ended with 139", "ended with 134"))]
    gone = ["area %d has %d servers" % (area, servers(area)) for area in PLACES if servers(area) != 1]
    return check(not signs and not gone, "no server crashed (%s)" % "; ".join((signs + gone)[:6]))


def give_up():
    crashed()
    print("market stress: %d FAILED" % len(failures))
    sys.exit(1)


def done(what, said, code):
    """Counts it if it worked. Only after the answer: others count meanwhile."""
    if said.get("code") == code:
        did[what] += 1


class Player:
    def __init__(self, name, seed):
        self.name, self.random, self.c = name, random.Random(seed), None

    def enter(self, seconds=40):
        """Into the game, whatever was killed a moment ago."""
        end = time.time() + seconds
        while time.time() < end:
            c = ac.Client(HOST, self.name, PASSWORD)
            try:
                c.connect(timeout=8)
                c.pump(0.5)
                if c.connected:
                    self.c = c
                    return True
            except Exception:
                pass
            c.close()
            time.sleep(0.7)
        return False

    def ready(self):
        """At a keeper, with the window open."""
        if not self.c or not self.c.connected:
            return self.enter() and self.ready()
        c = self.c
        for _ in range(3):
            c.market(0, "B", 1)
            c.say("market")
            n = len(c.market_answers(0))
            if c.wait_for(lambda: len(c.market_answers(0)) > n, 1.5):
                return True
            area = self.random.choice(list(PLACES))
            self.go(area)
        return False

    def go(self, area):
        self.c.say("/goto %d %d %d" % (PLACES[area] + (area,)))
        self.c.pump(1.2)

    def ask(self, kind, what, form="", *values, timeout=6):
        n = len(self.c.market_answers(kind))
        self.c.market(what, form, *values)
        self.c.wait_for(lambda: len(self.c.market_answers(kind)) > n, timeout)
        return (self.c.market_answers(kind)[n:] or [{}])[0]

    def act(self, what, form, *values):
        self.c.pump(0.27)  # four a second are allowed
        said = self.ask(5, what, form, *values)
        answers[what, said.get("code")] += 1
        return said

    def silver(self):
        """A slot with silver, and the quote for it."""
        for slot in [s for s in range(30, 70) if s in self.c.items]:
            q = self.ask(3, 3, "B", slot)
            if q.get("name") == "Silver":
                return slot, q
        return None, {"units": 0}

    def offer(self, amount, price):
        slot, q = self.silver()
        return self.act(6, "BIII", slot, q["mark"], min(amount, q["units"]), price) if slot else {}

    def found(self):
        return [l for l in self.ask(1, 1, "BBBBHBHBBB4s", 1, 0, 1, 0, 0, 255, 0, 0, 255, 4, b"silv").get("lines", []) if l["name"] == "Silver"]

    def buy(self, amount):
        for line in self.found():
            steps, left, total = self.ask(2, 2, "I16s", 0, line["key"]).get("steps", []), amount, 0
            for price, cnt in steps:
                total += price * min(left, cnt)
                left -= min(left, cnt)
            if left < amount:
                return self.act(5, "I16sII", 0, line["key"], amount - left, total)
        return {}

    def leave(self):
        """Gone, without a word."""
        if self.c:
            self.c.close()
        self.c = None


def play(p, end):
    while time.time() < end:
        try:
            started = time.time()
            ok = p.ready()
            spent["getting ready"] += time.time() - started
            if not ok:
                continue
            for _ in range(p.random.randint(3, 12)):
                if time.time() >= end or not p.c.connected:
                    break
                dice = p.random.random()
                if dice < 0.25:
                    done("offers", p.offer(p.random.randint(1, 120), p.random.randint(7, 99)), 4)
                elif dice < 0.75:
                    done("purchases", p.buy(p.random.randint(1, 15)), 1)
                elif dice < 0.82:
                    mine = p.ask(4, 4).get("offers", [])
                    if mine:
                        done("taken back", p.act(7, "I", p.random.choice(mine)["id"]), 5)
                elif dice < 0.9:
                    done("picked up", p.act(8, "I", 0), 6)
                elif dice < 0.97:  # and away, while it is on its way to him
                    p.c.market(8, "I", 0)
                    p.c.pump(p.random.choice([0.01, 0.04, 0.08]))
                    p.leave()
                    did["left while picking up"] += 1
                    break
                else:
                    p.go(p.random.choice(list(PLACES)))
                    break
        except Exception as e:  # the server was killed under him
            did["interrupted"] += 1
            p.leave()
            if not isinstance(e, (OSError, TimeoutError, ac.LoginRefused, AttributeError, KeyError, TypeError)):
                raise


def trouble(rnd, end):
    """Kills an area server or cuts all connections to the database."""
    while time.time() < end - 6:
        time.sleep(rnd.uniform(2, 5))
        if rnd.random() < 0.5:
            area = rnd.choice(list(PLACES))
            if not servers(area):
                failures.append("area %d was gone, and nobody had killed it" % area)
                print("FAIL " + failures[-1], flush=True)
            run("server", "pkill", "-9", "-f", process(area))
            time.sleep(0.5)
            if servers(area):  # two servers for one area would spoil everything
                failures.append("area %d could not be killed" % area)
                print("FAIL " + failures[-1], flush=True)
                return
            run("server", "sh", "-c", "{ ./server35 -a %d -e; echo ended with $?; } >>/tmp/area%d.log 2>&1" % (area, area), detach=True)
            did["kills"] += 1
        else:
            for ID in sql("select ID from information_schema.processlist where db='merc35' and ID<>connection_id()").split():
                sql("kill %s" % ID)
            did["cut connections"] += 1


def count(players):
    """All gold and silver there is, with everybody in the game and nobody doing anything."""
    gold = units = 0
    for p in players:
        p.leave()
    time.sleep(13)  # the longest time a lost character stays
    for p in players:
        if not check(p.enter(90) and p.ready(), "%s is in the game" % p.name):
            return None
        p.c.pump(1.0)
        gold += p.c.gold
        units += p.silver()[1]["units"]
    sums = sql("select ifnull((select sum(gold) from pickup),0),ifnull((select sum(cut) from market_sale),0),ifnull((select sum(amount) from market_offer),0),ifnull((select sum(amount) from pickup),0)").split()
    return gold + int(sums[0]) + int(sums[1]), units + int(sums[2]) + int(sums[3])


def two_rows(seller, buyer):
    """Gold of one offer in two rows: some was on its way to the seller while more was sold. The next sale is paid into
    one of them only. That happens rarely by itself, so his row is claimed by hand."""
    offer = seller.offer(30, 200).get("code") == 4
    row = "pickup where source=1 and sID=(select sID from chars where name='%s')" % seller.name
    bought = []
    for claim in ("(select ID from chars where name='%s')" % seller.name, "0", None):
        bought.append(buyer.buy(5).get("code"))
        if claim:
            sql("update pickup set claim=%s where source=1" % claim)
    rows = sql("select count(*) from " + row)
    gold = sql("select (select sum(gold) from %s)+(select sum(cut) from market_sale)" % row)
    check(offer and bought == [1, 1, 1] and rows == "2" and gold == "3000", "gold in two rows, and the next sale is paid once (%s rows, %s of 3000, %r)" % (rows, gold, bought))


print("seed %d" % SEED)
rnd = random.Random(SEED)
players = [Player(name, rnd.random()) for name in NAMES]
for p in players:
    if not check(p.enter() and p.ready(), "%s is at a market keeper" % p.name):
        give_up()
    p.c.say("/ggold 500")
    for _ in range(SILVER // 100):
        p.c.say("/create silver100")
        p.c.wait_for(lambda: p.c.citem is not None, 5)
        p.c.swap(next(s for s in range(30, 70) if s not in p.c.items))
        p.c.wait_for(lambda: p.c.citem is None, 5)
before = count(players)
if not before:
    give_up()
two_rows(players[0], players[1])

end = time.time() + SECONDS
threads = [threading.Thread(target=play, args=(p, end)) for p in players] + [threading.Thread(target=trouble, args=(random.Random(rnd.random()), end))]
for t in threads:
    t.start()
for t in threads:
    t.join()
print("    " + ", ".join("%d %s" % (n, what) for what, n in sorted(did.items())))
print("    %r, %d of %d seconds to get to a keeper" % (dict(answers), spent["getting ready"], SECONDS * len(players)))
check(did["purchases"] >= SECONDS / 2 and did["offers"] and did["picked up"] and did["kills"], "much was bought, sold and picked up")

crashed()
after = count(players)
if not after:
    give_up()
check(after == before, "every coin and every unit of silver is there (%d of %d, %d of %d)" % (after[0], before[0], after[1], before[1]))

# nothing stays hidden, and everything can be taken
seller, other = players[:2]
for p in players:
    for o in p.ask(4, 4).get("offers", []):
        p.act(7, "I", o["id"])
    for _ in range(4):
        p.act(8, "I", 0)
left = sql("select (select count(*) from market_offer),(select count(*) from pickup)").split()
check(left == ["0", "0"], "all of it can be picked up, nothing is left over (%r)" % left)

# an account that is locked sells nothing until it is open again, and staff can take an offer away
check(seller.offer(10, 50).get("code") == 4 and len(other.found()) == 1, "an offer, and everybody sees it")
account = "where ID=(select sID from chars where name='%s')" % seller.name
sql("update account set banned='Y' " + account)
check(not other.found(), "the account is locked: nobody sees it")
sql("update account set banned='N' " + account)
line = other.found()
check(len(line) == 1, "and open again: it is back")
ID = sql("select ID from market_offer")
other.c.text.clear()
other.c.say("/marketoffers " + seller.name)
other.c.pump(1.0)
check(any("Offer %s: 10 Silver for 0.50G each" % ID in t for t in other.c.text), "staff can look up his offers (%r)" % other.c.text[-3:])
other.c.say("/marketremove " + ID)
other.c.pump(1.0)
check(not other.found() and seller.act(8, "I", 0).get("code") == 6, "and take one away: he picks the goods up (%r)" % other.c.text[-2:])

crashed()
for p in players:
    p.leave()
print("market stress: %s" % ("%d FAILED" % len(failures) if failures else "all passed"))
sys.exit(1 if failures else 0)
