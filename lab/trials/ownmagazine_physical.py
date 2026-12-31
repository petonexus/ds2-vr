from own_magazine_trial import prove_models


def trial(stage):
    """On a named slope-2 copy, measure both physical insertions and fire again on ten different magazine mounts."""
    prove_models(stage, (10, 20, 24, 26, 28, 39, 40, 42, 44, 48), physical=True)
