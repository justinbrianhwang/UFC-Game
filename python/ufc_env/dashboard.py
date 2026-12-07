"""``ufc-dashboard``: a local, offline experiment dashboard for ``ufc-eval`` run directories.

    ufc-dashboard RUNS_DIR [MORE_DIRS...] --out report.html     # self-contained HTML file
    ufc-dashboard RUNS_DIR --serve [--port 8050]                 # http://127.0.0.1:8050, refreshes itself

Every number comes from ``ufc_env.evaluation.compute_summary`` (the same function that writes
``summary.json``); a run in progress is summarised in memory from its ``matches.jsonl`` without
writing into its directory. The page has no external assets (inline CSS and SVG, no scripts from a
CDN), binds to 127.0.0.1 only when served, and never uploads anything.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import html
import http.server
import json
import math
from pathlib import Path
import sys
import threading

from .evaluation import compute_summary, read_rows
from .schema import ROSTER, SDK_VERSION

CSS = """
:root{--surface:#ffffff;--plane:#f9f9f9;--ink:#191919;--ink2:#666666;--grid:#e7e7e7;--axis:#c2c2c2;
--s1:#257de0;--s1soft:#cce3fd;--neg:#f47230;--neutral:#efefef;--good:#006c10;--warn:#8a5a00;--bad:#b3261e;}
@media (prefers-color-scheme: dark){:root:not([data-theme="light"]){--surface:#191919;--plane:#0b0b0b;--ink:#efefef;
--ink2:#9c9c9c;--grid:#303030;--axis:#474747;--s1:#338ced;--s1soft:#0e3d7e;--neg:#e76624;--neutral:#383838;--good:#53c556;
--warn:#fbb315;--bad:#eb6263;}}
:root[data-theme="dark"]{--surface:#191919;--plane:#0b0b0b;--ink:#efefef;--ink2:#9c9c9c;--grid:#303030;--axis:#474747;
--s1:#338ced;--s1soft:#0e3d7e;--neg:#e76624;--neutral:#383838;--good:#53c556;--warn:#fbb315;--bad:#eb6263;}
*{box-sizing:border-box}body{margin:0;background:var(--plane);color:var(--ink);font:14px/1.45 system-ui,-apple-system,"Segoe UI",sans-serif}
main{max-width:1180px;margin:0 auto;padding:20px 16px 60px}h1{font-size:22px;margin:4px 0}h2{font-size:18px;margin:0}
h3{font-size:14px;margin:18px 0 6px;color:var(--ink2);font-weight:600;text-transform:uppercase;letter-spacing:.04em}
.sub{color:var(--ink2);font-size:13px}.card{background:var(--surface);border:1px solid var(--grid);border-radius:10px;padding:16px;margin:14px 0}
summary{cursor:pointer;list-style:none}summary::-webkit-details-marker{display:none}
.tiles{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:10px;margin:10px 0}
.tile{border:1px solid var(--grid);border-radius:8px;padding:10px}.tile .v{font-size:22px;font-weight:650}.tile .k{color:var(--ink2);font-size:12px}
table{border-collapse:collapse;width:100%;font-size:13px}th,td{text-align:left;padding:5px 8px;border-bottom:1px solid var(--grid);vertical-align:top}
th{color:var(--ink2);font-weight:600}td.n,th.n{text-align:right;font-variant-numeric:tabular-nums}.scroll{overflow-x:auto}
.badge{display:inline-block;padding:1px 8px;border-radius:10px;border:1px solid currentColor;font-size:12px;font-weight:600;margin-left:8px}
.complete{color:var(--good)}.running{color:var(--warn)}.failed,.interrupted{color:var(--bad)}
svg text{fill:var(--ink2);font-size:12px}svg .lbl{fill:var(--ink)}code{font-size:12px}
.note{color:var(--ink2);font-size:12px;margin-top:6px}
"""

STATUS_ICON = {"complete": "✔", "running": "●", "failed": "✖", "interrupted": "■"}


def _e(value) -> str:
    return html.escape(str(value))


def _fmt(value, digits=3, pct=False) -> str:
    if value is None or (isinstance(value, float) and not math.isfinite(value)): return "n/a"
    if pct: return f"{100 * value:.1f}%"
    if isinstance(value, float): return f"{value:.{digits}f}"
    return str(value)


def load_experiment(directory: Path, root: Path) -> dict | None:
    manifest_path = directory / "manifest.json"
    if not manifest_path.is_file(): return None
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None
    rows, partial = read_rows(directory)
    summary = compute_summary(rows, ignored_tail=partial)      # same statistics as summary.json
    scheduled = len(manifest.get("schedule") or [])
    steps = sum(int(r.get("steps") or 0) for r in rows)
    wall = manifest.get("wall_seconds")
    if wall is None and manifest.get("started_at"):
        try:
            wall = (datetime.now(timezone.utc) - datetime.fromisoformat(manifest["started_at"])).total_seconds()
        except ValueError:
            wall = None
    try: name = directory.relative_to(root).as_posix()
    except ValueError: name = directory.name
    if name in ("", "."): name = directory.resolve().name
    return {"name": name, "dir": directory, "manifest": manifest, "summary": summary, "rows": rows,
            "status": manifest.get("status", "unknown"), "scheduled": scheduled, "completed": len(rows),
            "steps": steps, "wall": wall, "partial_line": partial,
            "traces": [r["trace"] for r in rows if r.get("trace")]}


def find_experiments(roots: list[Path]) -> list[dict]:
    found = []
    for root in roots:
        root = Path(root)
        candidates = [root] if (root / "manifest.json").is_file() else sorted(p.parent for p in root.rglob("manifest.json"))
        for d in candidates:
            if (d / "export_report.json").is_file() and not (d / "matches.jsonl").is_file(): continue
            exp = load_experiment(d, root if root.is_dir() else root.parent)
            if exp: found.append(exp)
    return found


# ------------------------------------------------------------------------------------------ charts

def interval_chart(title: str, items: list[tuple[str, dict]]) -> str:
    """Dot = win rate over natural matches, whisker = Wilson 95 % interval; one row per group."""
    items = [(k, a) for k, a in items if a.get("win_rate") is not None]
    if not items: return f"<p class='note'>{_e(title)}: no natural matches yet.</p>"
    left, width, row = 230, 420, 26
    height = 30 + row * len(items)
    out = [f"<svg role='img' aria-label='{_e(title)}' viewBox='0 0 {left + width + 90} {height}' width='100%' "
           f"style='max-width:{left + width + 90}px'>"]
    for x in (0, .25, .5, .75, 1):
        px = left + x * width
        out.append(f"<line x1='{px}' x2='{px}' y1='18' y2='{height - 6}' stroke='var(--grid)' stroke-width='1'/>")
        out.append(f"<text x='{px}' y='12' text-anchor='middle'>{int(x * 100)}%</text>")
    for i, (label, a) in enumerate(items):
        y = 30 + i * row
        lo, hi = a["win_rate_wilson95"]
        tip = (f"{label}: {a['wins']} W / {a['draws']} D / {a['losses']} L of {a['natural']} natural; "
               f"win rate {_fmt(a['win_rate'], pct=True)} (Wilson 95% {_fmt(lo, pct=True)} to {_fmt(hi, pct=True)}); "
               f"{a['truncated']} truncated, {a['failed']} failed (not counted)")
        out.append(f"<g><title>{_e(tip)}</title>"
                   f"<rect x='0' y='{y - 12}' width='{left + width + 90}' height='{row}' fill='transparent'/>"
                   f"<text class='lbl' x='{left - 10}' y='{y + 4}' text-anchor='end'>{_e(label[:34])}</text>"
                   f"<line x1='{left + lo * width}' x2='{left + hi * width}' y1='{y}' y2='{y}' stroke='var(--s1)' stroke-width='2' stroke-linecap='round'/>"
                   f"<circle cx='{left + a['win_rate'] * width}' cy='{y}' r='5' fill='var(--s1)' stroke='var(--surface)' stroke-width='2'/>"
                   f"<text x='{left + width + 8}' y='{y + 4}'>{_fmt(a['win_rate'], pct=True)} (n={a['natural']})</text></g>")
    out.append("</svg>")
    return "".join(out)


def bar_chart(title: str, counts: dict[str, int]) -> str:
    if not counts: return f"<p class='note'>{_e(title)}: none yet.</p>"
    order = sorted(counts.items(), key=lambda kv: -kv[1])
    total = sum(counts.values()) or 1; left, width, row = 120, 380, 26
    peak = max(counts.values()) or 1          # all zero: draw empty bars instead of dividing by zero
    out = [f"<svg role='img' aria-label='{_e(title)}' viewBox='0 0 {left + width + 110} {12 + row * len(order)}' width='100%' "
           f"style='max-width:{left + width + 110}px'>"]
    for i, (label, n) in enumerate(order):
        y = 6 + i * row; w = max(2, width * n / peak)
        out.append(f"<g><title>{_e(label)}: {n} of {total} natural finishes</title>"
                   f"<text class='lbl' x='{left - 10}' y='{y + 14}' text-anchor='end'>{_e(label)}</text>"
                   f"<rect x='{left}' y='{y + 3}' width='{w:.1f}' height='16' rx='4' fill='var(--s1)'/>"
                   f"<text x='{left + w + 8}' y='{y + 15}'>{n} ({100 * n / total:.1f}%)</text></g>")
    out.append("</svg>")
    return "".join(out)


def matrix(summary: dict) -> str:
    """Row agent's win rate against each column agent (natural matches only)."""
    pairs = {}
    for key, a in summary.get("by_opponent", {}).items():
        agent, _, opponent = key.partition(" vs ")
        pairs[(agent, opponent)] = a
    agents = sorted({a for a, _ in pairs}); opponents = sorted({o for _, o in pairs})
    if len(pairs) < 2: return "<p class='note'>The model comparison matrix needs at least two agent pairings.</p>"
    cells = ["<div class='scroll'><table><tr><th>row agent vs column agent</th>" +
             "".join(f"<th class='n'>{_e(o)}</th>" for o in opponents) + "</tr>"]
    for agent in agents:
        cells.append(f"<tr><th>{_e(agent)}</th>")
        for opponent in opponents:
            a = pairs.get((agent, opponent))
            if not a or a.get("win_rate") is None:
                cells.append("<td class='n'>-</td>"); continue
            rate = a["win_rate"]
            # diverging fill around 50 %: blue above, orange below, neutral at the midpoint
            pole = "var(--s1)" if rate >= .5 else "var(--neg)"
            strength = int(min(1.0, abs(rate - .5) * 2) * 70)
            lo, hi = a["win_rate_wilson95"]
            cells.append(f"<td class='n' style='background:color-mix(in srgb, {pole} {strength}%, var(--neutral))' "
                         f"title='{_e(agent)} vs {_e(opponent)}: {a['wins']}/{a['natural']} natural wins, Wilson 95% "
                         f"{_fmt(lo, pct=True)} to {_fmt(hi, pct=True)}'>{_fmt(rate, pct=True)}<br>"
                         f"<span class='sub'>n={a['natural']}</span></td>")
        cells.append("</tr>")
    cells.append("</table></div><p class='note'>Cells: wins / natural matches of the row agent against the column agent. "
                 "Truncated and failed matches are excluded and listed per agent below. Blue above 50 %, orange below.</p>")
    return "".join(cells)


# ------------------------------------------------------------------------------------------ page

def experiment_section(exp: dict, open_: bool) -> str:
    m, s = exp["manifest"], exp["summary"]
    status = exp["status"]
    wall = exp["wall"]
    mps = exp["completed"] / wall if wall else None
    sps = exp["steps"] / wall if wall else None
    head = (f"<summary><h2>{_e(exp['name'])}<span class='badge {_e(status)}'>{STATUS_ICON.get(status, '?')} {_e(status)}</span></h2>"
            f"<div class='sub'>{exp['completed']} of {exp['scheduled']} scheduled matches recorded"
            f"{' (in progress: partial statistics)' if status == 'running' else ''} | engine {_e(m.get('engine_version'))} | "
            f"build {_e(m.get('build_id'))} | SDK {_e(m.get('sdk_version'))} | workers {_e(m.get('workers', 1))} | "
            f"started {_e(m.get('started_at', '?'))} | ruleset {_e(m.get('ruleset', 'legacy'))} | "
            f"observation {_e(m.get('observation_mode', 'state'))}{' | perturbed' if m.get('perturbation') else ''}</div></summary>")
    tiles = [("matches counted", s["matches"]), ("natural", s["categories"].get("natural", 0)),
             ("truncated", s["categories"].get("truncated", 0)), ("failed", s["categories"].get("failed", 0)),
             ("timing repeats excluded", s.get("timing_repeats_excluded", 0)),
             ("mean natural duration", _fmt(s["durations_seconds"]["natural"]["mean"], 1) + " s"),
             ("wall-clock", _fmt(wall, 1) + " s" if wall else "n/a"),
             ("matches / s", _fmt(mps, 2)), ("simulation steps / s", _fmt(sps, 0))]
    body = ["<div class='tiles'>" + "".join(f"<div class='tile'><div class='v'>{_e(v)}</div><div class='k'>{_e(k)}</div></div>"
                                            for k, v in tiles) + "</div>"]
    body.append("<h3>Agents</h3><div class='scroll'><table><tr><th>agent</th><th class='n'>W / D / L</th><th class='n'>natural</th>"
                "<th class='n'>truncated</th><th class='n'>failed</th><th class='n'>win rate (Wilson 95%)</th><th class='n'>damage dealt</th>"
                "<th class='n'>damage taken</th><th class='n'>strikes landed / thrown</th><th class='n'>accuracy</th>"
                "<th class='n'>knockdowns</th><th class='n'>final stamina</th><th class='n'>latency mean / max (ms)</th></tr>")
    for name, a in s["overall"].items():
        ci = a["win_rate_wilson95"]
        lat = a["latency_seconds"]
        body.append(f"<tr><td>{_e(name)}</td><td class='n'>{a['wins']} / {a['draws']} / {a['losses']}</td><td class='n'>{a['natural']}</td>"
                    f"<td class='n'>{a['truncated']}</td><td class='n'>{a['failed']}</td>"
                    f"<td class='n'>{_fmt(a['win_rate'], pct=True)}{'' if ci is None else f' [{_fmt(ci[0], pct=True)}, {_fmt(ci[1], pct=True)}]'}</td>"
                    f"<td class='n'>{_fmt(a.get('damage_dealt_mean'), 1)}</td><td class='n'>{_fmt(a.get('damage_taken_mean'), 1)}</td>"
                    f"<td class='n'>{_fmt(a.get('strikes_landed_mean'), 1)} / {_fmt(a.get('strikes_attempted_mean'), 1)}</td>"
                    f"<td class='n'>{_fmt(a.get('strike_accuracy'), pct=True)}</td><td class='n'>{_fmt(a.get('knockdowns_scored_mean'), 2)}</td>"
                    f"<td class='n'>{_fmt(a.get('final_stamina_mean'), 1)}</td>"
                    f"<td class='n'>{_fmt(lat['mean'] * 1000 if lat['mean'] is not None else None, 3)} / "
                    f"{_fmt(lat['max'] * 1000 if lat['max'] else None, 2)}</td></tr>")
    body.append("</table></div><p class='note'>Win rates use natural matches only; truncated and failed matches are "
                "counted separately and never as losses or draws. Combat columns are per-match means.</p>")
    body.append("<h3>Win rate by opponent</h3>" + interval_chart("Win rate by opponent", list(s["by_opponent"].items())))
    body.append("<h3>Win rate by fighter</h3>" + interval_chart("Win rate by fighter", list(s["by_fighter"].items())))
    body.append("<h3>Model comparison matrix</h3>" + matrix(s))
    pairs = s["side_swapped_pairs"]
    body.append("<h3>Side-swapped pairs</h3><table><tr><th>scope</th><th class='n'>complete natural pairs</th>"
                "<th class='n'>excluded groups</th><th class='n'>mean A-minus-B score</th><th class='n'>bootstrap 95%</th></tr>")
    for scope, p in [("all matchups", pairs)] + list(s["paired_by_matchup"].items()):
        b = p.get("bootstrap95")
        body.append(f"<tr><td>{_e(scope)}</td><td class='n'>{p['complete_natural_pairs']}</td><td class='n'>{p['excluded_groups']}</td>"
                    f"<td class='n'>{_fmt(p['mean'])}</td><td class='n'>{'n/a' if not b else f'[{_fmt(b[0])}, {_fmt(b[1])}]'}</td></tr>")
    body.append("</table>")
    body.append("<h3>Finish methods (natural matches)</h3>" + bar_chart("Finish methods", s["finish_methods"]))
    if s.get("grappling"): body.append(grappling_table(s["grappling"]))
    if exp["traces"]:
        body.append(f"<h3>Replay traces ({len(exp['traces'])})</h3><p class='note'>Watch one with "
                    f"<code>ufc-watch {_e(exp['name'])}/TRACE --game PATH_TO_GAME</code> or verify it with "
                    f"<code>ufc-eval replay</code>.</p><div class='scroll'><table><tr><th>trace</th></tr>" +
                    "".join(f"<tr><td><code>{_e(t)}</code></td></tr>" for t in exp["traces"][:200]) +
                    ("" if len(exp["traces"]) <= 200 else f"<tr><td>... {len(exp['traces']) - 200} more</td></tr>") + "</table></div>")
    if exp["partial_line"]:
        body.append("<p class='note'>The last line of matches.jsonl is being written and was skipped.</p>")
    return f"<details class='card' {'open' if open_ else ''}>{head}{''.join(body)}</details>"


def grappling_table(g: dict) -> str:
    """Advanced-ruleset metrics (metrics_v2): counts with their denominators; n/a for a zero denominator."""
    cols = [("takedowns landed / attempts", lambda x: f"{_fmt(x['takedowns']['landed'], 0)} / {_fmt(x['takedowns']['attempts'], 0)}"),
            ("takedown success", lambda x: _fmt(x["takedowns"]["success_rate"], pct=True)),
            ("takedown defence", lambda x: _fmt(x["takedowns"]["defense_rate"], pct=True)),
            ("clinch entries / attempts", lambda x: f"{_fmt(x['clinch']['entries'], 0)} / {_fmt(x['clinch']['attempts'], 0)}"),
            ("top / bottom s", lambda x: f"{_fmt(x['ground']['top_seconds'], 1)} / {_fmt(x['ground']['bottom_seconds'], 1)}"),
            ("advances / sweeps / escapes", lambda x: f"{_fmt(x['ground']['advances'], 0)} / {_fmt(x['ground']['sweeps'], 0)} / {_fmt(x['ground']['escapes'], 0)}"),
            ("ground strikes landed / thrown", lambda x: f"{_fmt(x['ground_strikes']['landed'], 0)} / {_fmt(x['ground_strikes']['attempted'], 0)}"),
            ("submissions finished / attempted", lambda x: f"{_fmt(x['submissions']['finishes'], 0)} / {_fmt(x['submissions']['attempts'], 0)}"),
            ("submission escapes", lambda x: f"{_fmt(x['submissions']['escaped_opponent_attempts'], 0)} of {_fmt(x['submissions']['opponent_attempts'], 0)}")]
    head = "".join(f"<th class='n'>{_e(c)}</th>" for c, _ in cols)
    rows = "".join(f"<tr><td>{_e(name)}</td>" + "".join(f"<td class='n'>{_e(f(x))}</td>" for _, f in cols) + "</tr>" for name, x in g.items())
    top = {}
    for name, x in g.items():
        for p, v in x["ground"]["top_seconds_by_position"].items(): top[f"{name} / {p}"] = round(v)
    return (f"<h3>Grappling (advanced ruleset, totals over {_e(sum(x['matches'] for x in g.values()) // 2)} matches)</h3>"
            f"<div class='scroll'><table><tr><th>agent</th>{head}</tr>{rows}</table></div>"
            + bar_chart("Seconds on top by ground position", top) +
            "<p class='note'>Rates show n/a when their denominator is zero. Positional time is not damage or submission threat.</p>")


def league_section(path: Path, data: dict) -> str:
    names = data.get("participants", [])
    out = [f"<details class='card' open><summary><h2>League: {_e(path.parent.name)}</h2><div class='sub'>{_e(data.get('format'))} | "
           f"ruleset {_e(data.get('ruleset'))} | seeds {_e(data.get('seeds'))} | natural bouts {_e(data.get('natural_bouts'))}</div></summary>"]
    if data.get("standings"):
        out.append("<table><tr><th>participant</th><th class='n'>W / D / L</th><th class='n'>truncated</th><th class='n'>failed</th>"
                   "<th class='n'>points</th><th class='n'>Elo</th></tr>")
        for n in data.get("ranking") or names:
            t = data["standings"][n]
            out.append(f"<tr><td>{_e(n)}</td><td class='n'>{t['W']} / {t['D']} / {t['L']}</td><td class='n'>{t['truncated']}</td>"
                       f"<td class='n'>{t['failed']}</td><td class='n'>{_fmt(t['points'], 1)}</td>"
                       f"<td class='n'>{_fmt(data['elo']['ratings'][n], 0)}</td></tr>")
        out.append("</table>")
        h = data.get("head_to_head", {})
        cells = "".join(f"<th>{_e(n)}</th>" for n in names)
        grid = []
        for a in names:
            row = [f"<td>{_e(a)}</td>"]
            for b in names:
                c = h.get(a, {}).get(b)
                if a == b or not c: row.append("<td class='n'>-</td>"); continue
                wr = c["win_rate"]
                shade = "" if wr is None else f" style='background:rgba(210,10,10,{0.15 + 0.6 * wr:.2f})'"
                row.append(f"<td class='n'{shade}>{_fmt(wr, pct=True)}<br><small>{c['W']}-{c['D']}-{c['L']} / n={c['natural']}</small></td>")
            grid.append("<tr>" + "".join(row) + "</tr>")
        out.append(f"<h3>Head to head (row vs column, natural bouts)</h3><div class='scroll'><table><tr><th></th>{cells}</tr>{''.join(grid)}</table></div>")
        if data.get("cycles"): out.append(f"<p class='note'>Cycle candidates: {_e(data['cycles'])} (not evidence of non-transitivity on small samples).</p>")
    if data.get("bracket"):
        out.append("<h3>Bracket</h3>" + "".join(f"<p>{_e(t['pair'])}: {_e(t['wins'])} -> {_e(t['winner'] or 'unresolved')}</p>"
                                               for rnd in data["bracket"] for t in rnd))
        out.append(f"<p>Champion: {_e(data.get('champion') or 'none (bracket incomplete)')}</p>")
    out.append("<p class='note'>Elo: initial 1000, K 24, schedule order; truncated and failed bouts excluded. Elo is not a complete "
               "measure of strategic strength.</p></details>")
    return "".join(out)


def benchmark_section(path: Path, data: dict) -> str:
    out = [f"<details class='card' open><summary><h2>Benchmark: {_e(data.get('protocol', {}).get('name', path.parent.name))}</h2>"
           f"<div class='sub'>{_e(data.get('label'))} | {_e(data.get('metrics_version'))}</div></summary>"
           "<table><tr><th>condition</th><th>kind</th><th>partition</th><th>categories</th><th>W / D / L by agent</th><th class='n'>matches / s</th></tr>"]
    for name, c in data.get("conditions", {}).items():
        wdl = "; ".join(f"{a}: {v['wins']}/{v['draws']}/{v['losses']}" for a, v in c["overall"].items())
        out.append(f"<tr><td>{_e(name)}</td><td>{_e(c['kind'])}</td><td>{_e(c.get('partition') or '')}</td><td>{_e(c['categories'])}</td>"
                   f"<td>{_e(wdl)}</td><td class='n'>{_fmt(c['efficiency']['matches_per_second'], 2)}</td></tr>")
    out.append("</table>")
    comps = data.get("comparisons", {})
    if comps:
        out.append("<h3>Comparisons</h3><table><tr><th>condition</th><th>kind</th><th class='n'>clean</th><th class='n'>perturbed</th>"
                   "<th class='n'>change</th><th class='n'>paired 95%</th><th>adaptation (pre / post damage diff per min)</th></tr>")
        for name, c in comps.items():
            p = c.get("paired") or {}
            sw, ct = c.get("switching") or {}, c.get("control") or {}
            adapt = "" if c["kind"] != "adaptation" else (f"switch {_fmt(sw.get('pre_mean'), 1)} / {_fmt(sw.get('post_mean'), 1)} (n={sw.get('used')}); "
                                                         f"control {_fmt(ct.get('pre_mean'), 1)} / {_fmt(ct.get('post_mean'), 1)} (n={ct.get('used')})")
            out.append(f"<tr><td>{_e(name)}</td><td>{_e(c['kind'])}</td><td class='n'>{_fmt(c.get('clean_score'))}</td>"
                       f"<td class='n'>{_fmt(c.get('perturbed_score'))}</td><td class='n'>{_fmt(c.get('absolute_change'))}</td>"
                       f"<td class='n'>{_e(p.get('ci95'))}</td><td>{_e(adapt)}</td></tr>")
        out.append("</table>")
    out.append("<p class='note'>Smoke protocols are infrastructure checks, not research comparisons. A non-significant difference is "
               "not evidence of equivalence.</p></details>")
    return "".join(out)


def find_reports(roots: list[Path]) -> list[str]:
    sections = []
    for root in roots:
        root = Path(root)
        for name, fn in (("league.json", league_section), ("benchmark.json", benchmark_section)):
            for p in sorted([root / name] if (root / name).is_file() else root.rglob(name)):
                try: sections.append(fn(p, json.loads(p.read_text(encoding="utf-8"))))
                except (OSError, ValueError, KeyError, TypeError): sections.append(f"<div class='card'>Could not read {_e(p.name)}.</div>")
    return sections


def render(experiments: list[dict], *, refresh: int | None = None, reports: list[str] | None = None) -> str:
    rows = "".join(
        f"<tr><td>{_e(e['name'])}</td><td><span class='{_e(e['status'])}'>{STATUS_ICON.get(e['status'], '?')} {_e(e['status'])}</span></td>"
        f"<td class='n'>{e['completed']} / {e['scheduled']}</td><td class='n'>{e['summary']['categories'].get('failed', 0)}</td>"
        f"<td class='n'>{e['summary']['categories'].get('truncated', 0)}</td><td class='n'>{_e(e['manifest'].get('workers', 1))}</td>"
        f"<td>{_e(', '.join(e['manifest'].get('agents', {}).keys()))}</td></tr>" for e in experiments)
    meta = f"<meta http-equiv='refresh' content='{refresh}'>" if refresh else ""
    sections = "".join(reports or []) + "".join(experiment_section(e, i == 0) for i, e in enumerate(experiments))
    if not experiments and not reports:
        sections = "<div class='card'>No evaluation run directories (with manifest.json) were found.</div>"
    return (f"<!doctype html><html lang='en'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
            f"{meta}<title>UFC-Game experiments</title><style>{CSS}</style></head><body><main>"
            f"<h1>Experiments</h1><div class='sub'>ufc_env {SDK_VERSION} | generated {datetime.now(timezone.utc).isoformat(timespec='seconds')} "
            f"| local file, no network access | unofficial, non-commercial research project</div>"
            f"<div class='card'><div class='scroll'><table><tr><th>experiment</th><th>status</th><th class='n'>recorded / scheduled</th>"
            f"<th class='n'>failed</th><th class='n'>truncated</th><th class='n'>workers</th><th>agents</th></tr>{rows}</table></div></div>"
            f"{sections}</main></body></html>")


def build_report(roots: list[str | Path], out: str | Path) -> Path:
    out = Path(out)
    paths = [Path(r) for r in roots]
    out.write_text(render(find_experiments(paths), reports=find_reports(paths)), encoding="utf-8")
    return out


def serve(roots: list[str | Path], port: int = 8050, *, refresh: int = 5) -> http.server.ThreadingHTTPServer:
    paths = [Path(r) for r in roots]

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path not in ("/", "/index.html"):
                self.send_error(404); return
            body = render(find_experiments(paths), refresh=refresh, reports=find_reports(paths)).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers(); self.wfile.write(body)

        def log_message(self, *args):  # quiet
            pass
    return http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)


def main(argv=None) -> int:
    p = argparse.ArgumentParser(prog="ufc-dashboard", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("runs", nargs="+", help="run directories or folders that contain them")
    p.add_argument("--out", help="write a self-contained HTML report to this file")
    p.add_argument("--serve", action="store_true", help="serve a live-updating page on 127.0.0.1")
    p.add_argument("--port", type=int, default=8050)
    a = p.parse_args(argv)
    if not a.out and not a.serve: p.error("use --out FILE and/or --serve")
    if a.out: print(f"wrote {build_report(a.runs, a.out)}")
    if a.serve:
        httpd = serve(a.runs, a.port)
        print(f"ufc-dashboard: http://127.0.0.1:{httpd.server_address[1]}/ (Ctrl+C to stop)", flush=True)
        try: httpd.serve_forever()
        except KeyboardInterrupt: pass
        finally: httpd.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
