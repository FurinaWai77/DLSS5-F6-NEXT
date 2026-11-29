import argparse
import difflib
import hashlib
import importlib.util
import json
import os
import re
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / 'build/gimi-flicker-81744'
RELEASE = ROOT / 'build/gimi-78308/release'
FROZEN = RELEASE / 'gimi-split-recovery-entry2'
FROZEN_RECEIPT = '5051825ED004F079D789DE1345C45ABF010FCCA33155CDDBBB40D6B43A51222D'
DLL = '05A8CF4D5D27A28EDAED365D3731F85B1F84CD37A4B69E14E40D35A104EFED60'
ASI = '22675B063701C85842AFA1903E6ED0889A2105E7DD7D274FF6658CA1E0ADE6DE'
PREVIOUS = '7E4CEA242BC4DF8C0100B88160A0E618B043CA3495C00FE9B6B70E7AAEBB7C39'
EXTRA_PREIMAGES = {
    'mods/gimi/GimiCommands.h': '8AFA51739360BF742FC0CD388B16DC6BCA16B25F3F840D62E18B0C7CEDD76705',
    'mods/gimi/GimiDrawCache.cpp': '78424872F54996374713BE0BAF9AE969D82ACA7E0CF10EB6F17BE6AFF9ED7C16',
}
PATCH = ROOT / 'docs/patches/F6-GIMI-single-instance-writer.patch'


def sha(data):
    return hashlib.sha256(data).hexdigest().upper()


def digest(data):
    return None if data is None else sha(data)


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def encode_json(value):
    return (json.dumps(value, indent=2) + '\n').encode('utf-8')


def verify_package():
    package = FROZEN / 'package'
    data = (package / 'technical-receipt.json').read_bytes()
    require(sha(data) == FROZEN_RECEIPT, 'Untrusted entry2 technical receipt SHA256')
    receipt = json.loads(data)
    require(receipt['status'] == 'BUILT_NOT_FUNCTION_VALIDATED' and receipt['pair'] == {
        'OptiScaler.dll': DLL, 'F6Mod.asi': ASI,
    }, 'Unexpected entry2 status or pair')
    for name, expected in receipt['pair'].items():
        require(sha((package / name).read_bytes()) == expected, f'Frozen artifact mismatch: {name}')
    return receipt


def frozen_source(relink, receipt, relative):
    if relative in EXTRA_PREIMAGES:
        source = relink.base.PROJECT / relative
        expected = EXTRA_PREIMAGES[relative]
    else:
        source = FROZEN / 'OptiScaler' / relative
        expected = receipt['postimages'][relative]
    data = source.read_bytes()
    require(sha(data) == expected, f'05A8 postimage mismatch: {relative}')
    return data


def previous_source(relink, receipt, relative):
    if relative in EXTRA_PREIMAGES:
        return frozen_source(relink, receipt, relative)
    source = relink.previous_source(relative)
    before = source.read_bytes() if source.is_file() else None
    require(digest(before) == receipt['preimages'][relative], f'7E4C preimage mismatch: {relative}')
    return before


def parse_changes(entries, paths):
    result = {}
    for entry in entries:
        relative, separator, value = entry.partition('=')
        require(separator and relative in paths and relative not in result and re.fullmatch('[a-fA-F0-9]{64}', value),
                f'Invalid, duplicate or unauthorized --change: {entry}')
        result[relative] = value.upper()
    return dict(sorted(result.items()))


def change_inputs(root, authorized, expected, frozen):
    actual = {}
    for relative in sorted(authorized):
        source = root / relative
        if not source.exists() and relative not in expected:
            continue
        require(source.is_file() and source.resolve().is_relative_to(root), f'Missing or unsafe candidate path: {relative}')
        candidate = source.read_bytes()
        if relative in expected:
            require(sha(candidate) == expected[relative] and candidate != frozen[relative],
                    f'Unapproved or unchanged postimage: {relative}')
            actual[relative] = candidate
        else:
            require(candidate == frozen[relative], f'Undeclared change in candidate: {relative}')
    return actual


def patch_bytes(before, after):
    hunks = []
    require(before.keys() == after.keys(), 'Preimages and postimages must describe the same paths')
    for relative in sorted(after):
        original, modified = before[relative], after[relative]
        require(original != modified and modified and modified.endswith(b'\n') and
                (original is None or original.endswith(b'\n')), f'Unchanged or unsupported text: {relative}')
        hunks.extend(difflib.diff_bytes(
            difflib.unified_diff, (original or b'').splitlines(keepends=True), modified.splitlines(keepends=True),
            b'/dev/null' if original is None else ('a/OptiScaler/' + relative).encode('ascii'),
            ('b/OptiScaler/' + relative).encode('ascii')))
    return b''.join(hunks)


def replay(relink, directory, name, payload, before, after, reverse_first=False):
    patch = directory / (name + '.patch')
    patch.write_bytes(payload)
    require(relink.vb.patch_paths(patch) == set(before) == set(after), f'Unexpected {name} path set')
    scratch = directory / name
    overlay = scratch / 'OptiScaler'
    overlay.mkdir(parents=True)
    start, end = (after, before) if reverse_first else (before, after)
    for relative, data in start.items():
        if data is not None:
            target = overlay / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
    for reverse, images in ((reverse_first, end), (not reverse_first, start)):
        relink.vb.apply_patch(patch, scratch, reverse=reverse)
        expected = {relative: sha(data) for relative, data in images.items() if data is not None}
        require(relink.old.path_manifest(overlay) == expected and {item.name for item in scratch.iterdir()} == {'OptiScaler'},
                f'{name} failed to restore exact {"preimages" if reverse else "postimages"}')


