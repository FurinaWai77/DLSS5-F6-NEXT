from pathlib import Path
import argparse

root=Path(__file__).resolve().parents[4]
parser=argparse.ArgumentParser()
parser.add_argument('--source',type=Path,default=root/'OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp')
parser.add_argument('--output',type=Path,default=root/'build/common-core-tests/Nvfp4AdmissionProduction.inl')
args=parser.parse_args()
source=args.source.read_text(encoding='utf-8-sig')
start=source.index('    // Count only a contiguous set of ready, separate feature histories.')
end=source.index('    const bool calibrationWanted = CalibrationWanted();', start)
if start>=end:
    raise SystemExit('FAIL: complete NVFP4 admission must precede colour and guide work')
body=source[start:end]
if body.count('unsigned int effectivePasses = 1;')!=1 or body.count('WantsFullModel(cfg, requestedPasses)')!=1:
    raise SystemExit('FAIL: cannot extract complete production model admission')
args.output.parent.mkdir(parents=True,exist_ok=True)
args.output.write_text(body,encoding='utf-8')
print('PASS production NVFP4 admission extracted before colour/guide/timer work')
