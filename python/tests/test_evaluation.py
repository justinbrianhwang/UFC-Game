import json
from pathlib import Path
import pytest
from ufc_env import _core
from ufc_env.evaluation import run_evaluation, schedule, summarize, wilson


def config():
    return {'agents':{'a':{'class':'ufc_env.agents:NoopAgent'},'b':{'class':'ufc_env.agents:NoopAgent'}},
            'matchups':[{'agent_a':'a','agent_b':'b','fighters_a':[0],'fighters_b':[1]}],
            'seeds':[0],'side_swap':True,'max_steps':2,'record_traces':'all'}


def test_schedule_swaps_and_seeds():
    c=config(); c['fighter_swap']=True; jobs=schedule(c)
    assert len(jobs)==4
    assert [j['a_side'] for j in jobs]==[0,1,0,1]
    assert [j['fighter_a'] for j in jobs]==[0,0,1,1]
    assert len({j['policy_seed_a'] for j in jobs})==1
    assert len({j['pair_id'] for j in jobs})==2
    c['matchups'][0]['fighters_a']='all'
    assert len(schedule(c))==30


def test_runner_truncation_summary_and_trace(tmp_path):
    manifest=run_evaluation(config(),tmp_path)
    assert manifest['status']=='complete' and manifest['completed_matches']==2
    summary=summarize(tmp_path)
    assert summary['categories']=={'truncated':2}
    assert summary['overall']['a']['draws']==0
    assert summary['overall']['a']['win_rate_wilson95'] is None
    rows=[json.loads(line) for line in (tmp_path/'matches.jsonl').read_text().splitlines()]
    assert all(row['outcome_a'] is None for row in rows)
    assert all(_core.replay_and_verify(str(tmp_path/row['trace']))['verified'] for row in rows)
    with pytest.raises(FileExistsError): run_evaluation(config(),tmp_path)


def test_runner_failed_agent(tmp_path):
    c=config();c['agents']['a']['class']='missing_package:NoAgent'
    manifest=run_evaluation(c,tmp_path)
    assert manifest['status']=='failed'
    summary=summarize(tmp_path)
    assert summary['overall']['a']['failed']==2 and summary['overall']['a']['draws']==0


def test_runner_interrupt(tmp_path,monkeypatch):
    import ufc_env.evaluation as evaluation
    def interrupt(*args): raise KeyboardInterrupt()
    monkeypatch.setattr(evaluation,'play_match',interrupt)
    result=run_evaluation(config(),tmp_path)
    assert result['status']=='interrupted'
    assert json.loads((tmp_path/'manifest.json').read_text())['status']=='interrupted'
    assert summarize(tmp_path)['matches']==0


def test_wilson_and_paired_summary(tmp_path):
    assert wilson(0,0) is None
    lo,hi=wilson(5,10);assert lo<.5<hi and hi-lo>.4
    run_evaluation(config(),tmp_path)
    rows=[json.loads(s) for s in (tmp_path/'matches.jsonl').read_text().splitlines()]
    # Synthetic result rows test statistics, not simulated match outcomes.
    for r in rows: r.update(category='natural',method='KO',outcome_a='W',outcome_b='L')
    (tmp_path/'matches.jsonl').write_text(''.join(json.dumps(r)+'\n' for r in rows))
    summary=summarize(tmp_path)
    assert summary['side_swapped_pairs']['complete_natural_pairs']==1
    assert summary['side_swapped_pairs']['mean']==1
    assert summary['side_swapped_pairs']['bootstrap95']==[1.,1.]
