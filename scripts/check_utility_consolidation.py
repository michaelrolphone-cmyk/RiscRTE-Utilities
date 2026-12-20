#!/usr/bin/env python3
"""Check the 20 utility review trees and optionally inventory every source change."""
import argparse
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / 'docs/consolidation/sources.json'


def git(*args):
    return subprocess.check_output(['git', *args], cwd=ROOT)


def tree(revision):
    files = {}
    for record in git('ls-tree', '-r', '-z', revision).decode().split('\0'):
        if record:
            identity, path = record.split('\t', 1)
            files[path] = identity
    return files


def inventory():
    manifest = json.loads(SOURCES.read_text())
    current = tree('HEAD')
    identities = set(current.values())
    result = {}
    git('merge-base', '--is-ancestor', manifest['main'], 'HEAD')
    for pr in manifest['pull_requests']:
        number, head, fork = pr['pr'], pr['head'], pr['fork']
        git('merge-base', '--is-ancestor', head, 'HEAD')
        git('merge-base', '--is-ancestor', fork, head)
        if git('rev-parse', head + '^{tree}').decode().strip() != pr['tree']:
            raise ValueError(f"PR #{number} tree changed")
        before, original = tree(fork), tree(head)
        changes = {}
        for path in sorted(before.keys() | original.keys()):
            value = original.get(path)
            if before.get(path) == value:
                continue
            status = 'different'
            if value == current.get(path):
                status = 'identical'
            elif value in identities:
                status = 'identical elsewhere'
            changes[path] = {'original': value, 'current': current.get(path), 'comparison': status}
        if len(changes) != pr['changes'] or number in result:
            raise ValueError(f"PR #{number} change list mismatch or duplicate")
        result[number] = changes
    if len(result) != 20:
        raise ValueError("Expected twenty utility pull requests")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--inventory', type=Path)
    args = parser.parse_args()
    report = inventory()
    if args.inventory:
        args.inventory.parent.mkdir(parents=True, exist_ok=True)
        args.inventory.write_text(json.dumps(report, indent=2) + '\n')
    print(f"Verified {len(report)} original review trees and {sum(map(len, report.values()))} path changes")


if __name__ == '__main__':
    main()
