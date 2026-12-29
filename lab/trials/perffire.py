from perf_measure import run


def trial(stage):
    """Measure aimed and scripted three-shot load at 60 percent in slope-2 without taking pictures."""
    run(stage, combat=True)
