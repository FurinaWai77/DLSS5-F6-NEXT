"""Compare bounded mode 101 working-colour ROI samples without flow alignment."""

import argparse
from collections import Counter
import json
import math
from pathlib import Path
import struct


SCHEMA = 'f6.nr-mode101-roi.v1'
BURST_SCHEMA = 'f6.nr-mode101-burst.v1'
STAGES = ('raw', 'fresh', 'corrected')
PLANES = (*STAGES, 'pictureMotion', 'pictureDistrust', 'previousRaw')
POST_COPY_STAGE = 'same command list after corrected writeback before Present or overlays'
BYTES = {10: 8, 24: 4, 28: 4, 61: 1}
ORDINAL_KINDS = {'dx11-bridge': 'bridge-source-boundary', 'native-dx12': 'successful-SR-source'}
ENCODINGS = ('linear-scRGB', 'sRGB-code-values', 'gamma-2.2-code-values')
MOTION_PROVENANCE = ('packed FinishedPictureGuide bound to FB16 pool',
                     'packed FinishedPictureGuide bound to FB16 endpoint dispatch')
DISTRUST_PROVENANCE = 'input to FinishedPictureGuide, not a separately bound FB16 input or pixel-acceptance mask'
UINT64_MAX = (1 << 64) - 1
BLOCK = 16
ROI_LIMIT = 256
OWNER_KEYS = ('pid', 'route', 'ordinalKind', 'swapchain', 'generation', 'feature', 'context',
              'guideEpoch', 'configuration', 'producerQueue', 'queue', 'backbufferFormat',
              'workingEncoding', 'sourceEncodingChoice', 'sourceExtent', 'copyRect')


def require(condition, message):
    if not condition:
        raise ValueError(message)


def integer(value, low=1, high=UINT64_MAX - 1):
    return type(value) is int and low <= value <= high


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, f'duplicate manifest key: {key}')
        result[key] = value
    return result


def read_manifest(path):
    limit = 32 * 1024
    with path.open('rb') as stream:
        data = stream.read(limit + 1)
    require(len(data) <= limit, 'oversized manifest')
    manifest = json.loads(data.decode('utf-8'), object_pairs_hook=unique_object)
    require(isinstance(manifest, dict), 'manifest must be an object')
    return manifest


def exact_integers(values, expected):
    return type(values) is list and all(type(value) is int for value in values) and values == list(expected)


def internal_gaps(ordinals):
    return [dict(first=before + 1, last=after - 1)
            for before, after in zip(ordinals, ordinals[1:]) if after > before + 1]


def read_burst(directory):
    burst = read_manifest(directory / 'burst.json')
    require(burst.get('schema') == BURST_SCHEMA and integer(burst.get('pid'), high=(1 << 32) - 1)
            and type(burst.get('requestedSamples')) is int and burst['requestedSamples'] == 4
            and type(burst.get('windowMs')) is int and burst['windowMs'] == 2000
            and burst.get('leadingAndTrailingCoverageKnown') is False, 'invalid burst contract')
    require(burst.get('termination') in ('sample-limit', 'window-expired', 'source-changed',
                                        'capture-rejected', 'shutdown'), 'invalid burst termination')
    rows = burst.get('observedSamples')
    require(type(rows) is list and len(rows) <= burst['requestedSamples'], 'invalid observed samples')
    require(burst['termination'] != 'sample-limit' or len(rows) == burst['requestedSamples'],
            'sample-limit burst has incomplete slots')
    saved = {}
    ordinals = []
    for slot, row in enumerate(rows):
        require(isinstance(row, dict) and integer(row.get('slot'), 0, 3) and row['slot'] == slot
                and integer(row.get('ordinal')) and integer(row.get('previousOrdinal'))
                and row['ordinal'] == row['previousOrdinal'] + 1, 'invalid burst slot identity')
        ordinal = row['ordinal']
        require(not ordinals or ordinal > ordinals[-1], 'non-increasing observed ordinals')
        ordinals.append(ordinal)
        status = row.get('status')
        if status == 'saved':
            name = f'frame-{ordinal}-slot-{slot}'
            require(row.get('directory') == name, 'wrong saved slot directory')
            saved[directory / name] = row
        else:
            require(status in ('recording-rejected', 'write-failed', 'shutdown')
                    and 'directory' in row and row['directory'] is None, 'invalid failed slot')
    gaps = burst.get('ordinalGaps')
    require(type(gaps) is list and all(isinstance(gap, dict) and integer(gap.get('first')) and integer(gap.get('last'))
                                      for gap in gaps) and gaps == internal_gaps(ordinals), 'invalid burst ordinal gaps')
    return saved, burst


