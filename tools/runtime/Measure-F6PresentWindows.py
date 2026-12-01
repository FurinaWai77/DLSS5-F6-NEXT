"""Summarize one closed F6 log in explicit same-day, half-open wall-clock windows."""
import argparse
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
import re
import statistics
import time

PRESENT = re.compile(rb'FGHooks::FGPresent flags: ([\da-fA-F]+), Frametime: ([\d.eE+-]+)')
FIELDS = re.compile(rb'\b(\w+)=([^\s,]+)')
NR_PARTITION = (b'total_ms', b'before_encode_ms', b'encode_ms', b'model_prepare_ms', b'model_ms',
                b'history_ms', b'resolve_ms', b'finish_ms')
NR_DETAIL = (b'scene_history_ms', b'prior_to_resolve_dispatch_ms', b'resolve_dispatch_ms', b'target_copyback_ms')
AUDIT_COUNTERS = ('calls', 'samples', 'wall_ticks', 'original_calls', 'original_samples', 'original_ticks',
                  'before_ticks', 'after_ticks', 'wrapper_ticks', 'positive', 'negative', 'pending', 'clock_failed')
FOLDED_INPUT = re.compile(rb'\bfoldedModePoll:(\d+)')


def nonnegative(fields, key):
    value = float(fields.get(key, -1))
    return value if math.isfinite(value) and value >= 0 else None


def describe(values):
    ordered = sorted(values)
    return {'n': len(ordered), 'mean': round(statistics.mean(ordered), 3),
            'median': round(statistics.median(ordered), 3),
            'p95': round(ordered[int((len(ordered) - 1) * .95)], 3),
            'p99': round(ordered[int((len(ordered) - 1) * .99)], 3),
            'over50': len(ordered) - sum(value <= 50 for value in ordered),
            'over100': len(ordered) - sum(value <= 100 for value in ordered)}


def audit_row(key, snapshots):
    first_clock, first_hz, first = snapshots[0]
    last_clock, last_hz, last = snapshots[-1]
    result = {'tid': key[0], 'item': key[1], 'path': key[2], 'first_snapshot': first_clock.decode(),
              'last_snapshot': last_clock.decode(), 'last_cumulative': last, 'observed_delta': None}
    if first_clock >= last_clock or first_hz != last_hz or last_hz <= 0:
        return result
    delta = {field: last[field] - first[field] for field in AUDIT_COUNTERS}
    if min(delta.values()) < 0:
        return result
    for field, denominator in (('wall', 'samples'), ('original', 'original_samples'), ('wrapper', 'original_samples')):
        samples = delta[denominator]
        delta[field + '_mean_ms'] = round(delta[field + '_ticks'] * 1000 / last_hz / samples, 6) if samples else None
    result['observed_delta'] = delta
    return result


