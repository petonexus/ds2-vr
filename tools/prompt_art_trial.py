"""Whether a picture of the game's interface has our own control pictures in it: they alone are amber (src/core/control_art.cpp)."""
from pathlib import Path


def pixels(picture):
    """Red, green, blue and alpha of a saved interface, and which of its pixels are in the amber of what the hand does, whatever light the
    game puts on it."""
    import numpy as np
    from PIL import Image
    with Image.open(picture) as opened:
        found = np.asarray(opened.convert("RGBA"), dtype=float)
    red, green, blue, alpha = np.moveaxis(found, 2, 0)
    return found, (alpha > 100) & (red > 140) & (green > .55 * red) & (green < .92 * red) & (blue < .5 * red)


def amber(picture):
    return int(pixels(picture)[1].sum())


def kinds(game, ours):
    """How many different pictures of ours stand in the saved interface `ours`, by where it differs from `game`, line under line. The game's
    own notices come and go between the two (S002/005), so only the columns with our amber in them count."""
    import numpy as np

    def parts(marked, gap):
        at = np.flatnonzero(marked)
        return [(part[0], part[-1] + 1) for part in np.split(at, np.flatnonzero(np.diff(at) > gap) + 1) if len(part)]

    lit, gold = [], None
    for picture in (game, ours):
        found, gold = pixels(picture)
        lit.append(found[..., :3] * found[..., 3:] / 255)
    changed = np.abs(lit[0] - lit[1]).max(axis=2) > 40
    ends = [end for part in parts(changed.any(axis=0), 20) if gold[:, slice(*part)].any() for end in part]
    if not ends:
        return 0
    across = slice(min(ends), max(ends))
    found = []
    for line in parts(changed[:, across].any(axis=1), 4):
        icon = lit[1][slice(*line), across]
        # The same picture twice lies up to 8 apart, for the light that the game puts on it. The three beside cargo, 67 and more.
        if gold[slice(*line), across].any() and all(np.abs(icon[:len(other)] - other[:len(icon)]).mean() > 30 for other in found):
            found.append(icon)
    return len(found)


def interface(stage, name):
    """The interface as the game draws it, moved into the evidence, and its amber pixels."""
    saved = stage.ask("hud", "save", name)
    if not saved.get("ok"):
        stage.unknown(f"no picture of the interface: {saved.get('why')}")
    source, kept = Path(saved["path"]), stage.folder / f"{name}.png"
    kept.write_bytes(source.read_bytes())
    source.unlink()
    return amber(kept)
