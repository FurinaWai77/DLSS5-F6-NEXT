"""Render the NR-off reference as three photo-textured terrain shelves."""

import argparse
import hashlib
import json
from pathlib import Path

import cv2
import numpy as np

from nr_photo_pack import SceneWriter


WIDTH, HEIGHT = 640, 360
FOCAL = 391.0
ROWS, COLS = np.indices((HEIGHT, WIDTH), dtype=np.float32)
PHOTO_QUADS = {
    'near': [(114, 425), (186, 420), (202, 453), (84, 467)],
    'middle': [(401, 217), (485, 207), (477, 239), (363, 248)],
    'far': [(377, 101), (436, 105), (505, 132), (394, 124)],
    'rock': [(325, 301), (367, 295), (366, 334), (332, 335)],
}
SHELVES = [('near', 0., 8., 0., 0., 3.4, 3.5),
           ('middle', 8., 19., .75, .028, 6., 5.),
           ('far', 19., 68., 1.65, .16, 12., 10.)]


def textures(photo):
    materials = {}
    source = photo.copy()
    for name, corners in PHOTO_QUADS.items():
        points = np.float32(corners) * [photo.shape[1] / 998, photo.shape[0] / 624]
        target = np.float32([(0, 0), (255, 0), (255, 255), (0, 255)])
        matrix = cv2.getPerspectiveTransform(points.astype('f'), target)
        tile = cv2.warpPerspective(photo, matrix, (256, 256), flags=cv2.INTER_LINEAR)
        levels = [tile]
        while levels[-1].shape[0] > 2:
            levels.append(cv2.resize(levels[-1], None, fx=.5, fy=.5, interpolation=cv2.INTER_AREA))
        materials[name] = levels
        cv2.polylines(source, [points.astype('i')], True, (25, 225, 255), 3)
        cv2.putText(source, name, tuple(points[0].astype(int)), cv2.FONT_HERSHEY_SIMPLEX, .9, (25, 225, 255), 2)
    return materials, source


def sample(levels, tex_x, tex_y, mask):
    footprint = np.maximum.reduce([np.abs(grad) for coord in (tex_x, tex_y) for grad in np.gradient(coord)])
    level = np.clip(np.log2(np.maximum(footprint, 1.)), 0, len(levels) - 1)[mask]
    result = np.zeros((int(mask.sum()), 3), np.float32)
    for index, texture in enumerate(levels):
        weight = np.maximum(0., 1. - np.abs(level - index))
        if np.any(weight):
            scale = 2. ** index
            image = cv2.remap(texture, ((tex_x + .5) / scale - .5).astype('f'),
                              ((tex_y + .5) / scale - .5).astype('f'), cv2.INTER_LINEAR,
                              borderMode=cv2.BORDER_REFLECT)
            result += image[mask] * weight[:, None]
    return np.rint(result).astype('u1')


def basis(yaw):
    angle, pitch = np.deg2rad([yaw, 10.])
    right = np.array([np.cos(angle), 0., -np.sin(angle)])
    forward = np.array([np.sin(angle) * np.cos(pitch), -np.sin(pitch), np.cos(angle) * np.cos(pitch)])
    return np.float32([right, np.cross(right, forward), forward])


