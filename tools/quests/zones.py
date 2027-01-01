"""Reads the zone files as src/create.c does: templates, maps, what blocks the
way, and everything that takes a player from one place to another. Used by
places.py (checks the quest table) and ways.py (writes src/questway_data.c)."""
import re
from collections import deque
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SIZE = 256

DOOR, CHEST, TELEPORT, TELE_DOOR, TRANSPORT, PICKDOOR, DOUBLE_DOOR = 2, 5, 10, 31, 18, 79, 187
LOCKPICK = 0x01000062  # IID_AREA17_LOCKPICK


def pairs(path):
    """(name, value) of a file; "name:" gives (name, ":"), ";" gives ("", ";")."""
    for line in path.read_text(encoding="latin-1").splitlines():
        line = line.strip()
        if not line or line[0] == "#":
            continue
        if line[0] == ";":
            yield "", ";"
        elif "=" in line:
            name, value = line.split("=", 1)
            value = value.strip()
            value = value[1:].split('"')[0] if value[:1] == '"' else value.split("#")[0].split()[0] if value.split("#")[0].split() else ""
            yield name.strip().lower(), value
        elif line.split("#")[0].strip().endswith(":"):
            yield line.split(":")[0].strip(), ":"


def templates(paths):
    out = {}
    cur = None
    for path in paths:
        for name, value in pairs(path):
            if value == ":":
                cur = {"flags": set(), "item": [], "file": path.name}
                out[name.lower()] = cur
            elif value == ";":
                cur = None
            elif cur is None:
                continue
            elif name == "flag":
                cur["flags"].add(value)
            elif name in ("item", "ritem"):
                cur["item"].append(value.lower())
            elif name == "arg":
                cur["arg"] = cur.get("arg", "") + value
            else:
                cur[name] = value
    return out


def data(item):
    """An item's driver data."""
    arg = item.get("arg", "")
    raw = bytes.fromhex(arg) if re.fullmatch(r"(?:[0-9A-Fa-f]{2})*", arg) else b""
    return raw + bytes(40 - len(raw)) if len(raw) < 40 else raw


class Area:
    def __init__(self, nr):
        base = ROOT / "zones"
        self.nr = nr
        self.items = templates(sorted((base / "generic").glob("*.itm")) + sorted((base / str(nr)).glob("*.itm")))
        self.chars = templates(sorted((base / "generic").glob("*.chr")) + sorted((base / str(nr)).glob("*.chr")))
        self.block = bytearray(b"\1" * (SIZE * SIZE))  # 1: never, 2: with the key, 3: takes them away
        self.item_at = {}
        self.char_at = {}
        ox = oy = x = y = 0
        fr = (0, 0)
        for path in sorted((base / str(nr)).glob("*.map")):
            for name, value in pairs(path):
                if name in ("field", "from", "to", "origin"):
                    a, b = (int(v) for v in value.split(",")[:2])
                if name == "field":
                    x, y = a + ox, b + oy
                    self.block[x + y * SIZE] = 0
                    self.item_at.pop((x, y), None)
                    self.char_at.pop((x, y), None)
                elif name == "origin":
                    ox, oy = a, b
                elif name == "from":
                    fr = (a + ox, b + oy)
                elif name == "to":
                    for ty in range(fr[1], b + oy + 1):
                        for tx in range(fr[0], a + ox + 1):
                            self.block[tx + ty * SIZE] = self.block[x + y * SIZE]
                elif name == "ch":
                    self.char_at[x, y] = value.lower()
                elif name == "it":
                    self.item_at[x, y] = value.lower()
                elif name == "flag" and value == "MF_MOVEBLOCK":
                    self.block[x + y * SIZE] = 1
        for n in range(SIZE):  # the edge of the map
            self.block[n] = self.block[n * SIZE] = 1
            self.block[n + (SIZE - 1) * SIZE] = self.block[SIZE - 1 + n * SIZE] = 1
        self.doors = {}  # (x, y): ID of the key
        for (x, y), name in self.item_at.items():
            it = self.items.get(name)
            if not it or self.block[x + y * SIZE]:
                continue
            driver = int(it.get("driver", 0))
            if driver == TELEPORT and "IF_STEPACTION" in it["flags"]:
                self.block[x + y * SIZE] = 3  # nobody walks over it
            if "IF_MOVEBLOCK" not in it["flags"]:
                continue
            d = data(it)
            if driver in (DOOR, DOUBLE_DOOR):
                if d[1] or d[2]:
                    self.doors[x, y] = int.from_bytes(d[1:5], "little")
                    self.block[x + y * SIZE] = 2
            elif driver == PICKDOOR:
                self.doors[x, y] = LOCKPICK
                self.block[x + y * SIZE] = 2
            elif driver == TELE_DOOR and not d[0] and not d[1]:
                pass
            else:
                self.block[x + y * SIZE] = 1
        self.label()

    def label(self):
        """Regions: what can be walked without a key."""
        self.region = [0] * (SIZE * SIZE)
        self.size = {}
        nr = 0
        for start in range(SIZE * SIZE):
            if self.block[start] or self.region[start]:
                continue
            nr += 1
            self.region[start] = nr
            queue = deque([start])
            cnt = 0
            while queue:
                m = queue.popleft()
                cnt += 1
                for n in (m + 1, m - 1, m + SIZE, m - SIZE):
                    if not self.block[n] and not self.region[n]:
                        self.region[n] = nr
                        queue.append(n)
            self.size[nr] = cnt

    def at(self, x, y):
        return self.region[x + y * SIZE]

    def near(self, x, y, dist=1):
        """Regions from which x,y can be touched (an item in a wall), or reached."""
        out = set()
        if self.at(x, y):
            out.add(self.at(x, y))
        elif dist:
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                if 0 < x + dx < SIZE and 0 < y + dy < SIZE and self.at(x + dx, y + dy):
                    out.add(self.at(x + dx, y + dy))
        return out

    def land(self, x, y, dist=6):
        """Where somebody sent to x,y comes to stand."""
        for d in range(dist + 1):
            for ty in range(y - d, y + d + 1):
                for tx in range(x - d, x + d + 1):
                    if max(abs(tx - x), abs(ty - y)) == d and 0 < tx < SIZE and 0 < ty < SIZE and self.at(tx, ty):
                        return tx, ty
        return None

    def places(self, what):
        """Where "ch=name", "it=name", "has=item" (monsters that carry it) or "chest=number" stand."""
        kind, name = what.split("=")
        if kind == "ch":
            return [p for p, n in self.char_at.items() if n == name]
        if kind == "it":
            return [p for p, n in self.item_at.items() if n == name]
        if kind == "chest":
            return [p for p, n in self.item_at.items() if int(self.items.get(n, {}).get("driver", 0)) == CHEST and data(self.items[n])[0] == int(name)]
        return [p for p, n in self.char_at.items() if name in self.chars.get(n, {}).get("item", [])]


def transports():
    """[(number, area, x, y, name)] of src/transport.c."""
    text = (ROOT / "src/transport.c").read_text(encoding="latin-1")
    out = []
    for nr, m in enumerate(re.finditer(r'^\s*\{"([^"]*)", (\d+), (\d+), (\d+)\},', text, re.M)):
        if int(m[4]):
            out.append((nr, int(m[4]), int(m[2]), int(m[3]), m[1]))
    return out
