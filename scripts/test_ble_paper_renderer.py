#!/usr/bin/env python3
"""Replay the BLE paper frontend with production scene/text/profile providers.

Requires compatible System-Apps and Drivers source checkouts and a host C
compiler with address/undefined sanitizer support. No hardware is accessed.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

from test_ble_shared_renderer import run as shared_renderer

ROOT = Path(__file__).resolve().parents[1]
SUMMARY = ROOT / 'build/ble-paper-renderer/summary.json'
REQUIRED = {
    'System-Apps': ('scripts/build_scene_services.py',
                    'lib/PortableApps/include/PortableApps.h',
                    'lib/PortableApps/src/adapter.c',
                    'Services/scene_host/host.c', 'Services/text_input/host.c',
                    'Services/scene_profile/profile.c'),
    'Drivers': ('Drivers/ble_sensors/driver.c', 'sdk/driver'),
}


def dependency(path, label):
    path = path.expanduser().resolve()
    missing = [name for name in REQUIRED[label] if not (path / name).exists()]
    if missing:
        raise ValueError(f'{label} checkout {path} is missing: {", ".join(missing)}')
    return path


def revision(path):
    result = subprocess.run(['git', '-C', str(path), 'rev-parse', 'HEAD'],
                            capture_output=True, text=True, check=True)
    return result.stdout.strip()


def write_receipt(system, drivers, cases):
    # This records only cases returned by this invocation, never stale glob results.
    rows = []
    for case in cases:
        frames = []
        for path in case['frames']:
            raw = path.read_bytes()
            frames.append({'path': str(path.relative_to(ROOT)),
                           'sha256': hashlib.sha256(raw).hexdigest()})
        rows.append({'scene': case['scene'], 'sanitized': case['sanitized'],
                     'frames': frames, 'log': str(case['log'].relative_to(ROOT))})
    if not rows or any(not row['frames'] for row in rows):
        raise ValueError('Renderer returned no frame evidence')
    receipt = {
        'schema': 1, 'scope': 'paper shared-provider host replay; no native custody or hardware qualification',
        'sources': {name: {'path': str(path), 'revision': revision(path)}
                    for name, path in [('utilities', ROOT), ('system_apps', system),
                                       ('drivers', drivers)]},
        'sanitizers': os.environ.get('BLE_SANITIZERS', 'address,undefined'),
        'cases': rows,
    }
    SUMMARY.parent.mkdir(parents=True, exist_ok=True)
    SUMMARY.write_text(json.dumps(receipt, indent=2) + '\n')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--system-apps', required=True, type=Path)
    parser.add_argument('--drivers', type=Path,
                        help='Drivers checkout; defaults to DRIVERS or a sibling RiscRTE-Drivers checkout')
    args = parser.parse_args(argv)
    # A failed rerun must not leave an old success receipt behind.
    SUMMARY.unlink(missing_ok=True)
    try:
        system = dependency(args.system_apps, 'System-Apps')
        drivers = dependency(args.drivers or Path(os.environ.get(
            'DRIVERS') or system.parent / 'RiscRTE-Drivers'), 'Drivers')
        cases = shared_renderer(system, drivers, paper=True)
        write_receipt(system, drivers, cases)
    except (OSError, ValueError, AssertionError, ImportError,
            subprocess.SubprocessError) as error:
        print(f'BLE paper renderer failed: {error}', file=sys.stderr)
        return 1
    print(f'BLE paper renderer: {len(cases)} replays passed; receipt: {SUMMARY}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
