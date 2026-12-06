import json
import sys
import numpy as np
import pytest
from ufc_env import _core
from ufc_env.actions import validate_action
from ufc_env.agents import NativeAIAgent, ScriptedAgent
from ufc_env.core import MatchSession
from ufc_env.rewards import RewardConfig


def test_natural_win_single_terminal_reward_and_damage():
    s=MatchSession(agents=(ScriptedAgent(),NativeAIAgent('Easy')),max_steps=14000,
                   reward_config=RewardConfig(damage_dealt=.01,damage_taken=-.01))
    s.reset(101); terminal_rewards=[]; damage_return=0.
    while s.category=='running':
        old=s.stats[0].copy();t=s.step()
        expected=.01*(s.stats[0]['damage_dealt']-old['damage_dealt'])-.01*(s.stats[0]['damage_taken']-old['damage_taken'])
        damage_return+=expected
        if t.terminated:
            terminal_rewards.append(t.rewards[0]-expected)
    assert s.category=='natural'
    # Removing the floating-point shaping term can leave a one-ULP remainder.
    # Keep the exact single-terminal-delivery check, with a tight numeric tolerance.
    assert len(terminal_rewards)==1
    assert terminal_rewards[0]==pytest.approx(1. if s.raw.winner==0 else -1. if s.raw.winner==1 else 0.,
                                             rel=0,abs=1e-12)
    assert s.returns[0]==pytest.approx(damage_return+terminal_rewards[0])
    assert s.stats[0]['damage_dealt']==s.stats[1]['damage_taken']
    if s.raw.round==1 and s.raw.fighters[1].health==0:
        assert s.stats[0]['damage_dealt']==pytest.approx(100.)
        assert s.stats[0]['calculated_damage_dealt']>=s.stats[0]['damage_dealt']
    prior=s.returns.copy()
    with pytest.raises(RuntimeError):s.step()
    assert s.returns==prior
    s.reset(101);assert s.returns==[0,0] and s.stats[0]['damage_dealt']==0
    s.close()


def test_damage_healing_and_overkill_semantics():
    env=_core.FightEnv(0,1,rounds=2);env.reset(111)
    noop=_core.FighterCommand();env.step(noop,noop,2.1)
    forward=validate_action({'moveDir':1});backward=validate_action({'moveDir':-1})
    for _ in range(20): env.step(forward,backward)
    guard=validate_action({'guard':True})
    env.step(validate_action({'hasAttack':True}),guard,.5)
    assert env.stats(0)['damage_dealt']>0
    assert env.stats(0)['damage_dealt']==pytest.approx(100-env.observe().fighters[1].health)
    damage=env.stats(1)['damage_taken'];health=env.observe().fighters[1].health
    # A single idle step spans round end, healing and the next intro.
    env.step(noop,noop,66.)
    assert env.observe().fighters[1].health>health
    assert env.stats(1)['damage_taken']==damage


@pytest.mark.parametrize('corruption', ['truncate','count','nan_move','huge_move','negative_huge_move',
                                      'bad_bool','bad_attack','extra','schema','negative_seed'])
def test_trace_parser_rejects_corruption(tmp_path,corruption):
    env=_core.FightEnv(0,1);env.reset(1);env.start_recording()
    env.step(_core.FighterCommand(),_core.FighterCommand())
    path=tmp_path/'test.ufctrace';env.save_trace(str(path));text=path.read_text()
    lines=text.splitlines();index=lines.index('---')+1
    if corruption=='truncate':lines=lines[:-1]
    elif corruption=='count':lines[-1]='END 2'
    elif corruption in ('nan_move','huge_move','negative_huge_move','bad_bool','bad_attack'):
        parts=lines[index].split()
        field,value={'nan_move':(0,'nan'),'huge_move':(0,'1e100'),'negative_huge_move':(0,'-1e100'),
                     'bad_bool':(1,'2'),'bad_attack':(6,'11')}[corruption]
        parts[field]=value;lines[index]=' '.join(parts)
    elif corruption=='extra':lines.append('extra')
    elif corruption=='schema':lines[0]='UFCTRACE 99'
    elif corruption=='negative_seed':lines=[line if not line.startswith('native_seed=') else 'native_seed=-1' for line in lines]
    path.write_text('\n'.join(lines)+'\n')
    with pytest.raises(RuntimeError):_core.replay_and_verify(str(path))


