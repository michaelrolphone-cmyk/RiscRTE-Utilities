#!/usr/bin/env python3
"""Qualify exact Viewer bytes through existing decoder and legacy Runtime readers.

This checks storage representation and custody, not product graph admission,
firmware upgrade ordering, target instructions or hardware. Runtime production
sources are not edited; the owning raw-reader fixture is included out of tree.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[1]
PINS = ROOT / 'docs/viewer-storage-runtime-pins.json'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(command, output, environment=None):
    result = subprocess.run(command, capture_output=True, text=True, env=environment, timeout=180)
    output.write_text(result.stdout + result.stderr)
    if result.returncode:
        raise RuntimeError('Command failed; see ' + str(output))
    return result.stdout


def runtime_dependencies(command, runtime):
    arguments, skip = [], False
    for item in command[1:]:
        if skip:
            skip = False
            continue
        if item == '-o':
            skip = True
            continue
        if item == '-c' or item.endswith('.o'):
            continue
        arguments.append(item)
    output = subprocess.check_output([command[0], '-MM', *arguments], text=True, timeout=180)
    result = {}
    for name in shlex.split(output.replace('\\\n', ' ').split(':', 1)[1]):
        path = Path(name).resolve()
        try:
            relative = path.relative_to(runtime).as_posix()
        except ValueError:
            continue
        result[relative] = digest(path)
    # The generated include is exactly this fixture with only its main renamed.
    name = 'test/runtime_file_image_test.cpp'
    result[name] = digest(runtime / name)
    return result


def qualify(legacy, decoder, system, target, output, leak_sanitizer=False):
    lock = json.loads(PINS.read_bytes())
    if output.exists():
        raise ValueError('Output already exists')
    encoder_path = system / 'scripts/image_envelope.py'
    if digest(encoder_path) != lock['encoder_sha256']:
        raise ValueError('Existing storage encoder source differs')
    for role, runtime in (('legacy', legacy), ('decoder', decoder)):
        if any(digest(runtime / name) != value for name, value in lock[role]['runtime_files'].items()):
            raise ValueError('Selected Runtime source differs: ' + role)
    raw = (target / 'first/model_viewer.elf').read_bytes()
    if raw != (target / 'repeat/model_viewer.elf').read_bytes():
        raise ValueError('Complete Viewer ELF repeat differs')
    spec = importlib.util.spec_from_file_location('viewer_storage_encoder', encoder_path)
    encoder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(encoder)
    encoded = encoder.encode_image(raw)
    output.mkdir(parents=True)
    (output / 'viewer.raw').write_bytes(raw)
    (output / 'viewer.encoded').write_bytes(encoded)
    # The owning fixture uses a bounded sample for exhaustive custody cuts.
    sample = b'\x7fELF' + bytes(range(256)) * 4
    (output / 'sample.raw').write_bytes(sample)
    (output / 'sample.encoded').write_bytes(encoder.encode_image(sample))
    environment = {**os.environ, 'ASAN_OPTIONS': 'detect_leaks=' + str(int(leak_sanitizer)) + ':abort_on_error=1',
                   'UBSAN_OPTIONS': 'halt_on_error=1'}
    results = []
    for role, runtime in (('legacy', legacy), ('decoder', decoder)):
        for mode in ('normal', 'sanitized'):
            folder = output / (role + '-' + mode)
            folder.mkdir()
            fixture = (runtime / 'test/runtime_file_image_test.cpp').read_text()
            if fixture.count('int main(){') != 1:
                raise ValueError('Owning raw-reader fixture entry differs')
            (folder / 'runtime_file_image_fixture.inc').write_text(
                fixture.replace('int main(){', 'static void inherited_raw_image_main(){'))
            sanitize = (['-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                         '-fno-omit-frame-pointer', '-no-pie'] if mode == 'sanitized' else [])
            commands, observed = [], {}
            objects = []
            if role == 'legacy':
                validator = folder / 'validator.o'
                commands.append(['cc', '-std=c11', *sanitize, '-I' + str(runtime / 'lib/elf_loader/include'),
                                 '-I' + str(runtime / 'test/native_bank_stubs'), '-c',
                                 str(runtime / 'lib/elf_loader/src/esp_elf_validate.c'), '-o', str(validator)])
                objects.append(str(validator))
                fixture_source = ROOT / 'test/canvas/viewer_storage_legacy_test.cpp'
                inputs = [output / 'viewer.raw', output / 'viewer.encoded']
            else:
                fixture_source = runtime / 'test/runtime_image_envelope_test.cpp'
                inputs = [output / 'sample.encoded', output / 'sample.raw',
                          output / 'viewer.encoded', output / 'viewer.raw']
            commands.append(['c++', '-std=c++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                             '-Wno-misleading-indentation', *sanitize, '-I' + str(folder),
                             *['-I' + str(runtime / name) for name in ('src', 'sdk/app', 'sdk/driver')],
                             str(fixture_source), *objects, '-o', str(folder / 'test')])
            for index, command in enumerate(commands):
                observed.update(runtime_dependencies(command, runtime))
                run(command, folder / ('compile-' + str(index) + '.log'))
            if observed != lock[role]['runtime_files']:
                raise ValueError('Compiled Runtime dependency closure differs: ' + role)
            text = run([str(folder / 'test'), *map(str, inputs)], folder / 'result.log', environment)
            print(role, mode, text.strip(), flush=True)
            results.append({'role': role, 'mode': mode, 'result': text.strip(),
                            'runtime_dependency_sha256': observed})
    for role, runtime in (('legacy', legacy), ('decoder', decoder)):
        if any(digest(runtime / name) != value for name, value in lock[role]['runtime_files'].items()):
            raise ValueError('Runtime source mutated during qualification')
    receipt = {'schema': 1, 'image': encoder.receipt(raw, encoded), 'tests': results,
               'runtime_pins_sha256': digest(PINS), 'script_sha256': digest(Path(__file__)),
               'legacy_probe_sha256': digest(ROOT / 'test/canvas/viewer_storage_legacy_test.cpp'),
               'sanitizer_environment': {key: environment[key] for key in ('ASAN_OPTIONS', 'UBSAN_OPTIONS')},
               'scope': __doc__, 'product_qualified': False, 'target_instructions_executed': False,
               'hardware_tested': False}
    (output / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    return receipt


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('legacy-runtime', 'decoder-runtime', 'system', 'viewer-target', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--leak-sanitizer', action='store_true')
    args = parser.parse_args()
    qualify(args.legacy_runtime.resolve(), args.decoder_runtime.resolve(), args.system.resolve(),
            args.viewer_target.resolve(), args.output.resolve(), args.leak_sanitizer)
