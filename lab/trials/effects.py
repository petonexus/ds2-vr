MOTION_BLUR, VIGNETTE, OFF_IN_PAIR = 0x1, 0x40, 0x3006B  # bits of the game's mask: motion blur, vignette, and with depth of field, grain, radial blur, distortion, aberration
REST = 0xFFFFFFFF & ~OFF_IN_PAIR  # bloom, colour, exposure and the rest: the same with and without a pair


def post(stage, pair):
    """The mod's word on the post effects once it says that a pair is drawn, or that none is, with the mask read."""
    return stage.until("a pair" if pair else "no pair",
                       lambda: next((now for now in [stage.ask("post")] if bool(now.get("pair")) == pair and "mask" in now), None), 5)


def trial(stage):
    """Both eyes are drawn without the game's motion blur, depth of field, vignette, grain, lens effects, flares and shake, with sharper textures under DLSS, and the screen of the menu has them as the game does."""
    state = lambda: stage.ask("vr", "status")["state"]
    stage.head()
    stage.pause(1)
    paired = post(stage, True)
    stage.expect(not paired["mask"] & OFF_IN_PAIR and paired.get("flares") == 0, f"both eyes are drawn without them: {paired}")
    stage.look("eyes")
    stage.pause(1)  # the game evaluates the shake every frame
    held = stage.ask("post")
    stage.expect(held.get("shake_hooked") and held.get("bloom_hooked") and held.get("shakes_held", 0) > paired.get("shakes_held", 0),
                 f"the camera shake is held back while both eyes are drawn: {held}")
    tiles, captures, curves = (held.get(key, 0) - paired.get(key, 0) for key in ("bloom_tiles", "bloom_captures", "curves_softened"))
    if paired["mask"] & 4:
        stage.expect(min(tiles, captures) > 0 and abs(tiles - captures) <= 2, f"bloom uses both tiles: {tiles}, {captures}")
        stage.expect(curves > 0, f"and its curve is built weaker than the game's: {held}")
    dlss = held.get("mip_bias", 0) < -0.1  # the game's own bias: below that only while DLSS draws the pair
    stage.expect(abs(held.get("mip_extra", 9) - (-0.7 if dlss else 0)) < 1e-6, f"textures get NVIDIA's bias under DLSS, none without: {held}")
    stage.game_menu()
    stage.until("the menu as a screen", lambda: state() == "screen", 10)
    flat = post(stage, False)
    wanted = OFF_IN_PAIR & ~(0 if flat.get("vignette_option") else VIGNETTE) & ~(0 if flat.get("motion_blur_option") else MOTION_BLUR)
    stage.expect(flat["mask"] & OFF_IN_PAIR == wanted and flat.get("flares") == flat.get("flares_option"),
                 f"on the screen of the menu they are as the game has them: {flat}")
    stage.expect(flat["mask"] & REST and flat["mask"] & REST == paired["mask"] & REST, "and nothing else of the mask changes")
    stage.expect(flat.get("mip_extra") == 0, f"and textures as the game has them: {flat}")
    stage.note(pair_mask=hex(paired["mask"]), flat_mask=hex(flat["mask"]), option=flat.get("vignette_option"),
               mip=held.get("mip_bias"), bloom_tiles=tiles, bloom_captures=captures)
    stage.pause(1.5)  # the menu opens with a movement, and a button pressed meanwhile is lost
    stage.press("menu")
    stage.until("both eyes back after the menu", lambda: state() == stage.ready, 15)
    back = post(stage, True)
    stage.expect(not back["mask"] & OFF_IN_PAIR and back.get("flares") == 0, "and without them again when both eyes come back")
    stage.look("closed")