def test_trace_mismatch_and_recording_reset(tmp_path):
    env=_core.FightEnv(0,1);env.reset(1);env.start_recording()
    for _ in range(3):env.step(_core.FighterCommand(),_core.FighterCommand())
    path=tmp_path/'bad_hash.ufctrace';env.save_trace(str(path));lines=path.read_text().splitlines()
    index=lines.index('---')+2;parts=lines[index].split();parts[-1]=f'{int(parts[-1],16)^1:x}';lines[index]=' '.join(parts)
    path.write_text('\n'.join(lines)+'\n')
    r=_core.replay_and_verify(str(path));assert not r['verified'] and r['mismatch_at']==1
    env.reset(2);assert env.trace_steps==0 and env.recording
    env.step(_core.FighterCommand(),_core.FighterCommand(),.1)
    with pytest.raises(ValueError):env.step(_core.FighterCommand(),_core.FighterCommand(),.2)
    assert env.trace_steps==1
    env.stop_recording();env.step(_core.FighterCommand(),_core.FighterCommand(),.2)
    assert env.trace_steps==1


def test_fresh_seed_and_policy_streams():
    a=MatchSession(); a.reset();seed=a.seeds['root'];a.step(({},{}));a.reset(seed)
    b=MatchSession();b.reset(seed)
    assert a.seeds==b.seeds
    assert len(set([a.seeds['environment_stream'],*a.seeds['policies']]))==3
    b.reset();assert a.seeds['root']!=b.seeds['root']


def test_watch_command(tmp_path,monkeypatch):
    from ufc_env.watch import main
    trace=tmp_path/'match.ufctrace';trace.touch();game=tmp_path/'game.exe';game.touch()
    called=[]
    monkeypatch.setattr('ufc_env.watch.subprocess.Popen',lambda args,**kwargs:called.append((args,kwargs)))
    monkeypatch.setenv('UFC_GAME',str(game))
    assert main([str(trace)])==0
    assert called[0][0]==[str(game.resolve()),'--replay',str(trace.resolve())]


def test_base_import_does_not_load_training_stack():
    import subprocess
    subprocess.run([sys.executable,'-c',"import ufc_env,sys; assert 'torch' not in sys.modules; assert 'stable_baselines3' not in sys.modules"],check=True)

def test_low_level_trace_snapshot_float_bits_and_readonly_observation(tmp_path):
    env=_core.FightEnv(0,1);env.reset(1);env.start_recording('float round trip','{}')
    smallest=np.nextafter(np.float32(0),np.float32(1))
    values=[np.float32(-0.),smallest,-smallest,np.finfo(np.float32).max,
            -np.finfo(np.float32).max,np.float32(.123456789)]
    for value in values:
        cmd=_core.FighterCommand();cmd.moveDir=float(value);env.step(cmd,_core.FighterCommand())
    snapshot=env.trace()
    assert snapshot['header']['native_seed']==1 and len(snapshot['steps'])==len(values)
    snapshot['steps'][0]['a'].moveDir=1
    assert np.signbit(env.trace()['steps'][0]['a'].moveDir)
    path=tmp_path/'float.ufctrace';env.save_trace(str(path))
    assert _core.replay_and_verify(str(path))['verified']
    lines=path.read_text().splitlines();start=lines.index('---')+1
    for value,line in zip(values,lines[start:]):
        assert np.float32(float(line.split()[0])).tobytes()==value.tobytes()
    with pytest.raises(AttributeError):env.observe().fighters[0].health=0
    controller=_core.NativeController(_core.FightStyle.PressureBoxer,_core.Difficulty.Normal,False,1)
    assert isinstance(controller.act(env,0),_core.FighterCommand)


def test_watch_wait_returns_game_exit_code(tmp_path, monkeypatch):
    from ufc_env.watch import main

    trace = tmp_path / 'match.ufctrace'; trace.touch()
    game = tmp_path / 'game.exe'; game.touch()
    calls = []

    class FakeProcess:
        def __init__(self, args, **kwargs):
            calls.append((args, kwargs))

        def wait(self):
            return 3   # the game reports a state-hash mismatch

    monkeypatch.setattr('ufc_env.watch.subprocess.Popen', FakeProcess)
    assert main([str(trace), '--game', str(game), '--speed', '4', '--wait']) == 3
    args, kwargs = calls[0]
    assert args == [str(game.resolve()), '--replay', str(trace.resolve()), '--replay-speed', '4.0', '--replay-exit']
    assert kwargs['cwd'] == game.resolve().parent
