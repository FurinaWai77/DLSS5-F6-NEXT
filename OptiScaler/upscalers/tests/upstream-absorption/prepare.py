"""Compile the production shader cache/destructors against a private creation-failure seam."""
from pathlib import Path
import argparse


def function(text, signature):
    begin = text.index(signature)
    brace = text.index("{", begin)
    depth = 1
    end = brace + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[begin:end] + "\n"


parser = argparse.ArgumentParser()
parser.add_argument("--source-root", type=Path, default=Path(__file__).resolve().parents[4])
parser.add_argument("--output", type=Path)
args = parser.parse_args()
root = args.source_root
shader = (root / "OptiScaler/shaders/Shader_Dx11.cpp").read_text(encoding="utf-8-sig")
rcas = (root / "OptiScaler/shaders/rcas/RCAS_Dx11.cpp").read_text(encoding="utf-8-sig")
result = "\n".join(function(shader, name) for name in (
    "Shader_Dx11::~Shader_Dx11()", "DXGI_FORMAT Shader_Dx11::TranslateTypelessFormats(",
    "bool Shader_Dx11::InitializeSRV(", "bool Shader_Dx11::InitializeUAV("))
result += function(rcas, "RCAS_Dx11::~RCAS_Dx11()")
output = args.output or root / "build/common-core-tests/UpstreamShaderOwnership.inl"
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(result, encoding="utf-8")
print(f"Extracted five production definitions to {output}")
