import os
from pathlib import Path


DEFAULT_HOME = Path(__file__).resolve().parents[2] / 'OptiScaler/shaders/shader_tools/dxc-home.txt'


def resolve_dxc(requested=None):
    dxc = Path(requested) if requested is not None else (
        Path(os.environ.get('F6_DXC_HOME') or DEFAULT_HOME.read_text(encoding='utf-8').strip()) / 'dxc.exe'
    )
    if not dxc.is_absolute() or dxc.name.lower() != 'dxc.exe':
        raise ValueError('Specify an absolute dxc.exe path with --dxc, or an absolute DXC directory with F6_DXC_HOME.')
    dxc = dxc.resolve()
    for path in (dxc, dxc.parent / 'dxcompiler.dll', dxc.parent / 'dxil.dll'):
        if not path.is_file():
            raise FileNotFoundError(f'Missing DXC toolchain file: {path}. Set F6_DXC_HOME or specify --dxc for a complete toolchain.')
    return dxc
