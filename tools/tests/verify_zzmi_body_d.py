import argparse
import ast
import hashlib
import itertools
import json
import re
from pathlib import Path

import numpy as np


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def read_json(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def digest(data):
    return hashlib.sha256(data).hexdigest()


def crc32c(data):
    result = 0xffffffff
    for byte in data:
        result ^= byte
        for _ in range(8):
            result = (result >> 1) ^ (0x82f63b78 if result & 1 else 0)
    return f'{result ^ 0xffffffff:08x}'


def section(ini, name):
    found = re.findall(r'^\[' + re.escape(name) + r'\]\s*\n(.*?)(?=^\[|\Z)', ini.read_text(encoding='utf-8-sig'), re.M | re.S | re.I)
    require(len(found) == 1, f'{ini}: missing or duplicate [{name}]')
    return [line.split(';')[0].strip().lower() for line in found[0].splitlines() if line.split(';')[0].strip()]


def condition(text, state):
    def value(node):
        if isinstance(node, ast.Name):
            return state[node.id]
        if isinstance(node, ast.Constant) and type(node.value) is int:
            return node.value
        if isinstance(node, ast.BoolOp):
            values = [value(item) for item in node.values]
            return (all if isinstance(node.op, ast.And) else any)(values)
        if isinstance(node, ast.Compare) and len(node.ops) == 1:
            left, right = value(node.left), value(node.comparators[0])
            if isinstance(node.ops[0], ast.Eq):
                return left == right
            if isinstance(node.ops[0], ast.LtE):
                return left <= right
        raise ValueError(f'Unsupported Body D condition: {text}')

    return value(ast.parse(text.replace('$', '').replace('&&', ' and ').replace('||', ' or '), mode='eval').body)


def ranges(lines, state):
    enabled = [True]
    result = []
    for line in lines:
        if line.startswith('if '):
            enabled.append(condition(line[3:], state) and enabled[-1])
        elif line == 'endif':
            enabled.pop()
        elif line.startswith('drawindexed') and enabled[-1]:
            count, first, base = map(int, line.split('=')[1].split(','))
            require(not base and not count % 3 and not first % 3 and count > 0, line)
            result.append((first, count))
        elif not line.startswith(('hash', 'match_', 'handling', 'ib ', 'f6_original_passes', 'drawindexed')):
            raise ValueError(f'Unsupported Body D instruction: {line}')
    require(len(enabled) == 1, 'Unbalanced Body D conditions')
    return result


def skin(vertices, influences, palette):
    bones = influences[:, 4:].copy().view('<u4')
    require(np.all(bones < len(palette)), 'Bone outside palette')
    matrices = (palette[bones] * influences[:, :4, None, None]).sum(axis=1)
    result = vertices.copy()
    for start in (0, 3, 6):
        result[:, start:start + 3] = np.einsum('ni,nij->nj', vertices[:, start:start + 3], matrices[:, :3, :3])
    result[:, :3] += matrices[:, 3, :3]
    return result


def verify_frame(folder, source, adapter):
    reads = read_json(folder / 'readbacks.json')
    buffers = {}
    for name, record in reads.items():
        data = (folder / (name + '.bin')).read_bytes()
        require(len(data) == record['size'] and digest(data) == record['sha256'], 'Bad readback: ' + name)
        buffers[name] = data
    shader = (folder / 'producer.cso').read_bytes()
    require(digest(shader) == '287106326fd12b3568839aa081ddd179fb46a5fe385f696433e08bff88c71fe1', 'Different producer')
    producer = read_json(folder / 'compute-bindings.json')
    dispatch = producer['event_index']
    def same_view(view, name):
        record = reads[name]
        require((view['buffer_handle'], view['offset'], view['size']) == (record['handle'], record['offset'], record['size']), 'Wrong view for ' + name)
    for binding in producer['bindings']:
        name = {('SRV', 0): 'rest', ('SRV', 1): 'weights', ('SRV', 2): 'palette', ('CBV', 0): 'count', ('UAV', 0): 'after'}[binding['type'], binding['binding_index']]
        require(reads[name]['event'] == dispatch, 'Producer event mismatch')
        same_view(binding['resources'][0]['buffer'], name)
    evt = next(item for item in read_json(folder / 'compute-events.json')['events'] if item['event_index'] == dispatch)
    require(evt['function_name'] == 'Dispatch' and [arg['value'] for arg in evt['arguments']] == [303, 1, 1], 'Dispatch shape')
    events = {event: owner for event, _, owner in read_json(folder / 'event-index.json')}
    submission = {}
    for event, detail in read_json(folder / 'queue-events.json'):
        if detail['function_name'] == 'ExecuteCommandLists':
            lists = detail['arguments'][1]
            for order, entry in enumerate(lists.get('children', [lists])):
                submission[entry['object']] = (events[event], event, order)
    first, count = 56844, 16194
    matches = read_json(folder / 'draws.json')['matches']
    passes = next(line.split('=')[1].strip().split(', ') for line in adapter if line.startswith('f6_original_passes'))
    observed = []
    for match in matches:
        event = match['event']
        require(match['args'] == dict(IndexCountPerInstance=count, InstanceCount=1, StartIndexLocation=first, BaseVertexLocation=0, StartInstanceLocation=0), 'Draw arguments')
        draw = read_json(folder / f'draw-{event}.json')
        ia = draw['vertex_input_state']
        require(ia['input_assembler_description']['primitive_topology'] == 'Triangle List' and ia['index_buffer_description']['format'] == 'R16_UINT', 'IA type')
        same_view(ia['index_buffer_description']['index_buffer'], 'original-ib')
        streams = {item['binding']: item['vertex_buffer'] for item in ia['vertex_buffer_descriptions']}
        for slot, name in ((0, 'draw-current'), (1, 'texcoord'), (3, 'draw-other')):
            same_view(streams[slot], name)
        producer_order, consumer_order = submission[events[dispatch]], submission[events[event]]
        require(producer_order[0] == consumer_order[0] and producer_order[1:] < consumer_order[1:], 'Producer/consumer queue order')
        stages = {item['id']['stage']: item['id']['replay_shader_id'] for item in draw['shader_state']['bound_shaders']}
        require(set(stages) == {'vertex', 'fragment'}, 'Unexpected shader stages')
        pair = ':'.join(crc32c((folder / f'{prefix}-{stages[stage]}.cso').read_bytes()) for prefix, stage in [('vs', 'vertex'), ('ps', 'fragment')])
        require(pair in passes, 'Unlisted shader pair ' + pair)
        observed.append({'event': event, 'pair': pair})
    require(len(matches) == 5 and {item['pair'] for item in observed} == set(passes), 'Pass coverage')
    require(reads['before']['event'] == dispatch - 1 and reads['before']['handle'] == reads['after']['handle'] == reads['draw-current']['handle'], 'Producer output identity')
    require(buffers['after'] == buffers['draw-current'] and reads['draw-other']['handle'] != reads['after']['handle'], 'Output/current stream mismatch')
    vertices = np.frombuffer(buffers['rest'], '<f4').reshape(-1, 10)
    weights = np.frombuffer(buffers['weights'], '<f4').reshape(-1, 8)
    palette = np.frombuffer(buffers['palette'], '<f4').reshape(-1, 4, 4)
    current = np.frombuffer(buffers['after'], '<f4').reshape(-1, 10)
    changed = int(np.any(current != np.frombuffer(buffers['before'], '<f4').reshape(-1, 10), axis=1).sum())
    require(changed == len(vertices) == int.from_bytes(buffers['count'][:4], 'little') == 19333 and len(palette) == 172, 'Input/output dimensions')
    error = float(np.abs(skin(vertices, weights, palette) - current).max())
    require(error < 1e-6, 'GPU/CPU skin mismatch')

    package_root, original = source
    mod_vertices = np.fromfile(package_root / 'PhoenixBodyPosition.buf', '<f4').reshape(-1, 10)
    mod_weights = np.fromfile(package_root / 'PhoenixBodyBlend.buf', '<f4').reshape(-1, 8)
    mod_ib = np.fromfile(package_root / 'PhoenixBodyD.ib', '<u4')
    triangles = np.frombuffer(buffers['original-ib'], '<u2')[first:first + count].reshape(-1, 3)
    def keys(points):
        return [tuple(row) for row in np.rint(points[:, :3].astype('d') * 1e6).astype('i8')]
    game_keys, mod_keys = keys(vertices), keys(mod_vertices)
    oriented = {}
    for number, triangle in enumerate(triangles):
        for shift in range(3):
            rotated = np.roll(triangle, shift)
            key = tuple(game_keys[vertex] for vertex in rotated)
            require(key not in oriented, 'Ambiguous oriented game triangle')
            oriented[key] = (number, rotated)
    groups, all_seen, mod_used, max_rest, max_pose, max_weight = {}, set(), set(), 0., 0., 0.
    for offset, length in ranges(original, dict.fromkeys(('swapvar_0', 'swapvar_1', 'swapvar_2'), 0)):
        mod = mod_ib[offset:offset + length].reshape(-1, 3)
        found = [oriented[tuple(mod_keys[vertex] for vertex in triangle)] for triangle in mod]
        ids = {number for number, _ in found}
        require(len(ids) == len(mod) and ids.isdisjoint(all_seen), 'Duplicate original triangle')
        all_seen.update(ids)
        groups[offset, length] = ids
        mod, game = mod.ravel(), np.asarray([triangle for _, triangle in found]).ravel()
        mod_used.update(mod.tolist())
        require(np.array_equal(mod_weights[mod, 4:].view('<u4'), weights[game, 4:].view('<u4')), 'Bones differ across matched corners')
        max_weight = max(max_weight, float(np.abs(mod_weights[mod, :4] - weights[game, :4]).max()))
        max_rest = max(max_rest, float(np.abs(mod_vertices[mod, :3] - vertices[game, :3]).max()))
        posed = skin(mod_vertices[mod], mod_weights[mod], palette)
        max_pose = max(max_pose, float(np.abs(posed[:, :3] - current[game, :3]).max()))
    require(len(mod_used) == 4897 and len(all_seen) == count // 3 and max_rest < 1e-8 and max_weight < 1e-6 and max_pose < 1e-6, 'Package/game geometry mismatch')
    masks = set()
    for outfit, skirt, sleeve in itertools.product(range(7), range(2), range(4)):
        state = dict(swapvar_0=outfit, swapvar_1=skirt, swapvar_2=sleeve)
        active = ranges(original, state)
        expected = sorted(number for span in active for number in groups[span])
        actual = [number for start, size in ranges(adapter, state) for number in range(start // 3, (start + size) // 3)]
        require(actual == expected, f'Missing, reordered or duplicate triangles: {state}')
        masks.add(tuple(active))
    require(len(masks) == 8, 'Did not cover all three switches')
    return dict(capture=folder.name, dispatch=dispatch, draws=observed, changedVertices=changed, gpuCpuMaxError=error,
                originalTriangles=len(all_seen), originalVertices=int(np.unique(triangles).size), packageVertices=len(mod_used),
                maxRestError=max_rest, maxWeightError=max_weight, maxPackagePoseError=max_pose, variableCombinations=56, visibilityMasks=len(masks))


def main():
    parser = argparse.ArgumentParser(description='Verify Phoenix Body D against recorded Nsight GPU bytes (requires NumPy).')
    parser.add_argument('evidence', type=Path)
    parser.add_argument('phoenix', type=Path)
    parser.add_argument('--adapter', type=Path, default=Path(__file__).resolve().parents[2] / 'configs/zenless-zone-zero/PhoenixBodyD/BodyD.ini')
    parser.add_argument('--receipt', type=Path)
    args = parser.parse_args()
    source = section(args.phoenix, 'TextureOverridePhoenixBodyD')
    adapter = section(args.adapter, 'TextureOverridePhoenixOriginalBodyD')
    frames = []
    for capture in read_json(args.evidence / 'captures.json'):
        path = Path(capture['Path'])
        with path.open('rb') as file:
            require(hashlib.file_digest(file, 'sha256').hexdigest() == capture['SHA256'].lower(), str(path))
        frames.append(verify_frame(args.evidence / path.stem, (args.phoenix.parent, source), adapter))
    require(len(frames) == 2 and frames[0]['capture'] != frames[1]['capture'], 'Two independent captures required')
    receipt = dict(frames=frames, adapterSHA256=digest(args.adapter.read_bytes()), phoenixSHA256=digest(args.phoenix.read_bytes()), gameTested=False)
    text = json.dumps(receipt, indent=2)
    print(text)
    if args.receipt:
        args.receipt.write_text(text + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
