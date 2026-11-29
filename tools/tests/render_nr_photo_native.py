"""Render a native-pixel far hillside photo proxy for the offline NR fixture."""

import argparse
import hashlib
from pathlib import Path

import cv2
import numpy as np

from nr_photo_pack import SceneWriter


CROP = (880, 190, 1520, 550)
WIDTH, HEIGHT = CROP[2] - CROP[0], CROP[3] - CROP[1]
CENTRE_X, CENTRE_Y, FOCAL = 1279.5, 799.5, 1450.0
ROWS, COLS = np.indices((HEIGHT, WIDTH), dtype=np.float32)
SOURCE_X, SOURCE_Y = COLS + CROP[0], ROWS + CROP[1]
RAYS = np.stack(((SOURCE_X - CENTRE_X) / FOCAL, (SOURCE_Y - CENTRE_Y) / FOCAL,
                 np.ones_like(ROWS)), axis=-1)
POSES = [(0., 0.), (0., 0.)] + [(index * .075, index * .085) for index in range(1, 7)]
STABILITY_SEGMENTS = (
    ('warmup', 4, 0., 0.),
    ('still', 5, 0., 0.),
    ('yaw', 5, .075, 0.),
    ('forward', 5, 0., .085),
    ('forward-turn', 5, .075, .085),
)
LAYERS = (
    ('photo_background', 82., 82., None),
    ('far_hillside', 73., 22., [(-125, -80), (132, 25), (260, 59), (377, 68), (460, 60),
                               (515, 72), (610, 75), (770, 100), (770, 232), (515, 203),
                               (411, 192), (320, 186), (224, 173), (142, 156), (54, 146), (-125, 104)]),
    ('upper_rock_riser', 33., 29., [(-125, 104), (54, 146), (142, 156), (224, 173),
                                  (320, 186), (411, 192), (520, 198), (770, 232), (770, 260),
                                  (524, 228), (421, 213), (313, 208), (166, 200), (46, 204), (-125, 185)]),
    ('lower_terrace', 28., 21., [(-125, 185), (46, 204), (166, 200), (313, 203), (421, 208),
                                (523, 220), (770, 246), (770, 272), (627, 247),
                                (474, 245), (395, 239), (354, 251), (262, 250), (-125, 264)]),
    ('lower_rock_riser', 24., 19., [(-125, 205), (115, 213), (263, 226), (353, 230), (393, 227),
                                  (475, 221), (627, 236), (770, 245), (770, 286),
                                  (545, 285), (457, 283), (366, 294), (250, 306), (-125, 323)]),
    ('foreground_shelf', 24., 14., [(-125, 173), (-14, 148), (50, 159), (114, 186), (167, 221),
                                   (227, 215), (282, 199), (310, 204), (355, 230), (379, 258),
                                   (370, 285), (438, 295), (540, 287), (770, 294), (770, 485), (-125, 485)]),
)
FAR_GRASS = (
    [(27, 105), (55, 96), (111, 103), (148, 114), (154, 139), (57, 135), (30, 128)],
    [(278, 104), (336, 94), (377, 101), (414, 111), (396, 141), (374, 157),
     (286, 150), (271, 143)],
    [(551, 137), (590, 128), (628, 114), (674, 119), (672, 165), (607, 172), (552, 170)],
)
SAMPLE_ROI = [285, 110, 382, 146]


def route(name):
    if name == 'native-eight':
        return POSES, {}
    poses, segments = [], []
    yaw, travel = 0., 0.
    for label, count, yaw_step, forward_step in STABILITY_SEGMENTS:
        start = len(poses)
        for _ in range(count):
            yaw += yaw_step
            travel += forward_step
            poses.append((yaw, travel))
        segments.append({'name': label, 'frame_start': start, 'frame_stop': len(poses), 'scored': label != 'warmup'})
    return poses, {'path': 'photo-native-stability', 'segments': segments, 'seed_frame': 0,
                   'segments_contract': '0-based half-open; only score adjacent pairs within a scored segment; '
                                        'continuous pose and history, no resets or cross-segment scoring'}


def footprint(shape, polygons):
    mask = np.zeros(shape, dtype=np.uint8)
    for polygon in polygons:
        vertices = np.asarray(polygon, dtype=np.int32) + CROP[:2]
        cv2.fillPoly(mask, [vertices.astype(np.int32)], 255)
    return mask


def normal(top_z, bottom_z):
    inverse_slope = (1. / bottom_z - 1. / top_z) / HEIGHT
    return np.float32([0., FOCAL * inverse_slope, 1. / top_z + (CENTRE_Y - CROP[1]) * inverse_slope])


def yaw_matrix(degrees):
    angle = np.deg2rad(degrees)
    cosine, sine = np.cos(angle), np.sin(angle)
    return np.float32([[cosine, 0., -sine], [0., 1., 0.], [sine, 0., cosine]])


def project(points):
    return (points[..., 0] * FOCAL / points[..., 2] + CENTRE_X,
            points[..., 1] * FOCAL / points[..., 2] + CENTRE_Y)


def lookup(image, coord_x, coord_y, interpolation):
    return cv2.remap(image, coord_x, coord_y, interpolation, borderMode=cv2.BORDER_CONSTANT)


