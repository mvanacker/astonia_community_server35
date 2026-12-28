"""Minimal scripted Astonia 3.5 client for smoke tests.

Speaks just enough of the game protocol to log in, follow area changes,
walk, send text commands and read back what the server reports. Command
lengths mirror prefetch() in the community client
(astonia_community_client/src/client/protocol.c); if the server starts
sending a command this parser does not know, it fails loudly rather than
guessing.
"""

import socket
import struct
import time
import zlib

LOGIN_PORT = 27584
CLIENT_PROTOCOL_VERSION = 3

# Server -> client command codes (src/client.h)
SV_SCROLL_UP, SV_SCROLL_DOWN, SV_SCROLL_LEFT, SV_SCROLL_RIGHT = 1, 2, 3, 4
SV_SCROLL_LEFTUP, SV_SCROLL_RIGHTUP, SV_SCROLL_LEFTDOWN, SV_SCROLL_RIGHTDOWN = 5, 6, 7, 8
SV_TEXT = 9
SV_SETVAL0, SV_SETVAL1 = 10, 11
SV_SETHP, SV_SETMANA = 12, 13
SV_SETITEM = 14
SV_ORIGIN = 15
SV_TICKER = 16
SV_SETCITEM = 17
SV_ACT = 18
SV_EXIT = 19
SV_NAME = 20
SV_SERVER = 21
SV_CONTAINER, SV_CONCNT = 22, 23
SV_ENDURANCE, SV_LIFESHIELD = 24, 25
SV_EXP, SV_EXP_USED = 26, 27
SV_PRICE, SV_CPRICE = 28, 29
SV_GOLD = 30
SV_LOOKINV = 31
SV_ITEMPRICE = 32
SV_AREAINFO = 33
SV_CEFFECT, SV_UEFFECT = 34, 35
SV_REALTIME = 36
SV_SPEEDMODE = 37
SV_CONTYPE, SV_CONNAME = 39, 40
SV_LOGINDONE = 43
SV_SPECIAL = 44
SV_TELEPORT = 45
SV_SETRAGE = 46
SV_MIRROR = 47
SV_PROF = 48
SV_PING = 49
SV_MIL_EXP = 51
SV_QUESTLOG = 52
SV_PROTOCOL = 53

# Client -> server command codes
CL_MOVE = 2
CL_SWAP = 3
CL_TAKE = 4
CL_DROP = 5
CL_TEXT = 8
CL_TICKER = 33

FIXED_LEN = {
    SV_SCROLL_UP: 1, SV_SCROLL_DOWN: 1, SV_SCROLL_LEFT: 1, SV_SCROLL_RIGHT: 1,
    SV_SCROLL_LEFTUP: 1, SV_SCROLL_RIGHTUP: 1, SV_SCROLL_LEFTDOWN: 1, SV_SCROLL_RIGHTDOWN: 1,
    SV_SETVAL0: 4, SV_SETVAL1: 4,
    SV_SETHP: 3, SV_SETMANA: 3, SV_SETRAGE: 3, SV_ENDURANCE: 3, SV_LIFESHIELD: 3,
    SV_SETITEM: 10, SV_ORIGIN: 5, SV_TICKER: 5, SV_SETCITEM: 9, SV_ACT: 7,
    SV_CONTAINER: 6, SV_PRICE: 6, SV_CPRICE: 5, SV_CONCNT: 2, SV_ITEMPRICE: 6, SV_CONTYPE: 2,
    SV_MIRROR: 5, SV_GOLD: 5, SV_EXP: 5, SV_EXP_USED: 5, SV_MIL_EXP: 5,
    SV_LOOKINV: 17 + 12 * 4, SV_AREAINFO: 7, SV_UEFFECT: 9, SV_SERVER: 7,
    SV_REALTIME: 5, SV_SPEEDMODE: 2, SV_LOGINDONE: 1, SV_SPECIAL: 13,
    SV_TELEPORT: 9,           # v3.5: 64 teleport bits
    SV_PROF: 10 + 1,          # P35_MAX + 1
    SV_PING: 5,
    SV_QUESTLOG: 101 + 36,    # 100 quests + struct shrine_ppd
    SV_PROTOCOL: 2,
}

# sizeof(struct cef_*) by effect type (amod_structs.h; all-int structs, same on 32 and 64 bit)
CEFFECT_LEN = {
    1: 16, 2: 28, 3: 20, 4: 28, 5: 12, 7: 16, 8: 16, 9: 24, 10: 16, 11: 20, 12: 16,
    13: 12, 14: 24, 15: 12, 16: 8, 17: 32, 18: 24, 19: 12, 20: 12, 21: 12, 22: 20,
    23: 16, 24: 12,
}

