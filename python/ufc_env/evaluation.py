"""Reproducible headless evaluations with durable per-match rows and uncertainty reports."""
from __future__ import annotations
import argparse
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
from .rewards import RewardConfig
from .schema import SDK_VERSION, OBSERVATION_SCHEMA_VERSION, ACTION_SCHEMA_VERSION, CONTROL_DT, ROSTER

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
            if not matches: raise ValueError(f"Unknown fighter {item}")
            item=matches[0]
        if isinstance(item, bool) or not isinstance(item, int) or not 0 <= item < len(ROSTER):
            raise ValueError(f"Invalid fighter {item}")
        result.append(item)
    return result


DUPLICATE_POLICIES = ('drop', 'error', 'keep_for_timing')


def gameplay_identity(config: dict, job: dict) -> str:
    """Canonical identity of the gameplay a scheduled match produces.

    Two jobs with the same identity replay the same simulation: per physical side the effective
    policy configuration (the agent spec, not its table name), the assigned fighter and the policy
    seed, plus the environment root seed and the match settings. Loop indices, pair ids and match
    ids are deliberately not part of it.
    """
    sides = {}
    for label in ('a', 'b'):
        sides[job[f'{label}_side']] = {'policy': config['agents'][job[f'agent_{label}']],
                                       'fighter': job[f'fighter_{label}'],
                                       'policy_seed': job[f'policy_seed_{label}']}
    identity = {'side0': sides[0], 'side1': sides[1], 'root_seed': job['root_seed'],
                'rounds': config.get('rounds', 3), 'max_steps': config.get('max_steps', 20000),
                'reward': RewardConfig(**config.get('reward', {})).to_dict()}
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
    RewardConfig(**config.get('reward',{}))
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
    traces=config.get('record_traces','none')
    if traces not in ('none','all') and (not isinstance(traces,list) or not all(isinstance(x,str) for x in traces)):
        raise ValueError('record_traces must be none, all, or a match-id list')
    selectors={j['id'] for j in jobs} | {f"gameplay:{j['gameplay_id']}" for j in jobs}
    if isinstance(traces,list) and set(traces)-selectors:
        raise ValueError('Unknown trace selector; use a match id or gameplay:<hash> from ufc-eval plan')
    return jobs, duplicates


def schedule(config: dict) -> list[dict]:
    """Jobs for a configuration (accidental duplicate gameplay handled as described above)."""
    return schedule_with_report(config)[0]


def trace_selected(selection: str | list[str], job: dict) -> bool:
    """Gameplay selectors survive match renumbering when the effective configuration is unchanged."""
    return selection == 'all' or isinstance(selection, list) and (
        job['id'] in selection or f"gameplay:{job['gameplay_id']}" in selection)


EXAMPLE_CONFIG = '''# A complete first evaluation using only the installed SDK.
seeds = [0]
side_swap = true
fighter_swap = false
rounds = 3
max_steps = 20000
record_traces = "all"

[agents.scripted]
class = "ufc_env.agents:ScriptedAgent"

[agents.easy]
class = "ufc_env.agents:NativeAIAgent"
[agents.easy.kwargs]
difficulty = "Easy"

[[matchups]]
agent_a = "scripted"
agent_b = "easy"
fighters_a = [0]
fighters_b = [1]
'''


def latency(values: list[float]) -> dict:
    return {'count':len(values),'mean':float(np.mean(values)) if values else None,
            'p95':float(np.percentile(values,95)) if values else None,'max':max(values) if values else None}


def play_match(config: dict, job: dict, out: Path) -> dict:
    row=dict(job); row.update(category='failed',outcome_a=None,outcome_b=None,method=None,round=None,
                              simulated_seconds=0.,steps=0,stats_a={},stats_b={},latency_a=latency([]),latency_b=latency([]),
                              return_a=0.,return_b=0.,error='',trace=None)
    agents=[]; session=None
    try:
        agents=[load_agent(config['agents'][job['agent_a']])]
        agents.append(load_agent(config['agents'][job['agent_b']]))
        side_agents=[None,None]; fighters=[0,0]; policy=[0,0]
        for label,i in (('a',0),('b',1)):
            side=job[f'{label}_side']; side_agents[side]=agents[i]; fighters[side]=job[f'fighter_{label}']; policy[side]=job[f'policy_seed_{label}']
        session=MatchSession(*fighters,rounds=config.get('rounds',3),agents=tuple(side_agents),
                             max_steps=config.get('max_steps',20000),reward_config=RewardConfig(**config.get('reward',{})))
        session.reset(job['root_seed'],policy_seeds=tuple(policy))
        recording=config.get('record_traces','none')
        if trace_selected(recording, job):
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
            for label in ('a','b'):
                side=job[f'{label}_side']; row[f'stats_{label}']=session.native.stats(side)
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
            'latency_seconds':{'samples':samples,'mean':sum((x['mean'] or 0)*x['count'] for x in lat)/samples if samples else None,
                               'p95_of_match_p95':float(np.percentile([x['p95'] for x in lat if x['count']],95)) if samples else None,
                               'max':max((x['max'] or 0 for x in lat),default=0)}}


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


