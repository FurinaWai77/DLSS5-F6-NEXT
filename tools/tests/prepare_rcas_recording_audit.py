"""Extract RCAS DX12 dispatch into a standalone CPU audit; no build or deployment."""

import hashlib
import importlib.util
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[2]
SHADER = ROOT / "OptiScaler/shaders/rcas/RCAS_Dx12.cpp"
HEADER = SHADER.with_suffix(".h")
EXTRACTOR = ROOT / "OptiScaler/dlssnr/tests/nr-reconfiguration/prepare.py"
OUT = ROOT / "build/rcas-recording-audit/RCASDispatchProduction.inl"

spec = importlib.util.spec_from_file_location("production_extractor", EXTRACTOR)
parser = importlib.util.module_from_spec(spec)
spec.loader.exec_module(parser)
source = SHADER.read_bytes()
header = HEADER.read_bytes()
heap_count = re.search(r"^#define RCAS_NUM_OF_HEAPS (\d+)$", header.decode().replace("\r\n", "\n"), re.M)[1]
slot_count = re.search(r"\bRecordingSlotCount = (\d+);", header.decode())[1]
dispatch = parser.extract(source.decode("utf-8-sig"), "bool RCAS_Dx12::Dispatch(")

OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text(
    f"// {SHADER.name} SHA256 {hashlib.sha256(source).hexdigest()}\n"
    f"// {HEADER.name} SHA256 {hashlib.sha256(header).hexdigest()}\n"
    "#ifdef RCAS_AUDIT_DECLARE_COUNTS\n"
    f"#define RCAS_NUM_OF_HEAPS {heap_count}\n"
    f"static constexpr unsigned RecordingSlotCount = {slot_count};\n"
    "#else\n"
    f"{dispatch}\n"
    "#endif\n",
    encoding="utf-8",
)
print(f"Extracted current RCAS source: {OUT}")
