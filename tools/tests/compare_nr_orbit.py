"""Export a synchronized display-referred comparison of the two FP16 host readbacks."""

import argparse
import json
from pathlib import Path
import subprocess

import imageio_ffmpeg
import numpy as np
from PIL import Image, ImageDraw, ImageFont


def compare(folder, scene):
    width, height, frames, fps = (scene[key] for key in ('width', 'height', 'frames', 'fps'))
    header = 32
    canvas = Image.new('RGB', (2 * width, height + header), '#22292c')
    font = ImageFont.truetype('msyh.ttc', 17)
    draw = ImageDraw.Draw(canvas)
    report = json.loads((folder / 'replay.json').read_text())
    comparison = report.get('comparison', 'NR')
    labels = {'NR': ('图 1   NR 前 · 关闭', '图 2   NR 后 · 预设 A + 重构'),
              'reconstruction': ('预设 A · 重构关闭', '预设 A · 重构开启'),
              'guard': (f"预设 A · 明暗保护 {report.get('guard_before')}", f"预设 A · 明暗保护 {report.get('guard_after')}")}
    for side, label in enumerate(labels[comparison]):
        draw.text((side * width + 10, 3), label, font=font, fill='white')
    layers = [np.memmap(folder / name / 'grass-output.rgba16f', dtype='<f2', mode='r',
                        shape=(frames, height, width, 4)) for name in ('before', 'after')]
    video = folder / 'orbit-nr-before-after.mp4'
    ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
    command = [ffmpeg, '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s',
               f'{canvas.width}x{canvas.height}', '-r', str(fps), '-i', 'pipe:0', '-c:v', 'libx264',
               '-crf', '14', '-preset', 'fast', '-pix_fmt', 'yuv420p', '-movflags', '+faststart', str(video)]
    with subprocess.Popen(command, stdin=subprocess.PIPE) as encoder:
        different_frames = 0
        try:
            for frame in range(frames):
                pictures = []
                for side, layer in enumerate(layers):
                    actual = layer[frame, :, :, :3].astype(np.float32)
                    if not np.isfinite(actual).all():
                        raise ValueError(f'non-finite output: frame {frame}, side {side}')
                    pixels = np.rint(np.clip(actual, 0, 1) * 255).astype('u1')
                    if np.ptp(pixels) == 0:
                        raise ValueError(f'blank output: frame {frame}, side {side}')
                    canvas.paste(Image.fromarray(pixels), (side * width, header))
                    pictures.append(pixels)
                if not np.array_equal(*pictures):
                    different_frames += 1
                elif comparison != 'foliage':
                    raise ValueError(f'no visible NR difference on frame {frame}')
                if frame == 0:
                    canvas.save(folder / 'orbit-before-after.png')
                encoder.stdin.write(canvas.tobytes())
        finally:
            encoder.stdin.close()
        if encoder.wait():
            raise RuntimeError('video encoder failed')
    if not different_frames:
        raise ValueError('identical display output for the entire replay')
    count, _ = imageio_ffmpeg.count_frames_and_secs(str(video))
    if count != frames:
        raise RuntimeError(f'encoded {count} frames instead of {frames}')
    print(f'{count} synchronized frames, {canvas.width}x{canvas.height}, {fps} fps: {video}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--scene', required=True, type=Path)
    args = parser.parse_args()
    compare(args.folder, json.loads((args.scene / 'scene.json').read_text()))
