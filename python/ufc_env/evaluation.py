"""Reproducible headless evaluations with durable per-match rows and uncertainty reports."""
from __future__ import annotations
import argparse
import copy
from collections import Counter, defaultdict
import csv
from datetime import datetime, timezone
import hashlib
import importlib.metadata
import json
import math
import os
import time
from pathlib import Path
import platform
import subprocess
import sys
import tomllib
from typing import Any
import numpy as np
from . import _core
from .agents import load_agent
from .core import MatchSession
from .metrics import METRICS_VERSION, grappling_metrics
from .rewards import RewardConfig, reward_from_dict
from .schema import SDK_VERSION, OBSERVATION_SCHEMA_VERSION, ACTION_SCHEMA_VERSION, CONTROL_DT, ROSTER, RULESETS, schema_for_ruleset


def observation_settings(config: dict):
    """(observation_mode, VisualConfig or None, PerturbationConfig or None) of a configuration."""
    from .perturb import PerturbationConfig
    from .visual import VisualConfig
    mode = config.get('observation_mode', 'state')
    visual = config.get('visual'); perturbation = config.get('perturbation')
    if visual is not None and not isinstance(visual, dict): raise ValueError('visual must be a table')
    if perturbation is not None and not isinstance(perturbation, dict): raise ValueError('perturbation must be a table')
    if visual is not None and 'assets_dir' in visual: raise ValueError('set assets with UFC_ASSETS_DIR, not in the configuration')
    v = VisualConfig(**visual) if visual is not None else (VisualConfig() if mode in ('rgb', 'multimodal') else None)
    p = PerturbationConfig(**perturbation) if perturbation is not None else None
    if p is not None and p.clean: p = None
    return mode, v, p


def _observation_manifest(config: dict) -> dict:
    mode, visual, perturbation = observation_settings(config)
    out = {'observation_mode': 'ego_structured_float32' if mode == 'state' else mode}
    if visual is not None:
        from .visual import find_assets
        out['visual'] = visual.spec()
        out['visual']['assets'] = 'game assets (sprites, arena image)' if find_assets(None) else 'procedural fallback art'
    if perturbation is not None: out['perturbation'] = perturbation.to_dict()
    return out


def config_ruleset(config: dict) -> str:
    """The configuration's ruleset: "legacy" (default, the v2.3.0 rules) or "advanced"."""
    ruleset = config.get('ruleset', 'legacy')
    if ruleset not in RULESETS: raise ValueError("ruleset must be 'legacy' or 'advanced'")
    return ruleset

SEED_CONVENTION = "root uint64 -> SplitMix64 increment/finalizer low32; zero output -> 0x6d2b79f5; SeedSequence(root).spawn(3): environment, agent A, agent B; agent streams follow identities across sides"


def _json(value: Any) -> str:
    return json.dumps(value, ensure_ascii=True, allow_nan=False, sort_keys=True)


def _write_json(path: Path, value: Any) -> None:
    temporary = path.with_suffix(path.suffix+'.tmp')
    with temporary.open('w', encoding='utf-8', newline='\n') as f:
        f.write(json.dumps(value, indent=2, ensure_ascii=True, allow_nan=False)); f.write('\n'); f.flush(); os.fsync(f.fileno())
    _replace_with_retry(temporary, path)


def _replace_with_retry(source: Path, target: Path, attempts: int = 20) -> None:
    """Atomic rename; on Windows a scanner or indexer can hold the target for a moment, so retry
    briefly before giving up (the temporary file keeps the complete data either way)."""
    for attempt in range(attempts):
        try:
            os.replace(source, target)
            return
        except PermissionError:
            if attempt == attempts - 1:
                raise
            time.sleep(0.05 * (attempt + 1))


def _version(name: str) -> str | None:
    try: return importlib.metadata.version(name)
    except importlib.metadata.PackageNotFoundError: return None


def _git_commit() -> str | None:
    try:
        return subprocess.check_output(['git','rev-parse','HEAD'], stderr=subprocess.DEVNULL,
                                       cwd=Path(__file__).resolve().parent, text=True, timeout=5).strip()
    except (OSError, subprocess.SubprocessError): return None


def _fighter_list(value: Any) -> list[int]:
    if value == 'all': return list(range(len(ROSTER)))
    if not isinstance(value, list) or not value: raise ValueError("Fighter selection must be a nonempty list or 'all'")
    result=[]
    for item in value:
        if isinstance(item, str):
            matches=[i for i,p in enumerate(ROSTER) if p['id']==item]
            if not matches:
                # custom fighters stay ids (their roster index is local to each process)
                if item not in [p['id'] for p in _core.roster()]: raise ValueError(f"Unknown fighter {item}")
                result.append(item); continue
            item=matches[0]
        if isinstance(item, bool) or not isinstance(item, int) or not 0 <= item < len(ROSTER):
            raise ValueError(f"Invalid fighter {item}")
        result.append(item)
    return result


DUPLICATE_POLICIES = ('drop', 'error', 'keep_for_timing')


_FILE_KEYS = ('checkpoint', 'manifest')
_file_hash_cache: dict[tuple[str, int, int], str] = {}


def file_sha256(path: str | Path) -> str:
    """SHA-256 of a file, cached per (resolved path, size, mtime) for repeated identity computations."""
    resolved = Path(path).resolve(); stat = resolved.stat()
    key = (str(resolved), stat.st_size, stat.st_mtime_ns)
    if key not in _file_hash_cache:
        with resolved.open('rb') as f: _file_hash_cache[key] = hashlib.file_digest(f, 'sha256').hexdigest()
    return _file_hash_cache[key]


def policy_identity(spec: dict, file_hashes: dict[str, str] | None = None) -> dict:
    """The agent spec with local file references replaced by their content hash.

    A checkpoint (or explicit manifest) is identified by its SHA-256, not by where it is stored, so
    moving a run, the repository or the model file does not change the gameplay identity. Hashes are
    taken from ``file_hashes`` (path -> sha256, e.g. from a run manifest) or computed from the file.
    A reference to a file that does not exist keeps its path string (marked ``unresolved_path``).
    Specs without file references are returned unchanged, so their identities equal those of 2.2.1.
    """
    if not any(key in container for container in (spec, spec.get('kwargs', {}) or {}) for key in _FILE_KEYS):
        return spec
    result = copy.deepcopy(spec)
    for container in (result, result.get('kwargs') or {}):
        for key in _FILE_KEYS:
            if key in container:
                path = str(container[key])
                if file_hashes and path in file_hashes and file_hashes[path]:
                    container[key] = {'sha256': file_hashes[path]}
                elif Path(path).is_file():
                    container[key] = {'sha256': file_sha256(path)}
                else:
                    container[key] = {'unresolved_path': path}
    return result


