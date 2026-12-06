"""Installed-package setup and trace selection without relying on mutable match numbers."""
import json
from pathlib import Path

import pytest

from ufc_env.evaluation import (load_config, main, run_evaluation, schedule,
                                trace_selected)


def test_installed_package_init_and_plan(tmp_path):
    config = tmp_path / 'first.toml'
    plan = tmp_path / 'plan.json'
    assert main(['init', '--out', str(config)]) == 0
    assert main(['plan', str(config), '--out', str(plan)]) == 0
    result = json.loads(plan.read_text())
    assert result['matches'] == 2 and result['duplicate_configurations'] == 0
    assert all(j['trace_selector'] == 'gameplay:' + j['gameplay_id'] for j in result['jobs'])
    with pytest.raises(FileExistsError):
        main(['init', '--out', str(config)])
    with pytest.raises(FileExistsError):
        main(['plan', str(config), '--out', str(plan)])


def test_gameplay_selector_survives_seed_order_change(tmp_path):
    config_path = tmp_path / 'config.toml'
    main(['init', '--out', str(config_path)])
    config = load_config(config_path)
    config['max_steps'] = 2
    config['seeds'] = [5, 6]
    target = schedule(config)[0]
    selector = 'gameplay:' + target['gameplay_id']
    config['record_traces'] = [selector]
    config['seeds'] = [6, 5]
    jobs = schedule(config)
    selected = [j for j in jobs if trace_selected(config['record_traces'], j)]
    assert len(selected) == 1 and selected[0]['root_seed'] == 5
    assert selected[0]['id'] != target['id']
    manifest = run_evaluation(config, tmp_path / 'run')
    assert manifest['status'] == 'complete'
    traces = list((tmp_path / 'run' / 'traces').glob('*.ufctrace'))
    assert [p.stem for p in traces] == [selected[0]['id']]


def test_unknown_trace_selector_rejected_before_execution(tmp_path):
    path = tmp_path / 'config.toml'
    main(['init', '--out', str(path)])
    config = load_config(path)
    config['record_traces'] = ['gameplay:' + '0' * 64]
    with pytest.raises(ValueError, match='Unknown trace selector'):
        schedule(config)
