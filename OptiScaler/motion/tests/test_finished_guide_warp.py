"""Compare production bidirectional DX12 flow and dilated FB to the replay oracle."""

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np


ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / 'OptiScaler'
WIDTH, HEIGHT, FRAMES = 70, 46, 5
sys.path.insert(0, str(ROOT / 'tools/tests'))
from nr_bucket_prototype import hard_distrust
from nr_present_fb import build_fb


def compile_host(work, devcmd):
    original = (SOURCE / 'runtime/tests/NrPresentTurnWarp.cpp').read_text(encoding='utf-8')
    method, entry = Path(__file__).with_name('FinishedGuideWarp.inl').read_text(encoding='utf-8').split('\n@@MAIN@@\n')
    extent = 'constexpr UINT Width = 640, Height = 360, Pixels = Width * Height, Frames = 90;'
    if original.count(extent) != 1:
        raise ValueError('changed fixture dimensions')
    original = original.replace(extent, f'constexpr UINT Width = {WIDTH}, Height = {HEIGHT}, Pixels = Width * Height, Frames = {FRAMES};')
    prefix, suffix = original.split('    FrameReceipt Frame(', 1)
    source = work / 'FinishedGuideWarp.cpp'
    source.write_text(prefix + method + '    FrameReceipt Frame(' + suffix.split('int wmain(')[0] + entry, encoding='utf-8')
    modules = ' '.join(f'"{SOURCE / "motion" / name}"' for name in
                       ('OpticalFlow_Dx12.cpp', 'SceneCut_Dx12.cpp', 'TrustMask_Dx12.cpp'))
    command = (f'call "{devcmd.resolve()}" -no_logo -arch=x64 -host_arch=x64 >nul && '
               f'cl /nologo /std:c++20 /EHsc /O2 /W4 /utf-8 /DNOMINMAX /I"{SOURCE}" '
               f'/Fe:FinishedGuideWarp.exe "{source}" {modules} d3d12.lib dxgi.lib')
    with (work / 'compile.log').open('wb') as log:
        subprocess.run('cmd.exe /d /s /c "' + command + '"', cwd=work, stdout=log, stderr=subprocess.STDOUT,
                       check=True, timeout=120)
    return work / 'FinishedGuideWarp.exe'


def input_pictures():
    sequence = np.random.default_rng(13).random((HEIGHT, WIDTH), dtype='f4') * .6 + .2
    frames = np.empty((FRAMES, HEIGHT, WIDTH, 4), dtype='<f2')
    for frame in range(FRAMES):
        shifted = np.roll(sequence, shift=(frame, frame * 2), axis=(0, 1))
        shifted[15:22, 15+frame*4:24+frame*4] = .15
        frames[frame, ..., :3] = shifted[..., None]
        frames[frame, ..., 3] = 1.
    return frames


def compare(output):
    half_shape = (HEIGHT // 2, WIDTH // 2, 4)
    full_elements = HEIGHT * WIDTH * 4
    half_elements = full_elements // 4
    planes = np.fromfile(output, dtype='<f2').reshape(FRAMES, full_elements + half_elements * 2)
    hard = np.zeros(half_shape[:2], dtype='u1')
    hard[7, 8] = 255
    hard[7, 15] = 254
    protect = hard_distrust(hard)
    protect[0, :] = protect[-1, :] = protect[:, 0] = protect[:, -1] = True
    protect[9, 11] = True

    for frame, record in enumerate(planes):
        guide = record[:full_elements].reshape(HEIGHT, WIDTH, 4)
        if not frame:
            expected = np.ones_like(protect)
            expected[[0, -1], :] = expected[:, [0, -1]] = False
            expected[9, 11] = False
            np.testing.assert_array_equal(guide[..., 3], expected)
            np.testing.assert_array_equal(guide[..., :3], 0)
            continue
        backward = record[full_elements:full_elements + half_elements].reshape(half_shape)
        reverse = record[-half_elements:].reshape(half_shape)
        displacement, usable, confidence = build_fb(backward, reverse)
        expected = usable & ~protect
        np.testing.assert_array_equal(guide[..., 3], expected)
        np.testing.assert_array_equal(guide[~expected], 0)
        np.testing.assert_allclose(guide[expected, :2], displacement[expected], atol=.005, rtol=.0005)
        np.testing.assert_allclose(guide[expected, 2], confidence[expected], atol=.0005, rtol=.0005)
        assert 0 < expected.sum() < expected.size
        assert np.any(~usable & ~protect) and np.any(usable & protect)
        print(f'frame {frame}: {expected.sum()} eligible, {np.count_nonzero(~usable)} FB-dilated vetoes')


def verify(executable, work):
    source, output = work / 'raw.rgba16f', work / 'guide.rgba16f'
    input_pictures().tofile(source)
    bootstrap = SOURCE / 'shaders/dlssnr/precompile/dlssnr_finished_residual_Shader.cso'
    subprocess.run([executable, bootstrap, source, output], check=True, timeout=90)
    compare(output)
    def guides(path):
        return np.fromfile(path,dtype='<f2').reshape(FRAMES,-1)[:,:HEIGHT*WIDTH*4].reshape(FRAMES,HEIGHT,WIDTH,4)
    legacy = guides(output)
    for name, knobs in [('baseline',(1.5,.1,0)),('fixed',(.25,.1,0)),('speed',(1.5,0,0)),('floor',(1.5,.1,.90))]:
        destination=work/(name+'.raw')
        subprocess.run([executable,bootstrap,source,destination,*map(str,knobs)],check=True,timeout=90)
        actual=guides(destination); allowed=actual[...,3]==1
        assert np.all(actual[...,2][~allowed]<0), 'rejection missing its reason'
        if name=='baseline':
            np.testing.assert_array_equal(allowed,legacy[...,3]==1)
            np.testing.assert_array_equal(actual[allowed],legacy[allowed])
        else:
            assert not np.any(allowed & (legacy[...,3]==0))
            assert np.any(actual[...,2]!=legacy[...,2]) and np.any(actual[allowed]!=legacy[allowed]) if name=='speed' else np.any(~allowed & (legacy[...,3]==1))
        print('guide thresholds:',name,int(allowed.sum()),flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--devcmd', type=Path, default=Path('D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'))
    args = parser.parse_args()
    parent = ROOT / 'build/finished-flow-guide'
    parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='warp-', dir=parent) as build_dir, \
            tempfile.TemporaryDirectory(prefix='f6-finished-guide-') as pixel_dir:
        verify(compile_host(Path(build_dir), args.devcmd), Path(pixel_dir))


if __name__ == '__main__':
    main()