def gameplay_identity(config: dict, job: dict, *, file_hashes: dict[str, str] | None = None) -> str:
    """Canonical identity of the gameplay a scheduled match produces.

    Two jobs with the same identity replay the same simulation: per physical side the effective
    policy configuration (the agent spec, not its table name, with checkpoint files identified by
    content hash), the assigned fighter and the policy seed, plus the environment root seed and the
    match settings. Loop indices, pair ids, match ids and output directories are deliberately not
    part of it.
    """
    sides = {}
    for label in ('a', 'b'):
        sides[job[f'{label}_side']] = {'policy': policy_identity(config['agents'][job[f'agent_{label}']], file_hashes),
                                       'fighter': job[f'fighter_{label}'],
                                       'policy_seed': job[f'policy_seed_{label}']}
    ruleset = config_ruleset(config)
    identity = {'side0': sides[0], 'side1': sides[1], 'root_seed': job['root_seed'],
                'rounds': config.get('rounds', 3), 'max_steps': config.get('max_steps', 20000),
                'reward': reward_from_dict(config.get('reward'), ruleset).to_dict()}
    # Only advanced configurations carry the key, so every Legacy identity is unchanged.
    if ruleset != 'legacy': identity['ruleset'] = f"{ruleset}-{_core.ADVANCED_RULESET_VERSION}"
    # What the policies observe changes what they do: part of the identity when not the default.
    mode, visual, perturbation = observation_settings(config)
    if mode != 'state': identity['observation_mode'] = mode
    if visual is not None: identity['visual'] = visual.to_dict()
    if perturbation is not None: identity['perturbation'] = perturbation.to_dict()
    if config.get('custom_fighters'):            # custom fighters by content, never by path or local index
        from .fighters import ensure_registered
        identity['custom_fighters'] = ensure_registered(config['custom_fighters'])
    return hashlib.sha256(_json(identity).encode('utf-8')).hexdigest()


def schedule_with_report(config: dict) -> tuple[list[dict], list[dict]]:
    """Expand the configuration into jobs and report accidental duplicate gameplay.

    Overlapping fighter lists combined with fighter_swap (or repeated matchups) can describe the
    same gameplay twice. ``duplicates`` in the config decides what happens: "drop" (default) keeps
    the first occurrence only, "error" rejects the configuration, "keep_for_timing" runs the repeat
    but marks it with ``duplicate_of`` so summaries never count it as additional gameplay evidence.
    """
    if not isinstance(config.get('agents'), dict) or not config['agents']: raise ValueError('agents table required')
    rounds=config.get('rounds',3); cap=config.get('max_steps',20000)
    if isinstance(rounds,bool) or not isinstance(rounds,int) or not 1<=rounds<=5: raise ValueError('rounds must be 1..5')
    if isinstance(cap,bool) or not isinstance(cap,int) or cap<=0: raise ValueError('max_steps must be positive')
    reward_from_dict(config.get('reward'), config_ruleset(config))
    observation_settings(config)
    if config.get('custom_fighters'):
        from .fighters import ensure_registered
        ensure_registered(config['custom_fighters'])
    seeds=config.get('seeds',[0])
    if not isinstance(seeds,list) or not seeds or any(isinstance(s,bool) or not isinstance(s,int) or not 0<=s<2**64 for s in seeds):
        raise ValueError('seeds must be a nonempty uint64 list')
    if not isinstance(config.get('matchups'),list) or not config['matchups']: raise ValueError('matchups array required')
    policy_mode=config.get('duplicates','drop')
    if policy_mode not in DUPLICATE_POLICIES:
        raise ValueError(f"duplicates must be one of {', '.join(DUPLICATE_POLICIES)}")
    jobs=[]; duplicates=[]; seen={}
    for mi, match in enumerate(config['matchups']):
        a,b=match['agent_a'],match['agent_b']
        if a not in config['agents'] or b not in config['agents']: raise ValueError('Unknown matchup agent')
        for fa in _fighter_list(match.get('fighters_a',match.get('fighters','all'))):
            for fb in _fighter_list(match.get('fighters_b',match.get('fighters','all'))):
                for si,seed in enumerate(seeds):
                    children=np.random.SeedSequence(seed).spawn(3)
                    policy=[int(s.generate_state(1,dtype=np.uint64)[0]) for s in children[1:]]
                    for fs in range(2 if match.get('fighter_swap',config.get('fighter_swap',False)) and fa!=fb else 1):
                        assigned=(fb,fa) if fs else (fa,fb)
                        # pair ids name the fighter assignment actually played, so equal assignments reached
                        # through different loops (and then dropped as duplicates) cannot split a pair
                        pair_id=f'p{mi}-a{assigned[0]}-b{assigned[1]}-s{si}'
                        for swapped in range(2 if match.get('side_swap',config.get('side_swap',True)) else 1):
                            job={'id':None,'pair_id':pair_id, 'agent_a':a,'agent_b':b,
                                 'fighter_a':assigned[0],'fighter_b':assigned[1], 'a_side':swapped,'b_side':1-swapped,
                                 'fighter_swapped':bool(fs),'root_seed':seed,'native_seed':_core.native_seed_for(seed),
                                 'policy_seed_a':policy[0],'policy_seed_b':policy[1],
                                 'environment_stream_seed':int(children[0].generate_state(1,dtype=np.uint64)[0])}
                            identity=gameplay_identity(config, job); job['gameplay_id']=identity
                            if policy_mode=='keep_for_timing': job['duplicate_of']=None   # same CSV columns on every row
                            if identity in seen:
                                first=seen[identity]
                                if policy_mode=='error':
                                    raise ValueError(
                                        f"Matchup {mi} ({a} vs {b}, fighters {assigned[0]}/{assigned[1]}, seed {seed}, "
                                        f"agent A on side {swapped}) repeats the gameplay of {first['id']} "
                                        f"(pair {first['pair_id']}). Overlapping fighter lists already contain both "
                                        "fighter assignments; set fighter_swap = false or remove the repeated matchup.")
                                duplicates.append({'matchup':mi,'pair_id':pair_id,'agent_a':a,'agent_b':b,
                                                   'fighter_a':assigned[0],'fighter_b':assigned[1],'a_side':swapped,
                                                   'root_seed':seed,'fighter_swapped':bool(fs),'duplicate_of':first['id'],
                                                   'gameplay_id':identity})
                                if policy_mode=='drop': continue
                                job['duplicate_of']=first['id']
                            job['id']=f'm{len(jobs):06d}'
                            jobs.append(job)
                            seen.setdefault(identity, job)
    resolve_trace_selection(config, jobs)       # validate selectors before anything runs
    return jobs, duplicates


