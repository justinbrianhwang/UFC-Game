# Experiment dashboard

`ufc-dashboard` shows the results of `ufc-eval` runs. It works without a network: the page is one
self-contained HTML file (inline CSS and SVG, no scripts, no external fonts or CDNs), and the optional
server binds to 127.0.0.1 only.

```bash
ufc-dashboard runs/ --out report.html          # write a report you can open or share as a file
ufc-dashboard runs/ --serve --port 8050        # http://127.0.0.1:8050/, refreshes every 5 s
```

`runs/` may be one run directory or a folder containing many (every directory with a `manifest.json`
is an experiment). Sharing copies made by `ufc-eval export` can be shown too.

## What it shows

Per experiment:

- status (complete / running / failed / interrupted, with an icon and a label), recorded vs scheduled
  matches, workers, engine/build/SDK versions, start time;
- tiles: matches counted, natural / truncated / failed, timing repeats excluded, mean natural fight
  duration, wall-clock time, matches per second and simulation steps per second;
- per agent: W / D / L, win rate with Wilson 95 % interval, damage dealt and received, strikes landed and
  thrown, accuracy, knockdowns, final stamina, inference latency (mean / max);
- win rate by opponent and by fighter (dot = win rate, line = Wilson interval, hover for counts);
- a model comparison matrix (row agent's win rate against each column agent) when the run has at least
  two pairings;
- side-swapped pair statistics (mean score difference and bootstrap interval), overall and per matchup;
- finish methods (KO, TKO, submission, decision, draw) as a bar chart;
- the recorded replay traces, with the commands to watch or verify them.

## Where the numbers come from

All statistics come from `ufc_env.evaluation.compute_summary`, the same function that writes
`summary.json`; there is no second statistics implementation. For a run that is still in progress the
dashboard reads `matches.jsonl` and summarises it in memory (a half-written last line is skipped); it
never writes into a run directory. Running experiments are labelled as such and their numbers are
partial.

Win rates use natural matches only. Truncated and failed matches are listed separately and are never
counted as losses or draws. Combat columns are per-match means over natural and truncated matches.

## Limitations

- Charts are static SVG with hover titles; there are no filters.
- The served page regenerates from disk on every request; very large runs (hundreds of thousands of
  rows) make each refresh correspondingly slower. Use `--out` for those.
- Paths shown are relative to the folder you pass; use `ufc-eval export` before sharing reports of runs
  whose configurations contain private paths.