def read_sample(directory):
    meta = read_manifest(directory / 'metadata.json')
    require(meta.get('schema') == SCHEMA and type(meta.get('mode')) is int and meta['mode'] == 101,
            'not a mode 101 ROI capture')
    unknown = ('srSceneCaptured', 'nativeGuidesCaptured', 'scanoutCaptured', 'sceneCoverageVerified',
               'previousFreshCaptured', 'previousCorrectedCaptured')
    require(all(meta.get(key) is False for key in unknown), 'invalid scope flags')
    keys = ('ordinal', 'previousHistoryOrdinal', 'attempt', 'generation', 'feature', 'context', 'guideEpoch',
            'captureSerial', 'swapchain', 'backbuffer', 'backbufferFormat', 'producerQueue', 'producerList',
            'producerFence', 'producerTarget', 'queue', 'list', 'fence', 'target', 'completed')
    require(integer(meta.get('pid'), high=(1 << 32) - 1) and all(integer(meta.get(key)) for key in keys)
            and integer(meta.get('configuration'), 0, UINT64_MAX) and integer(meta.get('bufferIndex'), 0, (1 << 32) - 1),
            'incomplete source, owner or fence receipt')
    require(meta['ordinal'] == meta['previousHistoryOrdinal'] + 1, 'nonadjacent recorded history')
    require(meta.get('producerOrder') == 'successful consumer queue Wait before NR recording', 'unknown producer order')
    require(meta['completed'] >= meta['target'] and meta['fence'] != meta['producerFence'],
            'missing physical readback fence completion')
    route = meta.get('route')
    require(type(route) is str and route in ORDINAL_KINDS and meta.get('ordinalKind') == ORDINAL_KINDS[route]
            and meta.get('workingEncoding') in ENCODINGS and integer(meta.get('sourceEncodingChoice'), 1, 4),
            'unknown route or working encoding')
    extent = meta.get('sourceExtent')
    require(type(extent) is list and len(extent) == 2
            and all(integer(value, 2, 16384) and value % 2 == 0 for value in extent), 'invalid picture extent')
    width, height = (min(value, ROI_LIMIT) for value in extent)
    box = [((extent[0] - width) // 2) & ~1, ((extent[1] - height) // 2) & ~1, width, height]
    require(exact_integers(meta.get('copyRect'), box), 'wrong fixed ROI')
    previous = meta.get('previousRawRegionCaptured')
    require(type(previous) is bool and meta.get('previousRawFullFrameCaptured') is (previous and box[2:] == extent),
            'wrong previousRaw coverage')
    post_copy = meta.get('postCopyTargetCaptured', False)
    require(type(post_copy) is bool and
            (meta.get('postCopyTargetStage') == POST_COPY_STAGE if post_copy else 'postCopyTargetStage' not in meta),
            'unknown post-copy target stage')
    images = meta.get('images')
    names = PLANES if previous else PLANES[:-1]
    if post_copy:
        names += ('postCopyTarget',)
    require(type(images) is list and len(images) == len(names) and all(isinstance(image, dict) for image in images)
            and tuple(image.get('name') for image in images) == names, 'wrong ROI planes')
    resources = [image.get('resource') for image in images]
    original_resources = resources[:-1] if post_copy else resources
    require(all(integer(resource) for resource in resources) and len(set(original_resources)) == len(original_resources),
            'aliased or missing ROI planes')
    fmt = images[0].get('dxgiFormat')
    require(integer(fmt) and fmt in (10, 24, 28), 'unsupported working colour format')
    if post_copy:
        require(resources[-1] == resources[1] == meta['backbuffer'] and meta['backbufferFormat'] == fmt,
                'post-copy target must identify the real backbuffer in the corrected format')
    require(meta.get('rows') == 'native little-endian typed pixels; tight rows, no flip', 'unknown ROI row encoding')
    if 'pictureMotionProvenance' in meta or 'pictureDistrustProvenance' in meta:
        require(meta.get('pictureMotionProvenance') in MOTION_PROVENANCE and
                meta.get('pictureDistrustProvenance') == DISTRUST_PROVENANCE, 'unknown ROI guide provenance')
    data = {}
    for name, image in zip(names, images):
        expected = {'pictureMotion': 10, 'pictureDistrust': 61}.get(name, fmt)
        divisor = 2 if name == 'pictureDistrust' else 1
        row_bytes = width // divisor * BYTES[expected]
        require(type(image.get('dxgiFormat')) is int and image['dxgiFormat'] == expected
                and exact_integers(image.get('allocationExtent'), [value // divisor for value in extent])
                and exact_integers(image.get('copyRect'), [value // divisor for value in box])
                and type(image.get('rowBytes')) is int and image['rowBytes'] == row_bytes, f'wrong {name} layout')
        size = row_bytes * (height // divisor)
        with (directory / f'{name}.raw').open('rb') as stream:
            payload = stream.read(size + 1)
        require(len(payload) == size, f'wrong {name} byte count')
        data[name] = payload
    return meta, fmt, data


def colours(data, fmt):
    if fmt == 10:
        for pixel in struct.iter_unpack('<4e', data):
            require(all(map(math.isfinite, pixel)), 'nonfinite working colour')
            yield pixel
    elif fmt == 28:
        yield from (tuple(channel / 255 for channel in pixel) for pixel in struct.iter_unpack('4B', data))
    else:
        for (packed,) in struct.iter_unpack('<I', data):
            rgb = tuple(((packed >> shift) & 1023) / 1023 for shift in (0, 10, 20))
            yield (*rgb, (packed >> 30) / 3)


def luma(pixel):
    return 0.2126 * pixel[0] + 0.7152 * pixel[1] + 0.0722 * pixel[2]


def storage_codes(data, fmt):
    if fmt == 10:
        for pixel in struct.iter_unpack('<4H', data):
            yield tuple(0xFFFF - channel if channel & 0x8000 else channel + 0x8000 for channel in pixel)
    elif fmt == 28:
        yield from struct.iter_unpack('4B', data)
    else:
        for (packed,) in struct.iter_unpack('<I', data):
            yield (packed & 1023, (packed >> 10) & 1023, (packed >> 20) & 1023, packed >> 30)


def max_rgb_step(before, after):
    return max(abs(left - right) for left, right in zip(before[:3], after[:3]))


def step_distribution(steps, pixels):
    changed = pixels - steps[0]
    return dict(rgbChangedPixels=changed, rgbChangedFraction=changed / pixels,
                maxRgbCodeStep=max(steps), maxRgbCodeStepPixelCounts=dict(sorted(steps.items())))


def guide_candidate(guide, index, box, extent):
    offset_x, offset_y, confidence, coverage = guide
    if coverage != 1.0 or not all(map(math.isfinite, (offset_x, offset_y, confidence))) or not 0 < confidence <= 1:
        return False
    left, top, width, _ = box
    previous_x = round(left + index % width + offset_x)
    previous_y = round(top + index // width + offset_y)
    return 0 <= previous_x < extent[0] and 0 <= previous_y < extent[1]


def measure_sample(data, fmt, box, extent, reasons_encoded=False):
    pixels = box[2] * box[3]
    luminance = {name: [] for name in STAGES}
    raw_to_fresh, fresh_to_corrected = Counter(), Counter()
    no_edit_changed = alpha_changed = 0
    guide_covered = candidates = candidate_edits = candidate_edits_unchanged = 0
    rejected = Counter()
    rejected_edits = Counter()
    energy = 0.0
    codes = zip(*(storage_codes(data[name], fmt) for name in STAGES))
    values = zip(*(colours(data[name], fmt) for name in STAGES))
    guides = struct.iter_unpack('<4e', data['pictureMotion'])
    for index, (stored, decoded, guide) in enumerate(zip(codes, values, guides)):
        raw_code, fresh_code, output_code = stored
        raw, fresh, output = decoded
        edit_step = max_rgb_step(raw_code, fresh_code)
        correction_step = max_rgb_step(fresh_code, output_code)
        raw_to_fresh[edit_step] += 1
        fresh_to_corrected[correction_step] += 1
        no_edit_changed += edit_step == 0 and correction_step > 0
        alpha_changed += output_code[3] != fresh_code[3]
        guide_covered += guide[3] == 1.0
        if reasons_encoded and guide[3] == 0.0:
            reason = -guide[2]
            code = int(reason) if reason.is_integer() and 1 <= reason <= 8 else 0
            rejected[code] += 1
            rejected_edits[code] += edit_step > 0
        if guide_candidate(guide, index, box, extent):
            candidates += 1
            candidate_edits += edit_step > 0
            candidate_edits_unchanged += edit_step > 0 and correction_step == 0
        energy += sum((output[channel] - fresh[channel]) ** 2 for channel in range(3))
        for name, value in zip(STAGES, (raw, fresh, output)):
            luminance[name].append(luma(value))
    distribution = dict(codeStepUnit='ordered binary16 codes' if fmt == 10 else 'native UNORM codes',
                        freshMinusRaw=step_distribution(raw_to_fresh, pixels),
                        correctedMinusFresh=step_distribution(fresh_to_corrected, pixels))
    writes = dict(pixels=pixels, freshRgbChangedFromRaw=pixels - raw_to_fresh[0],
                  correctedRgbChangedFromFresh=pixels - fresh_to_corrected[0],
                  correctedRgbUnchangedFromFresh=fresh_to_corrected[0],
                  correctedRgbChangedWithoutFreshEdit=no_edit_changed,
                  correctedAlphaChangedFromFresh=alpha_changed,
                  correctedToFreshRgbRms=math.sqrt(energy / (3 * pixels)))
    distrust = data['pictureDistrust']
    hard_distrust = distrust.count(255)
    guide_metrics = dict(packedEligiblePixels=guide_covered, packedEligibleFraction=guide_covered / pixels,
                         historyCandidatePixels=candidates, historyCandidateFraction=candidates / pixels,
                         historyCandidateWithFreshRgbEditPixels=candidate_edits,
                         historyCandidateWithFreshRgbEditAndUnchangedRgbPixels=candidate_edits_unchanged,
                         hardDistrustInputTexels=hard_distrust, hardDistrustInputTexelCount=len(distrust),
                         hardDistrustInputFraction=hard_distrust / len(distrust))
    if reasons_encoded:
        guide_metrics['packedRejections'] = dict(
            roiPixels=pixels, rejectedPixels=sum(rejected.values()), pixelsByCode=dict(rejected),
            freshRgbEditedPixelsByCode=dict(rejected_edits), closureFractionOfRoi=rejected[4] / pixels,
            closureFractionOfRejected=(rejected[4] / sum(rejected.values()) if rejected else None),
            neighbourVetoFractionOfRoi=rejected[5] / pixels)
    return luminance, writes, distribution, guide_metrics


def compare_post_copy(data, fmt, pixels):
    if 'postCopyTarget' not in data:
        return None
    corrected, target = data['corrected'], data['postCopyTarget']
    steps = Counter()
    alpha = 0
    for before, after in zip(storage_codes(corrected, fmt), storage_codes(target, fmt)):
        steps[max_rgb_step(before, after)] += 1
        alpha += before[3] != after[3]
    return dict(stage=POST_COPY_STAGE, byteMatch=corrected == target, alphaChangedPixels=alpha,
                **step_distribution(steps, pixels))


def measure_spatial_detail(luminance, width, height):
    raw, fresh, corrected = (luminance[name] for name in STAGES)
    energy = [0.0, 0.0]
    cross = [0.0, 0.0]
    raw_energy = raw_fresh_cross = raw_corrected_cross = 0.0
    change = 0.0
    count = 0
    for stride, rows, columns in ((1, height, width - 1), (width, height - 1, width)):
        for row in range(rows):
            for start in range(row * width, row * width + columns):
                end = start + stride
                raw_edge = raw[end] - raw[start]
                fresh_edge = fresh[end] - fresh[start]
                output_edge = corrected[end] - corrected[start]
                edit_edge = fresh_edge - raw_edge
                raw_energy += raw_edge * raw_edge
                raw_fresh_cross += fresh_edge * raw_edge
                raw_corrected_cross += output_edge * raw_edge
                energy[0] += fresh_edge * fresh_edge
                energy[1] += edit_edge * edit_edge
                cross[0] += output_edge * fresh_edge
                cross[1] += (output_edge - raw_edge) * edit_edge
                change += (output_edge - fresh_edge) ** 2
                count += 1
    def metric(index):
        return dict(referenceGradientRms=math.sqrt(energy[index] / count) if count else None,
                    signedProjection=cross[index] / energy[index] if energy[index] else None)
    return dict(edgePairs=count, freshPicture=metric(0), freshMinusRawEdit=metric(1),
                preNrPicture=dict(referenceGradientRms=math.sqrt(raw_energy / count) if count else None,
                                  freshSignedProjection=raw_fresh_cross / raw_energy if raw_energy else None,
                                  correctedSignedProjection=raw_corrected_cross / raw_energy if raw_energy else None),
                correctionGradientRms=math.sqrt(change / count) if count else None)


def measure_pair(before, after, width, height, blocks):
    by_stage = {}
    for name in STAGES:
        deltas = [current - previous for previous, current in zip(before[name], after[name])]
        block_deltas = [math.fsum(deltas[row * width + column]
                                  for row in range(top, top + BLOCK) for column in range(left, left + BLOCK))
                        / (BLOCK * BLOCK) for left, top in blocks]
        by_stage[name] = dict(blockMeanLumaDeltas=block_deltas,
                              blockMeanLumaRms=math.sqrt(math.fsum(delta * delta for delta in block_deltas)
                                                         / len(block_deltas)) if blocks else None,
                              roiPixelLumaRms=math.sqrt(math.fsum(delta * delta for delta in deltas) / (width * height)))
    return by_stage


def compare_stages(stages, source, target):
    earlier = stages[source]['blockMeanLumaDeltas']
    later = stages[target]['blockMeanLumaDeltas']
    original = stages[source]['blockMeanLumaRms']
    final = stages[target]['blockMeanLumaRms']
    return dict(blockDeltaChangeRms=math.sqrt(math.fsum((right - left) ** 2 for left, right in zip(earlier, later))
                                              / len(earlier)) if earlier else None,
                blockRmsRatio=final / original if original else None)


def analyze(paths):
    paths = [Path(path).resolve() for path in paths]
    require(1 <= len(paths) <= 4, 'provide one burst directory or 2–4 sample directories')
    burst = None
    if len(paths) == 1:
        saved, burst = read_burst(paths[0])
        paths = list(saved)
    else:
        parent = paths[0].parent
        require(all(path.parent == parent for path in paths), 'explicit sample directories must be siblings')
        if (parent / 'burst.json').exists():
            saved, burst = read_burst(parent)
    require(len(set(paths)) == len(paths), 'duplicate sample directories')

    first = first_fmt = last = last_raw = last_luminance = None
    blocks = []
    ordinals, frames, pairs = [], [], []
    for directory in paths:
        meta, fmt, data = read_sample(directory)
        ordinal = meta['ordinal']
        if burst is not None:
            row = saved.get(directory)
            require(row is not None and row['ordinal'] == ordinal and row['previousOrdinal'] == meta['previousHistoryOrdinal']
                    and burst['pid'] == meta['pid'], 'sample does not match its saved burst slot')
        if first is None:
            first, first_fmt = meta, fmt
            left, top, width, height = meta['copyRect']
            blocks = [(column, row) for row in range(0, height - BLOCK + 1, BLOCK)
                      for column in range(0, width - BLOCK + 1, BLOCK)]
        else:
            require(fmt == first_fmt and all(meta[key] == first[key] for key in OWNER_KEYS),
                    'sample owner, queue, configuration, encoding or ROI changed')
            require(ordinal > last['ordinal'], 'sample directories must be in increasing source order')

        reasons_encoded = meta.get('guideReasonsEncoded', False)
        require(type(reasons_encoded) is bool, 'invalid packed guide reason flag')
        luminance, writes, distribution, guide_metrics = measure_sample(data, fmt, meta['copyRect'], meta['sourceExtent'],
                                                                       reasons_encoded)
        previous_raw_match = None
        if last is not None and ordinal == last['ordinal'] + 1:
            if 'previousRaw' in data:
                require(data['previousRaw'] == last_raw, 'previousRaw does not match adjacent raw bytes')
                previous_raw_match = True
            stages = measure_pair(last_luminance, luminance, width, height, blocks)
            pairs.append(dict(previousOrdinal=last['ordinal'], ordinal=ordinal, previousRawByteMatch=previous_raw_match,
                              stages=stages, rawToFresh=compare_stages(stages, 'raw', 'fresh'),
                              freshToCorrected=compare_stages(stages, 'fresh', 'corrected')))
        ordinals.append(ordinal)
        frames.append(dict(directory=str(directory), ordinal=ordinal, previousHistoryOrdinal=meta['previousHistoryOrdinal'],
                           captureSerial=meta['captureSerial'], correctedVsFresh=writes,
                           storedRgbCodeSteps=distribution, guideCoverage=guide_metrics,
                           postCopyTargetVsCorrected=compare_post_copy(data, fmt, width * height),
                           pictureMotionProvenance=meta.get('pictureMotionProvenance'),
                           pictureDistrustProvenance=meta.get('pictureDistrustProvenance'),
                           sameFrameSpatialDetail=measure_spatial_detail(luminance, width, height)))
        last, last_raw, last_luminance = meta, data['raw'], luminance

    return dict(schema='f6.nr-mode101-roi-analysis.v1', source={key: first[key] for key in OWNER_KEYS} if first else None,
                workingDxgiFormat=first_fmt, burstManifestVerified=burst is not None,
                temporalEvidence=('no-saved-samples' if not frames else 'no-adjacent-pair' if not pairs else
                                  'no-full-blocks' if not blocks else 'adjacent-block-deltas'),
                burstPid=burst['pid'] if burst else None,
                burstTermination=burst['termination'] if burst else None,
                burstObservedSamples=burst['observedSamples'] if burst else None,
                burstOrdinalGaps=burst['ordinalGaps'] if burst else None,
                missingSelectedOrdinals=internal_gaps(ordinals), frames=frames, adjacentPairs=pairs,
                blockRects=[[left + column, top + row, BLOCK, BLOCK] for column, row in blocks],
                scope=('Fixed screen-space ROI: view and content motion are included, not motion-aligned. '
                       'Rec.709 luma weights applied to stored working values without transfer decoding. '
                       'Blocks are full 16x16 only; pixel RMS also includes edge pixels. '
                       'Fresh is this frame\'s input composition to mode 101, not a separate NR-off run. '
                       'Spatial detail uses signed horizontal and vertical adjacent luma gradients in the same ROI. '
                       'The edit projection removes the raw gradient from both fresh and corrected; it measures '
                       'the model-plus-Look edit, not model-only noise, grass identity or recovery of earlier texture. '
                       'Code-step distributions count the maximum absolute stored RGB channel step per pixel, '
                       'including zero. Binary16 steps follow ordered storage codes, including signed zeros. '
                       'Guide candidates satisfy packed eligibility, finite motion, positive in-range confidence '
                       'and a rounded prior endpoint inside the full frame. An unchanged candidate may have no '
                       'accepted history, zero correction, or a sub-code correction. The ROI does not distinguish these. '
                       'Packed rejection counts require explicitly encoded reasons. Code 4 is a centre round-trip failure, '
                       '5 is a neighbour flow veto, and 0 is unclassified. Fractions describe the captured ROI only. '
                       'When available, the same-list post-copy target comparison covers the exact backbuffer ROI '
                       'before Present and overlays. Scanout remains unobserved. '
                       'Without a burst manifest the directories do not attest a shared capture request.'))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directories', metavar='directory', nargs='+', type=Path,
                        help='burst directory, or two to four sample directories in source order')
    args = parser.parse_args()
    try:
        print(json.dumps(analyze(args.directories), indent=2, allow_nan=False))
    except (OSError, ValueError) as error:
        parser.exit(2, f'invalid ROI capture: {error}\n')
