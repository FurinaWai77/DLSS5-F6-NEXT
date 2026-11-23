import argparse
import base64
import collections
import hashlib
import json
import pathlib
import subprocess


class Replay:
    def __init__(self, executable, allow_file_replay=False):
        self.process = subprocess.Popen([str(executable), '--profile', 'native', '--transport', 'stdio'],
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        creationflags=subprocess.CREATE_NO_WINDOW)
        self.sequence = 0
        self.allow_file_replay = allow_file_replay

    def __enter__(self):
        self.rpc('server/discover', {})
        return self

    def __exit__(self, *exc):
        self.process.stdin.close()
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.terminate()
            self.process.wait()

    def rpc(self, method, params):
        self.sequence += 1
        params['_meta'] = {'io.modelcontextprotocol/protocolVersion': '2026-07-28',
                           'io.modelcontextprotocol/clientInfo': {'name': 'zzmi-frame-inspector', 'version': '1'},
                           'io.modelcontextprotocol/clientCapabilities': {'elicitation': {'form': {}}} if self.allow_file_replay else {}}
        packet = {'jsonrpc': '2.0', 'id': self.sequence, 'method': method, 'params': params}
        self.process.stdin.write(json.dumps(packet).encode() + b'\n')
        self.process.stdin.flush()
        for line in self.process.stdout:
            message = json.loads(line)
            if message.get('id') == self.sequence:
                if 'error' in message:
                    raise RuntimeError(message['error'])
                return message['result']
        raise RuntimeError('Nsight replay server closed before returning the request')

    def start_hidden_file_replay(self):
        if not self.allow_file_replay:
            raise RuntimeError('File replay not requested')
        call = {'name': 'ngfx_mcp.call_tool', 'arguments': {'tool_name': 'graphics_debugging_replay.go_online', 'arguments': {'show_window': False}}}
        result = self.rpc('tools/call', call.copy())
        if result.get('resultType') == 'input_required':
            if set(result['inputRequests']) != {'confirm_go_online'}:
                raise RuntimeError('Unexpected replay confirmation')
            result = self.rpc('tools/call', {**call, 'requestState': result['requestState'], 'inputResponses': {
                'confirm_go_online': {'action': 'accept', 'content': {'approved': True}}}})
        if not (result.get('structuredContent') or {}).get('live_replay_active'):
            raise RuntimeError(f'Hidden file replay did not start: {str(result)[:1000]}')

    def query(self, name, **kwargs):
        result = self.rpc('tools/call', {'name': 'ngfx_mcp.call_tool', 'arguments': {
            'tool_name': 'graphics_debugging_replay.' + name, 'arguments': kwargs}})
        data = result.get('structuredContent')
        if data is None:
            data = json.loads(result['content'][0]['text'])
        if result.get('isError') or result.get('resultType', 'complete') != 'complete' or 'error' in data:
            raise RuntimeError(f'{name}: {str(data)[:900]}')
        return data

    def read_view(self, event, view):
        record = self.query('get_buffer_data', event_index=event, buffer=view['buffer_handle'],
                            offset=view['offset'], byte_count=view['size'])
        if (record['event_index'], record['buffer'], record['offset'], record['byte_count'], record['encoding']) != (
                event, view['buffer_handle'], view['offset'], view['size'], 'base64'):
            raise RuntimeError('Replay returned a different buffer range')
        data = base64.b64decode(record['data'], validate=True)
        if len(data) != view['size']:
            raise RuntimeError('Incomplete replay readback')
        return data

    def shader_bytes(self, shader_id):
        descriptor = self.query('get_shader_bytecode', replay_shader_id=shader_id)
        contents = self.rpc('resources/read', {'uri': descriptor['uri']})['contents']
        if len(contents) != 1 or contents[0]['uri'] != descriptor['uri'] or descriptor['replay_shader_id'] != shader_id:
            raise RuntimeError('Replay returned a different shader')
        data = base64.b64decode(contents[0]['blob'], validate=True)
        if len(data) != descriptor['byte_count']:
            raise RuntimeError('Incomplete shader bytecode')
        return data


def walk(value):
    if isinstance(value, dict):
        yield value
        for item in value.values():
            yield from walk(item)
    elif isinstance(value, list):
        for item in value:
            yield from walk(item)


def save(folder, name, data):
    folder.joinpath(name + '.json').write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding='utf-8')


def arguments(event):
    return {arg['name']: arg.get('value') for arg in event['arguments']}


