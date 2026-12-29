import json

LONG = 60  # milliseconds between two pairs that he sees as a stop
PARTS = (("stand", 15, 0, 0), ("look 60", 5, 60, 0), ("look -60", 5, -60, 0), ("walk", 4, 0, 1), ("back", 4, 0, -1),
         ("walk 2", 4, 0, 1), ("back 2", 4, 0, -1), ("walk 3", 4, 0, 1), ("back 3", 4, 0, -1), ("stand again", 10, 0, 0))


def trial(stage):
    """An opening with whatever shader cache it began with: he stands, looks around and walks to and fro, and the stops are counted."""
    stage.look("standing")
    rows, frames = {}, []

    def take():
        """The pairs since the last look, up to now: the game keeps only the last ones."""
        count, last = stage.ask("path")["count"], frames[-1][0] if frames else 0
        while last < count:
            more = stage.ask("path", str(last))["frames"]
            if not more or more[-1][0] <= last:
                return
            frames.extend(frame[:2] for frame in more)
            last = more[-1][0]

    stage.ask("path", "start")
    try:
        for name, seconds, yaw, y in PARTS:
            take()
            first, began, start = len(frames), stage.clock(), stage.ask("vr", "status")
            stage.head(yaw=yaw), stage.stick(0, y)
            while stage.clock() - began < seconds:
                stage.pause(.5), take()
            stage.stick(0, 0)
            gaps = [b[1] - a[1] for a, b in zip(frames[first:], frames[first + 1:])]
            took, now = stage.clock() - began, stage.ask("vr", "status")
            rows[name] = {"seconds": round(took, 1), "pairs_a_second": round((now["pairs"] - start["pairs"]) / took, 1),
                          "long": [round(gap) for gap in gaps if gap >= LONG], "longest_ms": round(max(gaps, default=0))}
            stage.note(rows=rows)
    finally:
        stage.ask("path", "stop"), stage.neutral()
        (stage.folder / "path.json").write_text(json.dumps(frames), encoding="utf-8")
    seconds, stops = sum(row["seconds"] for row in rows.values()), sum(len(row["long"]) for row in rows.values())
    stage.note(long_gaps_a_minute=round(60 * stops / seconds, 1), measured_seconds=round(seconds, 1), stops=stops)
    stage.expect(len(frames) > 10 * seconds, f"the game drew pairs all the while: {len(frames)} in {seconds:.0f} s")