GAMEPLAY_SELECTOR = 'gameplay:'
MIN_SELECTOR_PREFIX = 8


def resolve_trace_selection(config: dict, jobs: list[dict]) -> set[str]:
    """Match ids whose trace is recorded, from ``record_traces``.

    ``"none"`` / ``"all"`` / a list of selectors. A selector is either a current match id
    (``m000012``; numbering depends on the schedule, see ``ufc-eval plan``) or a stable
    ``gameplay:<hex>`` selector: the gameplay id (or a unique prefix of at least 8 hex digits) printed
    by ``ufc-eval plan``. Gameplay selectors do not change when matchups are reordered or duplicates are
    removed. Unknown, ambiguous or malformed selectors are errors.
    """
    traces = config.get('record_traces', 'none')
    if traces == 'none': return set()
    if traces == 'all': return {j['id'] for j in jobs}
    if not isinstance(traces, list) or not all(isinstance(x, str) for x in traces):
        raise ValueError('record_traces must be "none", "all", or a list of match ids / gameplay:<id> selectors')
    ids = {j['id'] for j in jobs}; selected = set(); problems = []
    for selector in traces:
        if selector.startswith(GAMEPLAY_SELECTOR):
            prefix = selector[len(GAMEPLAY_SELECTOR):].lower()
            if len(prefix) < MIN_SELECTOR_PREFIX or any(c not in '0123456789abcdef' for c in prefix):
                problems.append(f'{selector!r}: use gameplay:<at least {MIN_SELECTOR_PREFIX} hex digits>'); continue
            hits = {j['gameplay_id'] for j in jobs if j['gameplay_id'].startswith(prefix)}
            if not hits: problems.append(f'{selector!r}: no scheduled match has this gameplay id')
            elif len(hits) > 1: problems.append(f'{selector!r}: ambiguous, matches {len(hits)} gameplay ids')
            else:
                gid = hits.pop()
                # a repeat kept for timing shares the gameplay id; record the first (statistical) row
                selected.add(next(j['id'] for j in jobs if j['gameplay_id'] == gid and not j.get('duplicate_of')))
        elif selector in ids: selected.add(selector)
        else: problems.append(f'{selector!r}: unknown match id (current ids are m000000..m{len(jobs)-1:06d}; '
                              'prefer gameplay:<id> selectors from "ufc-eval plan")')
    if problems: raise ValueError('Invalid record_traces selector(s): ' + '; '.join(problems))
    return selected


def schedule(config: dict) -> list[dict]:
    """Jobs for a configuration (accidental duplicate gameplay handled as described above)."""
    return schedule_with_report(config)[0]


def latency(values: list[float]) -> dict:
    return {'count':len(values),'mean':float(np.mean(values)) if values else None,
            'p95':float(np.percentile(values,95)) if values else None,'max':max(values) if values else None}


def play_match(config: dict, job: dict, out: Path, record_trace: bool | None = None) -> dict:
    row=dict(job); row.update(category='failed',outcome_a=None,outcome_b=None,method=None,round=None,
                              simulated_seconds=0.,steps=0,stats_a={},stats_b={},latency_a=latency([]),latency_b=latency([]),
                              return_a=0.,return_b=0.,error='',trace=None,final_a=None,final_b=None)
    agents=[]; session=None
    try:
        agents=[load_agent(config['agents'][job['agent_a']])]
        agents.append(load_agent(config['agents'][job['agent_b']]))
        side_agents=[None,None]; fighters=[0,0]; policy=[0,0]
        if config.get('custom_fighters'):
            from .fighters import ensure_registered, index_of
            ensure_registered(config['custom_fighters'])
        for label,i in (('a',0),('b',1)):
            side=job[f'{label}_side']; side_agents[side]=agents[i]; fighters[side]=job[f'fighter_{label}']; policy[side]=job[f'policy_seed_{label}']
            if isinstance(fighters[side],str):
                from .fighters import index_of
                fighters[side]=index_of(fighters[side])
        ruleset=config_ruleset(config)
        mode,visual,perturbation=observation_settings(config)
        session=MatchSession(*fighters,rounds=config.get('rounds',3),agents=tuple(side_agents),
                             max_steps=config.get('max_steps',20000),
                             reward_config=reward_from_dict(config.get('reward'),ruleset),ruleset=ruleset,
                             observation_mode=mode,visual_config=visual,perturbation=perturbation)
        session.reset(job['root_seed'],policy_seeds=tuple(policy))
        if record_trace is None:            # direct calls; run_evaluation passes the resolved selection
            traces=config.get('record_traces','none')
            record_trace=traces=='all' or isinstance(traces,list) and any(
                t==job['id'] or t.startswith(GAMEPLAY_SELECTOR) and len(t)>len(GAMEPLAY_SELECTOR)
                and job['gameplay_id'].startswith(t[len(GAMEPLAY_SELECTOR):].lower()) for t in traces)
        if record_trace:
            session.native.start_recording(job['id'],_json({'job':job,'seeds':session.seeds,'agents':config['agents']}))
            row['trace']=f"traces/{job['id']}.ufctrace"
        while session.category=='running': session.step()
        row['category']=session.category
    except Exception as exc:
        row['category']='failed'; row['error']=f'{type(exc).__name__}: {exc}'
    finally:
        if session is not None and hasattr(session,'raw'):
            row['steps']=session.steps; row['simulated_seconds']=session.native.fight_seconds; row['round']=session.raw.round
            if row['category']=='natural':
                method={0:'NONE',1:'KO',2:'TKO',3:'SUB',4:'DECISION',5:'DRAW'}[int(session.raw.method)]
                row['method']=method
                for label in ('a','b'):
                    row[f'outcome_{label}']='D' if session.raw.winner==-1 else 'W' if session.raw.winner==job[f'{label}_side'] else 'L'
            if session.ruleset!='legacy': row['ruleset']=session.ruleset
            for label in ('a','b'):
                side=job[f'{label}_side']; row[f'stats_{label}']=session.native.stats(side)
                if session.ruleset!='legacy': row[f'grappling_{label}']=session.native.grappling(side)
                fighter=session.raw.fighters[side]
                row[f'final_{label}']={'health':float(fighter.health),'stamina':float(fighter.stamina)}
                row[f'latency_{label}']=latency(session.latencies[side]); row[f'return_{label}']=session.returns[side]
            if row['trace']:
                try: session.native.save_trace(str(out/row['trace']))
                except Exception as exc:
                    row.update(category='failed',outcome_a=None,outcome_b=None,error=f'Trace save: {exc}')
        for agent in agents:
            try: agent.close()
            except Exception as exc:
                row.update(category='failed',outcome_a=None,outcome_b=None,error=f'Agent close: {exc}')
    return row