def summarize(log, windows, pid, commit):
    samples = [defaultdict(list) for _ in windows]
    counts = [Counter() for _ in windows]
    states = [Counter() for _ in windows]
    reflex_seen = [set() for _ in windows]
    nr_completed = [set() for _ in windows]
    nr_values = [defaultdict(dict) for _ in windows]
    cpu_windows = [dict() for _ in windows]
    audit_endpoints = [dict() for _ in windows]
    identity = set()
    commits = set()
    stat = log.stat()
    deadline = time.monotonic() + 9
    with log.open('rb') as lines:
        header = lines.read(65536)
        commits.update(match.decode() for match in re.findall(rb'OptiScaler v[^\n]*?\(([0-9a-f]{7,40})\) loaded', header))
        first = min(begin for begin, _ in windows)
        last = max(end for _, end in windows)
        low, high = 0, stat.st_size
        while high - low > 1048576:
            middle = (low + high) // 2
            lines.seek(middle)
            lines.readline()
            record = lines.readline()
            if not re.match(rb'^\[\d\d:\d\d:\d\d\.', record):
                break
            if record[1:16] < first:
                low = middle
            else:
                high = middle
        lines.seek(max(0, low - 1048576))
        if lines.tell():
            lines.readline()
        for index, line in enumerate(lines):
            if index % 8192 == 0 and time.monotonic() > deadline:
                raise RuntimeError('single-log time budget exceeded')
            if b'OptiScaler v' in line and b') loaded' in line:
                match = re.search(rb'\(([0-9a-f]{7,40})\) loaded', line)
                if match:
                    commits.add(match[1].decode())
            if line[:1] != b'[':
                continue
            clock = line[1:16]
            if clock[:8] > last[:8]:
                break
            for window, (begin, end) in enumerate(windows):
                if not begin <= clock < end:
                    continue
                tally, metrics, state = counts[window], samples[window], states[window]
                tally['lines'] += 1
                if b'] [E]' in line:
                    tally['errors'] += 1
                if b'DLSS-NR NVFP4:' in line and b'needs an RTX 50 series GPU' in line:
                    tally['nvfp4_incompatible_kernel_messages'] += 1
                if b'FGHooks::FGPresent flags: ' in line and (present := PRESENT.search(line)):
                    flags, duration = int(present[1], 16), float(present[2])
                    if not flags & 1 and math.isfinite(duration) and duration > 0:
                        metrics['non_test_present_interval_ms'].append(duration)
                        state[f'source_present_flags=0x{flags:X}'] += 1
                if b'F6 source pacing: ' in line or b'R858 Reflex raw: ' in line:
                    fields = dict(FIELDS.findall(line))
                    identity.add(int(fields[b'pid']))
                    for key in ('gpu_ms', 'before_gpu_ms', 'sdk_wall_ms', 'reflex_wall_ms', 'limiter_wall_ms'):
                        value = float(fields.get(key.encode(), -1))
                        if value >= 0:
                            metrics[key].append(value)
                    if b'fg_active' in fields:
                        state['fg_active=' + fields[b'fg_active'].decode() + ',generated_setting=' +
                              fields[b'applied_generated_snapshot'].decode()] += 1
                    if fields.get(b'fg_active') == b'true' and fields.get(b'sdk_call_known') == b'true':
                        for metric, field, called in (
                            ('pacing_sdk_present_call_ms', b'sdk_wall_ms', None),
                            ('pacing_reflex_wait_ms', b'reflex_wall_ms', b'reflex_called'),
                            ('pacing_explicit_limiter_wait_ms', b'limiter_wall_ms', b'limiter_called'),
                        ):
                            value = nonnegative(fields, field)
                            if value is not None and (called is None or fields.get(called) == b'true'):
                                metrics[metric].append(value)
                    if fields.get(b'report_frame_valid') == fields.get(b'gpu_active_valid') == b'true':
                        key = tuple(fields.get(item) for item in (b'frame', b'report_device', b'report_device_generation',
                                                                 b'report_begin_us', b'report_end_us'))
                        value = nonnegative(fields, b'gpu_active_ms')
                        if None not in key and key not in reflex_seen[window] and value is not None:
                            reflex_seen[window].add(key)
                            metrics['reflex_gpu_active_valid_dedup_ms'].append(value)
                if b'F6 NR GPU ' in line and any(phrase in line for phrase in (b'partition:', b'scene history:', b'resolve detail:')):
                    fields = dict(FIELDS.findall(line))
                    key = tuple(fields.get(item) for item in (b'sampleDispatch', b'sampleEpoch', b'queue', b'list', b'fenceTarget'))
                    if None not in key and fields.get(b'same_recording') == b'true':
                        if b'partition:' in line:
                            target, completed = int(fields[b'fenceTarget']), int(fields.get(b'fenceCompleted', 0))
                            if 0 < target <= completed < (1 << 64) - 1:
                                nr_completed[window].add(key)
                                names = NR_PARTITION
                            else:
                                names = ()
                        else:
                            names = NR_DETAIL
                        for name in names:
                            value = nonnegative(fields, name)
                            if value is not None:
                                nr_values[window][key].setdefault(name, value)
                if b'CallerCPU window op=' in line:
                    fields = dict(FIELDS.findall(line))
                    identity.add(int(fields[b'pid']))
                    key = tuple(fields[item] for item in (b'tid', b'op', b'kind', b'qpcBegin', b'qpcEnd'))
                    calls, wall = int(fields[b'calls']), nonnegative(fields, b'wallMs')
                    if calls > 0 and wall is not None and 0 < int(key[3]) < int(key[4]):
                        cpu_windows[window].setdefault(key, (calls, wall))
                if b'F6 common CPU audit: ' in line:
                    fields = dict(FIELDS.findall(line))
                    identity.add(int(fields[b'pid']))
                    key = (int(fields[b'tid']), fields[b'item'].decode(), fields[b'path'].decode())
                    values = {field: int(fields[field.encode()]) for field in AUDIT_COUNTERS}
                    snapshot = (clock, int(fields[b'qpc_hz']), values)
                    endpoints = audit_endpoints[window].setdefault(key, [snapshot, snapshot])
                    endpoints[-1] = snapshot
                if b' health frame:' in line and b' mode:' in line:
                    tally['input_health_debug_lines'] += 1
                    if match := FOLDED_INPUT.search(line):
                        tally['input_health_folded_mode_poll_changes'] += int(match[1])
                if b'EndFrame health ' in line:
                    for focus in (b'yes', b'no'):
                        if b'focused:' + focus + b' ' in line:
                            state['focused=' + focus.decode()] += 1
    if log.stat().st_size != stat.st_size or log.stat().st_mtime_ns != stat.st_mtime_ns:
        raise RuntimeError('log changed during sampling')
    if identity != {pid} or commits != {commit}:
        raise ValueError(f'unexpected pid/build: {identity}, {commits}')
    output = []
    for index, bounds in enumerate(windows):
        metrics = samples[index]
        for key in nr_completed[index]:
            for name, value in nr_values[index][key].items():
                metrics['nr_gpu_' + name.decode()].append(value)
        stages = defaultdict(lambda: [0, 0, 0.0])
        for (thread, op, kind, _, _), (calls, wall) in cpu_windows[index].items():
            sums = stages[(int(thread), op.decode(), kind.decode())]
            sums[0] += 1
            sums[1] += calls
            sums[2] += wall
        intervals = metrics.get('non_test_present_interval_ms')
        output.append({
            'start': bounds[0].decode(), 'end': bounds[1].decode(), 'counts': counts[index],
            'sampled_states': states[index], 'metrics': {key: describe(values) for key, values in metrics.items()},
            'mean_source_fps': round(1000 / statistics.mean(intervals), 3) if intervals else None,
            'caller_cpu_windows': [{'tid': thread, 'op': op, 'kind': kind, 'windows': count, 'calls': calls,
                                    'wall_ms': round(wall, 3), 'mean_ms': round(wall / calls, 3)}
                                   for (thread, op, kind), (count, calls, wall) in sorted(stages.items())],
            'common_cpu_audit': [audit_row(key, endpoints) for key, endpoints in sorted(audit_endpoints[index].items())],
        })
    return output


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--commit', required=True)
    parser.add_argument('--window', nargs=2, action='append', required=True, metavar=('START', 'END'))
    args = parser.parse_args()
    for start, end in args.window:
        if not all(re.fullmatch(r'(?:[01]\d|2[0-3]):[0-5]\d:[0-5]\d(?:\.\d{1,6})?', stamp)
                   for stamp in (start, end)) or start >= end:
            parser.error('expected increasing HH:MM:SS[.ffffff] timestamps')
    print(json.dumps(summarize(args.log, [(start.encode(), end.encode()) for start, end in args.window],
                               args.pid, args.commit), indent=2))
