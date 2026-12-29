"""Compile the Windows and local browser icons from the same raincoat Capybud as the Player shortcut."""
import struct
import sys
from pathlib import Path

# Original 64 x 64 sprite, one character per solid colour and dots for transparency.
PALETTE = {
    "A": bytes.fromhex("060114"),
    "B": bytes.fromhex("070519"),
    "C": bytes.fromhex("090411"),
    "D": bytes.fromhex("0f050b"),
    "E": bytes.fromhex("f5d540"),
    "F": bytes.fromhex("0c0811"),
    "G": bytes.fromhex("060321"),
    "H": bytes.fromhex("fbd628"),
    "I": bytes.fromhex("fcd030"),
    "J": bytes.fromhex("120907"),
    "K": bytes.fromhex("0d020d"),
    "L": bytes.fromhex("f1c440"),
    "M": bytes.fromhex("efd255"),
    "N": bytes.fromhex("010328"),
    "O": bytes.fromhex("0b021b"),
    "P": bytes.fromhex("180807"),
    "Q": bytes.fromhex("100405"),
    "R": bytes.fromhex("754b3f"),
    "S": bytes.fromhex("7d4d3b"),
    "T": bytes.fromhex("110207"),
    "U": bytes.fromhex("814a31"),
    "V": bytes.fromhex("8b5131"),
    "W": bytes.fromhex("85523b"),
    "X": bytes.fromhex("c89334"),
    "Y": bytes.fromhex("daaf60"),
    "Z": bytes.fromhex("d4af78"),
    "a": bytes.fromhex("0f0214"),
    "b": bytes.fromhex("ab7553"),
    "c": bytes.fromhex("aa6e48"),
    "d": bytes.fromhex("b4764b"),
    "e": bytes.fromhex("c16f04"),
    "f": bytes.fromhex("e1a02d"),
    "g": bytes.fromhex("eaa215"),
    "h": bytes.fromhex("1b0601"),
    "i": bytes.fromhex("02021d"),
    "j": bytes.fromhex("160310"),
    "k": bytes.fromhex("e8b736"),
    "l": bytes.fromhex("190209"),
    "m": bytes.fromhex("925b3f"),
    "n": bytes.fromhex("9b5d13"),
    "o": bytes.fromhex("593935"),
    "p": bytes.fromhex("f09b77"),
    "q": bytes.fromhex("3d1d18"),
    "r": bytes.fromhex("ee9c0f"),
    "s": bytes.fromhex("785750"),
    "t": bytes.fromhex("271016"),
    "u": bytes.fromhex("431800"),
    "v": bytes.fromhex("dc8d16"),
    "w": bytes.fromhex("8c4006"),
    "x": bytes.fromhex("476488"),
    "y": bytes.fromhex("754419"),
    "z": bytes.fromhex("c18135"),
    "0": bytes.fromhex("506e8e"),
    "1": bytes.fromhex("692f00"),
    "2": bytes.fromhex("290a04"),
    "3": bytes.fromhex("14264c"),
    "4": bytes.fromhex("2e486a"),
    "5": bytes.fromhex("000731"),
    "6": bytes.fromhex("476f98"),
    "7": bytes.fromhex("06103c"),
}
SPRITE = (
    "................................................................",
    "................................................................",
    "...........................ABBBBBCCB............................",
    "........................CCDEEEEEEEEEFCCG........................",
    "......................AFEEEHHHHHHHHHIEEJBB......................",
    ".....................JEEIIHHHHHHHHHHHHHIEEKBA...................",
    "....................JEEEEEEEHHHHHHHHHHHHHHILEDC.................",
    "...................AEEEDAAADMEHHHHHHHHHHHHHHIEEJC...............",
    "..................CEEEDNGGGOKPMEHHHHHHHHHHHHHHHIMF..............",
    ".................QMEMPOORSSSSRTPMEHHHHHHHHHHHHHHHEF.............",
    ".................QMPCORSUUUUUVWSPJMHHHHHHHHHHIHHIIXC............",
    "................DYZKabcdddccddVVWSPMHHHHHHHHIeIIIIfB............",
    "................DWQcbdddddddddddcURQMHHHHHHHIegIIIfB............",
    "...............BACbccdddddddddddccURhMHHHHHHHLegggYC............",
    "..............BCdcdcccdddddddddddddUSTEHHHHHHIefffP.............",
    ".............iAccdddcccddddddcbbbbddVjMHHHHHHHkTCD..............",
    ".............CSUVVVVUUccdddddbaOOjbddWPEHHHHHHkC................",
    "............DRSUVVVVUUUcdddddOOORRlbdmPMHHHHHHLD................",
    "...........BSSSSUUVSSUUUddddbjbbdcbdddWDEHHHHHInB...............",
    "...........BSSjaSUSOaSUUUddddbddddcdcdVRDEHHHHLfB...............",
    "...........BSURjSSjOoVUUUcdddddpppppcdcSDEHHHHgfB...............",
    "...........BSUUSSqRSUVUUUcdddddppppdddcSDEHHIgrfO...............",
    "...........BSUUUSqUUUUUUUcdddddddddddccSDEHHgrrgC...............",
    "...........BSUUVUqUUUUUUUdddddddddddddUSDEHgrrrgC...............",
    "...........BSUVVWqSUUUUUVddddddddddddcSRDEgrrrrfC...............",
    "...........BSUWVWqRSUSUUVdddddddddddcmsJMHrrrrgT................",
    "............aSlslRTRRlSUddddddddddcdcWTMHIgrrrgK................",
    "............BSRlRSRjjoScdddddddddcUUSPMHIfrrrgQ.................",
    ".............KRRSUUSWWcccdddddddVVSRtDEIgrrrrfC.................",
    "..............KRRSUVVVmcccccddmUVWRQJMHrrrrrfD..................",
    "...............BCRSSSSRSSSUUUUSSWQQMEIrrrrruC...................",
    ".................BOaaaOOOSUSSRjDPMEHIvvvwwwfj...................",
    "..................CMMMDGRSSSTTXEEHHLLwwwrrrrkD..................",
    "...................CJkMQaRRQMLLILffwweegrrrrrfT.................",
    "...................ixKkMDOKMILgeeeeIIHHIIIgrrrfA................",
    "...................ixxCMLyEILvvIIIIHHHHHHHIrrrgTB...............",
    "..................BCixxCLnIvvIIHHHHHHHHHHHIfrrrgC...............",
    "..................PzTB00FfIHHHHHHHHIHHHHHHEhfrrrfB..............",
    ".................DkuyMF00CMHHHHHHHIXHHHHHHHMhgrrgaB.............",
    ".................JkuLHMJ00CMHHHHHHI1HHHHHHHEhgrrgbA.............",
    "................FkkhEHHMJ00CMEHHHHHeIHHHHHHE2fgrgbA.............",
    "................JkkhEHHIzD0xGFMHHHHguHHHHHHHM2frfK3.............",
    "...............CkkPEHHHIeMFxxxFMEHHE2MHHHHHHE2fffB4G............",
    "...............CkkJEHHHIeIMJCx0BJEEHkQEHHHHHHkTCBi4G............",
    "...............O2kJEHHHIeIHEMF000BCMMAEHHHHEEkA0055B............",
    "...............BRaCEHHHIeIHHHMFB0xxBACMHHEMJDDN666GsB...........",
    "...............BSSKEHHHIeIHHHHEMFAxxxNCMMPTSSRG6665GG...........",
    "...............BSSKEHHHIeIHHHHHHEEFBGGGOaRSUVSG6666NG...........",
    "...............BSSTMHHHEeIHHHHHHHHEEMG45GRUUUSG6660NG...........",
    "................ARRJMEMhzEEHHHHHHHEEMG45NTRUSOG666NNG...........",
    "................BtoBaaTsjaPMEEEEEMKOa544NiORRG05550NG...........",
    ".............iiiiBBBmmmmWmmPQQKDDPWUSG44455GGNG7x665G...........",
    "............iididdiiUdddddddddiiiUUUUG44466666666665G...........",
    "............iddidddidddddddddiddiicddO4446666666664NB...........",
    "............iddddddUddddddddidddddidddA44466664444GB............",
    "............iddqqdddddddddddiddddddidddOGGGGGOOOACi.............",
    "............idqqqqdddddddddiddqqdddidddddddUUUUi................",
    "............idqqqqddddddUUUidqqqqddddddddddUUUUi................",
    ".............iqqqqdddUUUUUUicqqqqqdddddddUUUUUUi................",
    ".............iUqqqdcUUUUiUUiiUqqqqddUUUUUUUUUUii................",
    "..............iUUUUUiiii.iiiiqqqqqUUUUUUUUUUUii.................",
    "...............iiiii.........iiUUUUiiiiiiiiii...................",
    "...............................iiiii............................",
    "................................................................",
)


