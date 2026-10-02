#!/usr/bin/env python3
"""Run only inside qa_isolated_session.py; no real mount requests."""
import os
import subprocess

assert 'DISPLAY' not in os.environ and 'WAYLAND_DISPLAY' not in os.environ
assert os.environ['QT_QPA_PLATFORM'] == 'offscreen'

def call(*args):
    return subprocess.run(['dbus-send', '--print-reply', '--reply-timeout=2000', *args],
                          text=True, capture_output=True, timeout=5)

r = call('--session', '--dest=org.freedesktop.DBus', '/org/freedesktop/DBus',
         'org.freedesktop.DBus.ListActivatableNames')
assert r.returncode == 0, r.stderr
assert 'org.kde.kded6' not in r.stdout and 'org.freedesktop.portal.Desktop' not in r.stdout
r = call('--session', '--dest=org.freedesktop.DBus', '/org/freedesktop/DBus',
         'org.freedesktop.DBus.StartServiceByName', 'string:org.kde.kded6', 'uint32:0')
assert r.returncode != 0 and 'ServiceUnknown' in r.stderr, r.stderr
r = call('--system', '--dest=org.freedesktop.DBus', '/org/freedesktop/DBus',
         'org.freedesktop.DBus.ListNames')
assert r.returncode != 0 and 'no-system-bus' in r.stderr, r.stderr
print('PASS: host displays absent; kded activation unavailable; system bus inaccessible')
