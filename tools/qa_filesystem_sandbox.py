#!/usr/bin/env python3
"""Run QA with the host read-only. Requires bubblewrap; never falls back.

Only a fresh generated work directory is writable on the host. Private /tmp,
/run and /dev are disposable namespace storage. This is write containment,
not a confidentiality sandbox: host files remain readable. No native GUI.
"""
import os
import json
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import tempfile


def main():
    if sys.argv[1:] == ['--verify-boundary']:
        work = Path(os.environ.get('KMILLER_QA_SANDBOX_ROOT', '/nonexistent'))
        if not (os.statvfs('/').f_flag & os.ST_RDONLY):
            raise SystemExit('QA refused: host root is not read-only')
        if not work.is_dir() or os.statvfs(work).f_flag & os.ST_RDONLY:
            raise SystemExit('QA refused: private writable root missing')
        if Path('/run/dbus/system_bus_socket').exists():
            raise SystemExit('QA refused: host system bus is exposed')
        return
    if len(sys.argv) < 2:
        raise SystemExit('usage: qa_filesystem_sandbox.py COMMAND [ARG ...]')
    bwrap = shutil.which('bwrap')
    if not bwrap:
        raise SystemExit('QA refused: bubblewrap is required; no unsafe fallback')
    # Never accept an existing user-selected writable root.
    root = Path(tempfile.mkdtemp(prefix='kmiller-safe-')).resolve()
    work = root / 'work'
    work.mkdir(mode=0o700)
    nonce = secrets.token_hex(32)
    work_stat = work.stat()
    manifest = work / '.kmiller-qa-sandbox.json'
    manifest.write_text(json.dumps({
        'version': 1,
        'root': str(work),
        'nonce': nonce,
        'device': str(work_stat.st_dev),
        'inode': str(work_stat.st_ino),
    }, sort_keys=True) + '\n')
    manifest.chmod(0o600)
    sentinel = root / 'outside-writable-root.txt'
    sentinel.write_text('untouched sentinel\n')
    (work / 'outside-link').symlink_to(sentinel)
    env = {'PATH': '/usr/bin:/bin', 'LANG': 'C.UTF-8',
           'HOME': str(work / 'home'), 'TMPDIR': str(work),
           'XDG_CONFIG_HOME': str(work / 'config'),
           'XDG_CACHE_HOME': str(work / 'cache'),
           'XDG_DATA_HOME': str(work / 'data'),
           'XDG_RUNTIME_DIR': str(work / 'runtime'),
           'QT_QPA_PLATFORM': 'offscreen', 'QT_ACCESSIBILITY': '0',
           'NO_AT_BRIDGE': '1', 'KMILLER_DISABLE_JOB_UI': '1',
           'KMILLER_QA_KEEP': '1', 'KMILLER_QA_SANDBOX_ROOT': str(work),
           'KMILLER_QA_SANDBOX_NONCE': nonce,
           'KMILLER_QA_EVIDENCE_DIR': str(work / 'evidence')}
    for folder in ('home', 'config', 'cache', 'data', 'runtime'):
        (work / folder).mkdir(mode=0o700)
    args = [bwrap, '--unshare-all', '--die-with-parent', '--new-session',
            '--cap-drop', 'ALL', '--ro-bind', '/', '/', '--tmpfs', '/run',
            '--tmpfs', '/tmp', '--proc', '/proc', '--dev', '/dev',
            '--ro-bind', str(root), str(root), '--bind', str(work), str(work),
            '--chdir', str(work), '--']
    print('Preserved filesystem sandbox: ' + str(root), flush=True)
    # Probe only generated fixtures. An unexpected success is a hard failure.
    probe = '''import errno, os, pathlib, sys
w = pathlib.Path(sys.argv[1]); s = pathlib.Path(sys.argv[2])
p = w / 'writable-probe'; p.write_text('before'); p.write_text('after'); p.unlink()
for target in (s, w / 'outside-link'):
    try:
        with target.open('w') as f: f.write('UNEXPECTED')
    except OSError as e:
        assert e.errno in (errno.EROFS, errno.EACCES, errno.EPERM), e
    else: raise RuntimeError('write escaped sandbox')
try: s.unlink()
except OSError as e: assert e.errno in (errno.EROFS, errno.EACCES, errno.EPERM), e
else: raise RuntimeError('delete escaped sandbox')
assert s.read_text() == 'untouched sentinel\\n'
assert not pathlib.Path('/run/dbus/system_bus_socket').exists()
assert not pathlib.Path('/dev/nvme0n1').exists()
print('PASS: fixture writes allowed; outside overwrite/delete and symlink write blocked; host bus/device absent')
'''
    result = subprocess.run(args + [sys.executable, '-c', probe, str(work), str(sentinel)], env=env)
    if result.returncode or sentinel.read_text() != 'untouched sentinel\n':
        raise SystemExit('QA refused: filesystem containment probe failed')
    with (root / 'run.log').open('w') as log:
        result = subprocess.run(args + sys.argv[1:], env=env, stdout=log, stderr=subprocess.STDOUT)
    if sentinel.read_text() != 'untouched sentinel\n':
        raise SystemExit('QA failed: outside sentinel changed')
    print('QA command exit: ' + str(result.returncode), flush=True)
    print('Evidence: ' + str(root / 'run.log'), flush=True)
    raise SystemExit(result.returncode)


if __name__ == '__main__':
    main()
