from wrist_locale import confirm_native_sources, rehearse, temporary_rehearsal, wrist


def trial(stage):
    """Switch English and Portuguese inside VR, mark and scroll the same translated sheet, then capture fresh wrist reads."""
    observed = {}
    with temporary_rehearsal(stage) as (panel, sheet, path):
        # The last row is marked in English, edited in Portuguese, and still marked on returning to English.
        for label, language, mark, marked in (("en", "en", "ok", 0),
                                               ("pt-br", "pt-BR", "not ok", 1),
                                               ("en-return", "en", None, 1)):
            rehearse(stage, panel, sheet, path, label, language, mark, marked)
            previous = next(reversed(observed.values()), {})
            observed[label] = wrist(stage, language, label, previous)
            stage.note(wrist_locale=observed)
        confirm_native_sources(stage, observed)