def render(materials, pose, previous):
    yaw, travel = pose
    camera = np.float32([0., 2.3, travel])
    rays = np.stack([(COLS + .5 - WIDTH / 2) / FOCAL, (ROWS + .5 - HEIGHT / 2) / FOCAL,
                     np.ones_like(ROWS)], axis=-1) @ basis(yaw)
    depth = np.full(ROWS.shape, np.inf, 'f')
    labels = np.zeros(ROWS.shape, 'u1')
    sky = np.clip(np.float32([124, 90, 61]) + (ROWS / HEIGHT)[..., None] * [55, 65, 64], 0, 255)
    frame = sky.astype('u1')
    direction_x, direction_y, direction_z = rays.transpose(2, 0, 1)
    for identity, (name, start, end, base, slope, tile_width, tile_depth) in enumerate(SHELVES, 1):
        denominator = direction_y - slope * direction_z
        safe = np.where(np.abs(denominator) > 1e-6, denominator, 1e-6)
        distance = np.clip((base + slope * (travel - start) - camera[1]) / safe, -200., 200.)
        world_z = travel + direction_z * distance
        valid = (distance > .1) & (distance < depth) & (world_z >= start) & (world_z < end)
        if valid.any():
            frame[valid] = sample(materials[name], distance * direction_x * 256 / tile_width,
                                  (end - world_z) * 256 / tile_depth, valid)
            depth[valid], labels[valid] = distance[valid], identity
        if identity > 1:
            face_z = (start - travel) / direction_z
            face_y = camera[1] + face_z * direction_y
            valid = (face_z > .1) & (face_z < depth) & (face_y <= base) & (face_y > -1.)
            if valid.any():
                frame[valid] = sample(materials['rock'], face_z * direction_x * 70, -face_y * 90, valid)
                depth[valid], labels[valid] = face_z[valid], 4
    points = rays * np.where(labels != 0, depth, 1.)[:, :, None]
    points[..., 2] += np.where(labels != 0, travel - previous[1], 0.)
    projected = points @ basis(previous[0]).T
    motion = projected[..., :2] * FOCAL / projected[..., 2:] - np.stack(
        [COLS + .5 - WIDTH / 2, ROWS + .5 - HEIGHT / 2], axis=-1)
    if previous == pose:
        motion.fill(0.)
    return frame, depth, motion, labels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('photo', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('host_input', type=Path)
    parser.add_argument('--preview-only', action='store_true')
    args = parser.parse_args()
    photo = cv2.imdecode(np.fromfile(args.photo, 'u1'), cv2.IMREAD_COLOR)
    if photo is None or photo.shape[:2] != (1600, 2560):
        raise ValueError('Expected the original 2560x1600 reference')
    materials, marked = textures(photo)
    args.output.mkdir(parents=True, exist_ok=True)
    cv2.imwrite(str(args.output / 'source-patches.jpg'), cv2.resize(marked, (1280, 800), interpolation=cv2.INTER_AREA))
    poses = [(0., 0.), (0., 0.), (.6, 0.), (1.2, 0.), (1.2, .06), (1.2, .12), (1.8, .18), (2.4, .24)]
    if not args.preview_only:
        with SceneWriter(args.host_input, metadata={'reference_sha256': hashlib.sha256(args.photo.read_bytes()).hexdigest(),
                        'poses_yaw_deg_forward_m': poses, 'terrain_labels': ['sky', 'near', 'middle', 'far', 'risers']}) as scene:
            for index, pose in enumerate(poses):
                result = render(materials, pose, poses[max(0, index - 1)])
                scene.write_frame(*result)
                if index == 0:
                    first = result[0]
                    cv2.imwrite(str(args.output / 'plane-reference.png'), first)
                if index == 1:
                    assert np.array_equal(result[0], first) and not result[2].any()
                assert set(np.unique(result[3])) == set(range(5))
        print('Host input ready', flush=True)
    import av
    with av.open(str(args.output / 'plane-camera.mp4'), 'w') as video:
        stream = video.add_stream('libx264', rate=24)
        stream.width, stream.height, stream.pix_fmt = WIDTH, HEIGHT, 'yuv420p'
        stream.options = {'crf': '15'}
        for index in range(96):
            angle = .27 * np.clip(index - 11, 0, 30) - .26 * np.clip(index - 65, 0, 24)
            forward = .024 * np.clip(index - 40, 0, 48)
            pose = (angle, forward)
            for packet in stream.encode(av.VideoFrame.from_ndarray(render(materials, pose, pose)[0], format='bgr24')):
                video.mux(packet)
        for packet in stream.encode():
            video.mux(packet)
    (args.output / 'geometry.json').write_text(json.dumps({'sourceQuadSpace': [998, 624], 'textureQuads': PHOTO_QUADS,
              'shelves': SHELVES, 'sky': 'synthetic', 'textureSampling': 'mirrored mipmapped photo patches',
              'note': 'Coarse proxy geometry, not recovered world depth. No character, trees, grass blades, or animated lighting.'}, indent=2))


if __name__ == '__main__':
    main()
