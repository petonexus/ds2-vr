from cargo_flight import prepare
from grenade_trials import GrenadeWheel


def trial(stage):
    """Cancel a grenade wheel choice, equip the exact offered grenade and stow it without a launch."""
    wheel = GrenadeWheel(stage)
    prepare(stage)
    target = wheel.candidate()
    before = wheel.observation(target, "before")
    try:
        wheel.highlight(target)
        wheel.close()
        cancelled = wheel.observation(target, "cancelled")
        wheel.quiet(before, cancelled, "cancellation")
        stage.expect(not wheel.held() and not cancelled["selected"], "lowering the highlighted wrist equips nothing")
        retry = wheel.candidate()
        stage.expect((retry["slot"], retry["model"]) == (target["slot"], target["model"]),
                     "the same grenade remains offered after cancellation")
        wheel.equip(target)
        stage.pause(.20)
        equipped = wheel.observation(target, "equipped")
        wheel.quiet(cancelled, equipped, "selection")
    finally:
        wheel.stow()
    stowed = wheel.observation(target, "stowed")
    wheel.quiet(equipped, stowed, "stowing")
    stage.expect(stowed["slot_present"] and stowed["selected"] == 0, "stow returns the same grenade to its original slot")
    stock = wheel.total(before["stored"], "stored before selection")
    stage.expect(wheel.total(cancelled["stored"], "stored after cancellation") == stock, "cancellation consumes no stored stock")
    final = wheel.total(stowed["stored"], "stored after stow")
    active = wheel.total(equipped["active"], "equipped")
    if active > stock and final >= stock:
        stage.unknown("the active stock rose on equip; the kept stock and initialization need separate confirmation")
    stage.expect(active == stock, "the equipped grenade retains its stored stock")
    stage.expect(final == stock, "the stowed grenade retains its original stock")
