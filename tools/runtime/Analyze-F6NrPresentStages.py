"""Compare one completed mode 101 capture in its stored working colour space."""

import argparse
from contextlib import ExitStack
import json
from pathlib import Path

import numpy as np


NAMES = ('raw', 'fresh', 'corrected', 'pictureMotion', 'pictureDistrust')
BYTES = {10: 8, 24: 4, 28: 4, 61: 1}
UINT64_MAX = (1 << 64) - 1


def require(condition, message):
    if not condition:
        raise ValueError(message)


def positive(value):
    return type(value) is int and 0 < value < UINT64_MAX


def colours(data, fmt):
    if fmt == 10:
        values = np.frombuffer(data, '<f2').reshape(-1, 4).astype('f4')
        require(np.isfinite(values).all(), 'nonfinite working colour')
        return values
    if fmt == 28:
        return np.frombuffer(data, 'u1').reshape(-1, 4).astype('f4') / 255
    packed = np.frombuffer(data, '<u4')
    channels = [(packed >> shift) & 1023 for shift in (0, 10, 20)]
    return np.column_stack([*channels, packed >> 30]).astype('f4') / (1023, 1023, 1023, 3)


class PreviousRawRegion:
    def __init__(self, directory, rect, fmt):
        self.left, self.top, self.width, self.height = rect
        size = self.width * self.height * BYTES[fmt]
        with (directory / 'previousRaw.raw').open('rb') as stream:
            data = stream.read(size + 1)
        require(len(data) == size, 'previous raw region changed while reading')
        self.previous = colours(data, fmt).reshape(self.height, self.width, 4)
        self.nonfinite = self.outside = self.samples = 0
        self.flow_energy = self.static_energy = 0.0

    def compare(self, raw, motion, offset, width):
        indices = np.arange(offset, offset + len(raw))
        rows, columns = np.divmod(indices, width)
        rows, columns = rows - self.top, columns - self.left
        selected = (rows >= 0) & (rows < self.height) & (columns >= 0) & (columns < self.width)
        if not selected.any():
            return
        rows, columns = rows[selected], columns[selected]
        displacement = np.frombuffer(motion, '<f2').reshape(-1, 4)[selected, :2].astype('f4')
        finite = np.isfinite(displacement).all(axis=1)
        self.nonfinite += int((~finite).sum())
        displacement[~finite] = 0
        target_x, target_y = columns + displacement[:, 0], rows + displacement[:, 1]
        valid = finite & (target_x >= 0) & (target_x <= self.width - 1) & (target_y >= 0) & (target_y <= self.height - 1)
        self.outside += int((finite & ~valid).sum())
        self.samples += int(valid.sum())
        if not valid.any():
            return
        current = raw[selected, :3][valid]
        stationary = self.previous[rows[valid], columns[valid], :3]
        target_x, target_y = target_x[valid], target_y[valid]
        left, top = np.floor(target_x).astype(int), np.floor(target_y).astype(int)
        right, bottom = np.minimum(left + 1, self.width - 1), np.minimum(top + 1, self.height - 1)
        fraction_x, fraction_y = (target_x - left)[:, None], (target_y - top)[:, None]
        upper = self.previous[top, left, :3] * (1 - fraction_x) + self.previous[top, right, :3] * fraction_x
        lower = self.previous[bottom, left, :3] * (1 - fraction_x) + self.previous[bottom, right, :3] * fraction_x
        predicted = upper * (1 - fraction_y) + lower * fraction_y
        self.flow_energy += np.square(current - predicted, dtype='f8').sum(dtype='f8')
        self.static_energy += np.square(current - stationary, dtype='f8').sum(dtype='f8')

    def result(self):
        def rms(energy):
            return float((energy / (3 * self.samples)) ** .5) if self.samples else None
        return dict(rect=[self.left, self.top, self.width, self.height], comparedPixels=self.samples,
                    nonfiniteMotionPixels=self.nonfinite, outsidePreviousRegionPixels=self.outside,
                    reprojectedRawRgbRms=rms(self.flow_energy), samePositionRawRgbRms=rms(self.static_energy),
                    scope='Same current ROI pixels for both RMS; bilinear colour agreement, not visibility or shader acceptance.')


