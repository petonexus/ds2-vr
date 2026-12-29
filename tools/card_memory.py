"""What Windows and the driver say of one process on the card, from outside it: whether parts of its memory were pushed off the card, how much
goes over the bus, and how busy it keeps each engine of the card. Read only. DXGI inside the game says what it holds, but not what the
kernel moved out to make room."""
import ctypes as c
import struct
import time

SIZE, RESULT, WHICH = 0x328, 24, 800  # of D3DKMT_QUERYSTATISTICS on x64 (d3dkmthk.h asserts the first)
ADAPTER, PROCESS_ADAPTER, PROCESS_NODE, PROCESS_GROUP = 0, 2, 6, 9
MOVES, EVICTED, DEMOTED = 432, 40, 24  # PagingTransfer, TotalBytesEvictedFromProcess and Demoted[5] in the answers
QUERY = 0x1400  # PROCESS_QUERY_INFORMATION and the limited one
MB = 1 << 20


class Adapters(c.Structure):
    _fields_ = [("count", c.c_uint), ("list", c.c_void_p)]


class Reader:
    def __init__(self, pid):
        self.handle = self.board = self.nvml = None
        self.pid, self.ran = pid, None
        try:
            self.gdi, self.kernel = c.WinDLL("gdi32.dll"), c.WinDLL("kernel32.dll")
            self.kernel.OpenProcess.restype, self.kernel.CloseHandle.argtypes = c.c_void_p, [c.c_void_p]
            self.handle = self.kernel.OpenProcess(QUERY, False, pid) if pid else None
            cards = [(self._ask(PROCESS_GROUP, luid), luid) for luid in self._cards()] if self.handle else []
            found = max(((struct.unpack_from("<3Q", said)[2], luid) for said, luid in cards if said), default=None)
            self.board = found[1] if found else None  # the card on which the process holds most
            import gpu_meter
            self.nvml, self.device = gpu_meter.driver(), c.c_void_p()
            if self.nvml.nvmlInit_v2() or self.nvml.nvmlDeviceGetHandleByIndex_v2(0, c.byref(self.device)):
                self.nvml = None
        except (AttributeError, OSError):
            self.nvml = None

    def _cards(self):
        found = Adapters()
        self.gdi.D3DKMTEnumAdapters2(c.byref(found))
        rows = c.create_string_buffer(20 * found.count)
        found.list = c.addressof(rows)
        return [] if self.gdi.D3DKMTEnumAdapters2(c.byref(found)) else [rows.raw[20 * i + 4:20 * i + 12] for i in range(found.count)]

    def _ask(self, kind, luid, which=0):
        words = c.create_string_buffer(SIZE)
        struct.pack_into("<I8s4xQ", words, 0, kind, luid, self.handle or 0)
        struct.pack_into("<I", words, WHICH, which)
        return None if self.gdi.D3DKMTQueryStatistics(words) else words.raw[RESULT:WHICH]

    def engines(self):
        """Percent of the time since the last call in which the process kept each engine of the card busy, by its number: 0 draws."""
        whole = self._ask(ADAPTER, self.board)
        count = struct.unpack_from("<2I", whole)[1] if whole else 0
        said = [self._ask(PROCESS_NODE, self.board, node) for node in range(count)]
        now = time.perf_counter(), [struct.unpack_from("<Q", one)[0] if one else 0 for one in said]
        then, self.ran = self.ran, now
        if not then or now[0] <= then[0]:
            return {}
        busy = [(new - old) / 1e5 / (now[0] - then[0]) for old, new in zip(then[1], now[1])]  # (in steps of 100 ns)
        return {str(node): round(share, 1) for node, share in enumerate(busy) if share >= 0.1}

    def read(self):
        """Megabytes: asked for, held and pushed off the card now; evicted and moved over the bus since it began; the bus now, a second."""
        out = {}
        if self.board:
            if group := self._ask(PROCESS_GROUP, self.board):
                budget, wanted, held = struct.unpack_from("<3Q", group)
                out |= dict(budget=budget // MB, wanted=wanted // MB, held=held // MB, pushed=sum(struct.unpack_from("<5Q", group, DEMOTED)) // MB)
            if mine := self._ask(PROCESS_ADAPTER, self.board):
                out["evicted"] = struct.unpack_from("<Q", mine, EVICTED)[0] // MB
            if whole := self._ask(ADAPTER, self.board):
                out["moved"] = sum(struct.unpack_from("<8Q", whole, MOVES)[4:]) // MB
            out["engines"] = self.engines()
        if self.nvml:
            for name, counter in (("bus_from_card", 0), ("bus_to_card", 1)):
                value = c.c_uint()
                if not self.nvml.nvmlDeviceGetPcieThroughput(self.device, counter, c.byref(value)):
                    out[name] = value.value // 1024
        return out

    def close(self):
        if self.handle:
            self.kernel.CloseHandle(self.handle)
        self.handle = self.board = None


_kept = None


def of(pid):
    """The same for the session log, with one reader for as long as the process lives. Nothing here may end a session: then it says nothing."""
    global _kept
    try:
        if _kept is None or _kept.pid != pid:
            if _kept:
                _kept.close()
            _kept = Reader(pid)
        return _kept.read()
    except (AttributeError, OSError, ValueError, struct.error, c.ArgumentError):
        return {}
