"""How long the card worked, by program and engine, from Windows' own counters (GPU Engine, Running Time). No rights needed.

    python card_time.py [SECONDS]

`busy_percent` of the driver is a coarse share of samples. This is the time itself, in units of 100 ns, to be read as differences.
"""
import collections
import ctypes as c
import re
import sys
import time

PATH = r"\GPU Engine(*)\Running Time"
NAME = re.compile(r"pid_(\d+)_.*_eng_(\d+)_engtype_(.*)")


class Raw(c.Structure):
    _fields_ = [("status", c.c_uint), ("stamp", c.c_uint64), ("first", c.c_int64), ("second", c.c_int64), ("multi", c.c_uint)]


class Item(c.Structure):
    _fields_ = [("name", c.c_wchar_p), ("raw", Raw)]


class CardTime:
    def __init__(self):
        self.pdh = c.WinDLL("pdh")
        self.query, self.counter = c.c_void_p(), c.c_void_p()
        if self.pdh.PdhOpenQueryW(None, 0, c.byref(self.query)) or self.pdh.PdhAddEnglishCounterW(self.query, PATH, 0, c.byref(self.counter)):
            raise OSError("Windows has no counters of the card's engines")

    def read(self):
        """{(process, engine number, engine type): (running, stamp)}"""
        if self.pdh.PdhCollectQueryData(self.query):
            return {}
        size, count = c.c_uint(0), c.c_uint(0)
        self.pdh.PdhGetRawCounterArrayW(self.counter, c.byref(size), c.byref(count), None)
        room = c.create_string_buffer(size.value)
        if self.pdh.PdhGetRawCounterArrayW(self.counter, c.byref(size), c.byref(count), room):
            return {}
        found = collections.defaultdict(int)
        items = c.cast(room, c.POINTER(Item))
        stamp = 0
        for i in range(count.value):
            match = NAME.match(items[i].name)
            if match:
                found[int(match[1]), int(match[2]), match[3]] += items[i].raw.first
                stamp = max(stamp, items[i].raw.second)
        return dict(found), time.perf_counter(), stamp


def spent(a, b):
    """Milliseconds of each engine and process between two readings."""
    return {key: (value - a[0].get(key, value)) / 1e4 for key, value in b[0].items() if value > a[0].get(key, value)}


if __name__ == "__main__":
    meter = CardTime()
    a = meter.read(); time.sleep(float(sys.argv[1]) if len(sys.argv) > 1 else 3); b = meter.read()
    wall = (b[1] - a[1]) * 1000
    print("wall ms", round(wall), "stamps", (b[2] - a[2]) / 1e4)
    for key, ms in sorted(spent(a, b).items(), key=lambda x: -x[1])[:12]:
        print(key, round(100 * ms / wall, 1))