def wilson(wins: int, total: int) -> list[float] | None:
    if total==0: return None
    z=1.959963984540054; p=wins/total; denom=1+z*z/total
    centre=(p+z*z/(2*total))/denom
    delta=z*math.sqrt(p*(1-p)/total+z*z/(4*total*total))/denom
    return [max(0.,centre-delta),min(1.,centre+delta)]


def _aggregate(entries: list[tuple[dict,str]]) -> dict:
    outcomes=Counter(r[f'outcome_{label}'] for r,label in entries if r['category']=='natural')
    natural=sum(outcomes.values()); lat=[r[f'latency_{label}'] for r,label in entries]
    samples=sum(x['count'] for x in lat)
    return {'matches':len(entries),'natural':natural,'wins':outcomes['W'],'draws':outcomes['D'],'losses':outcomes['L'],
            'truncated':sum(r['category']=='truncated' for r,_ in entries),'failed':sum(r['category']=='failed' for r,_ in entries),
            'win_rate':outcomes['W']/natural if natural else None, 'win_rate_wilson95':wilson(outcomes['W'],natural),
            'mean_return':float(np.mean([r[f'return_{l}'] for r,l in entries])) if entries else None,
            **_combat_means(entries),
            'latency_seconds':{'samples':samples,'mean':sum((x['mean'] or 0)*x['count'] for x in lat)/samples if samples else None,
                               'p95_of_match_p95':float(np.percentile([x['p95'] for x in lat if x['count']],95)) if samples else None,
                               'max':max((x['max'] or 0 for x in lat),default=0)}}


def _combat_means(entries: list[tuple[dict,str]]) -> dict:
    """Per-agent combat averages over natural and truncated matches (failed matches have no state)."""
    played=[(r,l) for r,l in entries if r['category'] in ('natural','truncated') and r.get(f'stats_{l}')]
    def mean(values): return float(np.mean(values)) if values else None
    landed=sum(r[f'stats_{l}'].get('landed',0) for r,l in played); attempts=sum(r[f'stats_{l}'].get('attempts',0) for r,l in played)
    finals=[r[f'final_{l}'] for r,l in played if r.get(f'final_{l}')]
    return {'combat_matches':len(played),
            'damage_dealt_mean':mean([r[f'stats_{l}']['damage_dealt'] for r,l in played]),
            'damage_taken_mean':mean([r[f'stats_{l}']['damage_taken'] for r,l in played]),
            'strikes_landed_mean':mean([r[f'stats_{l}'].get('landed',0) for r,l in played]),
            'strikes_attempted_mean':mean([r[f'stats_{l}'].get('attempts',0) for r,l in played]),
            'strike_accuracy':landed/attempts if attempts else None,
            'knockdowns_scored_mean':mean([r[f'stats_{l}'].get('knockdowns',0) for r,l in played]),
            'final_stamina_mean':mean([f['stamina'] for f in finals]),
            'final_health_mean':mean([f['health'] for f in finals])}


def _paired(rows: list[dict]) -> dict:
    groups=defaultdict(list)
    for r in rows: groups[r['pair_id']].append(r)
    scores=[]
    for pair in groups.values():
        if len(pair)!=2 or {r['a_side'] for r in pair}!={0,1} or any(r['category']!='natural' for r in pair): continue
        scores.append(float(np.mean([{'W':1.,'D':0.,'L':-1.}[r['outcome_a']] for r in pair])))
    result={'complete_natural_pairs':len(scores),'excluded_groups':len(groups)-len(scores),'bootstrap_resamples':2000,
            'bootstrap_seed':2022001,'score':'mean A-minus-B (win=1, draw=0, loss=-1), averaged within side-swapped pairs',
            'mean':None,'bootstrap95':None}
    if scores:
        rng=np.random.default_rng(2022001); arr=np.asarray(scores)
        # Chunked resampling avoids a resamples-by-all-pairs allocation for large runs.
        means=[float(np.mean(rng.choice(arr,size=len(arr),replace=True))) for _ in range(2000)]
        result.update(mean=float(arr.mean()),bootstrap95=list(map(float,np.percentile(means,[2.5,97.5]))))
    return result


def read_rows(out: str | Path) -> tuple[list[dict], bool]:
    """Rows of matches.jsonl; a partially written final line (a run in progress) is ignored."""
    rows=[]; ignored_tail=False
    path=Path(out)/'matches.jsonl'
    if path.exists():
        with path.open(encoding='utf-8') as f:
            lines=f.readlines()
        for i,line in enumerate(lines):
            try: rows.append(json.loads(line))
            except json.JSONDecodeError:
                if i!=len(lines)-1: raise
                ignored_tail=True
    return rows, ignored_tail


def summarize(out: str | Path) -> dict:
    """Compute the summary of a run directory and write summary.json / summary.md into it."""
    out=Path(out); rows,ignored_tail=read_rows(out)
    summary=compute_summary(rows,ignored_tail=ignored_tail)
    _write_json(out/'summary.json',summary)
    (out/'summary.md').write_text(summary_markdown(summary),encoding='utf-8')
    return summary


