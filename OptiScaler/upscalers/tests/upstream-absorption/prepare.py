"""Compile the production DX11 resource caches against a private creation-failure seam."""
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
fsr = (root / "OptiScaler/upscalers/fsr31/FSR31Feature_Dx11.cpp").read_text(encoding="utf-8-sig")
result = "\n".join(function(shader, name) for name in (
    "Shader_Dx11::~Shader_Dx11()", "DXGI_FORMAT Shader_Dx11::TranslateTypelessFormats(",
    "bool Shader_Dx11::InitializeSRV(", "bool Shader_Dx11::InitializeUAV("))
result += function(rcas, "RCAS_Dx11::~RCAS_Dx11()")
result += fsr[fsr.index("#define ASSIGN_DESC"):fsr.index("FSR31FeatureDx11::FSR31FeatureDx11")]
result += function(fsr, "bool FSR31FeatureDx11::CopyTexture(")
result += function(fsr, "void FSR31FeatureDx11::ReleaseResources()")
output = args.output or root / "build/common-core-tests/UpstreamShaderOwnership.inl"
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(result, encoding="utf-8")
print(f"Extracted DX11 shader and FSR resource ownership definitions to {output}")
