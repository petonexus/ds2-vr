---
name: ds2-vr-bench
description: Use when analyzing existing DS2 VR lab data, comparing two trials, investigating a reported incident or preparing a handoff without launching the game.
---

# Review existing evidence offline

Read [AGENTS.md](../../../AGENTS.md) and [the lab setup](../../../docs/BUILD.md). Run from the repository root with `lab_dir` set to an external lab you are authorized to read. The repository’s `lab/` contains source code. An empty lab is normal for a new contributor.

## Establish what exists

```powershell
python tools/vrdev.py bench history --limit 8
python tools/vrdev.py bench audit --limit 12
python tools/vrdev.py bench stability
```

Use `python tools/vrdev.py bench handoff` when reviewing the current checkout and local notes. Inspect the JSON locally. It may contain private paths, branch names, notes and trial identifiers. If the lab is empty, report the missing evidence and suggest one synthetic check from [the test guide](../ds2-vr-check/SKILL.md). To learn the data model, inspect [the offline tests](../../../tools/tests/test_bench.py).

## Ask one question at a time

Substitute real IDs from the local results for the placeholders. A trial ID includes its run and trial directory. A run ID identifies the parent session.

| Question | Read-only command |
| --- | --- |
| Can I compare these trials? | `python tools/vrdev.py bench compare <trialA> <trialB>` |
| Were fresh pairs delivered regularly? | `python tools/vrdev.py bench cadence <trial> --windows` |
| What did the headset receive? | `python tools/vrdev.py bench headset-pairs <run>` |
| What happened around a mark? | `python tools/vrdev.py bench incident <run> --mark <checklistID>` |
| How did a run perform? | `python tools/vrdev.py bench performance <run>` |

1. Check status, cleanup, scene, build, settings, timing window and evidence quality. A diagnostic recording alone establishes no pass. Keep missing samples explicit.
2. For a comparison, vary one thing, report B minus A with units and record both values. Stop a numerical comparison if `comparable` is false. Do not combine runs with different output limits to claim a GPU improvement.
3. Separate fresh stereo pairs, reused pictures, generated frames and display Hz. State how long the measurement covers. For one outlier, identify the next repeat that could disprove your interpretation.

Summarize what was observed, what remains a hypothesis and the next check. Keep identifying data and raw evidence local. Avoid `bench note` and `bench report` during read-only review because they write files. Do not start a session, manipulate saves or contact a service.
