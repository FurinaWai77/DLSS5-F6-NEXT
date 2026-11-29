"""Pack reference-photo terrain frames for the isolated NrOrbitHost D3D fixture."""

from contextlib import ExitStack
import json
import math
from pathlib import Path

import numpy as np


INPUT_NAME = 'grass-input.bin'
TERRAIN_NAME = 'terrain-ids.u8'
METADATA_NAME = 'scene.json'


class SceneWriter:
    """Write top-down BGR8, positive view-space Z, pixel motion and U8 labels.

    Use as a context manager. A normal exit publishes scene.json last.
    Positive infinite Z denotes sky. Motion is current to previous with
    positive axes right/down, without jitter; labels are not fed to the host.
    """

    def __init__(self, scene_dir, width=640, height=360, fps=30, near=0.1, *, metadata=None):
        if type(width) is not int or type(height) is not int or min(width, height) < 1:
            raise ValueError('width and height must be positive integers')
        if not (math.isfinite(near) and near > 0 and math.isfinite(fps) and fps > 0):
            raise ValueError('near and fps must be finite and positive')
        self.scene_dir = Path(scene_dir)
        self.width = width
        self.height = height
        self.fps = fps
        self.near = near
        self.metadata = {} if metadata is None else dict(metadata)
        self.frames = 0
        self._outputs = ()

    def __enter__(self):
        self.scene_dir.mkdir(parents=True, exist_ok=True)
        self._paths = tuple(self.scene_dir / name for name in (INPUT_NAME, TERRAIN_NAME, METADATA_NAME))
        if any(path.exists() for path in self._paths):
            raise FileExistsError(f'cannot replace scene artifacts in {self.scene_dir}')
        self._stack = ExitStack()
        self._own = []
        try:
            self._outputs = tuple(self._open(path, 'xb') for path in self._paths[:2])
        except BaseException:
            self._abort()
            raise
        return self

    def _open(self, path, mode, **options):
        stream = self._stack.enter_context(path.open(mode, **options))
        self._own.append(path)
        return stream

    def _abort(self):
        self._stack.close()
        for path in self._own:
            path.unlink(missing_ok=True)

    def write_frame(self, bgr, view_z, motion_xy, terrain_id):
        if not self._outputs:
            raise RuntimeError('scene writer is not open')
        shape = (self.height, self.width)
        color, depth, motion, terrain = map(np.asarray, (bgr, view_z, motion_xy, terrain_id))
        if color.shape != (*shape, 3) or color.dtype != np.uint8:
            raise ValueError('expected (height, width, 3) BGR uint8')
        if depth.shape != shape or depth.dtype.kind != 'f' or not np.all(depth >= self.near):
            raise ValueError('expected (height, width) view Z >= near, or +inf for sky')
        if (motion.shape != (*shape, 2) or motion.dtype.kind != 'f' or
                not np.all(np.isfinite(motion)) or np.max(np.abs(motion)) > np.finfo(np.float16).max):
            raise ValueError('expected finite (height, width, 2) motion representable in RG16F')
        if terrain.shape != shape or terrain.dtype != np.uint8:
            raise ValueError('expected (height, width) terrain uint8')

        rgba = np.ones((*shape, 4), dtype='<f2')
        rgba[..., :3] = color[..., ::-1].astype(np.float32) / np.float32(255)
        rgba.tofile(self._outputs[0])
        (self.near / depth.astype(np.float32)).astype('<f4', copy=False).tofile(self._outputs[0])
        motion.astype('<f2', copy=False).tofile(self._outputs[0])
        terrain.tofile(self._outputs[1])
        self.frames += 1

    def finish(self, metadata=None):
        if not self._outputs:
            raise RuntimeError('scene writer is not open')
        if self.frames == 0:
            raise ValueError('cannot publish an empty scene')
        contract = dict(width=self.width, height=self.height, frames=self.frames, fps=self.fps,
                        input=INPUT_NAME, terrain_ids=TERRAIN_NAME, near=self.near,
                        color_encoding='sRGB', depth_encoding='infinite reversed device Z = near / view Z',
                        motion_encoding='current to previous pixels, +x right, +y down',
                        layout='little-endian planar per frame: RGBA16F, R32F, RG16F; no padding')
        combined = self.metadata | ({} if metadata is None else dict(metadata))
        if contract.keys() & combined.keys():
            raise ValueError(f'metadata overwrites reserved keys: {sorted(contract.keys() & combined.keys())}')
        receipt = json.dumps(combined | contract, indent=2, allow_nan=False) + '\n'
        try:
            self._stack.close()
            with self._open(self._paths[2], 'x', encoding='utf-8') as stream:
                stream.write(receipt)
            self._stack.close()
        except BaseException:
            self._abort()
            raise
        self._outputs = ()
        return self._paths[2]

    def __exit__(self, kind, value, traceback):
        if not self._outputs:
            return
        if kind is None:
            try:
                self.finish()
                return
            except BaseException:
                self._abort()
                self._outputs = ()
                raise
        self._abort()
        self._outputs = ()