def extract_skin(replay, folder, catalog, matches):
    if not matches:
        raise RuntimeError('No matching draw to trace')
    draw = matches[0]['event']
    state = replay.query('get_api_inspector_state', event_index=draw)['vertex_input_state']
    views = {item['binding']: item['vertex_buffer'] for item in state['vertex_buffer_descriptions']}
    current = views[0]
    access = replay.query('get_object_access_history', handle=current['buffer_handle'])
    candidates = []
    for item in access['accesses']:
        event = item['event_index']
        if event >= draw or 'shader_write' not in item['access_flags'] or not catalog[event]['function_id'].endswith('_Dispatch'):
            continue
        compute = replay.query('get_api_inspector_state', event_index=event)
        stage, = [stage['id'] for stage in compute['shader_state']['bound_shaders'] if stage['id']['stage'] == 'compute']
        bindings = replay.query('get_api_inspector_shader_state', event_index=event, bound_shader=stage)
        buffers = {(slot['type'], slot['binding_index']): slot['resources'][0]['buffer'] for slot in bindings['bindings']
                   if slot['set_index'] == 0 and len(slot['resources']) == 1 and 'buffer' in slot['resources'][0]}
        uav = buffers.get(('UAV', 0), {})
        if all(uav.get(field) == current[field] for field in ('buffer_handle', 'size', 'offset')):
            candidates.append((event, stage, compute, bindings, buffers))
    if len(candidates) != 1:
        raise RuntimeError(f'Expected one prior Dispatch writing the complete VB0 range, found {len(candidates)}')
    event, stage, compute, bindings, buffers = candidates[0]
    save(folder, 'compute-state', compute)
    save(folder, 'compute-bindings', bindings)
    save(folder, 'compute-events', replay.query('get_event_details', first_event=event))
    (folder / 'producer.cso').write_bytes(replay.shader_bytes(stage['replay_shader_id']))
    submits = [[eid, replay.query('get_event_details', first_event=eid)['events'][0]] for eid, item in sorted(catalog.items())
               if item['function_id'].endswith('_ExecuteCommandLists')]
    save(folder, 'queue-events', submits)
    for item in matches:
        stages = replay.query('get_api_inspector_state', event_index=item['event'])['shader_state']['bound_shaders']
        for bound in stages:
            stage = bound['id']
            prefix = {'vertex': 'vs', 'fragment': 'ps'}.get(stage['stage'])
            if prefix:
                shader_id = stage['replay_shader_id']
                (folder / f'{prefix}-{shader_id}.cso').write_bytes(replay.shader_bytes(shader_id))
    targets = {'before': (event - 1, current), 'after': (event, current), 'draw-current': (draw, current),
               'draw-other': (draw, views[3]), 'texcoord': (draw, views[1]), 'original-ib': (draw, state['index_buffer_description']['index_buffer'])}
    for slot, name in [(('SRV', 0), 'rest'), (('SRV', 1), 'weights'), (('SRV', 2), 'palette'), (('CBV', 0), 'count')]:
        targets[name] = (event, buffers[slot])
    replay.start_hidden_file_replay()
    reads = {}
    for name, (at, view) in targets.items():
        data = replay.read_view(at, view)
        (folder / (name + '.bin')).write_bytes(data)
        reads[name] = dict(event=at, handle=view['buffer_handle'], offset=view['offset'], size=view['size'], sha256=hashlib.sha256(data).hexdigest())
    save(folder, 'readbacks', reads)


def inspect(replay, capture, output, first, count, read_skin=False):
    folder = output / capture.stem
    folder.mkdir(parents=True, exist_ok=True)
    opened = replay.query('open_capture', capture_file_path=str(capture.resolve()))
    if opened.get('replay_mode') != 'offline':
        raise RuntimeError('Expected an offline capture session')
    catalog = replay.query('get_event_info')
    events = {item['event_index']: {key: item.get(key) for key in ('function_id', 'object', 'frame_index')}
              for item in walk(catalog.get('events', [])) if 'event_index' in item and 'function_id' in item}
    del catalog
    indexed = sorted(eid for eid, item in events.items() if item['function_id'].endswith('_DrawIndexedInstanced'))
    functions = collections.Counter(item['function_id'] for item in events.values())
    print(f'{capture.name}: {len(events)} events, {len(indexed)} indexed draws', flush=True)
    if not events:
        raise RuntimeError('No GPU event catalog')
    matches = []
    for eid in indexed:
        detail = replay.query('get_event_details', first_event=eid)['events'][0]
        if detail['event_index'] != eid or detail['function_name'] != 'DrawIndexedInstanced':
            raise RuntimeError(f'Incorrect detail for event {eid}')
        args = arguments(detail)
        if args.get('IndexCountPerInstance') == count and args.get('StartIndexLocation') == first:
            matches.append({'event': eid, 'commandList': events[eid]['object'], 'frame': events[eid]['frame_index'], 'args': args})
    save(folder, 'draws', {'capture': capture.name, 'first': first, 'count': count, 'events': len(events),
                           'indexedDraws': len(indexed), 'functions': functions, 'matches': matches})
    print('matching events:', [item['event'] for item in matches], flush=True)
    for item in matches:
        eid = item['event']
        state = replay.query('get_api_inspector_state', event_index=eid)
        save(folder, f'draw-{eid}', state)
    save(folder, 'event-index', [[eid, item['function_id'], item['object']] for eid, item in sorted(events.items())])
    if read_skin:
        extract_skin(replay, folder, events, matches)
    replay.query('close_capture')


def main():
    parser = argparse.ArgumentParser(description='Find the original indexed draws in a local, offline Nsight Graphics capture.')
    parser.add_argument('captures', type=pathlib.Path, nargs='+')
    parser.add_argument('--ngfx-mcp', type=pathlib.Path, required=True)
    parser.add_argument('--output', type=pathlib.Path, required=True)
    parser.add_argument('--first', type=int, required=True)
    parser.add_argument('--count', type=int, required=True)
    parser.add_argument('--read-skin', action='store_true', help='Trace the unique Body D compute writer and read GPU bytes from hidden file replay')
    args = parser.parse_args()
    files = []
    for capture in args.captures:
        with Replay(args.ngfx_mcp, allow_file_replay=args.read_skin) as replay:
            inspect(replay, capture, args.output, args.first, args.count, args.read_skin)
        with capture.open('rb') as file:
            files.append(dict(Path=str(capture.resolve()), Bytes=capture.stat().st_size, SHA256=hashlib.file_digest(file, 'sha256').hexdigest().upper()))
    save(args.output, 'captures', files)


if __name__ == '__main__':
    main()
