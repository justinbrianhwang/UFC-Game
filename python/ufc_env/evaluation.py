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


def schedule(config: dict) -> list[dict]:
    """Expand fighter assignments separately from side order, preserving pair identity."""
    if not isinstance(config.get('agents'), dict) or not config['agents']: raise ValueError('agents table required')
    rounds=config.get('rounds',3); cap=config.get('max_steps',20000)
    if isinstance(rounds,bool) or not isinstance(rounds,int) or not 1<=rounds<=5: raise ValueError('rounds must be 1..5')
    if isinstance(cap,bool) or not isinstance(cap,int) or cap<=0: raise ValueError('max_steps must be positive')
    RewardConfig(**config.get('reward',{}))
    seeds=config.get('seeds',[0])
    if not isinstance(seeds,list) or not seeds or any(isinstance(s,bool) or not isinstance(s,int) or not 0<=s<2**64 for s in seeds):
        raise ValueError('seeds must be a nonempty uint64 list')
    if not isinstance(config.get('matchups'),list) or not config['matchups']: raise ValueError('matchups array required')
    jobs=[]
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
                        pair_id=f'p{mi}-{fa}-{fb}-s{si}-f{fs}'
                        for swapped in range(2 if match.get('side_swap',config.get('side_swap',True)) else 1):
                            jobs.append({'id':f'm{len(jobs):06d}', 'pair_id':pair_id, 'agent_a':a,'agent_b':b,
                                         'fighter_a':assigned[0],'fighter_b':assigned[1], 'a_side':swapped,'b_side':1-swapped,
                                         'fighter_swapped':bool(fs),'root_seed':seed,'native_seed':_core.native_seed_for(seed),
                                         'policy_seed_a':policy[0],'policy_seed_b':policy[1],
                                         'environment_stream_seed':int(children[0].generate_state(1,dtype=np.uint64)[0])})
    traces=config.get('record_traces','none')
    if traces not in ('none','all') and (not isinstance(traces,list) or not all(isinstance(x,str) for x in traces)):
        raise ValueError('record_traces must be none, all, or a match-id list')
    if isinstance(traces,list) and set(traces)-{j['id'] for j in jobs}: raise ValueError('Unknown trace match id')
    return jobs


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
        if recording=='all' or isinstance(recording,list) and job['id'] in recording:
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
    jobs=schedule(config); out=Path(out); out.mkdir(parents=True,exist_ok=True)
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
    args=parser.parse_args(argv)
    if args.command=='run':
        path=Path(args.config); result=run_evaluation(load_config(path),args.out,config_source=path.read_text(encoding='utf-8'))
        print(_json({'status':result['status'],'matches':result['completed_matches']}))
        return 0 if result['status']=='complete' else 130 if result['status']=='interrupted' else 1
    if args.command=='summarize': print(_json(summarize(args.directory))); return 0
    result=_core.replay_and_verify(str(Path(args.trace))); print(_json(result)); return 0 if result['verified'] else 1

if __name__=='__main__': raise SystemExit(main())
