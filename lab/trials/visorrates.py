"""Refresh rates of a simulated headset with the mod's own intermediate frames."""
import visor_rates


def trial(stage):
    """Measure 90x3, 72x2, 72x3, 80x3 and 120x4 on the same turn in both orders, without taking pictures.
    Use slope-2 with DS2VR_OWN_FRAMES=1 and DS2VR_EYE_HEIGHT=2016. Allow about 210 seconds.
    DS2VR_TRIAL_RATES=90x3,72x2,72x3,80x3,120x4 selects modes, DS2VR_TRIAL_RATE_VISITS=1 halves the run.
    A pass means that the simulator held the clocks here. A real headset can have other costs."""
    visor_rates.run(stage)
