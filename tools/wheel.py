"""The terminal's wheel, by the page that A opens on each entry.

The mod cannot tell which entry is marked, and the wheel opens on the one it was left on. A page that A led to says it: Up
walks the ring below from left to right and Down walks it back. Read in lab/owner.log over 21 openings on 21 to 23 December
2026, where Up alone was pressed; a busy PC sometimes made it skip an entry.
"""
ENTRIES = (19, 26, 25, 52, 32, 41, 5, 29, 6)  # 19 is System. After a load the wheel stands on the last, one Up from it
CARGO = 5  # also where A leads on the map itself, when the wheel did not open


def way(page, pressed, known=None):
    """After A opened `page` instead of System: (the presses that lead to System from there, the entry the wheel is on).
    `pressed` led to that page from the entry `known`, None at first."""
    if page == CARGO:
        return pressed, known  # the wheel most likely did not open, and still stands where it was
    if page not in ENTRIES:
        return ("up",), None
    back = ENTRIES.index(page)
    ways = ("down",) * back, ("up",) * (len(ENTRIES) - back)
    return (ways[1] if page == known else min(ways, key=len)), page  # the last way did not move it: Up is the one seen to