def compute_summary(rows: list[dict], *, ignored_tail: bool = False) -> dict:
    """The statistics of a list of match rows (pure: reads nothing, writes nothing)."""
    # rows that repeat an already scheduled gameplay configuration (duplicates = "keep_for_timing")
    # only contribute latency samples, never outcome evidence
    repeats=[r for r in rows if r.get('duplicate_of')]
    rows=[r for r in rows if not r.get('duplicate_of')]
    overall=defaultdict(list); opponent=defaultdict(list); fighter=defaultdict(list); side=defaultdict(list)
    matchups=defaultdict(list)
    for r in rows:
        matchups[f"{r['agent_a']} vs {r['agent_b']}"].append(r)
        for label,other in (('a','b'),('b','a')):
            agent=r[f'agent_{label}']; entry=(r,label)
            overall[agent].append(entry)
            opponent[f"{agent} vs {r[f'agent_{other}']}"].append(entry)
            fv=r[f'fighter_{label}']
            fighter[f"{agent} / {fv if isinstance(fv,str) else ROSTER[fv]['id'] if fv<len(ROSTER) else fv}"].append(entry)
            side[f"{agent} / side {r[f'{label}_side']}"] .append(entry)
    summary={'matches':len(rows),'categories':dict(Counter(r['category'] for r in rows)),
             'finish_methods':dict(Counter(r['method'] for r in rows if r['category']=='natural')),
             'overall':{k:_aggregate(v) for k,v in overall.items()},'by_opponent':{k:_aggregate(v) for k,v in opponent.items()},
             'by_fighter':{k:_aggregate(v) for k,v in fighter.items()},'by_side':{k:_aggregate(v) for k,v in side.items()},
             'side_swapped_pairs':_paired(rows),'paired_by_matchup':{k:_paired(v) for k,v in matchups.items()},
             'durations_seconds':{category:{'count':len(v),'mean':float(np.mean(v)) if v else None,
                                            'p95':float(np.percentile(v,95)) if v else None,'max':max(v) if v else None}
                                  for category in ('natural','truncated','failed')
                                  for v in [[r['simulated_seconds'] for r in rows if r['category']==category]]},
             'ignored_partial_final_row':ignored_tail,
             'metrics_version':METRICS_VERSION,
             'timing_repeats_excluded':len(repeats),
             'notes':['Win rates use natural matches only; draws are not wins.',
                      'Truncated and failed matches never become draws.',
                      'Paired bootstrap resamples complete natural side-swapped pairs; small samples can have degenerate intervals.',
                      'Latency is wall-clock inference only; p95_of_match_p95 is not a pooled percentile.']}
    grappling={k:g for k,v in overall.items() for g in [grappling_metrics(v)] if g is not None}
    if grappling: summary['grappling']=grappling      # advanced-ruleset rows only (Legacy summaries are unchanged)
    return summary


def summary_markdown(summary: dict) -> str:
    lines=['# Evaluation summary','',f"Matches: {summary['matches']}. Categories: {_json(summary['categories'])}.",'',
           '| Agent | W / D / L | Natural | Truncated | Failed | Win rate (Wilson 95%) |',
           '| --- | --- | --- | --- | --- | --- |']
    for name,a in summary['overall'].items():
        interval=a['win_rate_wilson95']; rate='n/a' if interval is None else f"{a['win_rate']:.3f} [{interval[0]:.3f}, {interval[1]:.3f}]"
        lines.append(f"| {name} | {a['wins']} / {a['draws']} / {a['losses']} | {a['natural']} | {a['truncated']} | {a['failed']} | {rate} |")
    for title,key in [('By opponent','by_opponent'),('By fighter','by_fighter'),('By side','by_side'),
                      ('Side-swapped pairs','side_swapped_pairs'),('Pairs by matchup','paired_by_matchup'),
                      ('Durations','durations_seconds'),('Finish methods','finish_methods')]:
        lines.extend(['',f'## {title}','','```json',json.dumps(summary[key],indent=2),'```'])
    lines.extend(['','## Interpretation','']+summary['notes'])
    return '\n'.join(lines)+'\n'


def _agent_identities(config: dict) -> dict:
    identities={}
    for name,spec in config['agents'].items():
        checkpoint=spec.get('checkpoint',(spec.get('kwargs') or {}).get('checkpoint'))
        item={'spec':spec,'checkpoint_sha256':None,'privileged':None,'carries_state_across_matches':None}
        if checkpoint and Path(checkpoint).is_file(): item['checkpoint_sha256']=file_sha256(checkpoint)
        try:
            # Inspect the class declaration without loading model weights.
            import importlib
            module,cls=spec['class'].split(':'); factory=getattr(importlib.import_module(module),cls)
            item['privileged']=bool(getattr(factory,'privileged',False))
            item['carries_state_across_matches']=bool(getattr(factory,'carries_state_across_matches',False))
        except Exception as exc: item['inspection_error']=str(exc)
        identities[name]=item
    return identities


def _torch_runtime(config: dict) -> dict | None:
    """Device/version record for agents that declare a torch device (SB3 policies default to cpu)."""
    devices=set()
    for spec in config['agents'].values():
        kwargs=spec.get('kwargs') or {}
        if 'device' in kwargs: devices.add(kwargs['device'])
        elif spec.get('class','').endswith(':SB3PolicyAgent'): devices.add('cpu')
    if not devices: return None
    from .devices import resolve_device, runtime_info
    try: return {d: runtime_info(resolve_device(d)) for d in sorted(devices)}
    except ImportError as exc: return {'error': f'torch not importable: {exc}'}


MAX_WORKERS_DEFAULT = 1


def _worker_init(paths: list[str]) -> None:
    # spawn-started workers see the parent's import path, so custom agent modules resolve the same way
    for path in reversed(paths):
        if path not in sys.path: sys.path.insert(0, path)


def _validate_workers(workers: int) -> int:
    if isinstance(workers,bool) or not isinstance(workers,int) or workers<1:
        raise ValueError('workers must be a positive integer')
    limit=os.cpu_count() or 1
    if workers>limit: raise ValueError(f'workers={workers} exceeds the {limit} logical CPUs of this machine')
    return workers


def _failed_row(job: dict, error: str) -> dict:
    row=dict(job); row.update(category='failed',outcome_a=None,outcome_b=None,method=None,round=None,
                              simulated_seconds=0.,steps=0,stats_a={},stats_b={},latency_a=latency([]),latency_b=latency([]),
                              return_a=0.,return_b=0.,error=error,trace=None,final_a=None,final_b=None)
    return row


