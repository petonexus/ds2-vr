"""The page of one trial: every look with its two eyes side by side and its numbers. One file, readable offline."""
import html
import json

STYLE = """
body { font: 14px/1.4 system-ui, sans-serif; margin: 1.5em auto; max-width: 1400px; padding: 0 1em; color: #222; }
h1 span { padding: 0 .4em; color: #fff; border-radius: 3px; }
.passed { background: #2a7d2e; } .failed { background: #b3261e; } .unknown { background: #9a6a00; } .broken { background: #6b2fa0; }
.eyes { display: flex; gap: 6px; } .eyes img { width: 50%; min-width: 0; background: #000; }
table { border-collapse: collapse; margin: .4em 0 1.2em; } td, th { border: 1px solid #ccc; padding: 2px 8px; text-align: left; }
pre { background: #f4f4f4; padding: .5em; overflow: auto; } .no { color: #b3261e; }
"""


def table(rows):
    return "<table>" + "".join(f"<tr><th>{html.escape(str(key))}</th><td>{html.escape(str(value))}</td></tr>"
                               for key, value in rows) + "</table>"


def render(result, looks):
    """`result` as written to result.json, `looks` as the stage kept them."""
    parts = [f"<!doctype html><meta charset=utf-8><title>{html.escape(result['trial'])}: {result['outcome']}</title>"
             f"<style>{STYLE}</style><h1>{html.escape(result['trial'])} <span class={result['outcome']}>{result['outcome']}</span></h1>",
             f"<p>{html.escape(result['why'])}</p>"]
    parts += [f"<p>{html.escape(line)}</p>" for line in result.get("also", [])]
    if result.get("context"):
        parts += ["<h2>Build and scene</h2>", table(result["context"].items())]
    if not looks:
        parts.append("<p>No looks judged. Check the script's expectations before drawing visual conclusions.</p>")
    parts += ["<h2>Seconds</h2>", table(result["seconds"].items()), "<h2>Numbers</h2>", table(result["numbers"].items())]
    if result["expectations"]:
        parts.append("<h2>Expectations</h2><ul>" + "".join(
            f"<li class={'' if row['ok'] else 'no'}>{'held' if row['ok'] else 'FAILED'}: {html.escape(row['text'])}</li>"
            for row in result["expectations"]) + "</ul>")
    for look in looks:
        verdict = look.verdict or {"verdict": "unknown", "why": "not judged", "metrics": {}}
        parts += [f"<h2>{html.escape(look.name)} <span class={verdict['verdict']}>{verdict['verdict']}</span></h2>",
                  f"<p>{html.escape(verdict['why'])}</p>",
                  f"<div class=eyes><img src='{html.escape(look.left.name)}'><img src='{html.escape(look.right.name)}'></div>",
                  table([(key, json.dumps(value) if isinstance(value, (dict, list)) else value)
                         for key, value in {**look.numbers, **verdict["metrics"]}.items()])]
    if result.get("traceback"):
        parts.append(f"<h2>The script failed</h2><pre>{html.escape(result['traceback'])}</pre>")
    return "\n".join(parts)
