"""Render a palette-matched grass scene and paired NR guides (NumPy, Pillow)."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image


PALETTE = np.array([(27, 105, 66), (29, 109, 69), (30, 114, 71),
                    (32, 117, 73), (37, 123, 77)])
BLADE_TRIANGLES = np.array([(0, 1, 2), (1, 3, 2), (2, 3, 4), (3, 5, 4), (4, 5, 6)])
FPS, NEAR = 30, 0.1


def to_linear(v):
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def camera(frame, moving):
    t = np.sin(2.7 * frame / FPS) if moving else 0.
    return np.array([0.32 * t, 1.22, 0.12 * t]), 0.085 * t


def project(points, view, width, height):
    origin, yaw = view
    x, y, z = np.moveaxis(points - origin, -1, 0)
    x, z = x * np.cos(yaw) - z * np.sin(yaw), x * np.sin(yaw) + z * np.cos(yaw)
    pitch = .22
    y, z = y * np.cos(pitch) + z * np.sin(pitch), z * np.cos(pitch) - y * np.sin(pitch)
    scale = .97 * height / np.maximum(z, NEAR)
    return np.stack((width * .5 + x * scale, height * .5 - y * scale, z), axis=-1)


class Scene:
    def __init__(self):
        rng = np.random.default_rng(66218)
        mesh, ids, colors = [], [], []

        def add(triangles, rgb):
            ids.extend([len(mesh) + 1] * len(triangles))
            colors.extend(np.broadcast_to(rgb, (len(triangles), 3)))
            mesh.extend(triangles)

        # Split the ground in strips so a near-plane vertex cannot drop the meadow.
        for z0, z1 in [(1.0, 2.0), (2., 5.), (5., 13.), (13., 70.)]:
            quad = np.array([[-88, -.035, z0], [88, -.035, z0], [-88, -.035, z1], [88, -.035, z1]])
            add(quad[[[0, 1, 2], [1, 2, 3]]], [22, 78, 57])
        self.first_stone = len(mesh) + 1

        def stone(x, z, rx, rz, h, base, y=0.):
            a = np.arange(6) * (np.pi / 3) + rng.uniform(-.33, .33, 6)
            d = np.column_stack((rx * np.cos(a), np.zeros(6), rz * np.sin(a)))
            lo = d + [x, y, z]
            hi = d * rng.uniform(.68, .91, (6, 1)) + [x, y, z]
            hi[:, 1] += h * rng.uniform(.70, 1.23, 6)
            center = hi.mean(axis=0)
            triangles, shade = [], []
            for i in range(6):
                j = (i + 1) % 6
                triangles.extend(([lo[i], lo[j], hi[i]], [lo[j], hi[j], hi[i]], [hi[i], hi[j], center]))
                side = rng.uniform(.66, .98)
                shade.extend((side, side * rng.uniform(.94, 1.09), rng.uniform(.95, 1.17)))
            add(triangles, np.asarray(base) * np.array(shade)[:, None])

        path = [(2.71, 1.02, .85, .46), (3.76, .97, .79, .53), (4.88, .72, .82, .57),
                (6.05, .42, .91, .59), (7.51, .10, 1.02, .72), (9.08, -.45, 1.11, .82),
                (11., -.9, 1.23, .95), (13.3, -1.45, 1.34, 1.09)]
        for z, x, rx, rz in path:
            stone(x, z, rx, rz, .13, [43, 85, 121])
        for x, z, rx, rz, h, y in [(-1.70, 4.08, .48, .55, .35, 0),
                                   (2.93, 6.37, .95, .89, .60, 0),
                                   (-3.47, 9.02, 1.25, 1.12, .84, 0),
                                   (-1.40, 14., 1.92, 1.62, .30, 0),
                                   (-1.40, 14., 1.33, 1.17, .35, .22),
                                   (-1.40, 14., .62, .62, 1.05, .46),
                                   (-1.40, 14., .83, .80, .24, 1.35)]:
            stone(x, z, rx, rz, h, [39, 78, 115], y)
        for x in np.arange(-42, 45, 3.5):
            stone(x, rng.uniform(27, 36), rng.uniform(2.8, 4.1), rng.uniform(2.4, 4.7),
                  rng.uniform(3.8, 9.), rng.uniform([25, 48, 78], [41, 75, 117]))
        self.static = np.asarray(mesh, dtype=np.float32)
        self.first_blade = len(mesh) + 1

        z = np.r_[rng.uniform(1.75, 8.5, 850), rng.uniform(8.5, 23., 550)]
        x = rng.uniform(-.95, .95, len(z)) * z
        keep = np.abs(x - (1.55 - .225 * z)) > np.where(z < 13.4, .47, .9)
        x, z = np.repeat(x[keep], 5), np.repeat(z[keep], 5)
        n = len(x)
        x += rng.normal(0, .10, n)
        z += rng.normal(0, .14, n)
        self.roots = np.column_stack((x, np.zeros(n), z))
        self.height = rng.uniform(.15, .53, n)
        self.width = rng.uniform(.012, .040, n)
        angle = rng.uniform(0, 2 * np.pi, n)
        self.side = np.column_stack((np.cos(angle), np.zeros(n), np.sin(angle)))
        self.lean = rng.uniform(-.14, .14, (n, 3)) * [1, 0, 1]
        self.phase = x * 1.10 + z * .54 + rng.uniform(-.45, .45, n)
        shade = PALETTE[rng.integers(len(PALETTE), size=n)][:, None, :] * np.array([.89, .94, .99, 1.01, 1.04])[None, :, None]
        self.colors = np.concatenate((colors, shade.reshape(-1, 3)))
        self.ids = np.r_[ids, np.repeat(np.arange(self.first_blade, self.first_blade + n), 5)].astype(np.int32)

    def geometry(self, frame):
        t = frame / FPS
        gust = np.sin(6.1 * t + self.phase) + .34 * np.sin(10.8 * t + self.phase * 1.6)
        h = np.array([0., 0., .46, .46, .80, .80, 1.])
        w = np.array([1., -1., .70, -.70, .38, -.38, 0.])
        bend = self.lean + gust[:, None] * [.18, 0., .092]
        vertices = self.roots[:, None, :] + bend[:, None, :] * h[None, :, None] ** 2
        vertices[..., 1] += self.height[:, None] * h
        vertices += self.width[:, None, None] * w[None, :, None] * self.side[:, None, :]
        return np.concatenate((self.static, vertices[:, BLADE_TRIANGLES].reshape(-1, 3, 3))).astype(np.float32)


def rasterize(tri, width, height):
    """Return visible triangle, reciprocal depth and perspective-correct weights."""
    xy = tri[..., :2]
    lo = np.maximum(np.ceil(xy.min(axis=1) - .5).astype(np.int32), 0)
    hi = np.minimum(np.floor(xy.max(axis=1) - .5).astype(np.int32), [width - 1, height - 1])
    extent = np.maximum(hi - lo + 1, 0)
    a, b, c = np.moveaxis(xy, 1, 0)
    ab, ac = b - a, c - a
    area = ab[:, 0] * ac[:, 1] - ab[:, 1] * ac[:, 0]
    active = np.flatnonzero((extent.prod(axis=1) > 0) & (np.abs(area) > 1.e-6) & (tri[..., 2].min(axis=1) >= NEAR))
    depth = np.zeros(width * height, dtype=np.float32)
    winner = np.full(width * height, -1, dtype=np.int32)
    bary = np.zeros((width * height, 3), dtype=np.float32)
    count = extent[active].prod(axis=1)
    budget = np.cumsum(count)
    begin = 0
    while begin < len(active):
        end = max(begin + 1, np.searchsorted(budget, budget[begin] + 175_000, side='right'))
        sizes = count[begin:end]
        i = np.repeat(active[begin:end], sizes)
        offset = np.arange(len(i)) - np.repeat(np.cumsum(sizes) - sizes, sizes)
        x = lo[i, 0] + offset % extent[i, 0]
        y = lo[i, 1] + offset // extent[i, 0]
        dx, dy = x + .5 - a[i, 0], y + .5 - a[i, 1]
        u = (dx * ac[i, 1] - dy * ac[i, 0]) / area[i]
        v = (ab[i, 0] * dy - ab[i, 1] * dx) / area[i]
        w = 1 - u - v
        inside = (w >= 0) & (u >= 0) & (v >= 0)
        p, i = y[inside] * width + x[inside], i[inside]
        q = np.stack((w[inside], u[inside], v[inside]), axis=1) / tri[i, :, 2]
        inv_z = q.sum(axis=1).astype(np.float32)
        order = np.lexsort((-inv_z, p))
        _, first = np.unique(p[order], return_index=True)
        j = order[first]
        j = j[inv_z[j] > depth[p[j]]]
        depth[p[j]], winner[p[j]], bary[p[j]] = inv_z[j], i[j], q[j] / inv_z[j, None]
        begin = end
    return depth, winner, bary


def render(scene, cur, prev, frame, width, height, moving):
    cur_view, prev_view = camera(frame, moving), camera(frame - 1, moving)
    inv_z, winner, bary = rasterize(project(cur, cur_view, width, height), width, height)
    yy, xx = np.mgrid[:height, :width].reshape(2, -1)
    hit = winner >= 0
    i, b = winner[hit], bary[hit, :, None]
    ids = np.zeros(width * height, dtype=np.int32)
    ids[hit] = scene.ids[i]
    color = np.array([16., 37., 65.]) + (yy / height)[:, None] * [14., 24., 29.]
    fog = np.clip((1 / inv_z[hit] - 14.) / 47., 0., .55)[:, None]
    color[hit] = scene.colors[i] * (1 - fog) + np.array([25, 53, 82]) * fog
    shape = (height, width)
    outputs = [np.rint(color).clip(0, 255).astype(np.uint8).reshape(*shape, 3),
               (NEAR * inv_z).reshape(shape), ids.reshape(shape)]
    centers = np.column_stack((xx[hit] + .5, yy[hit] + .5))
    for geometry in (prev, cur):
        flow = np.zeros((width * height, 2), dtype=np.float32)
        point = np.sum(geometry[i] * b, axis=1)
        flow[hit] = project(point, prev_view, width, height)[:, :2] - centers
        outputs.append(flow.reshape(*shape, 2))
    return tuple(outputs)


def sequence(scene, frames, width, height, moving):
    prev = scene.geometry(-1)
    for f in range(frames):
        cur = scene.geometry(f)
        yield render(scene, cur, prev, f, width, height, moving)
        prev = cur


def write_fixture(scene, path, frames, moving):
    rgb, depth, ids, flow, cam = map(np.stack, zip(*sequence(scene, frames, 256, 256, moving)))
    rgba = np.ones((*rgb.shape[:3], 4), dtype='<f2')
    rgba[..., :3] = to_linear(rgb.astype(np.float32) / 255)
    grass = ids >= scene.first_blade
    stone = (ids >= scene.first_stone) & ~grass
    delta = np.linalg.norm(flow - cam, axis=-1)
    assert np.isfinite(flow).all() and np.isfinite(depth).all()
    assert np.max(delta[~grass]) == 0 and grass.any() and stone.any()
    if not moving:
        assert np.max(np.abs(cam)) < 1.e-3
    y, x = np.indices(ids.shape[1:])

    def previous_ids(motion):
        px = np.rint(x + motion[1:, ..., 0]).astype(int)
        py = np.rint(y + motion[1:, ..., 1]).astype(int)
        inside = (px >= 0) & (px < 256) & (py >= 0) & (py < 256)
        sampled = ids[np.arange(frames - 1)[:, None, None], py.clip(0, 255), px.clip(0, 255)]
        return np.where(inside, sampled, -1)

    correct, camera_only = previous_ids(flow), previous_ids(cam)
    exposed_stone = stone[1:] & (correct >= scene.first_blade)
    np.savez_compressed(path, rgb_srgb8=rgb, rgba_linear=rgba, depth_reverse_z=depth,
                        surface_id=ids, grass=grass, motion_px_prev_minus_cur=flow,
                        camera_only_px_prev_minus_cur=cam,
                        exposed_stone=np.pad(exposed_stone, ((1, 0), (0, 0), (0, 0))))
    if moving:
        # The static Source NR host explicitly requests tone-mapped sRGB.
        model = np.ones((256, 256, 4), dtype='<f2')
        model[..., :3] = rgb[0].astype(np.float32) / 255
        model.tofile(path.parent / 'model-input-srgb.rgba16f')
        Image.fromarray(rgb[0]).save(path.parent / 'model-input.png')
        Image.fromarray(np.uint8(grass[0] * 255)).save(path.parent / 'model-input-grass-mask.png')
    return dict(grass_coverage=float(grass.mean()),
                grass_same_id_correct=float((correct[grass[1:]] == ids[1:][grass[1:]]).mean()),
                grass_same_id_camera_only=float((camera_only[grass[1:]] == ids[1:][grass[1:]]).mean()),
                stone_same_id=float((correct[stone[1:]] == ids[1:][stone[1:]]).mean()),
                blade_motion_difference_p95_px=float(np.percentile(delta[grass], 95)),
                newly_visible_stone_pixels=int(exposed_stone.sum()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('--frames', type=int, default=60)
    args = parser.parse_args()
    if args.frames < 2:
        parser.error('at least 2 frames are required')
    args.out.mkdir(parents=True, exist_ok=True)
    scene = Scene()
    rgb, _, ids, _, _ = render(scene, scene.geometry(0), scene.geometry(-1), 0, 1600, 900, True)
    Image.fromarray(rgb).resize((960, 540), Image.Resampling.LANCZOS).save(args.out / 'grass-preview.png')
    print('Rendered grass-preview.png', flush=True)
    metrics = dict(fps=FPS, frames=args.frames, near=NEAR,
                   preview_grass_median_srgb=np.median(rgb[ids >= scene.first_blade], axis=0).tolist())
    for name, moving in [('wind-and-camera', True), ('wind-only', False)]:
        metrics[name] = write_fixture(scene, args.out / f'{name}.npz', args.frames, moving)
        print(f'Rendered {name}: {metrics[name]}', flush=True)
    images = [Image.fromarray(out[0]) for out in sequence(scene, args.frames, 640, 360, True)]
    images[0].save(args.out / 'grass-motion.webp', save_all=True, append_images=images[1:],
                   duration=[round((i+1)*1000/FPS)-round(i*1000/FPS) for i in range(args.frames)],
                   loop=0, quality=90, method=4)
    (args.out / 'metrics.json').write_text(json.dumps(metrics, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