def _execute(config: dict, jobs: list[dict], out: Path, selected: set[str], workers: int, emit) -> None:
    """Run ``jobs`` and hand every row to ``emit`` in canonical schedule order.

    ``workers == 1`` runs in-process. Otherwise a spawn-based process pool runs at most ``2 * workers``
    jobs at a time; out-of-order results wait in a buffer bounded by that window, so the single writer
    in the parent process always writes rows in schedule order (files are identical apart from timing
    fields for any worker count). Each job builds its own agents and MatchSession from its scheduled
    seeds, so results do not depend on which worker ran it or in what order.
    """
    if workers==1:
        for job in jobs: emit(play_match(config,job,out,job['id'] in selected))
        return
    import concurrent.futures as cf
    import multiprocessing
    context=multiprocessing.get_context('spawn')
    def new_pool(size):
        return cf.ProcessPoolExecutor(max_workers=size,mp_context=context,initializer=_worker_init,initargs=(list(sys.path),))
    def isolated(index):
        # a job that was in flight when a worker process died: run it alone, so only the job that
        # really kills its process is recorded as failed (it is never retried more than once)
        solo=new_pool(1)
        try:
            job=jobs[index]
            return solo.submit(play_match,config,job,out,job['id'] in selected).result()
        except cf.process.BrokenProcessPool as exc:
            return _failed_row(jobs[index],f'Worker process terminated: {exc}')
        except Exception as exc:
            return _failed_row(jobs[index],f'Worker error: {type(exc).__name__}: {exc}')
        finally:
            solo.shutdown(wait=True,cancel_futures=True)
    pool=new_pool(workers)
    pending={}; ready={}; next_write=0; submitted=0; window=2*workers
    try:
        while next_write<len(jobs):
            broken=[]
            while submitted<len(jobs) and len(pending)+len(ready)<window:
                job=jobs[submitted]
                try: pending[pool.submit(play_match,config,job,out,job['id'] in selected)]=submitted
                except cf.process.BrokenProcessPool:
                    broken.append(submitted)
                submitted+=1
                if broken: break
            if pending and not broken:
                done,_=cf.wait(pending,return_when=cf.FIRST_COMPLETED)
                for future in done:
                    index=pending.pop(future)
                    try: ready[index]=future.result()
                    except cf.process.BrokenProcessPool:
                        broken.append(index)
                    except Exception as exc:
                        ready[index]=_failed_row(jobs[index],f'Worker error: {type(exc).__name__}: {exc}')
            if broken:
                broken+=list(pending.values()); pending.clear()      # the whole pool is unusable now
                pool.shutdown(wait=True,cancel_futures=True)
                for index in sorted(set(broken)): ready[index]=isolated(index)
                pool=new_pool(workers)
            while next_write in ready:
                emit(ready.pop(next_write)); next_write+=1
    except BaseException:
        # stop the workers first, then write what can still be written
        for future in pending: future.cancel()
        processes=list((getattr(pool,'_processes',None) or {}).values())
        try: pool.shutdown(wait=False,cancel_futures=True)
        finally:
            for process in processes:
                if process.is_alive(): process.terminate()
            for process in processes: process.join(timeout=10)
        # only the contiguous run of finished rows: the file stays a prefix of the schedule (no gaps,
        # no split pairs); rows after an unfinished job are discarded with the interrupted run
        while next_write in ready:
            emit(ready.pop(next_write)); next_write+=1
        raise
    pool.shutdown(wait=True)


def run_evaluation(config: dict, out: str | Path, *, config_source: str | None = None, workers: int = 1) -> dict:
    jobs,duplicates=schedule_with_report(config); selected=resolve_trace_selection(config,jobs)
    workers=_validate_workers(workers)
    out=Path(out); out.mkdir(parents=True,exist_ok=True)
    if any((out/n).exists() for n in ('manifest.json','matches.jsonl','matches.csv')):
        raise FileExistsError('Output already contains an evaluation; choose a new directory')
    (out/'traces').mkdir(exist_ok=True)
    identities=_agent_identities(config)
    torch_runtime=_torch_runtime(config)     # fails early if a requested CUDA device is missing
    manifest={'status':'running','torch_runtime':torch_runtime,'engine_version':_core.ENGINE_VERSION,'native_api_version':_core.NATIVE_API_VERSION,
              'build_id':_core.build_id(),'git_commit':_git_commit(),'sdk_version':SDK_VERSION,
              'ruleset':config_ruleset(config),
              'ruleset_version':(f"advanced-{_core.ADVANCED_RULESET_VERSION}" if config_ruleset(config)=='advanced' else 'legacy'),
              'observation_schema_version':schema_for_ruleset(config_ruleset(config)),
              'action_schema_version':schema_for_ruleset(config_ruleset(config)),
              'versions':{'python':platform.python_version(),'numpy':np.__version__,'torch':_version('torch'),
                          'stable_baselines3':_version('stable-baselines3'),'gymnasium':_version('gymnasium'),'pettingzoo':_version('pettingzoo')},
              'os':platform.platform(),'cpu':platform.processor(),'logical_cpus':os.cpu_count(),'workers':workers,
              'control_dt':CONTROL_DT,**_observation_manifest(config),
              'mastery_bonus':[0,0],'agents':identities,'seed_convention':SEED_CONVENTION,'schedule':jobs,
              'duplicate_policy':config.get('duplicates','drop'),
              'duplicate_gameplay':{'count':len(duplicates),'entries':duplicates,
                                    'rule':'jobs with equal gameplay_identity (per-side policy spec with checkpoint files '
                                           'identified by SHA-256, fighter and policy seed, root seed, rounds, max_steps, '
                                           'reward config) describe the same simulation'},
              'record_traces_resolved':sorted(selected),
              'config':config,'config_source':config_source,'started_at':datetime.now(timezone.utc).isoformat(),
              'completed_matches':0,'error':None}
    _write_json(out/'manifest.json',manifest)
    failure=False; started=time.perf_counter()
    try:
        with (out/'matches.jsonl').open('w',encoding='utf-8',newline='\n') as jsonl, (out/'matches.csv').open('w',encoding='utf-8',newline='') as csvfile:
            writer=None
            def emit(row):
                nonlocal writer,failure
                if writer is None:
                    writer=csv.DictWriter(csvfile,fieldnames=list(row)); writer.writeheader()
                jsonl.write(_json(row)+'\n'); jsonl.flush(); os.fsync(jsonl.fileno())
                writer.writerow({k:_json(v) if isinstance(v,(dict,list)) else v for k,v in row.items()}); csvfile.flush(); os.fsync(csvfile.fileno())
                manifest['completed_matches']+=1; failure |= row['category']=='failed'
                _write_json(out/'manifest.json',manifest)
            _execute(config,jobs,out,selected,workers,emit)
        manifest['status']='failed' if failure else 'complete'
    except KeyboardInterrupt:
        manifest['status']='interrupted'; manifest['error']='KeyboardInterrupt'
    except Exception as exc:
        manifest['status']='failed'; manifest['error']=f'{type(exc).__name__}: {exc}'
        raise
    finally:
        manifest['finished_at']=datetime.now(timezone.utc).isoformat()
        manifest['wall_seconds']=time.perf_counter()-started
        _write_json(out/'manifest.json',manifest)
        summarize(out)
    return manifest


