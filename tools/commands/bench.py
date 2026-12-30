"""bench offline trial, visual and headset analysis, scene planning and handoffs. See bench --help."""
import argparse
import json

import bench_data as data
import bench_log
import bench_pair_flow
import bench_pairs
import bench_perf_window
import bench_review
import bench_series
import bench_trace
import bench_wrist
import machine


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise machine.Failed(message)


def options(words):
    parser = Parser(prog="vrdev.py bench", description="Read the lab offline. Only note and report write files.")
    cmd = parser.add_subparsers(dest="action", required=True)
    cmd.add_parser("scenes", help="list scene manifests without accessing the saves")
    plan = cmd.add_parser("plan", help="group independent trials by scene, preview only")
    plan.add_argument("jobs", metavar="TRIAL@SCENE", nargs="+")
    history = cmd.add_parser("history", help="summarize retained trial results")
    history.add_argument("--day", metavar="YYYYMMDD")
    history.add_argument("--trial")
    history.add_argument("--scene")
    history.add_argument("--limit", type=int, default=8, help="number of recent results to show")
    audit = cmd.add_parser("audit", help="separate explicit checks, diagnostic runs and cleanup failures")
    audit.add_argument("--day", metavar="YYYYMMDD")
    audit.add_argument("--trial")
    audit.add_argument("--status", choices=("checked", "diagnostic", "cleanup", "failed", "unknown", "broken",
                                           "unfinished", "unreadable", "inconsistent"))
    audit.add_argument("--limit", type=int, default=12)
    compare = cmd.add_parser("compare", help="check compatibility and show numeric B minus A for two results")
    compare.add_argument("ids", nargs=2, metavar="RUN/NNN-trial")
    cadence = cmd.add_parser("cadence", help="replay cadence and delivery checks from saved samples")
    cadence.add_argument("id", metavar="RUN/NNN-trial")
    cadence.add_argument("--windows", action="store_true", help="show the individual sampled delivery intervals")
    series = cmd.add_parser("compare-series", help="compare one metric across A/B/A and independent repeats")
    series.add_argument("--metric", required=True, help="fresh_hz, camera_p95_ms, projection_gaps_per_minute, "
                        "present_gaps_per_minute, or gpu:PASS (ms)")
    series.add_argument("--section", help="named gpucost or weaponclock section for a GPU metric")
    series.add_argument("--resolution", required=True, type=float, help="smallest reliable change in the metric's units")
    series.add_argument("--aba", nargs=3, required=True, metavar="RUN/NNN-trial")
    series.add_argument("--bab", nargs=3, metavar="RUN/NNN-trial")
    series.add_argument("--controls", nargs=2, metavar="RUN/NNN-trial")
    series.add_argument("--confirm", nargs=2, metavar="RUN/NNN-trial")
    series.add_argument("--reopen-each", action="store_true", help="require a separate game session for every trial")
    stability = cmd.add_parser("stability", help="find mixed CTest results in one or all build trees")
    stability.add_argument("--checkout")
    perf = cmd.add_parser("performance", help="first-person pair rates, memory and slow intervals by headset configuration")
    perf.add_argument("runs", nargs="*", metavar="RUN")
    perf.add_argument("--start", type=float, default=0, help="include samples from this second after the first sample")
    perf.add_argument("--end", type=float, help="stop before this second after the first sample")
    perf.add_argument("--samples", action="store_true", help="include individual samples for plotting")
    wrist = cmd.add_parser("wrist", help="check submitted wrist load states against the game's weight limits")
    wrist.add_argument("run")
    wrist.add_argument("--samples", action="store_true", help="include the weight and limits of each fresh cargo read")
    pairs = cmd.add_parser("headset-pairs", help="count fresh and reused stereo IDs in adjacent headset samples")
    pairs.add_argument("run")
    pairs.add_argument("--start", type=float, help="seconds from the first telemetry sample")
    pairs.add_argument("--end", type=float, help="seconds from the first telemetry sample")
    pairs.add_argument("--samples", action="store_true", help="include the accepted intervals")
    trace = cmd.add_parser("trace-pairs", help="match saved GPU ring and blit records by picture ID")
    trace.add_argument("id", metavar="RUN/NNN-trial")
    trace.add_argument("--section", required=True)
    timing = cmd.add_parser("perf-window", help="replay independent stereo timing and optional calibrated GPU passes")
    timing.add_argument("id", metavar="RUN/NNN-trial")
    timing.add_argument("--gpu", metavar="PASS")
    cmd.add_parser("pair-flow", help="join per-picture publication, selection and projection trace").add_argument(
        "id", metavar="RUN/NNN-trial")
    cmd.add_parser("visual", help="inspect a saved burst, flicker, same or eyecolour trial").add_argument("id", metavar="RUN/NNN-trial")
    cmd.add_parser("poses", help="list saved head, grip and input snapshots by display time").add_argument("id", metavar="RUN/NNN-trial")
    cmd.add_parser("report", help="write a local interactive review of one day").add_argument("day", metavar="YYYYMMDD|latest")
    incident = cmd.add_parser("incident", help="show telemetry from 15 s before to 5 s after an incident")
    incident.add_argument("run")
    when = incident.add_mutually_exclusive_group()
    when.add_argument("offset", nargs="?", type=float, help="seconds since the first headset.jsonl sample")
    when.add_argument("--mark", help="latest observed change to not ok for this checklist ID")
    note = cmd.add_parser("note", help="save a finding with a snapshot of this worktree")
    note.add_argument("topic")
    note.add_argument("kind", choices=("observed", "hypothesis", "ruled-out", "pending"))
    note.add_argument("message")
    note.add_argument("--evidence", metavar="RUN/NNN-trial")
    note.add_argument("--next", metavar="STEP")
    handoff = cmd.add_parser("handoff", help="current worktree and shared notes")
    handoff.add_argument("topic", nargs="?")
    handoff.add_argument("--peer", action="append", default=[], help="check overlap with a worktree by directory name")
    return parser.parse_args(words)