def summarize(out: str | Path) -> dict:
    out=Path(out); rows=[]; ignored_tail=False
    path=out/'matches.jsonl'
    if path.exists():
        with path.open(encoding='utf-8') as f:
            lines=f.readlines()
        for i,line in enumerate(lines):
            try: rows.append(json.loads(line))
            except json.JSONDecodeError:
                if i!=len(lines)-1: raise
                ignored_tail=True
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
            fighter[f"{agent} / {ROSTER[r[f'fighter_{label}']]['id']}"].append(entry)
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
             'timing_repeats_excluded':len(repeats),
             'notes':['Win rates use natural matches only; draws are not wins.',
                      'Truncated and failed matches never become draws.',
                      'Paired bootstrap resamples complete natural side-swapped pairs; small samples can have degenerate intervals.',
                      'Latency is wall-clock inference only; p95_of_match_p95 is not a pooled percentile.']}
    _write_json(out/'summary.json',summary)
    lines=['# Evaluation summary','',f"Matches: {len(rows)}. Categories: {_json(summary['categories'])}.",'',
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
    (out/'summary.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    return summary


def run_evaluation(config: dict, out: str | Path, *, config_source: str | None = None) -> dict:
    jobs,duplicates=schedule_with_report(config); out=Path(out); out.mkdir(parents=True,exist_ok=True)
    if any((out/n).exists() for n in ('manifest.json','matches.jsonl','matches.csv')):
        raise FileExistsError('Output already contains an evaluation; choose a new directory')
    (out/'traces').mkdir(exist_ok=True)
    identities={}
    for name,spec in config['agents'].items():
        checkpoint=spec.get('checkpoint',spec.get('kwargs',{}).get('checkpoint'))
        item={'spec':spec,'checkpoint_sha256':None,'privileged':None,'carries_state_across_matches':None}
        if checkpoint and Path(checkpoint).is_file():
            with Path(checkpoint).open('rb') as f: item['checkpoint_sha256']=hashlib.file_digest(f,'sha256').hexdigest()
        try:
            # Inspect the actual loaded class declaration without loading model weights twice.
            import importlib
            module,cls=spec['class'].split(':'); factory=getattr(importlib.import_module(module),cls)
            item['privileged']=bool(getattr(factory,'privileged',False))
            item['carries_state_across_matches']=bool(getattr(factory,'carries_state_across_matches',False))
        except Exception as exc: item['inspection_error']=str(exc)
        identities[name]=item
    manifest={'status':'running','engine_version':_core.ENGINE_VERSION,'native_api_version':_core.NATIVE_API_VERSION,
              'build_id':_core.build_id(),'git_commit':_git_commit(),'sdk_version':SDK_VERSION,
              'observation_schema_version':OBSERVATION_SCHEMA_VERSION,'action_schema_version':ACTION_SCHEMA_VERSION,
              'versions':{'python':platform.python_version(),'numpy':np.__version__,'torch':_version('torch'),
                          'stable_baselines3':_version('stable-baselines3'),'gymnasium':_version('gymnasium'),'pettingzoo':_version('pettingzoo')},
              'os':platform.platform(),'cpu':platform.processor(),'control_dt':CONTROL_DT,'observation_mode':'ego_structured_float32',
              'mastery_bonus':[0,0],'agents':identities,'seed_convention':SEED_CONVENTION,'schedule':jobs,
              'duplicate_policy':config.get('duplicates','drop'),
              'duplicate_gameplay':{'count':len(duplicates),'entries':duplicates,
                                    'rule':'jobs with equal gameplay_identity (per-side policy spec, fighter and policy seed, '
                                           'root seed, rounds, max_steps, reward config) describe the same simulation'},
              'config':config,'config_source':config_source,'started_at':datetime.now(timezone.utc).isoformat(),
              'completed_matches':0,'error':None}
    _write_json(out/'manifest.json',manifest)
    failure=False
    try:
        with (out/'matches.jsonl').open('w',encoding='utf-8',newline='\n') as jsonl, (out/'matches.csv').open('w',encoding='utf-8',newline='') as csvfile:
            writer=None
            for job in jobs:
                row=play_match(config,job,out)
                if writer is None:
                    writer=csv.DictWriter(csvfile,fieldnames=list(row)); writer.writeheader()
                jsonl.write(_json(row)+'\n'); jsonl.flush(); os.fsync(jsonl.fileno())
                writer.writerow({k:_json(v) if isinstance(v,(dict,list)) else v for k,v in row.items()}); csvfile.flush(); os.fsync(csvfile.fileno())
                manifest['completed_matches']+=1; failure |= row['category']=='failed'
                _write_json(out/'manifest.json',manifest)
        manifest['status']='failed' if failure else 'complete'
    except KeyboardInterrupt:
        manifest['status']='interrupted'; manifest['error']='KeyboardInterrupt'
    except Exception as exc:
        manifest['status']='failed'; manifest['error']=f'{type(exc).__name__}: {exc}'
        raise
    finally:
        manifest['finished_at']=datetime.now(timezone.utc).isoformat()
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
    for row in rows:
        identity=gameplay_identity(config,row)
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
    for spec in config.get('agents',{}).values():
        for container in (spec,spec.get('kwargs',{})):
            for key in ('checkpoint','manifest'):
                if key in container:
                    container[key]=str((path.parent/container[key]).resolve())
    return config


def main(argv=None) -> int:
    parser=argparse.ArgumentParser(prog='ufc-eval'); sub=parser.add_subparsers(dest='command',required=True)
    run=sub.add_parser('run'); run.add_argument('config'); run.add_argument('--out',required=True)
    summary=sub.add_parser('summarize'); summary.add_argument('directory')
    replay=sub.add_parser('replay'); replay.add_argument('trace')
    dedupe=sub.add_parser('dedupe',help='derive a duplicate-free copy of an existing evaluation directory')
    dedupe.add_argument('directory'); dedupe.add_argument('--out',required=True)
    dedupe.add_argument('--source-label',default=None,help='e.g. the release the results came from')
    dedupe.add_argument('--source-sha256',default=None,help='hash of the artifact the directory was extracted from')
    init=sub.add_parser('init',help='write a working example configuration without cloning the repository')
    init.add_argument('--out',required=True)
    plan=sub.add_parser('plan',help='list match ids and stable gameplay trace selectors before running')
    plan.add_argument('config'); plan.add_argument('--out',default=None)
    export=sub.add_parser('export',help='create a derived sharing copy without generated absolute paths')
    export.add_argument('directory'); export.add_argument('--out',required=True)
    args=parser.parse_args(argv)
    if args.command=='init':
        path=Path(args.out); path.parent.mkdir(parents=True,exist_ok=True)
        with path.open('x',encoding='utf-8',newline='\n') as f: f.write(EXAMPLE_CONFIG)
        print(_json({'created':str(path)})); return 0
    if args.command=='plan':
        jobs,duplicates=schedule_with_report(load_config(args.config))
        result={'matches':len(jobs),'duplicate_configurations':len(duplicates),
                'jobs':[{**j,'trace_selector':f"gameplay:{j['gameplay_id']}"} for j in jobs]}
        if args.out:
            path=Path(args.out)
            if path.exists(): raise FileExistsError('Choose a new plan output file')
            path.parent.mkdir(parents=True,exist_ok=True); _write_json(path,result)
        else: print(_json(result))
        return 0
    if args.command=='export':
        from .sharing import export_results
        print(_json(export_results(args.directory,args.out))); return 0
    if args.command=='dedupe':
        result=deduplicate_results(args.directory,args.out,source_label=args.source_label,source_sha256=args.source_sha256)
        print(_json({k:result[k] for k in ('original_rows','unique_configurations','excluded_duplicates',
                                           'excluded_with_differing_gameplay')}))
        return 0
    if args.command=='run':
        path=Path(args.config); result=run_evaluation(load_config(path),args.out,config_source=path.read_text(encoding='utf-8'))
        print(_json({'status':result['status'],'matches':result['completed_matches']}))
        return 0 if result['status']=='complete' else 130 if result['status']=='interrupted' else 1
    if args.command=='summarize': print(_json(summarize(args.directory))); return 0
    result=_core.replay_and_verify(str(Path(args.trace))); print(_json(result)); return 0 if result['verified'] else 1

if __name__=='__main__': raise SystemExit(main())