_SECRET = [
    b"\x00cgf\x00de8etzdf\x00dx\x00",
    b"jrfa\x00v7d\x00drt\x00edm\x00",
    b"t6zh\x00dlr\x00fu4dms\x00\x00",
    b"jkdm\x00u7z5g\x00j77\x00g\x00",
]


class ProtocolError(Exception):
    pass


class LoginRefused(Exception):
    pass


def encode_password(name: bytes, password: bytes) -> bytes:
    pw = password.ljust(17, b"\x00")
    secret = _SECRET[name[1] % 4]
    return bytes(pw[i] ^ secret[i] ^ name[i % 3] for i in range(16))


def _map_cmd_len(buf: bytes, p: int) -> int:
    """Length of an SV_MAP01/10/11 command starting at buf[p]."""
    b = buf[p]
    addr = b & 48
    n = 1 if addr in (0, 16) else 2 if addr == 32 else 3
    kind = b & 192
    if kind == 64:  # MAP01: effects
        n += 4 * bin(b & 15).count("1")
    elif kind == 128:  # MAP10: character
        if b & 1:
            n += 6
        if b & 2:
            n += 3
        if b & 4:
            n += 4
    else:  # MAP11: ground/item/flags
        if b & 1:
            n += 4
        if b & 2:
            n += 4
        if b & 4:
            isprite = struct.unpack_from("<I", buf, p + n)[0]
            n += 4
            if isprite & 0x80000000:
                n += 6
        if b & 8:
            n += 2 if buf[p + n] else 1
    return n