def answer(lab, args):
    if args.action == "scenes":
        return data.catalog(lab)
    if args.action == "plan":
        return data.plan(lab, args.jobs)
    if args.action == "history":
        return data.history(lab, args.day, args.trial, args.scene, args.limit)
    if args.action == "audit":
        return data.audit(lab, args.day, args.trial, args.limit, args.status)
    if args.action == "compare":
        return data.compare(lab, *args.ids)
    if args.action == "cadence":
        return bench_pairs.replay(lab, args.id, args.windows)
    if args.action == "compare-series":
        return bench_series.compare(lab, args.metric, args.section, args.resolution,
                                    args.aba, args.bab, args.controls, args.confirm, args.reopen_each)
    if args.action == "stability":
        return bench_log.stability(lab, args.checkout)
    if args.action == "performance":
        return bench_review.performance(lab, args.runs, args.samples, args.start, args.end)
    if args.action == "wrist":
        return bench_wrist.wrist(lab, args.run, args.samples)
    if args.action == "headset-pairs":
        return bench_pairs.headset(lab, args.run, args.start, args.end, args.samples)
    if args.action == "trace-pairs":
        return bench_trace.trace(lab, args.id, args.section)
    if args.action == "perf-window":
        return bench_perf_window.replay(lab, args.id, args.gpu)
    if args.action == "pair-flow":
        return bench_pair_flow.replay(lab, args.id)
    if args.action == "visual":
        return bench_review.visual(lab, args.id)
    if args.action == "poses":
        return bench_review.poses(lab, args.id)
    if args.action == "report":
        return bench_review.report(lab, args.day)
    if args.action == "incident":
        return data.incident(lab, args.run, args.offset, args.mark)
    if args.action == "note":
        return bench_log.note(lab, args.topic, args.kind, args.message, args.evidence, args.next)
    return bench_log.handoff(lab, args.topic, args.peer)


def run(*words):
    args = options(words or ["--help"])
    lab = machine.lab_dir(machine.ROOT, machine.local_settings())
    try:
        result = answer(lab, args)
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ValueError) as problem:
        raise machine.Failed(f"bench {args.action}: {problem}") from None
    if args.action in ("visual", "poses") and not result["available"]:
        return 2
    if args.action == "compare-series" and result["status"] == "invalid":
        return 2
    return 2 if args.action == "compare" and not result["comparable"] else 0