GAMEPLAY_FIELDS = ('category', 'outcome_a', 'outcome_b', 'method', 'round', 'simulated_seconds', 'steps',
                   'stats_a', 'stats_b', 'return_a', 'return_b')


def deduplicate_results(source: str | Path, out: str | Path, *, source_label: str | None = None,
                        source_sha256: str | None = None) -> dict:
    """Derive a corrected dataset from an existing evaluation directory without touching it.

    Rows are grouped by ``gameplay_identity`` computed from the source manifest's configuration.
    The first row of each group (in the original match order) is retained; later rows are written
    to ``excluded_duplicates.jsonl`` with ``duplicate_of`` and whether their gameplay fields were
    identical to the retained row. The retained rows are summarised again; the original engine,
    build and run metadata are kept in ``source_manifest.json`` (nothing is re-simulated).
    """
    source=Path(source); out=Path(out)
    if out.exists() and any(out.iterdir()): raise FileExistsError('Choose a new, empty output directory')
    out.mkdir(parents=True,exist_ok=True)
    manifest=json.loads((source/'manifest.json').read_text(encoding='utf-8'))
    config=manifest['config']
    with (source/'matches.jsonl').open(encoding='utf-8') as f:
        rows=[json.loads(line) for line in f if line.strip()]
    retained=[]; excluded=[]; first={}
    # checkpoints are identified by the hashes the source run recorded (the files may be gone)
    hashes={}
    for name,item in (manifest.get('agents') or {}).items():
        spec=config['agents'].get(name,{})
        path=spec.get('checkpoint',(spec.get('kwargs') or {}).get('checkpoint'))
        if path and item.get('checkpoint_sha256'): hashes[str(path)]=item['checkpoint_sha256']
    for row in rows:
        identity=gameplay_identity(config,row,file_hashes=hashes)
        if identity in first:
            kept=first[identity]
            same=all(row.get(k)==kept.get(k) for k in GAMEPLAY_FIELDS)
            excluded.append({**row,'gameplay_id':identity,'duplicate_of':kept['id'],'identical_gameplay':same})
        else:
            first[identity]={**row,'gameplay_id':identity}; retained.append(first[identity])
    with (out/'matches.jsonl').open('w',encoding='utf-8',newline='\n') as f:
        for row in retained: f.write(_json(row)+'\n')
    with (out/'excluded_duplicates.jsonl').open('w',encoding='utf-8',newline='\n') as f:
        for row in excluded: f.write(_json(row)+'\n')
    if retained:
        with (out/'matches.csv').open('w',encoding='utf-8',newline='') as f:
            writer=csv.DictWriter(f,fieldnames=list(retained[0])); writer.writeheader()
            for row in retained: writer.writerow({k:_json(v) if isinstance(v,(dict,list)) else v for k,v in row.items()})
    _write_json(out/'source_manifest.json',manifest)
    correction={'kind':'duplicate gameplay removal (derived dataset, no new simulation)',
                'source_directory':source.name,'source_release':source_label,'source_artifact_sha256':source_sha256,
                'source_engine_version':manifest.get('engine_version'),'source_build_id':manifest.get('build_id'),
                'source_sdk_version':manifest.get('sdk_version'),
                'rule':'rows with equal gameplay_identity (per-side policy spec, fighter and policy seed, root seed, '
                       'rounds, max_steps, reward config) describe the same simulation; the first row in original '
                       'match order is retained, later rows are excluded',
                'original_rows':len(rows),'unique_configurations':len(retained),'excluded_duplicates':len(excluded),
                'excluded_with_differing_gameplay':sum(not r['identical_gameplay'] for r in excluded),
                'retained_ids':[r['id'] for r in retained],
                'excluded':[{'id':r['id'],'duplicate_of':r['duplicate_of'],'identical_gameplay':r['identical_gameplay']}
                            for r in excluded],
                'derived_with':{'sdk_version':SDK_VERSION,'created_at':datetime.now(timezone.utc).isoformat()},
                'note':'Unique configurations are not automatically independent statistical samples; intervals '
                       'below treat each retained match as one observation.'}
    _write_json(out/'correction.json',correction)
    summarize(out)
    return correction


def load_config(path: str | Path) -> dict:
    path=Path(path).resolve()
    with path.open('rb') as f: config=tomllib.load(f)
    if any(isinstance(spec,dict) and 'model' in spec for spec in config.get('agents',{}).values()):
        from .registry import resolve_models       # [agents.X] model = "name" -> registered spec
        resolve_models(config)
    for spec in config.get('agents',{}).values():
        for container in (spec,spec.get('kwargs',{})):
            for key in ('checkpoint','manifest'):
                if key in container:
                    container[key]=str((path.parent/container[key]).resolve())
    return config


STARTER_CONFIG = """\
# ufc-eval starter configuration (written by `ufc-eval init`).
# Check the schedule with `ufc-eval plan THIS_FILE`, then run `ufc-eval run THIS_FILE --out runs/starter`.
# Paths in this file (checkpoint, manifest) are resolved relative to this file.

rounds = 3
max_steps = 14000           # truncation budget in 1/60 s control steps (truncated != draw)
seeds = [20000, 20001]      # one root seed per repetition; each seed -> native seed + policy seeds
side_swap = true            # play every assignment from both physical sides (paired comparison)
fighter_swap = false        # with overlapping fighter lists the product already has both assignments
duplicates = "drop"         # "drop" | "error" | "keep_for_timing"
# Traces: "none", "all", or a list of selectors. Prefer stable gameplay selectors printed by
# `ufc-eval plan` (e.g. "gameplay:1a2b3c4d") over match ids such as "m000000", which are renumbered
# when the schedule changes.
record_traces = "none"

[agents.scripted]
class = "ufc_env.agents:ScriptedAgent"

[agents.native_easy]       # privileged reference opponent (reads the full simulator state)
class = "ufc_env.agents:NativeAIAgent"
kwargs = { difficulty = "Easy" }

# A trained Stable-Baselines3 policy (needs `pip install ufc-env[train]`):
# [agents.my_policy]
# class = "ufc_env.agents:SB3PolicyAgent"
# checkpoint = "runs/my_run/model.zip"
# kwargs = { device = "cpu" }

[[matchups]]
agent_a = "scripted"
agent_b = "native_easy"
fighters_a = [0]
fighters_b = [1]
"""