class Client:
    def __init__(self, host: str, name: str, password: str, port: int = LOGIN_PORT, log=None, version: int = CLIENT_PROTOCOL_VERSION):
        self.host = host
        self.version = version
        self.port = port
        self.name = name.encode()
        self.password = password.encode()
        self.log = log or (lambda msg: None)
        self.sock = None
        self.reset_state()

    # ----- state -----

    def reset_state(self):
        self.inbuf = b""
        self.zs = zlib.decompressobj()
        self.login_done = False
        self.tick = 0
        self.x = self.y = None
        self.mirror = None
        self.protocol = None
        self.gold = None
        self.hp = None
        self.items = {}
        self.citem = None  # item held on the mouse cursor: (sprite, flags) or None
        self.text = []
        self.exit_reason = None
        self.redirect_port = None

    # ----- connection -----

    def connect(self, timeout: float = 20.0):
        """Log in, following area-server redirects, until SV_LOGINDONE."""
        deadline = time.time() + timeout
        port = self.port
        while True:
            self._open(port)
            while not self.login_done:
                if time.time() > deadline:
                    raise TimeoutError("no SV_LOGINDONE within %.0fs" % timeout)
                self.pump(0.2)
                if self.exit_reason is not None:
                    raise LoginRefused(self.exit_reason)
                if self.redirect_port:
                    break
            if self.login_done:
                return
            port = self.redirect_port
            self.log("redirected to area server on port %d" % port)
            self.close()

    def _open(self, port: int):
        self.reset_state()
        self.sock = socket.create_connection((self.host, port), timeout=10)
        self.sock.setblocking(False)
        info = b"\x00" * 12  # local ip, peer ip, unique id: informational only
        self.sock.sendall(
            self.name.ljust(40, b"\x00")[:40]
            + encode_password(self.name, self.password)
            + struct.pack("<I", 0x8FD46100 | self.version)
            + info
        )

    def close(self):
        if self.sock:
            try:
                self.sock.close()
            finally:
                self.sock = None

    @property
    def connected(self) -> bool:
        return self.sock is not None

    # ----- receiving -----

    def pump(self, seconds: float):
        """Read and process server ticks for about `seconds`."""
        end = time.time() + seconds
        while self.sock and time.time() < end:
            try:
                data = self.sock.recv(65536)
            except BlockingIOError:
                time.sleep(0.01)
                continue
            except ConnectionError:
                data = b""
            if not data:
                self.log("server closed the connection")
                self.close()
                return
            self.inbuf += data
            self._drain()

    def _drain(self):
        while True:
            buf = self.inbuf
            if len(buf) < 1:
                return
            if buf[0] == 0xFF:
                if len(buf) < 4:
                    return
                size = 4 + ((buf[2] << 8) | buf[3])
                head, compressed = 4, False
            elif buf[0] & 0x40:
                size = 1 + (buf[0] & 0x3F)
                head, compressed = 1, bool(buf[0] & 0x80)
            else:
                if len(buf) < 2:
                    return
                size = 2 + (((buf[0] << 8) | buf[1]) & 0x3FFF)
                head, compressed = 2, bool(buf[0] & 0x80)
            if len(buf) < size:
                return
            body = buf[head:size]
            self.inbuf = buf[size:]
            if compressed:
                body = self.zs.decompress(body)
            self._process(body)
            self.tick += 1
            # Keep-alive once a second, like the real client. The server
            # reads one command per player per tick, so one per tick would
            # queue every other command behind them.
            if self.login_done and self.tick % 24 == 0:
                self.send(struct.pack("<BI", CL_TICKER, self.tick))

    def _process(self, buf: bytes):
        p = 0
        while p < len(buf):
            c = buf[p]
            if c & 192:
                p += _map_cmd_len(buf, p)
                continue
            if c in FIXED_LEN:
                n = FIXED_LEN[c]
                self._handle_fixed(c, buf, p)
            elif c == SV_TEXT:
                ln = struct.unpack_from("<H", buf, p + 1)[0]
                n = 3 + ln
                line = buf[p + 3:p + n].decode("latin-1")
                self.text.append(line)
                self.log("text: %s" % line)
            elif c == SV_EXIT:
                ln = buf[p + 1]
                n = 2 + ln
                self.exit_reason = buf[p + 2:p + n].decode("latin-1")
                self.log("server demands exit: %s" % self.exit_reason)
            elif c == SV_NAME:
                n = 13 + buf[p + 12]
            elif c == SV_CONNAME:
                n = 2 + buf[p + 1]
            elif c == SV_CEFFECT:
                etype = struct.unpack_from("<i", buf, p + 6)[0]
                if etype not in CEFFECT_LEN:
                    raise ProtocolError("unknown effect type %d" % etype)
                n = 2 + CEFFECT_LEN[etype]
            else:
                raise ProtocolError("unknown server command %d at offset %d" % (c, p))
            p += n
        if p != len(buf):
            raise ProtocolError("tick parse overran by %d bytes" % (p - len(buf)))

    def _handle_fixed(self, c: int, buf: bytes, p: int):
        if c == SV_LOGINDONE:
            self.login_done = True
        elif c == SV_ORIGIN:
            self.x, self.y = struct.unpack_from("<HH", buf, p + 1)
        elif c == SV_TICKER:
            self.tick = struct.unpack_from("<I", buf, p + 1)[0]
        elif c == SV_MIRROR:
            self.mirror = struct.unpack_from("<I", buf, p + 1)[0]
        elif c == SV_PROTOCOL:
            self.protocol = buf[p + 1]
        elif c == SV_GOLD:
            self.gold = struct.unpack_from("<I", buf, p + 1)[0]
        elif c == SV_SETHP:
            self.hp = struct.unpack_from("<h", buf, p + 1)[0]
        elif c == SV_SETITEM:
            slot = buf[p + 1]
            sprite, flags = struct.unpack_from("<II", buf, p + 2)
            if sprite:
                self.items[slot] = (sprite, flags)
            else:
                self.items.pop(slot, None)
        elif c == SV_SETCITEM:
            sprite, flags = struct.unpack_from("<II", buf, p + 1)
            self.citem = (sprite, flags) if sprite else None
        elif c == SV_SERVER:
            self.redirect_port = struct.unpack_from("<H", buf, p + 5)[0]

    # ----- sending -----

    def send(self, data: bytes):
        if self.sock:
            self.sock.sendall(data)

    def move(self, x: int, y: int):
        self.send(struct.pack("<BHH", CL_MOVE, x, y))

    def take(self, x: int, y: int):
        self.send(struct.pack("<BHH", CL_TAKE, x, y))

    def swap(self, slot: int):
        """Swap inventory slot `slot` with the item on the cursor."""
        self.send(bytes([CL_SWAP, slot]))

    def drop(self, x: int, y: int):
        """Drop the cursor item onto map tile (x, y)."""
        self.send(struct.pack("<BHH", CL_DROP, x, y))

    def say(self, text: str):
        raw = text.encode("latin-1")[:254]
        self.send(bytes([CL_TEXT, len(raw) + 1]) + raw + b"\x00")

    def wait_for(self, predicate, timeout: float, step: float = 0.1) -> bool:
        end = time.time() + timeout
        while time.time() < end:
            if predicate():
                return True
            if not self.sock:
                return predicate()
            self.pump(step)
        return predicate()
