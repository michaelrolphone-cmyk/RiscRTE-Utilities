#!/usr/bin/env python3
"""Focused production RF/shared-client safety, Home routing and opt-out parity.

Host rendering, physical RF, and hardware input delivery are not simulated.
The suite runs separate normal, AddressSanitizer and UndefinedBehaviorSanitizer
executables. Restricted executors may need ASAN_OPTIONS=detect_leaks=0; caller
sanitizer settings are preserved and recorded rather than silently weakened.
"""
import argparse
import difflib
import hashlib
import json
import os
from pathlib import Path
from shared_input_parity_reference import Reference, blob_hash
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def run(command, **kwargs):
    result = subprocess.run(command, timeout=180, capture_output=True, text=True, **kwargs)
    if result.returncode:
        print(result.stdout, end='')
        print(result.stderr, end='')
        result.check_returncode()
    return result


def digest(data):
    return hashlib.sha256(data).hexdigest()


def reviewed_temporal_format_only(baseline, candidate):
    """Verify exact known display edits while still fencing all custody bytes."""
    manifest = (ROOT / 'test/shared_input_parity/evolution-v1.json').read_bytes()
    if blob_hash(manifest) != '60471f6de51a01eacf82c4a1a2cc8c288c84e5c1':
        return False
    entry = next(item for item in json.loads(manifest)['references']['rf']['files']
                 if item['path'] == 'Apps/rf_temporal_app.inc')
    if blob_hash(baseline) != entry['before_git_blob_sha1']:
        return False
    lines = baseline.decode().splitlines(keepends=True)
    # The custody hunk is deliberately NOT selected. The allowlist is the
    # include and the three reviewed display-only lines; no ignored regions.
    for hunk in reversed(entry['hunks']):
        start, old, new = hunk['start'], hunk['old'], hunk['new']
        if start not in (0, 229, 236, 241):
            continue
        if lines[start:start + len(old)] != old:
            return False
        lines[start:start + len(old)] = (
            ['#ifdef PORTABLE_RF_SHARED_CANVAS\n'] + new +
            (['#else\n'] + old if old else []) + ['#endif\n'])
    return ''.join(lines).encode() == candidate


def revision(tree):
    return run(['git', '-C', str(tree), 'rev-parse', 'HEAD']).stdout.strip()


def preprocess(tree, system, source, defines):
    command = [os.environ.get('CC', 'cc'), '-E', '-P', '-std=c11']
    command += ['-D' + define for define in defines]
    command += ['-I' + str(system / 'lib/PortableApps/include'),
                '-I' + str(system / 'lib/NativeApps/include'), 'Apps/' + source]
    data = run(command, cwd=tree).stdout
    # Preserve all literal contents. Formatting around #if/#else branches is
    # irrelevant; string/character literal tokens and numeric tokens are not.
    # Maximal-munch preprocessing numbers and punctuators matter: for example,
    # 1.0 differs from 1 . 0 and ++ differs from + + even after whitespace removal.
    tokens = re.findall(
        r'(?:u8|u|U|L)?"(?:\\.|[^"\\])*"|(?:u|U|L)?\'(?:\\.|[^\'\\])*\'|'
        r'(?:[0-9]|\.[0-9])(?:[eEpP][+-]|[A-Za-z_0-9.])*|[A-Za-z_$][A-Za-z_0-9$]*|'
        r'%:%:|>>=|<<=|\.\.\.|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||'
        r'\*=|/=|%=|\+=|-=|&=|\^=|\|=|##|<:|:>|<%|%>|%:|[^\s]', data)
    return '\n'.join(tokens).encode()


def token_comparison(before, after):
    result = {'token_identical': before == after,
              'before_sha256': digest(before), 'after_sha256': digest(after)}
    if before != after:
        left, right = before.decode().splitlines(), after.decode().splitlines()
        index = next((i for i, pair in enumerate(zip(left, right)) if pair[0] != pair[1]),
                     min(len(left), len(right)))
        result['first_difference'] = {'index': index, 'before': left[index:index+6],
                                      'after': right[index:index+6]}
    return result


