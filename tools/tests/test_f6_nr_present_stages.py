"""Independent pixel and provenance checks for the mode 101 stage reader."""

import json
import math
from pathlib import Path
from runpy import run_path
import struct
from tempfile import TemporaryDirectory
import unittest


analyze = run_path(str(Path(__file__).resolve().parents[1] / 'runtime' / 'Analyze-F6NrPresentStages.py'))['analyze']


class PresentStagesTest(unittest.TestCase):
    def setUp(self):
        temporary = TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)

    def fixture(self, fmt=28, width=4, height=2):
        meta = dict(schema='f6.nr-mode101-stages.v1', mode=101, ordinal=16, previousHistoryOrdinal=15,
                    route='native-dx12', ordinalKind='successful-SR-source', workingEncoding='sRGB-code-values',
                    sourceEncodingChoice=2, bufferIndex=0, backbufferFormat=28, configuration=0)
        for key in ('srSceneCaptured', 'previousPixelsCaptured', 'nativeGuidesCaptured', 'scanoutCaptured', 'sceneCoverageVerified'):
            meta[key] = False
        for index, key in enumerate(('pid', 'generation', 'guideEpoch', 'captureSerial', 'attempt', 'feature', 'context',
                'swapchain', 'backbuffer', 'producerQueue', 'producerList', 'producerFence', 'producerTarget', 'queue', 'list', 'fence', 'target'), 1):
            meta[key] = index
        meta['completed'] = meta['target']
        meta['images'] = []
        for index, (name, layout) in enumerate(zip(('raw', 'fresh', 'corrected', 'pictureMotion', 'pictureDistrust'), (fmt, fmt, fmt, 10, 61))):
            divisor = 2 if name == 'pictureDistrust' else 1
            stride = (width // divisor) * {10: 8, 24: 4, 28: 4, 61: 1}[layout]
            meta['images'].append(dict(name=name, resource=index + 101, dxgiFormat=layout,
                                       copyRect=[0, 0, width // divisor, height // divisor], rowBytes=stride))
            (self.directory / f'{name}.raw').write_bytes(bytes(stride * (height // divisor)))
        return meta

    def analyze_meta(self, meta):
        (self.directory / 'metadata.json').write_text(json.dumps(meta), encoding='utf-8')
        return analyze(self.directory)

    def region_fixture(self, width=4, height=2):
        meta = self.fixture(width=width, height=height)
        meta.pop('previousPixelsCaptured')
        region_width, region_height = min(width, 512), min(height, 512)
        meta.update(schema='f6.nr-mode101-stages.v2', previousRawRegionCaptured=True,
                    previousRawFullFrameCaptured=(region_width, region_height) == (width, height),
                    previousFreshCaptured=False, previousCorrectedCaptured=False)
        for image in meta['images']:
            image['allocationExtent'] = image['copyRect'][2:]
        meta['images'].append(dict(name='previousRaw', dxgiFormat=28, resource=106, allocationExtent=[width, height],
                                   copyRect=[(width-region_width)//2, (height-region_height)//2, region_width, region_height],
                                   rowBytes=region_width*4))
        (self.directory / 'previousRaw.raw').write_bytes(bytes(region_width * region_height * 4))
        return meta

    def test_fractional_motion_direction_and_nonfinite(self):
        meta = self.region_fixture()
        (self.directory / 'previousRaw.raw').write_bytes(b''.join(bytes([shade]*4) for shade in (0, 80, 160, 240)) * 2)
        (self.directory / 'raw.raw').write_bytes(b''.join(bytes([shade]*4) for shade in (40, 120, 200, 240)) * 2)
        (self.directory / 'pictureMotion.raw').write_bytes(b''.join(struct.pack('<4e', motion, 0, 0, 0)
            for motion in (.5, .5, .5, .5, .5, .5, .5, float('nan'))))
        region = self.analyze_meta(meta)['previousRawComparison']
        self.assertEqual(region['comparedPixels'], 6)
        self.assertEqual(region['outsidePreviousRegionPixels'], 1)
        self.assertEqual(region['nonfiniteMotionPixels'], 1)
        self.assertAlmostEqual(region['reprojectedRawRgbRms'], 0, places=7)
        self.assertAlmostEqual(region['samePositionRawRgbRms'], 40 / 255, places=7)

    def test_offset_region_and_half_open_box(self):
        meta = self.region_fixture(width=518)
        previous = self.directory / 'previousRaw.raw'
        with previous.open('r+b') as stream:
            stream.write(bytes([255] * 4))
        with (self.directory / 'raw.raw').open('r+b') as stream:
            stream.seek(3 * 4)
            stream.write(bytes([255] * 4))
        region = self.analyze_meta(meta)['previousRawComparison']
        self.assertEqual(region['rect'], [3, 0, 512, 2])
        self.assertEqual(region['comparedPixels'], 1024)
        self.assertEqual(region['samePositionRawRgbRms'], 0)
        self.assertEqual(region['reprojectedRawRgbRms'], 0)
        meta['images'][-1]['copyRect'][0] = 2
        with self.assertRaisesRegex(ValueError, 'wrong previousRaw layout'):
            self.analyze_meta(meta)

    def test_unobserved_region_is_not_zero_error(self):
        meta = self.region_fixture()
        (self.directory / 'pictureMotion.raw').write_bytes(struct.pack('<4e', 100, 0, 0, 0) * 8)
        region = self.analyze_meta(meta)['previousRawComparison']
        self.assertIsNone(region['reprojectedRawRgbRms'])
        self.assertIsNone(region['samePositionRawRgbRms'])
        for key, value in (('previousRawRegionCaptured', False), ('previousRawFullFrameCaptured', False),
                           ('previousCorrectedCaptured', True)):
            with self.subTest(key=key), self.assertRaises(ValueError):
                self.analyze_meta(dict(meta, **{key: value}))

    def test_packed_channels_and_fp16(self):
        for fmt, pixel, fresh, corrected, rms in (
            (10, bytes(8), struct.pack('<4e', 0, -.5, 0, 0), struct.pack('<4e', .5, -.5, 1, 1), math.sqrt(1.25 / 3)),
            (24, bytes(4), struct.pack('<I', 512 << 10), struct.pack('<I', 256 | (512 << 10) | (1023 << 20) | (3 << 30)), math.sqrt(((256/1023)**2 + 1) / 3)),
            (28, bytes(4), bytes([0, 16, 0, 0]), bytes([128, 16, 255, 255]), math.sqrt(((128/255)**2 + 1) / 3)),
        ):
            with self.subTest(fmt=fmt):
                meta = self.fixture(fmt)
                for name, content in zip(('raw', 'fresh', 'corrected'), (pixel, fresh, corrected)):
                    (self.directory / f'{name}.raw').write_bytes(content * 8)
                result = self.analyze_meta(meta)
                self.assertEqual([result[key] for key in ('freshRgbChangedFromRaw', 'correctedRgbChangedFromFresh',
                                 'correctedRgbChangedWithoutFreshEdit', 'correctedAlphaChangedFromFresh')], [8, 8, 0, 8])
                self.assertAlmostEqual(result['correctedToFreshRgbRms'], rms, places=7)

    def test_alpha_only_and_unedited_pixels_across_chunks(self):
        meta = self.fixture(width=514, height=128)
        plane = self.directory / 'corrected.raw'
        with plane.open('r+b') as stream:
            stream.write(bytes([0, 0, 0, 255]))
            stream.seek(-4, 2)
            stream.write(bytes([255, 0, 0, 0]))
        result = self.analyze_meta(meta)
        self.assertEqual(result['freshRgbChangedFromRaw'], 0)
        self.assertEqual(result['correctedAlphaChangedFromFresh'], 1)
        self.assertEqual(result['correctedRgbChangedWithoutFreshEdit'], 1)
        self.assertAlmostEqual(result['correctedToFreshRgbRms'], (result['pixels'] * 3) ** -.5)

    def test_reject_nonfinite_colour(self):
        for value in (float('nan'), float('inf')):
            meta = self.fixture(10)
            with (self.directory / 'fresh.raw').open('r+b') as stream:
                stream.write(struct.pack('<e', value))
            with self.assertRaisesRegex(ValueError, 'nonfinite'):
                self.analyze_meta(meta)

    def test_reject_wrong_provenance(self):
        for key, value in (('pid', True), ('producerFence', 0), ('completed', 16), ('target', (1 << 64) - 1),
                           ('previousHistoryOrdinal', 14), ('ordinalKind', 'bridge-source-boundary'),
                           ('route', 'unknown'), ('workingEncoding', 'auto'), ('scanoutCaptured', True)):
            with self.subTest(key=key):
                meta = self.fixture()
                meta[key] = value
                with self.assertRaises(ValueError):
                    self.analyze_meta(meta)

    def test_bridge_uses_its_own_source_clock(self):
        meta = self.region_fixture()
        meta.update(route='dx11-bridge', ordinalKind='bridge-source-boundary')
        result = self.analyze_meta(meta)
        self.assertEqual(result['route'], 'dx11-bridge')
        self.assertEqual(result['previousRawComparison']['comparedPixels'], result['pixels'])
        meta['ordinalKind'] = 'successful-SR-source'
        with self.assertRaisesRegex(ValueError, 'unknown route'):
            self.analyze_meta(meta)

    def test_reject_layout_and_short_planes(self):
        for field, value in (('name', 'raw'), ('resource', 101), ('dxgiFormat', 28), ('copyRect', [0, 0, 4, 2]), ('rowBytes', 4)):
            with self.subTest(field=field):
                meta = self.fixture()
                meta['images'][-1][field] = value
                with self.assertRaises(ValueError):
                    self.analyze_meta(meta)
        meta = self.fixture()
        (self.directory / 'pictureMotion.raw').write_bytes(b'')
        with self.assertRaisesRegex(ValueError, 'incomplete pictureMotion'):
            self.analyze_meta(meta)


if __name__ == '__main__':
    unittest.main()
