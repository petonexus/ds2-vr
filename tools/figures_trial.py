"""The figures near the ground that the game makes of grains, seen from one place while the head turns (issue 58). They stand in the world:
what lies behind them has to stay behind them, which a person sees in the pictures. The grains live for about a second, so each picture
waits until the old ones are gone. They come close to whoever stands there for long, so each look is short."""
import figures_way

GONE = 1.6             # seconds until every grain was born after the turn
ASIDE, TURN = 33, 25   # degrees from the end of the way to the figure, and as much as he turned in the recording that shows the fault
NOD = 15               # degrees up and down


def run(stage):
    ahead = figures_way.find(stage) + ASIDE
    seen = {}
    for name, yaw, pitch in (("ahead", ahead, 0), ("left", ahead + TURN, 0), ("right", ahead - TURN, 0), ("up", ahead, NOD), ("down", ahead, -NOD),
                             ("last", ahead, 0)):
        stage.head(yaw, pitch)
        stage.pause(GONE)
        stage.picture(name, full=True)
        seen[name] = {"yaw": round(yaw), "pitch": pitch, "shown": stage.ask("vr", "status")["state"]}
        stage.note(seen=seen)
    stage.expect(all(look["shown"] == stage.ready for look in seen.values()), f"both eyes are up in every picture: {seen}")
