"""Exercise real-ordinal gating, layout and same-pixel mode 101 ROI metrics."""

import json
import math
import os
from pathlib import Path
from runpy import run_path
import struct
from tempfile import TemporaryDirectory
import unittest


analyze = run_path(str(Path(__file__).resolve().parents[1] / 'runtime' / 'Analyze-F6NrMode101Roi.py'))['analyze']
POST_COPY_STAGE = 'same command list after corrected writeback before Present or overlays'


def write_json(path, metadata):
    path.write_text(json.dumps(metadata), encoding='utf-8')


def shade(level, alpha=255):
    return bytes([level, level, level, alpha])


class Mode101RoiTest(unittest.TestCase):
    def setUp(self):
        temporary = TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def sample(self, ordinal, slot=0, extent=(16, 16), fmt=28, previous=None, stages=None, post_copy=None, **overrides):
        directory = self.root / f'frame-{ordinal}-slot-{slot}'
        directory.mkdir()
        width, height = map(lambda value: min(256, value), extent)
        left = ((extent[0] - width) // 2) // 2 * 2
        top = ((extent[1] - height) // 2) // 2 * 2
        box = [left, top, width, height]
        metadata = dict(schema='f6.nr-mode101-roi.v1', mode=101, pid=100, route='dx11-bridge',
                        ordinalKind='bridge-source-boundary', ordinal=ordinal, previousHistoryOrdinal=ordinal - 1,
                        attempt=ordinal * 2, generation=3, feature=4, context=5, guideEpoch=6, configuration=0,
                        captureSerial=ordinal * 3, swapchain=8, backbuffer=9 + slot, bufferIndex=slot,
                        backbufferFormat=fmt, workingEncoding='sRGB-code-values', sourceEncodingChoice=2,
                        producerQueue=10, producerList=11 + slot, producerFence=12, producerTarget=ordinal,
                        queue=13, list=14 + slot, fence=20 + slot, target=1, completed=2,
                        producerOrder='successful consumer queue Wait before NR recording',
                        sourceExtent=list(extent), copyRect=box, previousRawRegionCaptured=previous is not None,
                        previousRawFullFrameCaptured=previous is not None and [width, height] == list(extent),
                        srSceneCaptured=False, nativeGuidesCaptured=False, scanoutCaptured=False,
                        sceneCoverageVerified=False, previousFreshCaptured=False, previousCorrectedCaptured=False,
                        rows='native little-endian typed pixels; tight rows, no flip', images=[])
        layouts = [('raw', fmt), ('fresh', fmt), ('corrected', fmt), ('pictureMotion', 10), ('pictureDistrust', 61)]
        if previous is not None:
            layouts.append(('previousRaw', fmt))
        if post_copy is not None:
            layouts.append(('postCopyTarget', fmt))
            metadata.update(postCopyTargetCaptured=True, postCopyTargetStage=POST_COPY_STAGE)
            stages = {**(stages or {}), 'postCopyTarget': post_copy}
        stages = stages or {}
        for resource, (name, layout) in enumerate(layouts, 200):
            if post_copy is not None and name in ('fresh', 'postCopyTarget'):
                resource = metadata['backbuffer']
            divisor = 2 if name == 'pictureDistrust' else 1
            stride = width // divisor * {28: 4, 24: 4, 10: 8, 61: 1}[layout]
            metadata['images'].append(dict(name=name, dxgiFormat=layout, resource=resource, rowBytes=stride,
                                           copyRect=[value // divisor for value in box],
                                           allocationExtent=[value // divisor for value in extent]))
            payload = previous if name == 'previousRaw' else stages.get(name, bytes(stride * height // divisor))
            (directory / f'{name}.raw').write_bytes(payload)
        metadata.update(overrides)
        write_json(directory / 'metadata.json', metadata)
        return directory

    def burst(self, *ordinals, failed=(), termination='window-expired', **overrides):
        rows = [dict(slot=slot, ordinal=ordinal, previousOrdinal=ordinal - 1,
                     status='write-failed' if ordinal in failed else 'saved',
                     directory=None if ordinal in failed else f'frame-{ordinal}-slot-{slot}')
                for slot, ordinal in enumerate(ordinals)]
        metadata = dict(schema='f6.nr-mode101-burst.v1', pid=100, requestedSamples=4, windowMs=2000,
                        termination=termination, leadingAndTrailingCoverageKnown=False, observedSamples=rows,
                        ordinalGaps=[dict(first=before + 1, last=after - 1)
                                     for before, after in zip(ordinals, ordinals[1:]) if after > before + 1])
        metadata.update(overrides)
        write_json(self.root / 'burst.json', metadata)

    def test_shared_blocks_temporal_rms_and_true_working_pixel_changes(self):
        extent = (34, 18)
        width, height = extent
        pixels = width * height
        before = shade(0) * pixels
        raw = (shade(64) * 16 + shade(128) * 16 + shade(255) * 2) * height
        fresh = shade(100) + raw[4:]
        corrected = shade(110) + shade(96, 128) + fresh[8:]
        self.sample(20, extent=extent, stages=dict(raw=before, fresh=before, corrected=before))
        self.sample(21, slot=1, extent=extent, previous=before, stages=dict(raw=raw, fresh=fresh, corrected=corrected))
        self.burst(20, 21)
        result = analyze([self.root])
        self.assertTrue(result['burstManifestVerified'])
        self.assertEqual(result['blockRects'], [[0, 0, 16, 16], [16, 0, 16, 16]])
        pair, = result['adjacentPairs']
        self.assertTrue(pair['previousRawByteMatch'])
        self.assertAlmostEqual(pair['stages']['raw']['blockMeanLumaRms'], math.sqrt((64**2 + 128**2) / 2) / 255)
        self.assertAlmostEqual(pair['stages']['raw']['roiPixelLumaRms'],
                               math.sqrt((16 * (64**2 + 128**2) + 2 * 255**2) / width) / 255)
        self.assertAlmostEqual(pair['stages']['fresh']['blockMeanLumaDeltas'][0], (64 + 36 / 256) / 255)
        self.assertAlmostEqual(pair['stages']['corrected']['blockMeanLumaDeltas'][0], (64 + 78 / 256) / 255)
        writes = result['frames'][1]['correctedVsFresh']
        self.assertEqual(writes['freshRgbChangedFromRaw'], 1)
        self.assertEqual(writes['correctedRgbChangedFromFresh'], 2)
        self.assertEqual(writes['correctedRgbUnchangedFromFresh'], pixels - 2)
        self.assertEqual(writes['correctedRgbChangedWithoutFreshEdit'], 1)
        self.assertEqual(writes['correctedAlphaChangedFromFresh'], 1)
        self.assertAlmostEqual(writes['correctedToFreshRgbRms'], math.sqrt((10**2 + 32**2) / pixels) / 255)
        steps = result['frames'][1]['storedRgbCodeSteps']
        self.assertEqual(steps['codeStepUnit'], 'native UNORM codes')
        self.assertEqual(steps['freshMinusRaw']['maxRgbCodeStepPixelCounts'], {0: pixels - 1, 36: 1})
        self.assertEqual(steps['correctedMinusFresh']['maxRgbCodeStepPixelCounts'], {0: pixels - 2, 10: 1, 32: 1})
        self.assertEqual(steps['freshMinusRaw']['rgbChangedFraction'], 1 / pixels)
        self.assertEqual(steps['correctedMinusFresh']['rgbChangedFraction'], 2 / pixels)

    def test_guide_coverage_and_unchanged_candidates_are_distinct(self):
        extent = (262, 16)
        pixels = 256 * 16
        raw = shade(100) * pixels
        fresh = shade(101) * 3 + raw[12:]
        corrected = shade(101) + shade(102) + fresh[8:]
        guides = b''.join(struct.pack('<4e', *guide) for guide in ((-2, 0, .5, 1), (0, 0, 1, 1),
                         (-6, 0, .5, 1), (0, 0, 0, 1), (0, 0, math.nan, 1), (0, 0, .5, 0)))
        guides += bytes(pixels * 8 - len(guides))
        distrust = bytes([255, 254]) + bytes(pixels // 4 - 2)
        self.sample(20, extent=extent, stages=dict(raw=raw, fresh=fresh, corrected=corrected,
                    pictureMotion=guides, pictureDistrust=distrust))
        self.burst(20)
        result = analyze([self.root])
        coverage = result['frames'][0]['guideCoverage']
        self.assertEqual(coverage['packedEligiblePixels'], 5)
        self.assertEqual(coverage['packedEligibleFraction'], 5 / pixels)
        self.assertEqual(coverage['historyCandidatePixels'], 2)
        self.assertEqual(coverage['historyCandidateFraction'], 2 / pixels)
        self.assertEqual(coverage['historyCandidateWithFreshRgbEditPixels'], 2)
        self.assertEqual(coverage['historyCandidateWithFreshRgbEditAndUnchangedRgbPixels'], 1)
        self.assertEqual(coverage['hardDistrustInputTexels'], 1)
        self.assertEqual(coverage['hardDistrustInputFraction'], 4 / pixels)
        self.assertIn('The ROI does not distinguish these', result['scope'])

    def test_round_trip_rejection_is_not_a_neighbour_veto(self):
        guides = [(0, 0, -4, 0), (0, 0, -5, 0), (0, 0, -4, 0), (0, 0, math.nan, 0)]
        motion = b''.join(struct.pack('<4e', *guide) for guide in guides + [(0, 0, 1, 1)] * 252)
        planes = dict(pictureMotion=motion, fresh=shade(80) + bytes(255 * 4))
        self.sample(20, stages=planes, guideReasonsEncoded=True)
        self.sample(21, slot=1, stages=planes)
        self.burst(20, 21)
        frames = analyze([self.root])['frames']
        counts = frames[0]['guideCoverage']['packedRejections']
        self.assertEqual(counts['pixelsByCode'], {4: 2, 5: 1, 0: 1})
        self.assertEqual(counts['freshRgbEditedPixelsByCode'][4], 1)
        self.assertEqual(counts['closureFractionOfRoi'], 2 / 256)
        self.assertEqual(counts['closureFractionOfRejected'], 2 / 4)
        self.assertEqual(counts['neighbourVetoFractionOfRoi'], 1 / 256)
        self.assertNotIn('packedRejections', frames[1]['guideCoverage'])

    def test_post_copy_target_compares_bytes_and_preserves_legacy_planes(self):
        corrected = shade(100) * 256
        self.sample(20, stages=dict(corrected=corrected))
        self.sample(21, slot=1, previous=bytes(1024), stages=dict(corrected=corrected), post_copy=corrected)
        mismatch = shade(101) + shade(100, 254) + corrected[8:]
        self.sample(22, slot=2, stages=dict(corrected=corrected), post_copy=mismatch)
        self.burst(20, 21, 22)
        legacy, match, changed = [frame['postCopyTargetVsCorrected'] for frame in analyze([self.root])['frames']]
        self.assertIsNone(legacy)
        self.assertTrue(match['byteMatch'])
        self.assertEqual(match['rgbChangedPixels'], 0)
        self.assertFalse(changed['byteMatch'])
        self.assertEqual(changed['rgbChangedPixels'], 1)
        self.assertEqual(changed['rgbChangedFraction'], 1 / 256)
        self.assertEqual(changed['alphaChangedPixels'], 1)
        self.assertEqual(changed['maxRgbCodeStepPixelCounts'], {0: 255, 1: 1})

    def test_post_copy_target_requires_provenance_identity_and_same_layout(self):
        before = self.sample(20)
        after = self.sample(21, slot=1, post_copy=bytes(1024))
        manifest = after / 'metadata.json'
        original = json.loads(manifest.read_text())
        for message, bad_value in (
            ('unknown post-copy target stage', lambda row: row.update(postCopyTargetStage='after Present')),
            ('real backbuffer', lambda row: row.update(backbufferFormat=24)),
            ('real backbuffer', lambda row: row['images'][-1].update(resource=299)),
            ('real backbuffer', lambda row: row['images'][1].update(resource=299)),
            ('wrong postCopyTarget layout', lambda row: row['images'][-1].update(dxgiFormat=24)),
            ('wrong postCopyTarget layout', lambda row: row['images'][-1]['copyRect'].__setitem__(0, 2)),
        ):
            with self.subTest(message=message):
                metadata = json.loads(json.dumps(original))
                bad_value(metadata)
                write_json(manifest, metadata)
                with self.assertRaisesRegex(ValueError, message):
                    analyze([before, after])

    def test_sparse_sequence_never_forms_a_pair_across_a_gap(self):
        self.sample(20)
        self.sample(24, slot=2)
        self.sample(25, slot=3)
        self.burst(20, 22, 24, 25, failed=(22,), termination='sample-limit')
        result = analyze([self.root])
        self.assertEqual(result['missingSelectedOrdinals'], [dict(first=21, last=23)])
        self.assertEqual(result['burstOrdinalGaps'], [dict(first=21, last=21), dict(first=23, last=23)])
        pair, = result['adjacentPairs']
        self.assertEqual((pair['previousOrdinal'], pair['ordinal']), (24, 25))
        self.assertIsNone(pair['previousRawByteMatch'])

    def test_failed_or_partial_burst_is_not_zero_motion(self):
        self.burst(20, failed=(20,), termination='capture-rejected')
        result = analyze([self.root])
        self.assertEqual(result['temporalEvidence'], 'no-saved-samples')
        self.assertTrue(result['burstManifestVerified'])
        self.assertEqual(result['burstPid'], 100)
        self.assertIsNone(result['source'])
        self.assertEqual(result['burstObservedSamples'][0]['status'], 'write-failed')
        self.assertEqual(result['adjacentPairs'], [])
        self.burst()
        self.assertEqual(analyze([self.root])['burstTermination'], 'window-expired')
        self.burst(20)
        with self.assertRaises(FileNotFoundError):
            analyze([self.root])
        self.sample(20)
        result = analyze([self.root])
        self.assertEqual(result['temporalEvidence'], 'no-adjacent-pair')
        self.assertEqual(result['frames'][0]['ordinal'], 20)
        self.assertEqual(result['adjacentPairs'], [])
        self.burst(20, 22)
        self.sample(22, slot=1)
        self.assertEqual(analyze([self.root])['temporalEvidence'], 'no-adjacent-pair')

    def test_stage_attribution_preserves_signed_block_delta(self):
        def planes(raw, fresh, corrected):
            return {name: shade(level) * 256 for name, level in zip(('raw', 'fresh', 'corrected'), (raw, fresh, corrected))}

        before = self.sample(20, stages=planes(50, 40, 55))
        after = self.sample(21, slot=1, stages=planes(50, 60, 35))
        result = analyze([before, after])
        self.assertEqual(result['temporalEvidence'], 'adjacent-block-deltas')
        pair, = result['adjacentPairs']
        self.assertIsNone(pair['rawToFresh']['blockRmsRatio'])
        self.assertAlmostEqual(pair['rawToFresh']['blockDeltaChangeRms'], 20 / 255)
        self.assertAlmostEqual(pair['freshToCorrected']['blockRmsRatio'], 1)
        self.assertAlmostEqual(pair['freshToCorrected']['blockDeltaChangeRms'], 40 / 255)

    def test_current_model_edit_detail_is_not_raw_detail(self):
        raw = (shade(60) + shade(160)) * 128
        fresh = (shade(65) + shade(155)) * 128
        for slot, output in enumerate((raw, fresh, (shade(55) + shade(165)) * 128)):
            self.sample(20 + slot, slot=slot, stages=dict(raw=raw, fresh=fresh, corrected=output))
        self.sample(23, slot=3, stages=dict(raw=raw, fresh=raw, corrected=raw))
        self.burst(20, 21, 22, 23)
        stats = [frame['sameFrameSpatialDetail'] for frame in analyze([self.root])['frames']]
        for row in stats:
            self.assertEqual(row['edgePairs'], 2 * 16 * 15)
        self.assertGreater(stats[0]['freshPicture']['signedProjection'], 1)
        for row, expected in zip(stats, (0, 1, -1)):
            self.assertAlmostEqual(row['freshMinusRawEdit']['signedProjection'], expected)
        self.assertIsNone(stats[3]['freshMinusRawEdit']['signedProjection'])
        self.assertEqual(stats[1]['correctionGradientRms'], 0)

    def test_pre_nr_edges_distinguish_model_loss_from_correction_loss(self):
        flat = shade(120) * 256
        edges = (shade(60) + shade(180)) * 128
        half_edges = (shade(90) + shade(150)) * 128
        for slot, (raw, fresh, corrected) in enumerate(((edges, half_edges, half_edges),
                                                        (edges, edges, flat), (flat, edges, edges))):
            self.sample(20 + slot, slot=slot, stages=dict(raw=raw, fresh=fresh, corrected=corrected))
        self.burst(20, 21, 22)
        stages = [row['sameFrameSpatialDetail']['preNrPicture'] for row in analyze([self.root])['frames']]
        self.assertAlmostEqual(stages[0]['freshSignedProjection'], 0.5)
        self.assertAlmostEqual(stages[0]['correctedSignedProjection'], 0.5)
        self.assertAlmostEqual(stages[1]['freshSignedProjection'], 1.0)
        self.assertAlmostEqual(stages[1]['correctedSignedProjection'], 0.0)
        self.assertIsNone(stages[2]['freshSignedProjection'])
        self.assertIsNone(stages[2]['correctedSignedProjection'])

    def test_small_roi_has_pixel_comparison_but_no_block_statistic(self):
        before = self.sample(20, extent=(8, 16))
        after = self.sample(21, slot=1, extent=(8, 16))
        result = analyze([before, after])
        self.assertEqual(result['temporalEvidence'], 'no-full-blocks')
        pair, = result['adjacentPairs']
        self.assertEqual(pair['stages']['fresh']['roiPixelLumaRms'], 0)
        self.assertIsNone(pair['freshToCorrected']['blockDeltaChangeRms'])
        self.assertIsNone(pair['freshToCorrected']['blockRmsRatio'])

    @unittest.skipUnless(os.getenv('F6_NR_WARP_BURST'), 'requires an explicit dynamic NrPresentationOutputWarp bundle')
    def test_real_warp_stage_readback(self):
        result = analyze([os.environ['F6_NR_WARP_BURST']])
        self.assertTrue(result['burstManifestVerified'])
        pairs = result['adjacentPairs']
        self.assertEqual([(pair['previousOrdinal'], pair['ordinal'], pair['previousRawByteMatch']) for pair in pairs],
                         [(101, 102, True), (104, 105, None)])
        for pair in pairs:
            for key, delta in (('raw', 0), ('fresh', 40), ('corrected', 10)):
                self.assertAlmostEqual(pair['stages'][key]['blockMeanLumaRms'], delta / 255)
            self.assertAlmostEqual(pair['freshToCorrected']['blockRmsRatio'], .25)
        for frame in result['frames']:
            target = frame['postCopyTargetVsCorrected']
            if target is not None:
                self.assertTrue(target['byteMatch'])
                self.assertEqual(target['rgbChangedPixels'], 0)
                self.assertGreater(frame['storedRgbCodeSteps']['correctedMinusFresh']['rgbChangedPixels'], 0)

    def test_historical_and_endpoint_guide_provenance(self):
        distrust = 'input to FinishedPictureGuide, not a separately bound FB16 input or pixel-acceptance mask'
        implementations = ('packed FinishedPictureGuide bound to FB16 pool',
                           'packed FinishedPictureGuide bound to FB16 endpoint dispatch')
        for index, implementation in enumerate(implementations):
            with self.subTest(implementation=implementation):
                ordinal = 30 + index * 2
                before = self.sample(ordinal, pictureMotionProvenance=implementation, pictureDistrustProvenance=distrust)
                after = self.sample(ordinal + 1, slot=1, pictureMotionProvenance=implementation,
                                    pictureDistrustProvenance=distrust)
                frames = analyze([before, after])['frames']
                self.assertEqual([frame['pictureMotionProvenance'] for frame in frames], [implementation] * 2)
                self.assertEqual([frame['pictureDistrustProvenance'] for frame in frames], [distrust] * 2)

    def test_missing_guide_provenance_is_unknown_and_unverified_claim_is_rejected(self):
        before = self.sample(34)
        after = self.sample(35, slot=1)
        for frame in analyze([before, after])['frames']:
            self.assertIsNone(frame['pictureMotionProvenance'])
            self.assertIsNone(frame['pictureDistrustProvenance'])
        bad = self.sample(36, pictureMotionProvenance='packed FinishedPictureGuide bound to FB16 endpoint dispatch',
                          pictureDistrustProvenance='pixel acceptance mask')
        with self.assertRaisesRegex(ValueError, 'unknown ROI guide provenance'):
            analyze([after, bad])

    def test_explicit_order_and_previous_raw_mismatch(self):
        before = self.sample(20)
        after = self.sample(21, slot=1, previous=bytes(16 * 16 * 4))
        self.assertFalse(analyze([before, after])['burstManifestVerified'])
        with self.assertRaisesRegex(ValueError, 'increasing source order'):
            analyze([after, before])
        (after / 'previousRaw.raw').write_bytes(shade(0) * (16 * 16))
        with self.assertRaisesRegex(ValueError, 'does not match adjacent raw bytes'):
            analyze([before, after])

    def test_half_resolution_layout_and_true_offset(self):
        extent = (262, 20)
        before = self.sample(20, extent=extent)
        after = self.sample(21, slot=1, extent=extent, previous=bytes(256 * 20 * 4))
        self.assertEqual(analyze([before, after])['blockRects'][0], [2, 0, 16, 16])
        manifest = after / 'metadata.json'
        metadata = json.loads(manifest.read_text())
        metadata['images'][4]['copyRect'][0] = 2
        write_json(manifest, metadata)
        with self.assertRaisesRegex(ValueError, 'wrong pictureDistrust layout'):
            analyze([before, after])

    def test_format_packed_unorm_and_float(self):
        for fmt, pixel, luma in ((24, struct.pack('<I', 1023 | (3 << 30)), 0.2126),
                                 (10, struct.pack('<4e', -0.5, 1.25, 0, 1), 1.25 * 0.7152 - 0.5 * 0.2126)):
            with self.subTest(fmt=fmt):
                before = self.sample(fmt, fmt=fmt)
                after = self.sample(fmt + 1, slot=1, fmt=fmt, stages=dict(corrected=pixel * 256))
                result = analyze([before, after])
                self.assertAlmostEqual(result['adjacentPairs'][0]['stages']['corrected']['blockMeanLumaRms'], luma)
                self.assertEqual(result['frames'][1]['correctedVsFresh']['correctedAlphaChangedFromFresh'], 256)
                steps = result['frames'][1]['storedRgbCodeSteps']
                expected = 1023 if fmt == 24 else 0x3D00
                self.assertEqual(steps['correctedMinusFresh']['maxRgbCodeStepPixelCounts'], {expected: 256})

    def test_missing_receipt_or_changed_owner_fails_closed(self):
        before = self.sample(20)
        for slot, (key, value) in enumerate((('pid', 101), ('queue', 30), ('feature', 40), ('guideEpoch', 70),
                                             ('configuration', 100), ('completed', 0), ('target', 3),
                                             ('fence', 12), ('producerTarget', 0), ('producerOrder', 'ready'),
                                             ('previousHistoryOrdinal', 18), ('schema', 'f6.nr-mode101-stages.v2')), 1):
            with self.subTest(key=key):
                after = self.sample(21, slot=slot, **{key: value})
                with self.assertRaises(ValueError):
                    analyze([before, after])

    def test_unverified_burst_slot_and_inexact_payload(self):
        before = self.sample(20)
        after = self.sample(21, slot=1)
        self.burst(20, 22)
        with self.assertRaisesRegex(ValueError, 'saved burst slot'):
            analyze([before, after])
        self.burst(20, 21)
        (after / 'fresh.raw').write_bytes(bytes(1025))
        with self.assertRaisesRegex(ValueError, 'wrong fresh byte count'):
            analyze([self.root])


if __name__ == '__main__':
    unittest.main()
