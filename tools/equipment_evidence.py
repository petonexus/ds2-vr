"""Interpret the read-only native equipment catalog without filtering its evidence."""


def stand_for_selection(stage):
    """Exit only a verified parked starting vehicle before looking for on-foot equipment."""
    held = stage.ask("arms").get("held") or {}
    if held.get("action") == 14 and stage.context.get("scene") in ("open-ground", "vehicle", "flock", "field-02"):
        if stage.context["scene"] == "open-ground" and held.get("board") is not True:
            stage.broken("start on the parked board in open-ground")
        stage.press("x", 180)
        stage.until("on foot in first person after the parked vehicle",
                    lambda: (stage.ask("arms").get("held") or {}).get("action") == 1
                    and stage.ask("vr", "status").get("first_person") is True, 12)
        stage.pause(1)
    elif held.get("action") != 1:
        stage.broken("start on foot or in the scene's parked vehicle")


def report(catalog):
    linked = {row["slot"] for row in catalog["rows"] if row["mapped"] and row["equip_offered"]}
    names = {"pcc": [], "ladder": [], "anchor": [], "grenade": [], "long_gun": [], "carrier": []}
    for item in catalog["items"]:
        category, detail, model = (item[key] for key in ("category", "detail", "model"))
        grip = item["kind"]
        name = None
        if category == 4 and detail in (30, 31):
            name = "pcc" if detail == 30 else "ladder"
        elif category in (2, 4) and detail == 32 and type(model) is int and 109 <= model <= 111:
            name = "anchor"
        elif item.get("hand_grenade") is True:
            name = "grenade"
        elif grip == "long":
            name = "long_gun"
        if name:
            names[name].append({**item, "equip_offered": item["slot"] in linked})
    empty = "absent" if catalog["coverage"] == "complete" else "unknown"
    inventory = "absent" if catalog.get("inventory_coverage") == "complete" else "unknown"
    return {name: {"status": "found" if items else "unclassified" if name == "carrier" else empty,
                   "inventory_status": "found" if items else "unclassified" if name == "carrier" else inventory,
                   "items": items} for name, items in names.items()}
