#!/usr/bin/env python3
"""Check handoff timing without accessing USB or a phone."""
import importlib.util
from pathlib import Path
import sys
from types import SimpleNamespace
from unittest.mock import patch

path = Path(__file__).with_name('wait-unlocked-handoff.py')
spec = importlib.util.spec_from_file_location('handoff', path)
handoff = importlib.util.module_from_spec(spec)
spec.loader.exec_module(handoff)
arguments = [str(path), 'TEST', '--boot-start-monotonic', '100']

with patch.object(sys, 'argv', arguments), \
     patch.object(handoff.time, 'monotonic', return_value=200), \
     patch.object(handoff.subprocess, 'run') as run:
    try:
        handoff.main()
        raise AssertionError('Expired boot accepted')
    except SystemExit as error:
        assert 'expired' in str(error)
    run.assert_not_called()

for slow in (False, True):
    now = [100.0]
    commands = []

    def run(arguments, **kwargs):
        command = arguments[3:]
        commands.append(command)
        output = ''
        if command == ['getvar', 'product']:
            output = 'product: xnuloader\n'
        elif command == ['getvar', 'result']:
            output = 'result: menu-ios-running\n'
        elif command[0] == 'get_staged':
            Path(command[1]).write_text(
                'UMI passcode observer: UI_locked=0 has_passcode=1 '
                'authenticated=1 effectively_locked=0\n')
            if slow:
                now[0] = 186.0
        return SimpleNamespace(stdout=output)

    with patch.object(sys, 'argv', arguments), \
         patch.object(handoff.time, 'monotonic', side_effect=lambda: now[0]), \
         patch.object(handoff.subprocess, 'run', side_effect=run):
        try:
            handoff.main()
            assert not slow
        except SystemExit as error:
            assert slow and 'expired' in str(error)
    assert (['oem', 'pair-usb'] in commands) == (not slow)

print('PASS: expired boot and slow capture retain USB; timely authenticated boot hands off')
