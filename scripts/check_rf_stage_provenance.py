#!/usr/bin/env python3
"""Check frozen RF token stages independently of the legacy parity verdict."""
import argparse
import json
from pathlib import Path
import re


def check(report, lock):
    if report.get('schema') != 1 or lock.get('schema') != 1:
        raise ValueError('Unsupported RF provenance schema')
    for observed, expected in (
        ('system_revision', 'system_revision'),
        ('baseline_revision', 'historical_revision'),
        ('predecessor_revision', 'predecessor_revision'),
    ):
        if report.get(observed) != lock[expected]:
            raise ValueError(f'Wrong {observed}')
    if report['archived_reference']['reviewed_source_revision'] != lock['reviewed_revision']:
        raise ValueError('Wrong reviewed source revision')

    expected_profiles = lock['profiles']
    profiles = report['parity']
    keys = [(entry['source'], tuple(entry['defines'])) for entry in expected_profiles]
    if len(keys) != 9 or len(set(keys)) != 9 or len(profiles) != 9:
        raise ValueError('RF provenance requires nine distinct profiles')
    for profile, expected in zip(profiles, expected_profiles):
        if (profile['source'], profile['defines']) != (expected['source'], expected['defines']):
            raise ValueError('RF profile identity or order mismatch')
        historical, reviewed, predecessor = (
            expected[key] for key in ('historical', 'reviewed', 'predecessor'))
        if len({historical, reviewed, predecessor}) != 3 or not all(
            re.fullmatch('[0-9a-f]{64}', value) for value in (historical, reviewed, predecessor)
        ):
            raise ValueError('RF lock must contain three distinct exact stage hashes')
        pairs = {
            'historical-to-reviewed': (historical, reviewed),
            'reviewed-to-predecessor': (reviewed, predecessor),
            'predecessor-to-candidate': (predecessor, predecessor),
        }
        if set(profile['attribution']) != set(pairs):
            raise ValueError('Unexpected or missing RF stage')
        for stage, (left, right) in pairs.items():
            record = profile['attribution'][stage]
            if (record['before_sha256'], record['after_sha256']) != (left, right) or (
                record['token_identical'] is not (left == right)
            ):
                raise ValueError(f"{profile['source']} {profile['defines']}: {stage} changed")
        if (profile['before_sha256'], profile['after_sha256']) != (historical, predecessor) or (
            profile['token_identical'] is not False
        ):
            raise ValueError('Legacy mismatch must remain visible in attribution')
    return len(profiles)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('report', type=Path)
    parser.add_argument('lock', type=Path)
    args = parser.parse_args()
    count = check(json.loads(args.report.read_text()), json.loads(args.lock.read_text()))
    print(f'Checked {count} exact RF stage profiles; separate legacy parity verdict unchanged.')
