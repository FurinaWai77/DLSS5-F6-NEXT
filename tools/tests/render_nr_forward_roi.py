"""Render a magnified before/after clip from one moving world-space grass patch."""

import argparse
import json
from pathlib import Path

import imageio_ffmpeg
import numpy as np
from PIL import Image, ImageDraw, ImageFont


def render(scene, before, after, output, before_label, after_label):
    spec = json.loads((scene/'scene.json').read_text())
    shape = (spec['frames'], spec['height'], spec['width'])
    labels = np.memmap(scene/'surface-ids.u32', '<u4', 'r', shape=shape)
    roots = np.load(scene/'blade-roots.npy')
    root_cells = np.floor(roots[:, :2] / 2).astype(int)
    cells, root_to_cell, root_counts = np.unique(root_cells, axis=0, return_inverse=True, return_counts=True)
    pixel_to_cell = np.full(len(roots) + 10000, -1, dtype=np.int32)
    pixel_to_cell[10000:] = root_to_cell
    rows, cols = np.indices(shape[1:])
    pixels = [np.memmap(path/'grass-output.rgba16f', '<f2', 'r', shape=(*shape, 4))
              for path in (before, after)]
    centroids = np.full((len(cells), shape[0], 2), np.nan, dtype='f4')
    areas = np.zeros((len(cells), shape[0]), dtype='i4')
    for frame, surface in enumerate(labels):
        patch = pixel_to_cell[surface]
        valid = patch >= 0
        index = patch[valid]
        counts = np.bincount(index, minlength=len(cells))
        areas[:, frame] = counts
        xsum = np.bincount(index, cols[valid], minlength=len(cells))
        ysum = np.bincount(index, rows[valid], minlength=len(cells))
        active = counts > 0
        centroids[active, frame, 0] = xsum[active] / counts[active]
        centroids[active, frame, 1] = ysum[active] / counts[active]
    persistent = (areas.min(axis=1) >= 18) & (root_counts >= 8) & (cells[:,1] >= 5)
    choices = np.flatnonzero(persistent)
    if not len(choices):
        raise ValueError('no persistently visible grass patch')
    mean = np.nanmean(centroids[choices], axis=1)
    selected = choices[np.argmin(np.abs(mean[:,0]-430) + .45*np.abs(mean[:,1]-260))]
    stream = imageio_ffmpeg.write_frames(str(output), (640, 288), fps=15, codec='libx264',
        pix_fmt_in='rgb24', pix_fmt_out='yuv420p', quality=6, macro_block_size=16,
        output_params=['-preset','fast'])
    stream.send(None)
    font = ImageFont.truetype('msyh.ttc', 16)
    try:
        for frame in range(shape[0]):
            cx, cy = centroids[selected,frame]
            left, top = int(round(cx))-40, int(round(cy))-32
            pictures = []
            for plane in pixels:
                image = np.rint(np.clip(plane[frame,:,:,:3].astype('f4'),0,1)*255).astype('u1')
                crop = Image.fromarray(image).crop((left,top,left+80,top+64)).resize((320,256),Image.Resampling.NEAREST)
                pictures.append(crop)
            canvas = Image.new('RGB',(640,288),'#202326')
            canvas.paste(pictures[0],(0,32)); canvas.paste(pictures[1],(320,32))
            draw=ImageDraw.Draw(canvas)
            cell = tuple(int(value) for value in cells[selected] * 2)
            draw.text((8,7),before_label,font=font,fill='white')
            draw.text((328,7),f'{after_label} · {frame+1}/{shape[0]} · xz={cell}',font=font,fill='white')
            stream.send(np.asarray(canvas,dtype='u1').tobytes())
            if frame==0: canvas.save(output.with_suffix('.png'))
    finally:
        stream.close()
    print(f'patch={tuple(int(value) for value in cells[selected]*2)} roots={root_counts[selected]} min_pixels={areas[selected].min()}')


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('scene',type=Path)
    parser.add_argument('before',type=Path)
    parser.add_argument('after',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--before-label',default='NR off')
    parser.add_argument('--after-label',default='NR on')
    args=parser.parse_args()
    render(args.scene,args.before,args.after,args.output,args.before_label,args.after_label)
