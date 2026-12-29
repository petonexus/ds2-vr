from wrist_locale import capture_rehearsal, language_from_panel
from wrist_plans import check_recipe, choose, inspect_sheets, mark_last, open_run, private_catalog, run_tab


def trial(stage):
    """Scroll the real ready catalog inside VR, retain a mark across language and plan changes, and return to the ordinary checklist."""
    with private_catalog(stage) as (panel, recipes, original):
        first, last = recipes[0], recipes[-1]
        language = original["language"]
        open_run(stage, panel)
        check_recipe(stage, panel(), first, language, 0)
        choose(stage, panel, len(recipes), last, scan=True)
        inspect_sheets(stage, panel, recipes, language, last_marked=False)
        mark_last(stage, panel, last, language)
        check_recipe(stage, choose(stage, panel, 1, first), first, language, 0)
        other = "en" if language == "pt-BR" else "pt-BR"
        language_from_panel(panel, stage, other)
        run_tab(stage, panel)
        inspect_sheets(stage, panel, recipes, other, last_marked=True)
        check_recipe(stage, choose(stage, panel, len(recipes), last), last, other, 1)
        capture_rehearsal(stage, "plans-translated", "top")
        language_from_panel(panel, stage, language)
        run_tab(stage, panel)
        restored = choose(stage, panel, 0, None)
        stage.expect(restored.get("list") == original.get("list") and restored.get("language") == language,
                     "the visor returns to the ordinary checklist in its original language")
