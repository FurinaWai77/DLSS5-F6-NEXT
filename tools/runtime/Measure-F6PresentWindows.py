"""Summarize one closed F6 log in explicit same-day, half-open wall-clock windows."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
import statistics
import time


def summarize(log, windows, pid, commit):
    samples = [defaultdict(list) for _ in windows]
    counts = [Counter() for _ in windows]
    states = [Counter() for _ in windows]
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
                if b'FGHooks::FGPresent flags: 0, Frametime: ' in line:
                    duration = float(line.split(b'Frametime: ', 1)[1].split()[0])
                    if duration > 0:
                        metrics['non_test_present_interval_ms'].append(duration)
                if b'F6 source pacing: ' in line or b'R858 Reflex raw: ' in line:
                    fields = dict(re.findall(rb'\b(\w+)=([^\s,]+)', line))
                    identity.add(int(fields[b'pid']))
                    for key in ('gpu_ms', 'before_gpu_ms', 'sdk_wall_ms', 'reflex_wall_ms', 'limiter_wall_ms'):
                        value = float(fields.get(key.encode(), -1))
                        if value >= 0:
                            metrics[key].append(value)
                    if b'fg_active' in fields:
                        state['fg_active=' + fields[b'fg_active'].decode() + ',generated_setting=' +
                              fields[b'applied_generated_snapshot'].decode()] += 1
                if b'EndFrame health ' in line:
                    for focus in (b'yes', b'no'):
                        if b'focused:' + focus + b' ' in line:
                            state['focused=' + focus.decode()] += 1
    if log.stat().st_size != stat.st_size or log.stat().st_mtime_ns != stat.st_mtime_ns:
        raise RuntimeError('log changed during sampling')
    if identity != {pid} or commits != {commit}:
        raise ValueError(f'unexpected pid/build: {identity}, {commits}')
    return [{
        'start': bounds[0].decode(), 'end': bounds[1].decode(), 'counts': counts[index],
        'sampled_states': states[index], 'metrics': {key: {'n': len(values), 'mean': round(statistics.mean(values), 3),
        'median': round(statistics.median(values), 3)} for key, values in samples[index].items()},
    } for index, bounds in enumerate(windows)]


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
