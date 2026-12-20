#!/usr/bin/env python3
"""Recover the exact original Viewer inputs retained by its prior owning run.

Only the four original input files are restored. Historical built applications,
providers and qualification results are not used in place of current builds.
"""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import shutil
import stat
import tempfile
import zipfile

DEFAULT_LOCK = Path(__file__).resolve().parents[1] / 'docs/viewer-retained-inputs.json'
INPUTS = {name: item['sha256'] for name, item in
          json.loads(DEFAULT_LOCK.read_bytes())['inputs'].items()}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def encode(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':'))


def digest(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def fields_equal(actual, expected):
    return isinstance(actual, dict) and all(
        encode(actual.get(key)) == encode(value) for key, value in expected.items())


def check_identity(lock, artifact, run):
    require(type(lock.get('schema')) is int and lock['schema'] == 1,
            'Invalid retained input lock')
    expected = lock['artifact']
    require(fields_equal(artifact, {
        'id': expected['id'], 'name': expected['name'],
        'size_in_bytes': expected['bytes'], 'digest': 'sha256:' + expected['sha256'],
        'expired': False, 'url': 'https://api.github.com/repos/' + expected['repository'] +
        '/actions/artifacts/' + str(expected['id']),
    }), 'Retained artifact metadata differs or is expired')
    require(fields_equal(artifact.get('workflow_run'), {
        'id': expected['run_id'], 'repository_id': expected['repository_id'],
        'head_repository_id': expected['repository_id'], 'head_sha': expected['head_sha'],
        'head_branch': expected['head_branch'],
    }), 'Retained artifact owning run differs')
    require(fields_equal(run, {
        'id': expected['run_id'], 'workflow_id': expected['workflow_id'],
        'path': expected['workflow_path'], 'head_sha': expected['head_sha'],
        'head_branch': expected['head_branch'], 'status': 'completed', 'conclusion': 'success',
    }) and fields_equal(run.get('repository'), {
        'id': expected['repository_id'], 'full_name': expected['repository'],
    }), 'Retained owning workflow differs or did not succeed')
    require(set(lock['inputs']) == set(INPUTS) and all(
        item['member'] == 'inputs/' + name and item['sha256'] == INPUTS[name]
        and type(item['bytes']) is int and item['bytes'] > 0
        for name, item in lock['inputs'].items()), 'Original input contract differs')


def checked_members(archive):
    members = {}
    for info in archive.infolist():
        name = info.filename
        raw = name[:-1] if info.is_dir() else name
        require(info.orig_filename == name and raw and '\\' not in raw and
                not any(ord(c) < 32 or ord(c) == 127 for c in raw) and
                not PurePosixPath(raw).is_absolute() and ':' not in raw.split('/')[0] and
                all(part not in ('', '.', '..') for part in raw.split('/')),
                'Unsafe ZIP path: ' + repr(name))
        kind = stat.S_IFMT(info.external_attr >> 16)
        require(kind in (0, stat.S_IFDIR if info.is_dir() else stat.S_IFREG) and
                not info.flag_bits & 1, 'Unsupported ZIP member: ' + name)
        require(raw not in members, 'Duplicate ZIP path: ' + raw)
        members[raw] = info
    for name in members:
        require(not any(str(parent) in members and not members[str(parent)].is_dir()
                        for parent in PurePosixPath(name).parents),
                'ZIP file/directory collision: ' + name)
    return members


def recover(archive_path, output, lock, artifact, run):
    archive_path, output = Path(archive_path), Path(output)
    require(not output.exists() and not output.is_symlink(), 'Output already exists')
    check_identity(lock, artifact, run)
    expected = lock['artifact']
    require(archive_path.stat().st_size == expected['bytes'] and
            digest(archive_path) == expected['sha256'], 'Retained archive bytes differ')
    with zipfile.ZipFile(archive_path) as archive:
        members = checked_members(archive)
        for name, item in lock['inputs'].items():
            member = members.get(item['member'])
            require(member is not None and not member.is_dir() and member.file_size == item['bytes'],
                    'Original input missing or size differs: ' + name)
            with archive.open(member) as source:
                actual = hashlib.file_digest(source, 'sha256').hexdigest()
            require(actual == INPUTS[name], 'Original input bytes differ: ' + name)
        for name, revision in lock['source_heads'].items():
            member = 'source/' + name + '.head'
            require(member in members and archive.read(member) == (revision + '\n').encode(),
                    'Retained source head differs: ' + name)
        require(lock['source_heads']['utilities'] == expected['head_sha'],
                'Retained Utilities source differs from owning run')
        receipt_name = 'products/receipt.json'
        require(receipt_name in members, 'Retained product receipt missing')
        receipt_bytes = archive.read(receipt_name)
        require(hashlib.sha256(receipt_bytes).hexdigest() == lock['product_receipt_sha256'],
                'Retained product receipt bytes differ')
        receipt = json.loads(receipt_bytes)
        require(receipt.get('inputs') == INPUTS and set(receipt.get('products', {})) ==
                {'watch', 'wave', 'x4'}, 'Retained product receipt input lineage differs')
        # Validate every input and record before publishing any recovered file.
        output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='.viewer-inputs-', dir=output.parent) as temporary:
            staged = Path(temporary) / 'inputs'
            staged.mkdir()
            for name, item in lock['inputs'].items():
                target = staged / name
                with archive.open(members[item['member']]) as source, target.open('xb') as destination:
                    shutil.copyfileobj(source, destination)
                require(digest(target) == INPUTS[name], 'Extracted input differs: ' + name)
            require(not output.exists() and not output.is_symlink(), 'Output appeared during recovery')
            staged.rename(output)
    return {
        'schema': 1, 'artifact': expected, 'source_heads': lock['source_heads'],
        'product_receipt_sha256': lock['product_receipt_sha256'], 'inputs': lock['inputs'],
        'scope': 'Exact original input bytes only; current build and admission gates must still run.',
        'current_source_qualified': False, 'resident_product_qualified': False,
        'target_instructions_executed': False, 'hardware_tested': False,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--artifact-metadata', type=Path, required=True)
    parser.add_argument('--run-metadata', type=Path, required=True)
    parser.add_argument('--lock', type=Path, default=DEFAULT_LOCK)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    documents = [json.loads(path.read_bytes())
                 for path in (args.lock, args.artifact_metadata, args.run_metadata)]
    print(json.dumps(recover(args.archive, args.output, *documents), sort_keys=True, indent=2))


if __name__ == '__main__':
    main()
