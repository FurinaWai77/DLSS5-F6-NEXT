"""Execute production GIMI ingress/return bodies with real D3D11 WARP owners.

Only the interpreter, plan preparation and GPU-packet retirement are counters;
no game, user configuration, NVIDIA runtime or MOD package is loaded. The
content tests exercise CPU publication/writeback, not GPU completion.
"""
import argparse
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[4]
HERE = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--negative", choices=("opaque", "present", "device", "provisional",
                                         "provisional-return", "provisional-unmap", "stale-map", "stale-return",
                                         "constant-contention", "skinning-map-contention", "stream-contention", "stream-stale-proof",
                                         "gpu-write-contention", "gpu-write-target", "input-thread", "input-replay"))
args = parser.parse_args()


def extract(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0
    tokens = r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|//[^\n]*|/\*[\s\S]*?\*/|[{}]'
    for token in re.finditer(tokens, source[opening:]):
        if token.group() == "{":
            depth += 1
        elif token.group() == "}":
            depth -= 1
            if not depth:
                return source[start:opening + token.end()]
    raise ValueError(f"Incomplete production body: {signature}")


source = (ROOT / "OptiScaler/mods/gimi/GimiRuntime.cpp").read_text(encoding="utf-8-sig")
header = (ROOT / "OptiScaler/mods/gimi/GimiRuntime.h").read_text(encoding="utf-8-sig")
signatures = (
    "CaptureRoute DeviceEvent(", "CaptureRoute ContextEvent(", "std::size_t Bucket(",
    "template<class T> std::uint64_t Pointer(", "constexpr GUID ResourceTag", "constexpr GUID LayoutTag", "constexpr GUID ShaderTag",
    "template<class T> class GameTag", "template<class T> std::shared_ptr<T> FindGameTag(",
    "template<class T> bool AttachGameTag(", "std::shared_ptr<GameResource> FindGameResource(",
    "CaptureRoute ResourceEvent(", "void MissedResourceEvent(", "bool CoverageUnknown()", "bool Unavailable()", "bool DispatchVertexBuffer()",
    "struct DynamicBufferMap", "struct DispatchWrite", "bool UsesDynamicMap()", "bool Mapped() const noexcept { return UsesDynamicMap()", "bool CpuWitnessCurrent()",
    "bool HasDispatchWrite(", "void PublishDispatchWrite(",
    "bool StreamProofCurrent()", "void PublishStreamWrite(", "ResourceIdentity GameIdentity(", "struct Layout\n",
    "std::shared_ptr<const Layout> FindGameLayout(", "void CaptureLayoutRegisters(", "std::shared_ptr<const Shader> FindGameShader(",
    "struct alignas(16) ConstantBlock", "struct ConstantContent",
    "bool CopyConstantCpu(", "struct ConstantMap\n", "struct ConstantMaps\n", "ConstantMaps& ConstantMapStore(",
    "CaptureRoute RouteOf(", "std::shared_ptr<Capture> Captured(", "void RefreshCaptureFlags(",
    "void LostCoverage(", "void CreationCoverageLocked(", "void DeviceCreated(",
    "void CreationCoverage(", "CreationHookRequest ClaimCreationHooks(", "void CompleteCreationHooks(",
    "void LayoutCreated(", "void StreamOutputCoverage(", "void StreamOutputTargets(", "void StreamOutputDrawn(",
    "void StreamOutputUnknownDraw(", "void StreamOutputCleared(", "static void AdvanceStreamOutputs(", "static void InvalidateReadWrite(",
    "bool PureConstantBuffer(", "static CaptureRoute AdoptDynamicConstantMap(",
    "std::uint64_t VertexMapStarting(", "void VertexMapFailed(", "void VertexUnmapped(",
    "static bool OwnsDynamicMap(", "static void UnmapWithoutCpuWitness(",
    "static void ObserveWrite(", "void Written(",
    "static bool ConstantUnconditional(", "CpuContentSubmission CpuContentSubmission::Update(",
    "CpuContentSubmission CpuContentSubmission::Copy(", "void ConstantMapped(",
    "CpuContentSubmission CpuContentSubmission::Unmap(", "void CpuContentSubmission::Returned(",
    "void OpaqueBoundary(", "struct InputRoot\n", "InputRoot FindInputRoot(", "void ResetInputQueue(",
    "void SetInputOwner(", "void QueueInput(", "void ConsumeInput(", "void InputFrame(", "void Park(", "void ApplySelection(", "void Present(",
)
bodies = {key: extract(source, key) for key in signatures}
if args.negative:
    key, old, new = {
        "opaque": ("void OpaqueBoundary(", "if (event) captureRouting.Lose(event, boundary);",
                   "captureRouting.Lose(captureRouting.Read(), boundary);"),
        "present": ("void Present(",
                    "if (CaptureEnabled() && (!s.captureConfirmed || !s.capture || device != s.capture->device.Get() || context != s.capture->context.Get())) return;", ""),
        "device": ("void DeviceCreated(", "if (s.captureConfirmed && source != CaptureSource::PresentOwner && next != s.capture) return;", ""),
        "provisional": ("void DeviceCreated(", "if (s.captureConfirmed && source != CaptureSource::PresentOwner && next != s.capture) return;",
                        "if (s.capture && source != CaptureSource::PresentOwner && next != s.capture) return;"),
        "provisional-return": ("void CpuContentSubmission::Returned(",
                               "Captured(s, RouteOf(*capture)) != capture", "s.capture != capture"),
        "provisional-unmap": ("CpuContentSubmission CpuContentSubmission::Unmap(",
                              "Captured(s, RouteOf(*capture)) != capture", "s.capture != capture"),
        "stale-map": ("void VertexMapFailed(", "if (!event || event.generation != generation) return;", "if (!event) return;"),
        "stale-return": ("void CpuContentSubmission::Returned(", "if (!lock.owns_lock()) return;",
                         "if (!lock.owns_lock()) { captureRouting.Lose(captureRouting.Read(), CaptureLoss::WriteContention); return; }"),
        "constant-contention": ("CpuContentSubmission CpuContentSubmission::Update(", "if (!lock.owns_lock()) return out;",
                                "if (!lock.owns_lock()) { captureRouting.Lose(event, CaptureLoss::WriteContention); return out; }"),
        "skinning-map-contention": ("bool UsesDynamicMap()", "return dynamicConstant || (buffer && vertexReadOnly && !capturedInput && !gpuBuffer &&\n"
                                    "            bufferDesc.Usage == D3D11_USAGE_DYNAMIC && bufferDesc.CPUAccessFlags == D3D11_CPU_ACCESS_WRITE);",
                                    "return dynamicConstant;"),
        "stream-contention": ("void StreamOutputTargets(",
                              "captureRouting.NoteStreamGap(event, Pointer(context), GetCurrentThreadId(), CaptureLoss::StreamBindingContention);",
                              "captureRouting.Lose(event, CaptureLoss::StreamBindingContention);"),
        "stream-stale-proof": ("ResourceIdentity GameIdentity(", " && game.StreamProofCurrent()", ""),
        "gpu-write-contention": ("void MissedResourceEvent(", "    const bool firstGap =",
                                 "    if (contention == CaptureLoss::WriteContention) "
                                 "{ captureRouting.Lose(route, contention); return; }\n"
                                 "    const bool firstGap ="),
        "gpu-write-target": ("static void AdvanceStreamOutputs(", "!game || game->Unavailable()", "!game"),
        "input-thread": ("void QueueInput(", "frame.thread != GetCurrentThreadId())", "frame.thread != thread)"),
        "input-replay": ("void SetInputOwner(", "ResetInputQueue();", ""),
    }[args.negative]
    if bodies[key].count(old) != 1:
        raise ValueError(f"Negative-control anchor changed: {args.negative}")
    bodies[key] = bodies[key].replace(old, new)

# Definitions with actual dependencies are placed between small fixture types.
fixture = (HERE / "capture_routing.cpp").read_text(encoding="utf-8")
formats = (HERE.parent / "GimiFormats.cpp").read_text(encoding="utf-8-sig")
format_signature = "std::uint32_t FormatElementBytes("
fixture = fixture.replace("// FORMAT: " + format_signature, extract(formats, format_signature))
for key, body in bodies.items():
    if key in ("void ResetInputQueue(", "void SetInputOwner(", "void QueueInput(", "void ConsumeInput("):
        body = body.replace("void ", "void Session::", 1)
    terminator = ";" if key.startswith(("struct ", "constexpr GUID ", "template<class T> class ")) else ""
    fixture = fixture.replace("// PRODUCTION: " + key, body + terminator + ("\n" if key.endswith("\n") else ""))
for signature in ("struct CreationHookRequest", "class CpuContentSubmission final"):
    fixture = fixture.replace("// HEADER: " + signature, extract(header, signature) + ";")
if any(marker in fixture for marker in ("// PRODUCTION:", "// HEADER:", "// FORMAT:")):
    raise ValueError("Unresolved production insertion")
output = ROOT / "build/gimi-owner-routing"
output.mkdir(parents=True, exist_ok=True)
label = args.negative or "positive"
cpp = output / f"capture-routing-{label}.cpp"
exe = output / f"capture-routing-{label}.exe"
cpp.write_text(fixture, encoding="utf-8")
devcmd = Path("D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat")
command = (f'cl /nologo /std:c++20 /EHsc /W4 /O2 /I"{ROOT / "OptiScaler"}" '
           f'"{cpp}" /Fo"{output / (label + ".obj")}" /Fe"{exe}" '
           '/link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib')
batch = output / f"capture-routing-{label}.cmd"
batch.write_text(f'@echo off\ncall "{devcmd}" -arch=x64 -host_arch=x64 >nul\n'
                 f'if errorlevel 1 exit /b %errorlevel%\n{command}\nexit /b %errorlevel%\n',
                 encoding="utf-8")
subprocess.run(["cmd.exe", "/d", "/c", str(batch)], check=True)
result = subprocess.run([str(exe)], check=False)
raise SystemExit(result.returncode)