def render(photo, layers, far_grass, pose, previous_pose):
    yaw, travel = pose
    origin = np.float32([0., 0., travel])
    rays = RAYS @ yaw_matrix(yaw)
    depth = np.full((HEIGHT, WIDTH), np.inf, dtype=np.float32)
    terrain = np.zeros((HEIGHT, WIDTH), dtype=np.uint8)
    coord_x = np.empty_like(depth)
    coord_y = np.empty_like(depth)
    for identity, (plane, polygon) in enumerate(layers, 1):
        denominator = rays @ plane
        candidate = (1. - origin @ plane) / np.where(np.abs(denominator) < 1e-6, 1e-6, denominator)
        point = rays * candidate[..., None] + origin
        plane_x, plane_y = project(point)
        valid = (candidate > .1) & (candidate < depth)
        if polygon is not None:
            valid &= lookup(polygon, plane_x, plane_y, cv2.INTER_NEAREST) != 0
        depth[valid] = candidate[valid]
        terrain[valid] = identity
        coord_x[valid], coord_y[valid] = plane_x[valid], plane_y[valid]

    if not np.all(terrain):
        raise RuntimeError('uncovered frame after backstop photo plane')
    if np.any((coord_x < 1) | (coord_x >= photo.shape[1] - 2) |
              (coord_y < 1) | (coord_y >= photo.shape[0] - 2)):
        raise RuntimeError('sample crossed the source screenshot guard band')
    frame = lookup(photo, coord_x, coord_y, cv2.INTER_LINEAR)
    if pose == previous_pose:
        motion = np.zeros((HEIGHT, WIDTH, 2), np.float32)
    else:
        point = rays * depth[..., None] + np.float32([0., 0., travel - previous_pose[1]])
        prev_x, prev_y = project(point @ yaw_matrix(previous_pose[0]).T)
        motion = np.stack((prev_x - SOURCE_X, prev_y - SOURCE_Y), axis=-1)
    far = (terrain == 2) & (lookup(far_grass, coord_x, coord_y, cv2.INTER_NEAREST) != 0)
    return frame, depth, motion, terrain, far


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('photo', type=Path)
    parser.add_argument('scene', type=Path, help='new scene directory, preferably on the temp drive')
    parser.add_argument('previews', nargs='?', type=Path, help='optional new small preview directory')
    parser.add_argument('--route', choices=('native-eight', 'stability'), default='native-eight')
    args = parser.parse_args()
    if args.scene.exists() or (args.previews and args.previews.exists()):
        parser.error('scene and preview directories must be new')
    poses, route_metadata = route(args.route)
    source = args.photo.read_bytes()
    photo = cv2.imdecode(np.frombuffer(source, np.uint8), cv2.IMREAD_COLOR)
    if photo is None or photo.shape != (1600, 2560, 3):
        parser.error('source must be the original 2560×1600 photo')
    layers = [(normal(top_z, bottom_z), None if polygon is None else footprint(photo.shape[:2], [polygon]))
              for _, top_z, bottom_z, polygon in LAYERS]
    grass = footprint(photo.shape[:2], FAR_GRASS)
    margin = np.ones((13, 13), np.uint8)
    original_crop = photo[CROP[1]:CROP[3], CROP[0]:CROP[2]]
    preview_frames, masks, metadata = [], [], []
    previous_interior = None
    with SceneWriter(args.scene, metadata={
            'path': 'photo-native-forward-turn', 'reference_sha256': hashlib.sha256(source).hexdigest(),
            'reference_extent': [2560, 1600], 'native_crop_xyxy': CROP, 'source_scale': 1,
            'poses_yaw_deg_forward_m': poses, 'terrain_labels': {index: layer[0] for index, layer in enumerate(LAYERS, 1)},
            'far_grass_mask': 'far-grass-mask.u8', 'far_grass_preview_roi_xyxy': SAMPLE_ROI,
            'far_grass_mask_format': '0/255 uint8 frame-major; projected clean reference polygons, eroded 6px '
                                     'from edges and checked on the previous frame',
            'geometry': 'stylized screenshot-projected planes; not inferred depth or game motion',
            'planes_reference_local_polygons': LAYERS,
    } | route_metadata) as writer:
        for index, pose in enumerate(poses):
            previous_pose = poses[max(0, index - 1)]
            frame, depth, motion, terrain, far = render(photo, layers, grass, pose, previous_pose)
            if pose == previous_pose == poses[0] and (not np.array_equal(frame, original_crop) or motion.any()):
                raise RuntimeError('stationary reference is not byte-exact or has motion')
            interior = cv2.erode(far.astype(np.uint8) * 255, margin, borderType=cv2.BORDER_CONSTANT, borderValue=0)
            visible = interior != 0
            if previous_interior is not None:
                visible &= lookup(previous_interior, COLS + motion[..., 0], ROWS + motion[..., 1], cv2.INTER_NEAREST) != 0
            previous_interior = interior
            mask = visible.astype(np.uint8) * 255
            if visible.sum() < 3500:
                raise RuntimeError(f'insufficient interior far grass in frame {index}')
            metadata.append({'grass_samples': int(visible.sum()),
                             'mean_grass_motion_xy_px': motion[visible].mean(axis=0).tolist()})
            writer.write_frame(frame, depth, motion, terrain)
            if args.previews:
                preview_frames.append(frame)
            masks.append(mask)
        with (args.scene / 'far-grass-mask.u8').open('xb') as stream:
            for mask in masks:
                mask.tofile(stream)
        writer.finish(metadata={'frames_summary': metadata})

    if args.previews:
        args.previews.mkdir(parents=True)
        for index, frame in enumerate(preview_frames):
            if not cv2.imwrite(str(args.previews / f'frame-{index:02}.png'), frame):
                raise RuntimeError('unable to save native preview PNG')
        if not cv2.imwrite(str(args.previews / 'far-grass-mask-00.png'), masks[0]):
            raise RuntimeError('unable to save far-grass mask preview')
    print(f'{len(poses)} frames at {WIDTH}x{HEIGHT}; stationary reference frames exactly match the native source crop')


if __name__ == '__main__':
    main()
