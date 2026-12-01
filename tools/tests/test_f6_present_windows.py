import importlib.util
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / 'runtime' / 'Measure-F6PresentWindows.py'
SPEC = importlib.util.spec_from_file_location('measure_present_windows', SCRIPT)
MEASURE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MEASURE)


class PresentWindowsTests(unittest.TestCase):
    def test_explicit_identity_and_separate_measurements(self):
        report = ('R858 Reflex raw: pid=42 frame=6 report_device=0xA report_device_generation=1 '
                  'report_begin_us=123 report_end_us=456 report_frame_valid=true gpu_active_valid=true gpu_active_ms=18')
        nr_sample = 'sampleDispatch=2 sampleEpoch=44 queue=0xA list=0xB fenceTarget=3 same_recording=true'
        caller = 'CallerCPU window op=srVendorEvaluate kind=inclusive_call pid=42 tid=12'
        lines = [
            'OptiScaler vF6 (abcdef12) loaded',
            'FGHooks::FGPresent flags: 0, Frametime: 40',
            'FGHooks::FGPresent flags: 200, Frametime: 60',
            'FGHooks::FGPresent flags: 1, Frametime: 999',
            'FGHooks::FGPresent flags: 201, Frametime: 999',
            report, report, report.replace('gpu_active_valid=true', 'gpu_active_valid=false'),
            'F6 source pacing: pid=42 fg_active=true applied_generated_snapshot=5 sdk_call_known=true sdk_wall_ms=7 '
            'reflex_called=true reflex_wall_ms=9 limiter_called=false limiter_wall_ms=0',
            f'F6 NR GPU resolve detail: {nr_sample} resolve_dispatch_ms=2 target_copyback_ms=-1',
            f'F6 NR GPU scene history: {nr_sample} scene_history_ms=4',
            f'F6 NR GPU partition: {nr_sample} fenceCompleted=3 total_ms=14 model_ms=8',
            f'F6 NR GPU partition: {nr_sample} fenceCompleted=3 total_ms=14 model_ms=8',
            f'F6 NR GPU partition: {nr_sample.replace("sampleDispatch=2", "sampleDispatch=3")} fenceCompleted=1 model_ms=999',
            f'{caller} qpcBegin=10 qpcEnd=20 calls=1 wallMs=1',
            f'{caller} qpcBegin=20 qpcEnd=30 calls=3 wallMs=9',
            f'{caller} qpcBegin=20 qpcEnd=30 calls=3 wallMs=9',
        ]
        with TemporaryDirectory() as temporary:
            log = Path(temporary) / 'session.log'
            log.write_text(''.join(f'[19:00:00.{index:06d}] [I] {line}\n' for index, line in enumerate(lines)),
                           encoding='utf8')
            windows = [(b'19:00:00', b'19:01:00')]
            result, = MEASURE.summarize(log, windows, 42, 'abcdef12')
            with self.assertRaisesRegex(ValueError, 'unexpected pid/build'):
                MEASURE.summarize(log, windows, 99, 'abcdef12')
        metrics = result['metrics']
        self.assertEqual((2, 50, 1), tuple(metrics['non_test_present_interval_ms'][key] for key in ('n', 'mean', 'over50')))
        self.assertEqual(20, result['mean_source_fps'])
        self.assertEqual((1, 18), tuple(metrics['reflex_gpu_active_valid_dedup_ms'][key] for key in ('n', 'mean')))
        self.assertEqual(7, metrics['pacing_sdk_present_call_ms']['mean'])
        self.assertEqual(9, metrics['pacing_reflex_wait_ms']['mean'])
        self.assertNotIn('pacing_explicit_limiter_wait_ms', metrics)
        self.assertEqual((1, 8), tuple(metrics['nr_gpu_model_ms'][key] for key in ('n', 'mean')))
        self.assertEqual(4, metrics['nr_gpu_scene_history_ms']['mean'])
        self.assertEqual(2, metrics['nr_gpu_resolve_dispatch_ms']['mean'])
        self.assertNotIn('nr_gpu_target_copyback_ms', metrics)
        stages, = result['caller_cpu_windows']
        self.assertEqual({'tid': 12, 'op': 'srVendorEvaluate', 'kind': 'inclusive_call', 'windows': 2,
                          'calls': 4, 'wall_ms': 10.0, 'mean_ms': 2.5}, stages)

    def test_common_audit_deltas_and_health_noise(self):
        common = 'F6 common CPU audit: pid=42 tid=12 item={} path={} qpc_hz=1000000 '

        def row(item, path, multiplier):
            counters = (64, 1, 500, 64, 1, 300, 100, 100, 200, 0, 0, 0, 0)
            return common.format(item, path) + ' '.join(f'{field}={value * multiplier}'
                                                        for field, value in zip(MEASURE.AUDIT_COUNTERS, counters))

        records = [
            ('19:00:00', 'OptiScaler vF6 (abcdef12) loaded'),
            ('19:00:01', row('ExecuteCommandLists', 'tracking_off', 9)),
            ('19:00:03', 'OptiInput::LogInputHealthSnapshotLocked EndFrame health frame:600 mode:none foldedModePoll:10'),
            ('19:00:04', row('ExecuteCommandLists', 'tracking_off', 10)),
            ('19:00:05', row('ExecuteGuideBefore', 'stage', 1)),
            ('19:00:07', row('ExecuteCommandLists', 'tracking_off', 11)),
        ]
        with TemporaryDirectory() as temporary:
            log = Path(temporary) / 'session.log'
            log.write_text(''.join(f'[{clock}.000000] [I] {message}\n' for clock, message in records), encoding='utf8')
            result, = MEASURE.summarize(log, [(b'19:00:02', b'19:00:08')], 42, 'abcdef12')
        execute, guide = result['common_cpu_audit']
        self.assertEqual(704, execute['last_cumulative']['calls'])
        self.assertEqual(64, execute['observed_delta']['calls'])
        self.assertEqual(0.5, execute['observed_delta']['wall_mean_ms'])
        self.assertEqual(0.3, execute['observed_delta']['original_mean_ms'])
        self.assertEqual(0.2, execute['observed_delta']['wrapper_mean_ms'])
        self.assertIsNone(guide['observed_delta'])
        self.assertEqual(1, result['counts']['input_health_debug_lines'])
        self.assertEqual(10, result['counts']['input_health_folded_mode_poll_changes'])


if __name__ == '__main__':
    unittest.main()
