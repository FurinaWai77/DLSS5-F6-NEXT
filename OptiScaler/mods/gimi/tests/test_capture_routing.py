"""Execute production GIMI ingress/return bodies with real D3D11 WARP owners.

The interpreter, plan preparation and GPU-packet retirement are counters;
the separate same-creation vertex-refresh receipt is outside this fixture.
No game, user configuration, NVIDIA runtime or MOD package is loaded.
"""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[4]
HERE = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--texture-only", action="store_true", help="run just the texture event cases")
parser.add_argument("--runtime-source", type=Path,
                    help="use a historical GimiRuntime.cpp for the texture event bodies only")
parser.add_argument("--negative", choices=("opaque", "present", "device", "provisional",
                                         "provisional-return", "provisional-unmap", "stale-map", "stale-return",
                                         "constant-contention", "skinning-map-contention", "stream-contention", "stream-stale-proof", "raster-return-contention",
                                         "gpu-write-contention", "gpu-write-target", "texture-write-contention", "texture-raster-epoch",
                                         "input-thread", "input-replay"))
args = parser.parse_args()
if args.runtime_source and (not args.texture_only or args.negative):
    parser.error("--runtime-source requires --texture-only without --negative")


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


source = (HERE.parent / "GimiRuntime.cpp").read_text(encoding="utf-8-sig")
header = (HERE.parent / "GimiRuntime.h").read_text(encoding="utf-8-sig")
texture_source = args.runtime_source.read_text(encoding="utf-8-sig") if args.runtime_source else source
signatures = (
    "struct WindowJob", "bool SameWindow(", "std::size_t WindowBucket(", "struct WindowEntry", "struct WindowSet",
    "CaptureRoute DeviceEvent(", "CaptureRoute ContextEvent(", "std::size_t Bucket(", "struct GameCaptureBudget", "struct GameCaptureCharge",
    "template<class T> std::uint64_t Pointer(", "constexpr GUID ResourceTag", "constexpr GUID LayoutTag", "constexpr GUID ShaderTag",
    "template<class T> class GameTag", "template<class T> std::shared_ptr<T> FindGameTag(",
    "template<class T> bool AttachGameTag(", "std::shared_ptr<GameResource> FindGameResource(",
    "CaptureRoute ResourceEvent(", "void MissedResourceEvent(", "bool CoverageUnknown()", "bool Unavailable()", "bool DispatchVertexBuffer()",
    "struct DynamicBufferMap", "struct DispatchWrite", "bool UsesDynamicMap()", "bool Mapped() const noexcept\n", "bool CpuWitnessCurrent()",
    "bool HasDispatchWrite(", "void PublishDispatchWrite(",
    "bool StreamProofCurrent()", "void PublishStreamWrite(", "struct NativeStreamWrite", "ResourceIdentity GameIdentity(", "struct Layout\n",
    "std::shared_ptr<const Layout> FindGameLayout(", "void CaptureLayoutRegisters(", "std::shared_ptr<const Shader> FindGameShader(",
    "struct alignas(16) ConstantBlock", "struct ConstantContent",
    "bool CopyConstantCpu(", "struct ConstantMap\n", "struct ConstantMaps\n", "ConstantMaps& ConstantMapStore(",
    "CaptureRoute RouteOf(", "std::shared_ptr<Capture> Captured(", "void RefreshCaptureFlags(",
    "void LostCoverage(", "void ConsumeRasterReturn(", "void CreationCoverageLocked(", "void DeviceCreated(",
    "void CreationCoverage(", "CreationHookRequest ClaimCreationHooks(", "void CompleteCreationHooks(",
    "HashPolicy TextureHashPolicy(", "void TextureCreated(", "bool AuthorizeTextures(", "void LayoutCreated(",
    "void StreamOutputCoverage(", "void StreamOutputTargets(", "void StreamOutputDrawn(",
    "void StreamOutputUnknownDraw(", "void StreamOutputCleared(", "static void AdvanceStreamOutputs(", "static void InvalidateReadWrite(",
    "bool PureConstantBuffer(", "static CaptureRoute AdoptDynamicConstantMap(",
    "std::uint64_t VertexMapStarting(", "void VertexMapFailed(", "void VertexUnmapped(",
    "static bool OwnsDynamicMap(", "static void UnmapWithoutCpuWitness(",
    "static void ObserveWrite(", "void Written(",
    "static bool ConstantUnconditional(", "CpuContentSubmission CpuContentSubmission::Update(",
    "CpuContentSubmission CpuContentSubmission::Copy(", "void ConstantMapped(",
    "CpuContentSubmission CpuContentSubmission::Unmap(", "void CpuContentSubmission::Returned(",
    "void OpaqueBoundary(", "struct InputRoot\n", "struct InputInbox\n", "InputRoot FindInputRoot(", "void ResetInputQueue(",
    "bool RasterReturnScope::Arm(", "RasterReturnScope::~RasterReturnScope(", "void RasterReturnScope::Returned(", "void RasterReturnScope::Complete(",
    "void SetInputOwner(", "void QueueInput(", "void ConsumeInput(", "void InputFrame(", "void Park(", "void ApplySelection(", "void Present(",
)
texture_signatures = {
    "CaptureRoute ResourceEvent(", "void MissedResourceEvent(", "bool Mapped() const noexcept\n", "bool CoverageUnknown()",
    "bool Unavailable()", "ResourceIdentity GameIdentity(", "HashPolicy TextureHashPolicy(", "void TextureCreated(",
    "bool AuthorizeTextures(", "static void InvalidateReadWrite(", "static bool OwnsDynamicMap(",
    "std::uint64_t VertexMapStarting(", "void VertexMapFailed(", "void VertexUnmapped(", "static void ObserveWrite(",
    "void Written(", "void ConstantMapped(", "static void UnmapWithoutCpuWitness(",
    "CpuContentSubmission CpuContentSubmission::Unmap(", "void OpaqueBoundary(",
}
bodies = {}
for key in signatures:
    selected = texture_source if key in texture_signatures else source
    anchor = key
    if key == "bool Mapped() const noexcept\n" and key not in selected:
        anchor = "bool Mapped() const noexcept { return UsesDynamicMap()"
    bodies[key] = extract(selected, anchor)