def manifest(baseline, patch, payload, before, after, markers):
    return {
        'baseline': baseline, 'patch': Path(os.path.relpath(patch, OUTPUT)).as_posix(), 'sha256': sha(payload),
        'preimages': {name: digest(data) for name, data in before.items()},
        'postimages': {name: sha(data) for name, data in after.items()},
        'forbiddenMarkers': markers,
    }


def main():
    parser = argparse.ArgumentParser(description='Verify and generate the 05A8 writer delta plus 7E4C cumulative recipe.')
    parser.add_argument('--incremental-root', type=Path, required=True, help='OptiScaler directory with reviewed postimages.')
    parser.add_argument('--change', action='append', required=True, metavar='PATH=SHA256', help='Exact allowed modified file; repeat for every modification.')
    parser.add_argument('--write', action='store_true', help='Publish new output files, never overwrite. Default is an isolated dry run.')
    args = parser.parse_args()
    source_root = args.incremental_root.resolve(strict=True)
    require(source_root.is_dir() and not source_root.is_relative_to(FROZEN), 'Supply a separate incremental source directory')
    receipt = verify_package()
    frozen_paths = set(receipt['paths'])
    require(len(frozen_paths) == len(receipt['paths']) == 9 and not frozen_paths.intersection(EXTRA_PREIMAGES),
            'Unexpected frozen entry2 path scope')
    paths = frozen_paths | EXTRA_PREIMAGES.keys()
    reviewed = parse_changes(args.change, paths)

    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location('writer_predecessor', RELEASE / 'relink.py')
    relink = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(relink)
    baseline = relink.verify_baseline()
    require(baseline['pair'] == {'OptiScaler.dll': PREVIOUS, 'F6Mod.asi': ASI}, 'Unexpected 7E4C package pair')
    staged = relink.verify_stage(FROZEN, baseline)
    for key in ('baseline', 'baselineReceipt', 'candidateManifest', 'paths', 'preimages', 'postimages', 'patch',
                'forbiddenMarkers', 'patchReplaysBothDirections'):
        require(staged[key] == receipt[key], f'Entry2 build receipt differs from stage: {key}')

    original = {name: previous_source(relink, receipt, name) for name in sorted(paths)}
    frozen = {name: frozen_source(relink, receipt, name) for name in sorted(paths)}
    changes = change_inputs(source_root, paths, reviewed, frozen)
    markers = list(dict.fromkeys(receipt['forbiddenMarkers']))
    for name, data in changes.items():
        relink.old.absence(data, tuple(markers), name)

    increment_before = {name: frozen[name] for name in changes}
    candidate = frozen | changes
    cumulative_after = {name: data for name, data in candidate.items() if data != original[name]}
    cumulative_before = {name: original[name] for name in cumulative_after}
    require(set(cumulative_after) == frozen_paths | changes.keys(), 'Cumulative patch would erase a frozen entry2 change')
    increment = patch_bytes(increment_before, changes)
    cumulative = patch_bytes(cumulative_before, cumulative_after)
    entry2 = (FROZEN / 'release.patch').read_bytes()
    require(sha(entry2) == receipt['patch'], 'Entry2 stage patch changed')
    with tempfile.TemporaryDirectory(prefix='writer-replay-', dir=OUTPUT) as temp:
        directory = Path(temp)
        replay(relink, directory, 'entry2-reverse', entry2,
               {name: original[name] for name in frozen_paths}, {name: frozen[name] for name in frozen_paths}, True)
        replay(relink, directory, 'incremental', increment, increment_before, changes)
        replay(relink, directory, 'cumulative', cumulative, cumulative_before, cumulative_after)

    cumulative_patch = OUTPUT / 'writer-cumulative.patch'
    increment_manifest = manifest(DLL, PATCH, increment, increment_before, changes, markers)
    cumulative_manifest = manifest(PREVIOUS, cumulative_patch, cumulative, cumulative_before, cumulative_after, markers)
    increment_json, cumulative_json = encode_json(increment_manifest), encode_json(cumulative_manifest)
    source_receipt = encode_json({
        'status': 'VERIFIED_SOURCE_DELTA_NOT_BUILT', 'entry2ReceiptSha256': FROZEN_RECEIPT, 'entry2Pair': receipt['pair'],
        'patchReplaysBothDirections': True, 'paths': list(changes), 'preimages': increment_manifest['preimages'],
        'postimages': reviewed, 'entry2AdditionalPreimages': EXTRA_PREIMAGES,
        'incrementalManifestSha256': sha(increment_json), 'incrementalPatchSha256': sha(increment),
        'cumulativeManifestSha256': sha(cumulative_json), 'cumulativePatchSha256': sha(cumulative),
    })
    outputs = {
        PATCH: increment, OUTPUT / 'writer-incremental.json': increment_json,
        cumulative_patch: cumulative, OUTPUT / 'writer-cumulative.json': cumulative_json,
        OUTPUT / 'writer-source-receipt.json': source_receipt,
    }
    verify_package()
    if args.write:
        require(all(not path.exists() for path in outputs), 'Output already exists; no existing file is replaced')
        for path, data in outputs.items():
            with path.open('xb') as stream:
                stream.write(data)
    print(json.dumps({'mode': 'write' if args.write else 'dry-run', 'changes': reviewed,
                      'outputs': {str(path): sha(data) for path, data in outputs.items()}}, indent=2))


if __name__ == '__main__':
    main()
