import numpy as np
from PIL import Image


def colours(rgb):
    """Hue in degrees and the spread of the channels, of each block's mean colour."""
    high, low = rgb.max(axis=2), rgb.min(axis=2)
    spread, safe = high - low, np.maximum(high - low, 1e-9)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    lit = spread > 0
    red = (high == r) & lit
    green = (high == g) & lit & ~red
    blue = lit & ~red & ~green
    hue = np.zeros_like(high)
    hue[red] = ((g - b) / safe)[red]
    hue[green] = ((b - r) / safe + 2.0)[green]
    hue[blue] = ((r - g) / safe + 4.0)[blue]
    return (hue * 60.0) % 360.0, spread


def trial(stage):
    """With no distance between the eyes and equal lenses, the left eye's colours match the right eye's, not the noise of a stale cull history."""
    stage.sim("fov 45 45 45")  # outer, up and down, inner: the headset's own lenses are mirrored and would differ even with no distance
    stage.ask("set", "eyes.separation", "0")
    stage.pause(1)  # the mod takes the new lens by itself within a few frames
    stage.until("the game to show the last move", stage.shown, 10)
    stage.picture("eyes")
    load = lambda name: np.asarray(Image.open(stage.folder / name).convert("RGB"), dtype=np.float64)
    left, right = load("eyes_left.png"), load("eyes_right.png")
    if left.shape != right.shape:
        stage.broken(f"the pictures differ in size: left {left.shape}, right {right.shape}")
    tile = 16
    rows, columns = left.shape[0] // tile, left.shape[1] // tile
    means = lambda picture: picture[:rows * tile, :columns * tile].reshape(rows, tile, columns, tile, 3).mean(axis=(1, 3))
    hue_left, saturation_left = colours(means(left))
    hue_right, _ = colours(means(right))
    turn = np.abs(hue_left - hue_right)
    turn = np.minimum(turn, 360.0 - turn)
    coloured = (turn > 50.0) & (saturation_left > 45.0)  # a colour the right eye lacks, on a bright leaf
    neon, worst, total = int(coloured.sum()), float(turn[coloured].max()) if coloured.any() else 0.0, int(turn.size)
    stage.note(tiles=total, tiles_neon=neon, worst_hue=round(worst, 1))
    stage.expect(neon <= 2, f"the left eye's colours match the right eye's: {neon} of {total} blocks carry a colour the right eye lacks, "
                 f"by more than 50 degrees of hue, worst {worst:.1f}")
    stage.sim("fov profile")