for key in ("static void ReportTextureGap(", "static bool TextureEventOwner("):
    bodies[key] = extract(texture_source, key) if key in texture_source else ""
for key in ("CpuContentSubmission CpuContentSubmission::Update(", "void CpuContentSubmission::Returned("):
    branch = "if (!game->constant)\n    {"
    if branch in bodies[key]:
        bodies[key] = bodies[key].replace(extract(bodies[key], branch), branch.splitlines()[0] + " return" +
                                          (" out;" if "::Update(" in key else ";"))
if args.negative:
    key, old, new = {
        "raster-return-contention": ("void RasterReturnScope::Complete(", "s.observedRaster.Publish(ticket, actual);", ""),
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
        "texture-write-contention": ("static void ObserveWrite(", "if (owner->textureEvents.Enabled())",
                                     "if (owner->buffer && owner->textureEvents.Enabled())"),
        "texture-raster-epoch": ("void ConsumeRasterReturn(",
                                 "session->drawTextureEpoch == capture->gameBudget->textureEpoch.Read() &&", ""),
        "input-thread": ("void InputFrame(", "frame.thread != GetCurrentThreadId())", "!Store().active || frame.thread != Store().active->thread)"),
        "input-replay": ("void SetInputOwner(", "ResetInputQueue();", ""),
    }[args.negative]
    if bodies[key].count(old) != 1:
        raise ValueError(f"Negative-control anchor changed: {args.negative}")
    bodies[key] = bodies[key].replace(old, new)

# Definitions with actual dependencies are placed between small fixture types.
fixture = (HERE / "capture_routing.cpp").read_text(encoding="utf-8")
formats = (HERE.parent / "GimiFormats.cpp").read_text(encoding="utf-8-sig")
for signature in ("std::uint32_t FormatElementBytes(", "static unsigned BlockBytes(", "bool FormatSurface("):
    fixture = fixture.replace("// FORMAT: " + signature, extract(formats, signature))
for key, body in bodies.items():
    if key in ("void ResetInputQueue(", "void SetInputOwner(", "void QueueInput(", "void ConsumeInput("):
        body = body.replace("void ", "void Session::", 1)
    terminator = ";" if key.startswith(("struct ", "constexpr GUID ", "template<class T> class ")) else ""
    fixture = fixture.replace("// PRODUCTION: " + key, body + terminator + ("\n" if key.endswith("\n") else ""))
for signature in ("struct CreationHookRequest", "class CpuContentSubmission final", "class RasterReturnScope final"):
    fixture = fixture.replace("// HEADER: " + signature, extract(header, signature) + ";")
if any(marker in fixture for marker in ("// PRODUCTION:", "// HEADER:", "// FORMAT:")):
    raise ValueError("Unresolved production insertion")
output = ROOT / "build/gimi-owner-routing"
label = args.negative or "positive"
if args.runtime_source:
    digest = hashlib.sha256(args.runtime_source.read_bytes()).hexdigest()
    label += f"-{digest[:8]}"
    print(f"Texture event bodies: {args.runtime_source.resolve()} SHA256={digest} (current host lifecycle/identity)", flush=True)
output /= label
output.mkdir(parents=True, exist_ok=True)
cpp = output / f"capture-routing-{label}.cpp"
exe = output / f"capture-routing-{label}.exe"
cpp.write_text(fixture, encoding="utf-8")
devcmd = Path("D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat")
command = (f'cl /nologo /std:c++20 /EHsc /W4 /O2 /I"{ROOT / "OptiScaler"}" '
           f'"{cpp}" "{HERE.parent / "GimiIdentity.cpp"}" /Fe"{exe}" '
           '/link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib')
batch = output / f"capture-routing-{label}.cmd"
batch.write_text(f'@echo off\ncall "{devcmd}" -arch=x64 -host_arch=x64 >nul\n'
                 f'if errorlevel 1 exit /b %errorlevel%\n{command}\nexit /b %errorlevel%\n',
                 encoding="utf-8")
subprocess.run(["cmd.exe", "/d", "/c", str(batch)], cwd=output, check=True)
result = subprocess.run([str(exe), *(["--texture-only"] if args.texture_only else [])], check=False)
raise SystemExit(result.returncode)