def write_starter_config(path: str | Path, *, force: bool = False) -> Path:
    """Write STARTER_CONFIG (validated by scheduling it first) without overwriting by default."""
    path=Path(path)
    if path.exists() and not force: raise FileExistsError(f'{path} exists; pass --force to overwrite')
    config=tomllib.loads(STARTER_CONFIG); schedule_with_report(config)
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(STARTER_CONFIG,encoding='utf-8',newline='\n')
    return path


def plan(config: dict) -> dict:
    """The schedule ``run`` would execute (same function), with trace selection and duplicates."""
    jobs,duplicates=schedule_with_report(config); selected=resolve_trace_selection(config,jobs)
    return {'matches':len(jobs),'statistical_matches':sum(not j.get('duplicate_of') for j in jobs),
            'pairs':len({j['pair_id'] for j in jobs}),'duplicate_policy':config.get('duplicates','drop'),
            'duplicates':duplicates,'record_traces':sorted(selected),
            'jobs':[{k:j.get(k) for k in ('id','gameplay_id','pair_id','agent_a','agent_b','fighter_a','fighter_b',
                                          'a_side','root_seed','policy_seed_a','policy_seed_b','duplicate_of')}
                    |{'record_trace':j['id'] in selected} for j in jobs]}


def _print_plan(result: dict) -> None:
    print(f"{result['matches']} matches ({result['statistical_matches']} counted in statistics), "
          f"{result['pairs']} side-swap pair groups, {len(result['duplicates'])} duplicate gameplay entries "
          f"(policy: {result['duplicate_policy']}), {len(result['record_traces'])} traces selected")
    print(f"{'id':8} {'gameplay selector':26} {'pair':18} {'agent A':14} {'agent B':14} {'fA':>2} {'fB':>2} {'A side':>6} {'root seed':>20} trace")
    for j in result['jobs']:
        note=' (timing repeat of '+j['duplicate_of']+')' if j.get('duplicate_of') else ''
        print(f"{j['id']:8} gameplay:{j['gameplay_id'][:16]:17} {j['pair_id']:18} {j['agent_a'][:14]:14} {j['agent_b'][:14]:14} "
              f"{j['fighter_a']:>2} {j['fighter_b']:>2} {j['a_side']:>6} {j['root_seed']:>20} {'yes' if j['record_trace'] else '-'}{note}")
    for d in result['duplicates']:
        print(f"dropped/marked duplicate: matchup {d['matchup']} fighters {d['fighter_a']}/{d['fighter_b']} seed {d['root_seed']} "
              f"A side {d['a_side']} repeats {d['duplicate_of']}")


def main(argv=None) -> int:
    # like `python -m`, resolve plug-in modules (module:Class) from the current directory too
    if os.getcwd() not in sys.path: sys.path.insert(0, os.getcwd())
    parser=argparse.ArgumentParser(prog='ufc-eval'); sub=parser.add_subparsers(dest='command',required=True)
    run=sub.add_parser('run',help='run an evaluation configuration')
    run.add_argument('config'); run.add_argument('--out',required=True)
    run.add_argument('--workers',type=int,default=MAX_WORKERS_DEFAULT,
                     help='worker processes (default 1; the schedule and results do not depend on it)')
    planner=sub.add_parser('plan',help='print the schedule a run would execute, with stable gameplay selectors')
    planner.add_argument('config'); planner.add_argument('--json',action='store_true',help='machine-readable output')
    init=sub.add_parser('init',help='write a valid starter configuration from the installed package')
    init.add_argument('--out',required=True); init.add_argument('--force',action='store_true')
    summary=sub.add_parser('summarize'); summary.add_argument('directory')
    replay=sub.add_parser('replay'); replay.add_argument('trace')
    dedupe=sub.add_parser('dedupe',help='derive a duplicate-free copy of an existing evaluation directory')
    dedupe.add_argument('directory'); dedupe.add_argument('--out',required=True)
    dedupe.add_argument('--source-label',default=None,help='e.g. the release the results came from')
    dedupe.add_argument('--source-sha256',default=None,help='hash of the artifact the directory was extracted from')
    export=sub.add_parser('export',help='write a sharing copy of a run directory with local paths removed')
    export.add_argument('directory'); export.add_argument('--out',required=True)
    args=parser.parse_args(argv)
    try:
        if args.command=='dedupe':
            result=deduplicate_results(args.directory,args.out,source_label=args.source_label,source_sha256=args.source_sha256)
            print(_json({k:result[k] for k in ('original_rows','unique_configurations','excluded_duplicates',
                                               'excluded_with_differing_gameplay')}))
            return 0
        if args.command=='export':
            from .export import export_run
            report=export_run(args.directory,args.out)
            print(_json({k:report[k] for k in ('exported_files','excluded_files','replacements','traces_verified')}))
            return 0 if report['ok'] else 1
        if args.command=='init':
            print(f'wrote {write_starter_config(args.out,force=args.force)}'); return 0
        if args.command=='plan':
            result=plan(load_config(args.config))
            if args.json: print(json.dumps(result,indent=1))
            else: _print_plan(result)
            return 0
        if args.command=='run':
            path=Path(args.config); result=run_evaluation(load_config(path),args.out,config_source=path.read_text(encoding='utf-8'),
                                                         workers=args.workers)
            print(_json({'status':result['status'],'matches':result['completed_matches'],'workers':result['workers']}))
            return 0 if result['status']=='complete' else 130 if result['status']=='interrupted' else 1
    except (ValueError,FileExistsError,FileNotFoundError) as exc:
        print(f'ufc-eval {args.command}: error: {exc}',file=sys.stderr); return 2
    if args.command=='summarize': print(_json(summarize(args.directory))); return 0
    result=_core.replay_and_verify(str(Path(args.trace))); print(_json(result)); return 0 if result['verified'] else 1

if __name__=='__main__': raise SystemExit(main())
