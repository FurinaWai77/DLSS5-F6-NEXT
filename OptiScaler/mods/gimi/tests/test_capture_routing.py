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
                                         "gpu-write-contention", "gpu-write-target", "dispatch-uav-gap-slot", "texture-write-contention", "texture-raster-epoch",
                                         "apmi-source-contention", "apmi-source-revision", "input-thread", "input-replay"))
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
    "struct ApmiSourceWrites", "struct DispatchWriteSet", "bool RevokeDispatchTargets(",
    "struct DynamicBufferMap", "struct DispatchWrite\n", "bool UsesDynamicMap()", "bool Mapped() const noexcept\n", "bool CpuWitnessCurrent()",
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
    "static void ObserveWrite(", "void Written(", "static void ObserveViewWrite(", "void DispatchWrites(",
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
        "apmi-source-contention": ("static void ObserveWrite(", "if (owner->apmiSource.revision.Read())", "if (false)"),
        "apmi-source-revision": ("bool RevokeDispatchTargets(", "writes.First(packet.targets[slot].get())", "packet.targets[slot]"),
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
        "dispatch-uav-gap-slot": ("void DispatchWrites(", "static_cast<std::int16_t>(first + slot)", "static_cast<std::int16_t>(slot)"),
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
if args.runtime_source:
    fixture = "#define HISTORICAL_TEXTURE_BODIES\n" + fixture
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

if not args.texture_only:
    fixture = '#include <mods/gimi/GimiDx11Resources.h>\n' + fixture
    output_lifetime = "\n".join(extract(source, key) + end for key, end in (
        ("constexpr GUID OutputTextureTag", ";"), ("constexpr GUID OutputViewTag", ";"),
        ("struct OutputViewState", ";"), ("struct OutputView final", ";"), ("struct OutputFailure", ";"),
        ("std::shared_ptr<OutputViewState> FindOutputViewState(", ""),
        ("std::shared_ptr<OutputView> RetainOutputView(", ""),
    ))
    output_operand = extract(source, "std::shared_ptr<const OutputView> FindOutputOperand(")
    binding_equals = extract(source, "bool Same(Binding a, Binding b)")
    fixture = fixture.replace("int main(int argc, char** argv)", """
namespace output_lifetime
{
using namespace gimi;
struct OutputView;
""" + output_lifetime + "\n" + binding_equals + """
struct OutputOperands
{
    std::shared_ptr<Capture> capture = std::make_shared<Capture>();
    std::array<std::shared_ptr<OutputView>, 9> outputViews{};
    std::array<Dx11RetainedBinding, 1> aliases{};
""" + output_operand + r"""
};
void CheckLifetimes(Device& owner, Device& foreign)
{
    constexpr std::uint64_t generation = 41;
    OutputFailure failure;
    OutputOperands operands;
    operands.capture->generation = generation;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = 4;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    std::uint64_t previousView = 0;
    for (unsigned index = 0; index < 4100; ++index)
    {
        const bool depth = index % 2 != 0;
        desc.Format = depth ? DXGI_FORMAT_D32_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags = depth ? D3D11_BIND_DEPTH_STENCIL : D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11DepthStencilView> dsv;
        Check(SUCCEEDED(owner.device->CreateTexture2D(&desc, nullptr, &texture)), "create transient WARP texture");
        Check(SUCCEEDED(depth ? owner.device->CreateDepthStencilView(texture.Get(), nullptr, &dsv) :
            owner.device->CreateRenderTargetView(texture.Get(), nullptr, &rtv)), "create transient WARP output view");
        auto lease = RetainOutputView(owner.device.Get(), generation, rtv, dsv, failure);
        Check(bool(lease), "historical output churn must not exhaust current admissions");
        const auto binding = lease->state->binding;
        Check(binding.view > previousView && lease->state->descriptor.depth == depth, "fresh exact RTV/DSV identity");
        previousView = binding.view;
        std::weak_ptr<OutputView> owned = lease;
        std::weak_ptr<OutputViewState> viewTag = lease->state;
        std::weak_ptr<IdentityRecord> textureTag = FindGameTag<IdentityRecord>(texture.Get(), OutputTextureTag);
        if (!index)
        {
            Check(RetainOutputView(owner.device.Get(), generation, rtv, dsv, failure) == lease, "reuse active lease");
            Check(!RetainOutputView(foreign.device.Get(), generation, rtv, dsv, failure), "reject another device even on cache hit");
            lease.reset();
            Check(owned.expired() && !viewTag.expired(), "tag never keeps a COM lease alive");
            lease = RetainOutputView(owner.device.Get(), generation, rtv, dsv, failure);
            Check(lease && Same(binding, lease->state->binding), "same native view keeps its identity without an active lease");
            owned = lease;
            operands.outputViews[0] = lease;
            Check(operands.FindOutputOperand(binding) == lease, "resolve a current output");
            operands.aliases[0].output = OutputView::Describe(lease);
            operands.outputViews = {};
            Check(operands.FindOutputOperand(binding) == lease, "committed alias retains the exact previous output");
            operands.capture->generation = generation + 1;
            auto renewed = RetainOutputView(owner.device.Get(), generation + 1, rtv, dsv, failure);
            Check(renewed && renewed->state->binding.generation == generation + 1 &&
                renewed->state->binding.view != binding.view && renewed->state->binding.object != binding.object &&
                !FindOutputViewState(rtv.Get(), generation) && !operands.FindOutputOperand(binding), "reject prior capture generation");
            Check(operands.aliases[0].output.rtv == rtv.Get() && !owned.expired(), "recapture does not drop a real retained owner");
            operands.aliases = {};
            operands.capture->generation = generation;
            viewTag = renewed->state;
            textureTag = FindGameTag<IdentityRecord>(texture.Get(), OutputTextureTag);
        }
        Check(!viewTag.expired() && !textureTag.expired(), "native objects own their descriptor tags");
        lease.reset();
        Check(owned.expired(), "last explicit lease releases while the app still owns its view");
        dsv.Reset(); rtv.Reset(); texture.Reset();
        Check(viewTag.expired() && textureTag.expired(), "releasing native objects frees both tags without a COM cycle");
    }
}
}
int main(int argc, char** argv)
""").replace("Device main, auxiliary;", "Device main, auxiliary;\n        output_lifetime::CheckLifetimes(main, auxiliary);")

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
           f'"{cpp}" "{HERE.parent / "GimiIdentity.cpp"}" "{ROOT / "OptiScaler/runtime/HookCpuTiming.cpp"}" /Fe"{exe}" '
           '/link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib')
batch = output / f"capture-routing-{label}.cmd"
batch.write_text(f'@echo off\ncall "{devcmd}" -arch=x64 -host_arch=x64 >nul\n'
                 f'if errorlevel 1 exit /b %errorlevel%\n{command}\nexit /b %errorlevel%\n',
                 encoding="utf-8")
subprocess.run(["cmd.exe", "/d", "/c", str(batch)], cwd=output, check=True)
result = subprocess.run([str(exe), *(["--texture-only"] if args.texture_only else [])], check=False)
raise SystemExit(result.returncode)
