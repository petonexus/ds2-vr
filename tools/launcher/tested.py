"""What was played in the headset, for the mark beside the resolution. Written by hand from the record of each session: nothing here is
calculated, and a choice without a row says that it was not tested. The newest session with two minutes or more of a choice has its row.

"stable" is a choice that held 95 % of the pairs it needs for nine tenths of the time and never fell under 80 % of them for longer than
a moment, with a fight and a ride in those minutes. "falls" is any other one that was played. By that rule nothing is stable yet.
Experimental, Detail at 80 % came within one reading of it in R41: 89.9 % of 10 minutes with a fight and a ride, never under 26 pairs. The
fight alone ran at 28 in the middle and 26 at the worst. In R40 it held 96 % of 7 minutes, but he fought and rode in "Sharper all over"
there, and the evening before, in a build before the last of R40, the same picture had fallen to 20.

The rows are of both eyes and the picture that every opening starts with: "Crisper middle" since R40, "Today" until R39. In R39 "Today"
held 83 % of 10 minutes, 26 pairs at the worst, and "Crisper middle", which he chose in VR, 94 % of 9, also 26. Other forms that he can
choose in VR have no row. "Sharper all over", his favourite, held 51 % of 5 minutes in R40 and fell to 22 in the fight; in R39 it held 8 %
of 2 minutes, and in R41 he only stood still in it, for less than a minute. One eye drawn at a time held 49 % of 2 minutes in R40. Nor has
OFXR in R38, which made 4 pictures of each one of the game, a choice that this page does not offer.
"""
from collections import namedtuple

CARD = "RTX 4080 SUPER, 16 GB"  # every session below
STATES = "stable", "falls"

# `held`: percent of the time with 95 % or more of `target`. `typical` and `worst` are pairs a second: the middle one, and the one that only
# a fiftieth of the time was slower than. `obs`: whether OBS recorded, from its own log. `run`: public test key (date and sequence, without the original time).
Row = namedtuple("Row", "mode quality scale state version day obs minutes held typical worst target run")
ROWS = (
    Row("mod", "detail", 80, "falls", "R41", "20261226", True, 10, 89.9, 30, 26, 30, "20261226-000001"),
    Row("mod", "detail", 85, "falls", "R30", "20261223", True, 18, 20, 26, 22, 30, "20261223-000002"),
    Row("mod", "detail", 60, "falls", "R28", "20261222", True, 6, 36, 28, 24, 30, "20261222-000001"),
    Row("ofxr", "detail", 60, "falls", "R29", "20261223", True, 20, 36, 28, 24, 30, "20261223-000001"),
    Row("ofxr", "detail", 80, "falls", "R30", "20261223", True, 3, 80, 29, 21, 30, "20261223-000003"),
    Row("ofxr", "detail", 100, "falls", "R30", "20261223", True, 3, 16, 27, 24, 30, "20261223-000003"),
)


def shown():
    """What the page gets."""
    told = "mode", "quality", "scale", "state", "version", "day", "obs", "typical", "worst", "target"
    return {"card": CARD, "rows": [{key: getattr(row, key) for key in told} for row in ROWS]}
