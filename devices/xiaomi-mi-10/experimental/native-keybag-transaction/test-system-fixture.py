#!/usr/bin/env python3
"""Verify packaging isolation using local fixture inputs; never boot a device."""
import argparse
import hashlib
from pathlib import Path
import plistlib
import subprocess
import tempfile

p = argparse.ArgumentParser(description=__doc__)
for name in ('base', 'daemon', 'binaries', 'entitlements'):
    p.add_argument('--' + name, required=True, type=Path)
a = p.parse_args()
source = Path(__file__).resolve().parent
ui_jobs = {
    'LaunchDaemons/com.apple.SpringBoard.plist',
    'LaunchDaemons/com.apple.PosterBoard.plist',
    'LaunchDaemons/com.hakios.demo.plist',
    'LaunchDaemons/com.hakios.umi-pair-screen-test.plist',
}
def fingerprint(root):
    return {str(f.relative_to(root)): hashlib.sha256(f.read_bytes()).hexdigest()
            for f in root.rglob('*') if f.is_file() and not f.is_symlink()}

before = fingerprint(a.base)
assert ui_jobs <= before.keys(), 'Use the complete interactive input fixture'
with tempfile.TemporaryDirectory(prefix='umi-fixture-pack-') as directory:
    cases = (
        ('backend', [], []),
        ('ui', ['--ui-diagnostics'], []),
        ('rearm', ['--rearm-shared-retry', '--gate-probe'], ['--rearm']),
        ('faults', ['--fault-shared-retry', '--gate-probe'], ['--faults']),
        ('commit-fault', ['--commit-fault-shared-retry', '--gate-probe'], ['--commit-fault']),
        ('committed-restart', ['--verify-committed-restart'], ['--committed-restart']),
    )
    for case, pack_arguments, probe_arguments in cases:
        output = Path(directory) / case
        interactive = case == 'ui'
        command = ['python3', str(source / 'prepare-system-fixture.py')]
        for name in ('base', 'daemon', 'binaries', 'entitlements'):
            command += ['--' + name, str(getattr(a, name))]
        command += ['--output', str(output)]
        subprocess.run(command + pack_arguments, check=True)
        manifest = {line.split('\t')[-1] for line in Path(str(output)+'.manifest').read_text().splitlines()}
        for name in ui_jobs:
            assert (output / name).exists() == interactive, name
            assert (name in manifest) == interactive, name
        job = plistlib.loads((output / 'LaunchDaemons/com.hakios.umi-system-service-fixture.plist').read_bytes())
        assert job['ProgramArguments'] == ['/redwood/bin/umi-system-service-test'] + probe_arguments
        service = plistlib.loads((output / 'LaunchDaemons/com.apple.mobile.keybagd.plist').read_bytes())
        assert 'com.apple.mobile.keybagd.xpc' in service['MachServices']
        if case in ('faults', 'commit-fault', 'committed-restart'):
            assert service['KeepAlive'] == {'SuccessfulExit': False}
        assert service['EnvironmentVariables'].get('UMI_TXN_GATE_PROBE') == ('1' if '--gate-probe' in pack_arguments else None)
        after = fingerprint(output)
        for name, digest in before.items():
            if name.startswith('lib/') and name in after and name != 'lib/umi-native-txn.dylib':
                assert after[name] == digest, name
        assert fingerprint(a.base) == before, 'Input helper was modified'
print('PASS: default backend excludes UI jobs; explicit diagnosis retains UI; original libraries and input helper unchanged')