def record_attribution(output, source, defines, before, reviewed, prior, candidate):
    """Keep exact token deltas visible; this evidence never changes pass/fail."""
    label = source.removesuffix('.c') + '-' + digest(json.dumps(defines).encode())[:12]
    stages = [('historical-to-reviewed', before, reviewed),
              ('reviewed-to-predecessor', reviewed, prior),
              ('predecessor-to-candidate', prior, candidate)]
    evidence = {}
    for stage, left, right in stages:
        if left is None or right is None:
            continue
        result = token_comparison(left, right)
        if not result['token_identical']:
            name = label + '-' + stage + '.diff'
            (output / name).write_text(''.join(difflib.unified_diff(
                left.decode().splitlines(keepends=True),
                right.decode().splitlines(keepends=True),
                fromfile=stage.split('-to-')[0], tofile=stage.split('-to-')[1])))
            result['diff'] = name
        evidence[stage] = result
    return evidence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--system-apps', required=True, type=Path)
    parser.add_argument('--baseline-utilities', type=Path,
                        help='Published Spectrum migration; RF opt-out and Audio both modes must match')
    parser.add_argument('--predecessor-utilities', type=Path,
                        help='Optional exact pre-change snapshot to localize parity drift')
    parser.add_argument('--record-attribution', action='store_true',
                        help='Archive reviewed migration and remaining exact token deltas without relaxing parity')
    parser.add_argument('--current-stage', action='store_true',
                        help='Qualify the exact locked predecessor stage and current behavior; retain the distinct historical literal verdict')
    parser.add_argument('--output', type=Path, default=ROOT / 'build/rf-shared-input-safety')
    args = parser.parse_args()
    if args.current_stage and not (args.baseline_utilities and args.predecessor_utilities and args.record_attribution):
        parser.error('--current-stage requires both exact references and --record-attribution')
    system = args.system_apps.resolve()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    fixture = ROOT / 'test/native_apps/rf_shared_input_safety_test.c'
    source_names = ('Apps/rf_application.inc', 'Apps/context_signal_library.inc',
                    'Apps/audio_spectrum.c', 'Apps/waterfall.c')
    source_hashes = {name: digest((ROOT / name).read_bytes()) for name in source_names}
    report = {'schema': 1, 'hardware_verified': False,
              'fixture_sha256': digest(fixture.read_bytes()),
              'system_revision': revision(system), 'utilities_revision': revision(ROOT),
              'sanitizer_environment': {key: os.environ[key] for key in ('ASAN_OPTIONS', 'UBSAN_OPTIONS') if key in os.environ},
              'tests': [], 'parity': []}
    modes = [('normal', []),
             ('ASan', ['-fsanitize=address', '-fno-omit-frame-pointer', '-no-pie']),
             ('UBSan', ['-fsanitize=undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer'])]
    for mode, flags in modes:
        cases = [('watch', fixture, []),
                 ('continuous-resident-home', fixture, ['-DPORTABLE_RADIO_CONTINUOUS_CAPTURE', '-DPORTABLE_RESIDENT_SHELL_CLIENT', '-DRF_TEST_HOME_APP="default.elf"']),
                 ('app-data-scope', ROOT / 'test/native_apps/rf_app_data_scope_test.c', [])]
        for profile, source, defines in cases:
            target = output / ('rf-' + profile + '-' + mode.lower())
            command = [os.environ.get('CC', 'cc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                       *flags, *defines, '-I' + str(system / 'lib/PortableApps/include'),
                       '-I' + str(system / 'lib/NativeApps/include'), '-I' + str(ROOT / 'Apps'),
                       str(source), '-lm', '-o', str(target)]
            run(command)
            result = run([str(target)], env=os.environ.copy())
            print(f'{mode} / {profile}: {result.stdout}', end='')
            if result.stderr:
                print(result.stderr, end='')
            (output / (target.name + '.log')).write_text(result.stdout + result.stderr)
            report['tests'].append({'mode': mode, 'profile': profile, 'passed': True,
                                    'command': command, 'stdout': result.stdout})
    shared = preprocess(ROOT, system, 'waterfall.c', ['PORTABLE_RF_SHARED_TEXT_INPUT'])
    assert b'draw_keyboard' not in shared and b'keyboard_activate' not in shared and b'keyboard_before' not in shared
    assert b'portable_text_client_begin' in shared
    report['shared_local_keyboard_absent'] = True
    if args.baseline_utilities:
        baseline = args.baseline_utilities.resolve()
        report['baseline_revision'] = revision(baseline)
        profiles = [[], ['PORTABLE_NOVA_UI', 'PORTABLE_ALARM_CLIENT'],
                    ['PORTABLE_RADIO_CONTINUOUS_CAPTURE', 'PORTABLE_RESIDENT_POLICY',
                     'PORTABLE_CONTEXTS_CLIENT', 'PORTABLE_BLE_BROADCAST',
                     'PORTABLE_HOME_APP="default.elf"', 'PORTABLE_RETURN_APP="springboard.elf"']]
        predecessor = args.predecessor_utilities.resolve() if args.predecessor_utilities else None
        report['predecessor_revision'] = revision(predecessor) if predecessor else None
        reference = None
        if args.record_attribution:
            if not predecessor:
                parser.error('--record-attribution requires --predecessor-utilities')
            reference = Reference(baseline, 'rf')
            report['archived_reference'] = reference.evidence
        failures = []
        checks = [(source, flags) for source in ('waterfall.c', 'audio_spectrum.c') for flags in profiles]
        checks += [('audio_spectrum.c', flags + ['PORTABLE_SPECTRUM_SHARED_TEXT_INPUT']) for flags in profiles]
        for source, flags in checks:
            prior = None
            before = preprocess(baseline, system, source, flags)
            after = preprocess(ROOT, system, source, flags)
            rec = {'source': source, 'defines': flags, **token_comparison(before, after)}
            if predecessor:
                prior = preprocess(predecessor, system, source, flags)
                rec['historical_to_predecessor'] = token_comparison(before, prior)
                rec['predecessor_to_candidate'] = token_comparison(prior, after)
            if reference:
                reviewed = preprocess(reference.path, system, source, flags)
                rec['attribution'] = record_attribution(
                    output, source, flags, before, reviewed, prior, after)
            report['parity'].append(rec)
            print('RF parity '+json.dumps(rec), flush=True)
            if not rec['token_identical'] and not args.current_stage:
                failures.append(f'{source} historical preprocessor token mismatch: {flags}')
            if predecessor and not rec['predecessor_to_candidate']['token_identical']:
                failures.append(f'{source} predecessor preprocessor token mismatch: {flags}')
        if reference:
            reference.temporary.cleanup()
        # These are the c12781b2 operation-scope/checkpoint/retained-load paths.
        for name in ('Apps/rf_app_data_scope.h', 'Apps/rf_temporal_app.inc',
                     'Apps/context_fingerprint_app.inc', 'test/native_apps/rf_startup_dirty_checkpoint_test.c',
                     'test/native_apps/rf_startup_contexts_test.c'):
            candidate = (ROOT / name).read_bytes()
            historical_bytes = (baseline / name).read_bytes()
            prior_bytes = (predecessor / name).read_bytes() if predecessor else None
            historical_equal = candidate == historical_bytes
            prior_equal = candidate == prior_bytes if prior_bytes is not None else None
            exact_temporal_format_only = (name == 'Apps/rf_temporal_app.inc' and
                                          reviewed_temporal_format_only(historical_bytes, candidate) and
                                          (prior_bytes is None or historical_bytes == prior_bytes))
            rec = {'historical_equal': historical_equal, 'predecessor_equal': prior_equal,
                   'exact_reviewed_temporal_format_only': exact_temporal_format_only,
                   'candidate_sha256': digest(candidate)}
            report.setdefault('storage_source_comparison', {})[name] = rec
            print('RF storage parity '+name+' '+json.dumps(rec), flush=True)
            if (not historical_equal or prior_equal is False) and not exact_temporal_format_only:
                failures.append(name+' changed against a required baseline')
    else:
        failures = []
    assert source_hashes == {name: digest((ROOT / name).read_bytes()) for name in source_names}, 'Production source changed during the test run; rerun for consistent evidence'
    assert report['fixture_sha256'] == digest(fixture.read_bytes()), 'Fixture changed during the test run'
    report['production_sources'] = source_hashes
    if args.current_stage:
        # Historical, reviewed and predecessor tokens intentionally differ.
        # The frozen nine-profile lock admits only the already recorded exact
        # transitions and candidate==predecessor. No source region is ignored.
        from check_rf_stage_provenance import check
        lock_path = ROOT / 'test/shared_input_parity/rf-stages-v1.json'
        try:
            count = check(report, json.loads(lock_path.read_text()))
            report['current_stage'] = {'qualified_profiles': count,
                'lock_sha256': digest(lock_path.read_bytes()),
                'historical_literal_parity': all(item['token_identical'] for item in report['parity']),
                'candidate_matches_locked_predecessor': True,
                'behavioral_runs': len(report['tests'])}
        except (KeyError, TypeError, ValueError) as error:
            report['current_stage'] = {'failure': str(error)}
            failures.append('Current RF stage provenance changed: '+str(error))
    (output / 'evidence.json').write_text(json.dumps(report, indent=2) + '\n')
    if failures:
        raise AssertionError('; '.join(failures))
    print('Current RF stage and behavior qualified; historical literal verdict retained:' if args.current_stage else
          'Focused RF shared-input safety passed; evidence:', output / 'evidence.json')


if __name__ == '__main__':
    main()
