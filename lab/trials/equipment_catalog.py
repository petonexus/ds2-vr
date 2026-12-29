from collections import Counter

from equipment_evidence import report, stand_for_selection


def trial(stage):
    """Read every native selector row and occupied slot without opening, equipping or using anything."""
    stand_for_selection(stage)
    # The builder inventory is independent of selector coverage. Read it while on foot.
    stage.note(builder_inventory=stage.ask("gun", "equipment", "builders"))
    equipped = stage.ask("gun").get("gun")
    first = stage.ask("arms", "equipment")
    stage.pause(.20)
    catalog = stage.ask("arms", "equipment")
    stage.note(equipment=catalog)
    if not first.get("ok") or not catalog.get("ok") or first != catalog:
        stage.unknown("no stable native equipment catalog")
    if catalog.get("row_count") != len(catalog["rows"]):
        stage.unknown("the native selector did not return all its rows")
    targets = report(catalog)
    other = stage.ask("arms", "inputs")
    carrier = [row for row in other.get("offers", []) if row["function"] in (242, 243) and not row["disabled"]]
    if carrier:
        targets["carrier"] = {"status": "native_action_observed", "actions": carrier}
    row_states = Counter(row.get("state", "unclassified") for row in catalog["rows"])
    stage.note(targets=targets, row_states=dict(sorted(row_states.items())))
    if catalog["coverage"] != "complete":
        stage.unknown("partial native catalog; unlisted selector categories are unresolved")
    stage.expect([row["row"] for row in catalog["rows"]] == list(range(catalog["row_count"])),
                 "all native selector rows are covered once in order")
    stage.expect(equipped == stage.ask("gun").get("gun"), "the held weapon remains at its baseline")
