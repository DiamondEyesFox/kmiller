#!/usr/bin/env python3
"""Protected manual Wayland trial; not normal desktop-integration acceptance.

Only new test storage is writable. Host Wayland/clipboard is shared, not the
host D-Bus or devices. Use only synthetic fixture data in clipboard operations.
No cleanup, no unsandboxed fallback, no job-UI suppression.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from qa_isolated_session import CONFIG


def main():
    check_only = '--check-only' in sys.argv[1:]
    diagnostic_test = '--diagnostic-test' in sys.argv[1:]
    argv = [a for a in sys.argv[1:] if a not in ('--check-only', '--diagnostic-test')]
    if len(argv) != 1:
        raise SystemExit('usage: qa_native_trial.py [--check-only] ABSOLUTE_BINARY')
    binary = Path(argv[0]).resolve(strict=True)
    bwrap = shutil.which('bwrap')
    if not bwrap or not os.access(binary, os.X_OK):
        raise SystemExit('Refused: executable and Bubblewrap required')
    display = os.environ.get('WAYLAND_DISPLAY', '')
    runtime = os.environ.get('XDG_RUNTIME_DIR', '')
    if not display or not runtime:
        raise SystemExit('Refused: no existing Wayland session')
    socket = Path(display) if display.startswith('/') else Path(runtime) / display
    if not socket.is_socket():
        raise SystemExit('Refused: Wayland socket unavailable')
    root = Path(tempfile.mkdtemp(prefix='kmiller-native-safe-')).resolve()
    work = root / 'work'
    for part in ('home', 'config/DiamondEyesFox', 'cache', 'data', 'runtime',
                 'files/source', 'files/destination'):
        (work / part).mkdir(mode=0o700, parents=True, exist_ok=True)
    source_config = Path.home() / '.config/DiamondEyesFox/KMiller.conf'
    if source_config.is_file():
        shutil.copy2(source_config, work / 'config/DiamondEyesFox/KMiller.conf')
    fixture = work / 'files'
    for name, text in {
        'source/collision.txt': 'NEW SOURCE CONTENT — synthetic KMiller fixture\n',
        'destination/collision.txt': 'ORIGINAL DESTINATION — preserve on Cancel\n',
        'source/undo-copy.txt': 'Synthetic nonconflicting copy and undo fixture\n',
    }.items():
        (fixture / name).write_text(text)
    baseline = {str(p.relative_to(fixture)): hashlib.sha256(p.read_bytes()).hexdigest()
                for p in fixture.rglob('*') if p.is_file()}
    (root / 'baseline.json').write_text(json.dumps(baseline, indent=2))
    sentinel = root / 'protected-sentinel.txt'
    sentinel.write_text('unchanged\n')
    (work / 'escape-link').symlink_to(sentinel)
    config = work / 'session.conf'
    config.write_text(CONFIG)
    env = {'PATH': '/usr/bin:/bin', 'LANG': 'C.UTF-8',
           'HOME': str(work / 'home'), 'TMPDIR': str(work),
           'XDG_CONFIG_HOME': str(work / 'config'),
           'XDG_CACHE_HOME': str(work / 'cache'), 'XDG_DATA_HOME': str(work / 'data'),
           'XDG_RUNTIME_DIR': str(work / 'runtime'),
           'WAYLAND_DISPLAY': str(work / 'runtime/native-wayland'),
           'QT_QPA_PLATFORM': 'wayland', 'QT_QUICK_BACKEND': 'software',
           'QT_ACCESSIBILITY': '0', 'NO_AT_BRIDGE': '1',
           'DBUS_SYSTEM_BUS_ADDRESS': 'unix:path=' + str(work / 'runtime/no-system-bus')}
    if diagnostic_test:
        # Native QtTest's longer application name can exceed Unix socket path
        # limits under the retained evidence root. /tmp here is private tmpfs.
        env['XDG_RUNTIME_DIR'] = '/tmp/qa-runtime'
        env['TMPDIR'] = '/tmp'
    args = [bwrap, '--unshare-all', '--die-with-parent', '--new-session',
            '--cap-drop', 'ALL', '--ro-bind', '/', '/', '--tmpfs', '/run',
            '--tmpfs', '/tmp', '--perms', '0700', '--dir', '/tmp/qa-runtime',
            '--proc', '/proc', '--dev', '/dev',
            '--ro-bind', str(root), str(root), '--bind', str(work), str(work),
            '--ro-bind', str(socket), env['WAYLAND_DISPLAY'],
            '--chdir', str(fixture), '--', 'dbus-run-session',
            '--config-file=' + str(config), '--']
    print('Protected native trial: ' + str(root), flush=True)
    probe = '''import errno, os, pathlib, subprocess, sys
w=pathlib.Path(sys.argv[1]); s=pathlib.Path(sys.argv[2])
assert os.statvfs('/').f_flag & os.ST_RDONLY
assert 'KMILLER_DISABLE_JOB_UI' not in os.environ
p=w/'probe'; p.write_text('test'); p.unlink()
for t in (s, w/'escape-link'):
    try: t.write_text('UNEXPECTED')
    except OSError as e: assert e.errno in (errno.EROFS,errno.EACCES,errno.EPERM)
    else: raise RuntimeError('write escaped')
try: s.unlink()
except OSError as e: assert e.errno in (errno.EROFS,errno.EACCES,errno.EPERM)
else: raise RuntimeError('delete escaped')
assert s.read_text()=='unchanged\\n'
assert not pathlib.Path('/run/dbus/system_bus_socket').exists()
assert not pathlib.Path('/dev/nvme0n1').exists()
r=subprocess.run(['dbus-send','--session','--print-reply','--reply-timeout=2000',
 '--dest=org.freedesktop.DBus','/org/freedesktop/DBus',
 'org.freedesktop.DBus.ListActivatableNames'],capture_output=True,text=True,timeout=5)
assert r.returncode==0 and 'org.kde.kded6' not in r.stdout and 'org.freedesktop.portal.Desktop' not in r.stdout
print('PASS: read-only host, private fixtures, protected sentinel, no host bus/device; native job UI enabled')
'''
    result = subprocess.run(args + [sys.executable, '-c', probe, str(work), str(sentinel)], env=env)
    if result.returncode or sentinel.read_text() != 'unchanged\n':
        raise SystemExit('Refused: native containment preflight failed')
    if check_only:
        return
    metadata = {'root': str(root), 'fixture': str(fixture), 'binary': str(binary),
                'binary_sha256': hashlib.sha256(binary.read_bytes()).hexdigest(),
                'host_config_sha256': hashlib.sha256(source_config.read_bytes()).hexdigest()
                if source_config.is_file() else None}
    if diagnostic_test:
        env['WAYLAND_DEBUG'] = 'client'
    with (root / 'native.log').open('w') as log:
        command = ([str(binary)] if diagnostic_test else
                   [str(binary), '--path', str(fixture), '--app-id', 'kmiller-safe-native'])
        child = subprocess.Popen(args + command, env=env,
                                 stdout=log, stderr=subprocess.STDOUT)
        metadata['launcher_pid'] = child.pid
        (root / 'launch.json').write_text(json.dumps(metadata, indent=2))
        print('Launcher PID: ' + str(child.pid), flush=True)
        result = child.wait()
    if sentinel.read_text() != 'unchanged\n':
        raise SystemExit('ERROR: protected sentinel changed')
    print('Native exit: ' + str(result), flush=True)
    raise SystemExit(result)


if __name__ == '__main__':
    main()