def analyze(directory):
    manifest = directory / 'metadata.json'
    with manifest.open('rb') as stream:
        data = stream.read(128 * 1024)
    require(len(data) < 128 * 1024, 'oversized metadata')
    meta = json.loads(data.decode('utf-8'))
    require(isinstance(meta, dict), 'invalid manifest')
    with_previous = meta.get('schema') == 'f6.nr-mode101-stages.v2'
    require((with_previous or meta.get('schema') == 'f6.nr-mode101-stages.v1') and meta.get('mode') == 101,
            'not a mode 101 stage capture')
    unknown = ('srSceneCaptured', 'nativeGuidesCaptured', 'scanoutCaptured', 'sceneCoverageVerified')
    unknown += ('previousFreshCaptured', 'previousCorrectedCaptured') if with_previous else ('previousPixelsCaptured',)
    require(all(meta.get(key) is False for key in unknown), 'unknown stage contract')
    required = ('pid', 'ordinal', 'previousHistoryOrdinal', 'generation', 'guideEpoch', 'captureSerial',
                'attempt', 'feature', 'context', 'swapchain', 'backbuffer', 'producerQueue', 'producerList',
                'producerFence', 'producerTarget', 'queue', 'list', 'fence', 'target', 'completed')
    require(all(positive(meta.get(key)) for key in required), 'incomplete source or fence identity')
    require(meta['ordinal'] == meta['previousHistoryOrdinal'] + 1 and meta['completed'] >= meta['target'],
            'nonadjacent history or uncompleted capture')
    ordinal_kinds = {'dx11-bridge': 'bridge-source-boundary', 'native-dx12': 'successful-SR-source'}
    require(meta.get('route') in ordinal_kinds and meta.get('ordinalKind') == ordinal_kinds[meta['route']]
            and meta.get('workingEncoding') in
            ('linear-scRGB', 'sRGB-code-values', 'gamma-2.2-code-values'), 'unknown route or working encoding')
    require(type(meta.get('configuration')) is int and 0 <= meta['configuration'] <= UINT64_MAX and
            type(meta.get('bufferIndex')) is int and 0 <= meta['bufferIndex'] < (1 << 32) and
            positive(meta.get('backbufferFormat')) and meta.get('sourceEncodingChoice') in (1, 2, 3, 4),
            'incomplete picture identity or encoding')
    images = meta['images']
    names = (*NAMES, 'previousRaw') if with_previous else NAMES
    require(isinstance(images, list) and len(images) == len(names) and
            all(isinstance(image, dict) for image in images) and tuple(image.get('name') for image in images) == names,
            'wrong stage planes')
    resources = [image.get('resource') for image in images]
    require(all(positive(value) for value in resources) and len(set(resources)) == len(resources), 'aliased or missing planes')
    width, height = images[0]['copyRect'][2:]
    require(positive(width) and positive(height) and max(width, height) <= 16384 and width % 2 == height % 2 == 0
            and width * height <= 8_388_608, 'unsupported active extent')
    fmt = images[0]['dxgiFormat']
    require(fmt in (10, 24, 28), 'unsupported working colour format')
    pixels = width * height
    for name, image, expected in zip(names, images, (fmt, fmt, fmt, 10, 61, fmt)):
        divisor = 2 if name == 'pictureDistrust' else 1
        extent = [width // divisor, height // divisor]
        rect = [0, 0, *extent]
        if name == 'previousRaw':
            region_width, region_height = min(512, width), min(512, height)
            rect = [(width - region_width) // 2, (height - region_height) // 2, region_width, region_height]
            require(meta.get('previousRawRegionCaptured') is True and
                    meta.get('previousRawFullFrameCaptured') is (rect == [0, 0, width, height]), 'wrong previous coverage')
        if with_previous:
            require(image.get('allocationExtent') == extent, f'wrong {name} extent')
        row_bytes = rect[2] * BYTES[expected]
        require(image.get('dxgiFormat') == expected and image['copyRect'] == rect
                and image['rowBytes'] == row_bytes, f'wrong {name} layout')
        require((directory / f'{name}.raw').stat().st_size == row_bytes * rect[3], f'incomplete {name}')

    edited = corrected = no_edit_changed = alpha_changed = 0
    energy = 0.0
    region = PreviousRawRegion(directory, images[-1]['copyRect'], fmt) if with_previous else None
    with ExitStack() as files:
        streams = [files.enter_context((directory / f'{name}.raw').open('rb')) for name in NAMES[:3]]
        motion_stream = files.enter_context((directory / 'pictureMotion.raw').open('rb')) if region else None
        for offset in range(0, pixels, 65536):
            count = min(65536, pixels - offset)
            size = count * BYTES[fmt]
            blocks = [stream.read(size) for stream in streams]
            require(all(len(block) == size for block in blocks), 'stage changed while reading')
            raw, fresh, output = [colours(block, fmt) for block in blocks]
            if region:
                motion = motion_stream.read(count * BYTES[10])
                require(len(motion) == count * BYTES[10], 'motion changed while reading')
                region.compare(raw, motion, offset, width)
            model_edit = np.any(raw[:, :3] != fresh[:, :3], axis=1)
            difference = output[:, :3] - fresh[:, :3]
            changed = np.any(difference != 0, axis=1)
            edited += int(model_edit.sum())
            corrected += int(changed.sum())
            no_edit_changed += int((~model_edit & changed).sum())
            alpha_changed += int((fresh[:, 3] != output[:, 3]).sum())
            energy += np.square(difference, dtype='f8').sum(dtype='f8')
    return dict(pid=meta['pid'], route=meta['route'], ordinal=meta['ordinal'], workingEncoding=meta['workingEncoding'],
                pixels=pixels, freshRgbChangedFromRaw=edited, correctedRgbChangedFromFresh=corrected,
                correctedRgbChangedWithoutFreshEdit=no_edit_changed, correctedAlphaChangedFromFresh=alpha_changed,
                previousRawComparison=region.result() if region else None,
                correctedToFreshRgbRms=float((energy / (3 * pixels)) ** .5),
                scope='Current pre-writeback stages; no final display, temporal flicker, native coverage or loaded DLL identity claim.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(analyze(args.directory), indent=2))
    except (KeyError, TypeError, OSError, ValueError) as error:
        parser.exit(2, f'invalid stage capture: {error}\n')
