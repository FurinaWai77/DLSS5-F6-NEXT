import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest

import numpy as np

from nr_photo_pack import INPUT_NAME, METADATA_NAME, TERRAIN_NAME, SceneWriter


class SceneWriterTests(unittest.TestCase):
    def setUp(self):
        self.directory = self.enterContext(TemporaryDirectory(prefix='photo-pack-'))
        self.scene = Path(self.directory) / 'scene'
        self.bgr = np.zeros((360, 640, 3), dtype=np.uint8)
        self.view_z = np.full((360, 640), np.inf, dtype=np.float32)
        self.motion = np.zeros((360, 640, 2), dtype=np.float32)
        self.terrain = np.zeros((360, 640), dtype=np.uint8)

    def test_host_file_has_tightly_packed_frames_in_draw_order(self):
        width, height = 640, 360
        pixels = width * height
        with SceneWriter(self.scene, metadata={'path': 'forward'}) as writer:
            for frame in range(8):
                self.bgr[1, 2] = [9, 15, 230 + frame]
                self.view_z[1, 2] = 2
                self.motion[1, 2] = [-2.5, 3.25 + frame]
                self.terrain[1, 2] = frame + 1
                writer.write_frame(self.bgr, self.view_z, self.motion, self.terrain)

        receipt = json.loads((self.scene / METADATA_NAME).read_text(encoding='utf-8'))
        self.assertEqual((receipt['width'], receipt['height'], receipt['frames'], receipt['path']),
                         (width, height, 8, 'forward'))
        sample = width + 2
        with (self.scene / INPUT_NAME).open('rb') as picture, (self.scene / TERRAIN_NAME).open('rb') as ids:
            for frame in range(8):
                base = frame * pixels * 16
                picture.seek(base + 8 * sample)
                self.assertEqual(picture.read(8), struct.pack('<4e', (230 + frame) / 255, 15 / 255, 9 / 255, 1))
                picture.seek(base + pixels * 8)
                self.assertEqual(picture.read(4), struct.pack('<f', 0))
                picture.seek(base + pixels * 8 + 4 * sample)
                self.assertEqual(picture.read(4), struct.pack('<f', .05))
                picture.seek(base + pixels * 12 + 4 * sample)
                self.assertEqual(picture.read(4), struct.pack('<2e', -2.5, 3.25 + frame))
                ids.seek(frame * pixels + sample)
                self.assertEqual(ids.read(1), bytes([frame + 1]))
        self.assertEqual((self.scene / INPUT_NAME).stat().st_size, 8 * pixels * 16)
        self.assertEqual((self.scene / TERRAIN_NAME).stat().st_size, 8 * pixels)

    def test_invalid_depth_removes_only_owned_outputs(self):
        self.scene.mkdir()
        original = self.scene / 'keep.txt'
        original.write_text('untouched', encoding='utf-8')
        self.view_z[0, 0] = np.nan
        with self.assertRaisesRegex(ValueError, 'view Z'):
            with SceneWriter(self.scene) as writer:
                writer.write_frame(self.bgr, self.view_z, self.motion, self.terrain)
        self.assertEqual(list(self.scene.iterdir()), [original])

    def test_existing_scene_is_not_replaced(self):
        self.scene.mkdir()
        existing = self.scene / INPUT_NAME
        existing.write_bytes(b'keep')
        with self.assertRaises(FileExistsError):
            with SceneWriter(self.scene):
                self.fail('unexpected open')
        self.assertEqual(existing.read_bytes(), b'keep')


if __name__ == '__main__':
    unittest.main()