def colour(x, y):
    return PALETTE.get(SPRITE[int(y*64)][int(x*64)])


def dib(size):
    pixels = bytearray()
    mask = bytearray()
    samples = 4 if size < 64 else (2 if size == 96 else 1)
    for row in range(size - 1, -1, -1):
        transparent = bytearray((size + 31) // 32 * 4)
        for col in range(size):
            part = []
            for i in range(samples):
                for j in range(samples):
                    rgb = colour((col + (i+.5)/samples) / size, (row + (j+.5)/samples) / size)
                    if rgb:
                        part.append(rgb)
            pixels.extend(round(sum(p[k] for p in part) / len(part)) if part else 0 for k in (2, 1, 0))
            pixels.append(round(255 * len(part) / (samples * samples)))
            if not part:
                transparent[col // 8] |= 0x80 >> (col % 8)
        mask.extend(transparent)
    return struct.pack("<IiiHHIIiiII", 40, size, 2*size, 1, 32, 0, len(pixels), 0, 0, 0, 0) + pixels + mask


def icon():
    sizes = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
    entries = bytearray(struct.pack("<HHH", 0, 1, len(sizes)))
    data = bytearray()
    for size in sizes:
        image = dib(size)
        entries.extend(struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(image), 6 + 16*len(sizes) + len(data)))
        data.extend(image)
    return entries + data


if __name__ == "__main__":
    Path(sys.argv[1]).write_bytes(icon())
