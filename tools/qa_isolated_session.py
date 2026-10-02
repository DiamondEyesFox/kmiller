#!/usr/bin/env python3
"""Headless QA bus boundary, not a filesystem/security sandbox.

No host service activation directories; no host system bus or display route.
Applies environment BEFORE starting dbus-daemon, not merely to its client.
"""
import os
from pathlib import Path
import sys
import tempfile

CONFIG = '''<busconfig>
  <type>session</type>
  <listen>unix:tmpdir=/tmp</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow send_destination="*"/>
    <allow receive_sender="*"/>
    <allow own="*"/>
  </policy>
</busconfig>
'''


def main():
    if len(sys.argv) < 3:
        raise SystemExit('usage: qa_isolated_session.py QA_ROOT COMMAND [ARG ...]')
    root = Path(sys.argv[1]).resolve(strict=True)
    env = os.environ.copy()
    for key in ('DBUS_SESSION_BUS_ADDRESS', 'DBUS_SESSION_BUS_PID',
                'DBUS_STARTER_ADDRESS', 'DBUS_STARTER_BUS_TYPE',
                'DISPLAY', 'WAYLAND_DISPLAY', 'WAYLAND_SOCKET',
                'SESSION_MANAGER', 'AT_SPI_BUS_ADDRESS', 'XAUTHORITY'):
        env.pop(key, None)
    for key, folder in {'HOME': 'home', 'XDG_CONFIG_HOME': 'config',
                        'XDG_CACHE_HOME': 'cache', 'XDG_DATA_HOME': 'data',
                        'XDG_RUNTIME_DIR': 'runtime'}.items():
        path = root / folder
        path.mkdir(mode=0o700, parents=True, exist_ok=True)
        env[key] = str(path)
    # Empty private directory ensures a nonexistent socket, rather than
    # falling back to /run/dbus/system_bus_socket (UDisks/Polkit).
    isolated = Path(tempfile.mkdtemp(prefix='bus-', dir=root / 'runtime'))
    env['DBUS_SYSTEM_BUS_ADDRESS'] = 'unix:path=' + str(isolated / 'no-system-bus')
    env['QT_QPA_PLATFORM'] = 'offscreen'
    env['QT_ACCESSIBILITY'] = '0'
    env['NO_AT_BRIDGE'] = '1'
    env['KMILLER_DISABLE_JOB_UI'] = '1'
    config = isolated / 'session.conf'
    config.write_text(CONFIG)
    os.execvpe('dbus-run-session', ['dbus-run-session', '--config-file=' + str(config),
                                  '--', *sys.argv[2:]], env)


if __name__ == '__main__':
    main()
