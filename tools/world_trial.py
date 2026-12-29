"""What stands near a saved place, and why the ground refuses a building there. Both only look: nothing is built and nothing is fired."""
import math

from placement_trial import PCC_MODELS, ToolWheel, select_pcc_on_wrist

NAMES = {3: "post", 4: "watchtower", 5: "catapult", 9: "zipline", 12: "bridge", 16: "jump ramp", 20: "travel station", 23: "fixed gun",
         24: "turret terminal", 28: "search light"}
WANTED = (4, 5, 9, 23, 28)              # what could hold a player who only has the headset's controllers
PROJECTS = {342: "watchtower", 347: "zipline", 343: "catapult"}
AIMS = [(3 * math.sin(turn), height, -3 * math.cos(turn)) for height in (.1, 1.0) for turn in (0, .5, -.5, 1.0, -1.0)]
METRES = 1500


def standing(stage):
    """The nearest of each kind that could hold him fast."""
    stage.look("here")
    seen = stage.ask("world", "structures", str(METRES))
    if not seen.get("read"):
        stage.unknown(f"the game's list of structures cannot be read here: {seen.get('why')}")
    stage.pause(2)
    again = stage.ask("world", "structures", str(METRES))
    near = {}
    for one in again.get("nearest", ()):
        near.setdefault(NAMES.get(one["category"], one["category"]), {"away": round(one["away"]), "up": round(one["up"])})
    stage.note(standing=near, known=again["known"], left_out=again["left_out"], all=again["nearest"])
    if not again["known"]:
        stage.unknown("the list is there and empty: nothing stands near, or its entries are no structure as we know them")
    stage.expect(again["known"] > 4 * again["left_out"], f"nearly every entry is a structure as we know them: {again['known']} and {again['left_out']} others")
    stage.expect(abs(again["known"] - seen["known"]) <= max(4, seen["known"] // 10), f"the list holds still: {seen['known']}, then {again['known']}")
    return {NAMES[kind]: near.get(NAMES[kind]) for kind in WANTED}


def preview(stage, project):
    now = stage.ask("gun", "placement").get("placement") or {}
    return now if now.get("visible") and now.get("project") == project and now.get("refused_by") is not None else None


def survey(stage, project):
    """Ten aims with the building shown in the hand. The left trigger shows it, the right one would build and is never touched. The game
    clears its marks only at a good site, so what an aim before left up is not `new`."""
    old = stage.ask("gun", "placement").get("placement") or {}
    rows, left = [], set(old.get("refused_by") or ()) if old.get("project") == project else set()
    stage.head(pitch=-17)
    stage.point(AIMS[0])
    stage.sim("trigger r 0", "trigger l 1")
    try:
        for aim in AIMS:
            stage.point(aim)
            stage.pause(.6)
            now = preview(stage, project)
            rows.append({"aim": [round(v, 1) for v in aim], "good": now and now.get("checks_weapon_readiness"),
                         "mask": now and now.get("restriction_mask"), "marks": now and now["refused_by"],
                         "new": sorted(set(now["refused_by"]) - left) if now else []})
            if now: left = set(now["refused_by"])
        stage.picture(f"site-{PROJECTS[project]}")
    finally:
        stage.sim("trigger r 0", "trigger l 0")
        stage.pause(.4)
    return rows


def sitewhy(stage):
    wheel = ToolWheel(stage)
    wheel.ready()
    if wheel.held():
        stage.broken("start on foot with empty hands and a PCC in the inventory")
    before = stage.ask("gun", "construction").get("built")
    found = {}
    stage.note(sites=found)
    try:
        wheel.equip_first(PCC_MODELS, "PCC")
        wheel.close()
        offered = {row["id"] for row in (stage.ask("gun", "placement").get("placement") or {}).get("offers", ())}
        for project, name in PROJECTS.items():
            if project not in offered:
                found[name] = "not offered"
                continue
            select_pcc_on_wrist(wheel, project)
            rows = survey(stage, project)
            shown = [row for row in rows if row["marks"] is not None]
            came = {}  # mark: the aims at which it came up
            for i, row in enumerate(rows):
                for mark in row["new"]: came.setdefault(mark, []).append(i)
            found[name] = {"shown": len(shown), "good": sum(bool(row["good"]) for row in shown),
                           "refused_by": came, "aims": rows}
    finally:
        wheel.close()
        if wheel.held():
            stage.press("y", 180)
            stage.until("empty hands after the look", lambda: not wheel.held(), 4)
    stage.expect(stage.ask("gun", "construction").get("built") == before, "nothing was built")
    seen = {name: site for name, site in found.items() if isinstance(site, dict)}
    if not seen:
        stage.unknown("this PCC offers none of the three")
    if not any(site["shown"] for site in seen.values()):
        stage.unknown("no building was ever shown in the hand")
    silent = [name for name, site in seen.items() if site["good"] < site["shown"] and not site["refused_by"]]
    stage.expect(not silent, f"each refusal names its check: {silent}")
