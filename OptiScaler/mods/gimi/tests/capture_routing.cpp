#include <mods/gimi/GimiCaptureRouting.h>
#include <mods/gimi/GimiResourceCoverageGap.h>
#include <mods/gimi/GimiPresentSource.h>
#include <mods/gimi/GimiCaptureDiagnostics.h>
#include <mods/gimi/GimiDrawCache.h>
#include <mods/gimi/GimiFormats.h>
#include <mods/gimi/GimiIdentity.h>
#include <mods/gimi/GimiIndexContent.h>
#include <mods/gimi/GimiSkinningContract.h>
#include <mods/gimi/GimiTextureEvents.h>
#include <mods/gimi/MiGame.h>
#include <mods/MiWorkLane.h>
#include <runtime/ModuleLifetime.h>
#include <runtime/HookCpuTiming.h>
#include <menu/input/input_system.h>
#include <d3d11_4.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace gimi::runtime;
using gimi::CpuImage;
using gimi::FormatElementBytes;
using gimi::FormatSurface;
using gimi::HashPolicy;
using gimi::HashTexture2D;
using gimi::IdentityRecord;
using gimi::IsObservedIndexUav;
using gimi::Knowledge;
using gimi::ResourceIdentity;
using gimi::SurfaceLayout;
using gimi::TextureHashLayout;
namespace gimi {
// FORMAT: std::uint32_t FormatElementBytes(
// FORMAT: static unsigned BlockBytes(
// FORMAT: bool FormatSurface(
}
unsigned checks = 0;
unsigned coverageWarnings = 0;
template<class... Args> void LOG_WARN(const char*, Args&&...) noexcept { ++coverageWarnings; }
template<class... Args> void LOG_INFO(const char*, Args&&...) noexcept {}
void Check(bool ok, const char* reason)
{
    ++checks;
    if (!ok) throw std::runtime_error(reason);
}
std::atomic_bool enabled{true}, presentNeeded{true}, mapCaptureLive{false}, streamCaptureLive{false}, dispatchCaptureLive{false};
std::atomic<std::uint64_t> contractRevision{1};
std::atomic<unsigned> constantMapCount{0};
CaptureRouting captureRouting;
std::array<TextureRouteMaps, CaptureRouting::Capacity> textureRouteMaps;
bool Enabled() noexcept { return enabled.load(); }
bool CaptureEnabled() noexcept { return Enabled(); }
bool NeedsPresent() noexcept { return presentNeeded.load(); }
Game fixtureGame = Game::Genshin;
Game CurrentGame() noexcept { return fixtureGame; }
namespace mi::textures { bool Enabled() noexcept { return false; } bool NeedsBoundary() noexcept { return false; } }
std::uint64_t Ids() noexcept { static std::uint64_t id = 1; return id++; }
constexpr std::size_t RegistryProbeLimit = 32;
constexpr std::size_t CpuBudget = 128u * 1024u * 1024u;
constexpr UINT ConstantByteLimit = 65536;
namespace zzmi
{
std::atomic_bool requested{false};
void Configure(std::nullptr_t) noexcept {}
void InputFrame(const OptiInput::KeyboardFrame&, bool) noexcept {}
}
// HEADER: struct CreationHookRequest
// HEADER: class CpuContentSubmission final
// HEADER: class RasterReturnScope final
// PRODUCTION: CaptureRoute DeviceEvent(
// PRODUCTION: CaptureRoute ContextEvent(
// PRODUCTION: std::size_t Bucket(
using gimi::IndexWindow;
constexpr std::size_t WindowCapacity = 512;
// PRODUCTION: struct WindowJob
// PRODUCTION: bool SameWindow(
// PRODUCTION: std::size_t WindowBucket(
// PRODUCTION: struct WindowEntry
// PRODUCTION: struct WindowSet

void CheckWindowCollision()
{
    WindowJob a{true, {}, DXGI_FORMAT_R16_UINT, 0, 46005, 23994};
    a.identity.object = 1;
    a.identity.contentGeneration = 1;
    auto b = a;
    b.first = 5694;
    b.count = 30;
    while (b.identity.object < 65536 && WindowBucket(a) != WindowBucket(b)) ++b.identity.object;
    Check(WindowBucket(a) == WindowBucket(b) && !SameWindow(a,b), "two distinct index windows collide");
    WindowSet set;
    IndexWindow first{}, second{};
    first.known = second.known = true;
    first.maximum = 123;
    second.maximum = 456;
    const auto find = [&](const WindowJob& key) {
        for (const auto& entry : set.entries) if (SameWindow(entry.key, key)) return entry.window.maximum;
        return 0u;
    };
    for (unsigned frame = 0; frame < 8; ++frame) {
        set.Store(a,first); set.Store(b,second);
        Check(find(a) == 123 && find(b) == 456, "same-set reads retain independent ranges across frames");
    }
    ++a.identity.contentGeneration;
    Check(find(a) == 0, "a write invalidates the previous generation");
}
// PRODUCTION: template<class T> std::uint64_t Pointer(
// PRODUCTION: struct alignas(16) ConstantBlock
// PRODUCTION: struct ConstantContent
// PRODUCTION: bool CopyConstantCpu(
// PRODUCTION: struct GameCaptureBudget
// PRODUCTION: struct GameCaptureCharge
template<class T> struct TestAddress
{
    T* pointer = nullptr;
    T* Get() const noexcept { return pointer; }
    T* operator->() const noexcept { return pointer; }
    explicit operator bool() const noexcept { return pointer != nullptr; }
};
// PRODUCTION: struct DynamicBufferMap
// PRODUCTION: struct ApmiSourceWrites
struct GameResource
{
    ApmiSourceWrites apmiSource;
    GameCaptureCharge charge;
    TestAddress<ID3D11Resource> resource;
    TestAddress<ID3D11Buffer> nativeBuffer;
    bool buffer = false;
    std::atomic_bool streamTextureValid{false};
    D3D11_BUFFER_DESC bufferDesc{};
    D3D11_TEXTURE2D_DESC textureDesc{};
    std::uint32_t streamTextureDataHash = 0;
    const char* initialContent = "not-texture";
    std::unique_ptr<ConstantContent> constant;
    IdentityRecord record;
    TextureEvents textureEvents;
    bool mapped = false, vertexReadOnly = false, gpuBuffer = false, capturedInput = false;
    bool gpuOrdered = false, soCursorKnown = false;
    std::uint64_t soGap = UINT64_MAX;
    struct { std::uint64_t session = 0; } meshWriter;
    // PRODUCTION: struct NativeStreamWrite
    NativeStreamWrite nativeStreamWrite;
    unsigned soRouteSlot = 0;
    // PRODUCTION: bool StreamProofCurrent()
    std::uint64_t gpuRevision = 1, soCursorUpper = 0, readGeneration = 0;
    std::uint64_t soSequenceBegin = 0, soWriteBegin = 0, soWriteEnd = 0;
    // PRODUCTION: void PublishStreamWrite(
    // PRODUCTION: struct DispatchWrite
    DispatchWrite dispatchWrite;
    FirstResourceCoverageGap firstCoverageGap;
#ifdef HISTORICAL_TEXTURE_BODIES
    std::atomic_bool unavailable{false};
#endif
    std::atomic_bool dispatchGapReported{false}, dispatchWriteMissed{false};
    // PRODUCTION: bool DispatchVertexBuffer()
    bool dynamicConstant = false, boundConstant = false;
    std::uint64_t readObject = 0;
    DynamicBufferMap dynamicMap;
    // PRODUCTION: bool CoverageUnknown()
    // PRODUCTION: bool UsesDynamicMap()
    // PRODUCTION: bool Mapped() const noexcept
    // PRODUCTION: bool CpuWitnessCurrent()
    // PRODUCTION: bool Unavailable()
    // PRODUCTION: bool HasDispatchWrite(
    // PRODUCTION: void PublishDispatchWrite(
};
// PRODUCTION: constexpr GUID ResourceTag
// PRODUCTION: constexpr GUID LayoutTag
// PRODUCTION: constexpr GUID ShaderTag
// PRODUCTION: template<class T> class GameTag
// PRODUCTION: template<class T> std::shared_ptr<T> FindGameTag(
// PRODUCTION: template<class T> bool AttachGameTag(
// PRODUCTION: std::shared_ptr<GameResource> FindGameResource(
// PRODUCTION: CaptureRoute ResourceEvent(
// PRODUCTION: bool PureConstantBuffer(
// PRODUCTION: void MissedResourceEvent(
// PRODUCTION: ResourceIdentity GameIdentity(
struct Shader { gimi::ShaderIdentity identity; gimi::Dx11StreamOutputContract stream; std::uint64_t computeOutputs = 0; };
// PRODUCTION: std::shared_ptr<const Shader> FindGameShader(
struct HookServices { bool (*internal)(ID3D11DeviceContext*) noexcept = nullptr; };
namespace gimi::runtime { struct Selection { bool enabled = true; unsigned model = 1; }; }
void RepairSelectionPaths(Selection&, Game) noexcept {}
struct LayoutElement
{
    std::string semantic;
    UINT semanticIndex = 0, slot = 0, offset = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};
// PRODUCTION: struct Layout
// PRODUCTION: std::shared_ptr<const Layout> FindGameLayout(
// PRODUCTION: void CaptureLayoutRegisters(
constexpr unsigned GimiVertexSlots = 8;
struct Capture
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11DeviceContext1> rangeContext;
    std::uint64_t generation = 0, creationAttempt = 0, creationPresentAttempt = 0, streamRevision = 1, invalidation = 1, vertexReadRevision = 1;
    std::uint64_t streamBindingGap = 0;
    unsigned routeSlot = 0;
    CaptureSource firstSource = CaptureSource::DeviceAdoption;
    LONG creationResult = NO_ERROR;
    bool creationPolicyPublished = false;
    bool coverage = false, creations = false, opaque = false, exhausted = false, streamCoverage = false;
    HookServices hooks;
    std::vector<unsigned> resizeRules;
    std::uint64_t resizeRevision = 0;
    std::array<std::shared_ptr<GameResource>, D3D11_SO_BUFFER_SLOT_COUNT> streamTargets{};
    std::array<ComPtr<ID3D11Buffer>, D3D11_SO_BUFFER_SLOT_COUNT> streamBuffers{};
    std::array<UINT, D3D11_SO_BUFFER_SLOT_COUNT> streamOffsets{};
    std::shared_ptr<GameCaptureBudget> gameBudget = std::make_shared<GameCaptureBudget>();
    void Stop(const char*) noexcept { exhausted = true; }
    void ReportStop() {}
};
// PRODUCTION: struct ConstantMap
// PRODUCTION: struct ConstantMaps
// PRODUCTION: ConstantMaps& ConstantMapStore(
// PRODUCTION: struct InputRoot
// PRODUCTION: InputRoot FindInputRoot(
struct Commands
{
    bool previous = false, pending = false;
    unsigned pressed = 0, accepted = 0, discarded = 0;
    bool CanInitialize() const { return !pending; }
    void Accept() { pending = false; ++accepted; }
    void Discard() { pending = false; ++discarded; }
    unsigned releasedHolds = 0;
    void ReleaseKeyHolds() noexcept { ++releasedHolds; }
    void PrimeKeyEdges(const std::array<bool, 256>& keys) { previous = keys[VK_F1]; }
    bool ApplyKeyCycles(const std::array<bool, 256>& keys, bool)
    { pressed += keys[VK_F1] && !previous; previous = keys[VK_F1]; return true; }
};
struct UserState { bool dirty = false; bool Dirty() const { return dirty; } bool PollDirty(Commands&) { return dirty; } };
struct InputPlan
{
    bool enabled = false;
    struct Config { struct Host { bool toggleInput = true, disableAllInput = false; } host; } config;
    std::vector<unsigned> KeyCycles() const { return enabled ? std::vector{1u} : std::vector<unsigned>{}; }
    const Config* Configuration() const { return &config; }
};
struct State;
struct SelectionLoad;
// PRODUCTION: struct InputInbox
struct Session
{
    State& root;
    explicit Session(State& state) : root(state) {}
    enum class PacketState { Empty, Fenced, Unsealed, Quarantine };
    struct Packet { PacketState state = PacketState::Empty; };
    std::array<Packet, 1> packets;
    std::shared_ptr<Capture> capture;
    std::unique_ptr<Commands> commands = std::make_unique<Commands>();
    UserState userState;
    std::uint64_t generation = Ids();
    std::uint64_t invocation = 0, observedContract = 0, drawResourceGap = 0, drawStreamGap = 0, drawTextureEpoch = 0;
    std::uint64_t drawApmiSourceEpoch = 0;
    struct { int epochs = 0; } snapshot;
    DWORD thread = GetCurrentThreadId();
    bool accepting = true, captureLossReported = false, quarantined = false;
    unsigned retireCalls = 0, saves = 0, preparations = 0, model = 0;
    void ServicePackets() { ++retireCalls; }
    bool HasPackets() const { return packets.front().state != PacketState::Empty; }
    std::unique_ptr<InputPlan> plan = std::make_unique<InputPlan>();
    bool dispatchShaders = false;
    bool localMeshPackage = false;
    struct InputPacket { OptiInput::KeyboardFrame frame; bool accepting = false; };
    std::array<InputPacket, 64> inputPackets{};
    std::uint32_t inputHead = 0, inputCount = 0;
    bool inputGap = false;
    std::uint64_t lastInputGeneration = 0;
    InputRoot inputOwner;
    std::weak_ptr<const NativePresentSource> inputSource;
    bool primeKeyEdges = true, rootInputDisabled = false, rootTogglePrevious = false, stateSaveBlocked = false;
    void ResetInputQueue() noexcept;
    void SetInputOwner(InputRoot, const NativePresentSourcePtr&) noexcept;
    void QueueInput(const OptiInput::KeyboardFrame&, InputRoot, bool) noexcept;
    void ConsumeInput() noexcept;
    void PublishUserState() {}
    bool saveSucceeds = true;
    bool SaveUserState(bool, std::uint64_t)
    { ++saves; if (!saveSucceeds) return false; userState.dirty = false; return true; }
    void PrepareDescriptors() { ++preparations; }
    void PrepareWindows() { ++preparations; }
    void PreparePipelines(std::unique_lock<std::mutex>&, const NativePresentSourcePtr&) { ++preparations; }
    void ReportAdmission() {} // logging is outside this routing/content fixture
    void Quarantine(const char*) { accepting = false; quarantined = true; }
    bool Current(ID3D11Device*, ID3D11DeviceContext*, int) const
    { return accepting && !captureRouting.Lost(); }
};
struct State
{
    PresentSources presentSources;
    std::mutex ownerMutex, requestMutex;
    InputInbox inputInbox;
    std::shared_ptr<Capture> capture;
    std::array<std::shared_ptr<Capture>, CaptureRouting::Capacity> candidates{};
    bool captureConfirmed = false;
    std::shared_ptr<Session> active;
    std::array<std::shared_ptr<Session>, 2> retired{};
    Selection selection;
    std::uint64_t loaded = 0, attempted = 0, revision = 1, nativePresentTicket = 0;
    RasterReturnReceipt observedRaster;
    mi::WorkLane prepareLane;
    std::shared_ptr<mi::WorkLane::Task<SelectionLoad>> preparing;
    std::uint64_t preparingRevision = 0;
    struct Observation
    {
        char message[768]{}, hostRoot[8]{};
        unsigned hostNativeSettings = 0, hostSourceSettings = 0, hostInactiveSettings = 0;
        unsigned pending = 0, quarantined = 0;
        std::uint64_t matched = 0, executed = 0, unknown = 0;
        unsigned inputRejected = 0, inputSnapshots = 0, inputConsumed = 0;
    } observation;
    unsigned parks = 0, loads = 0;
    void Message(const char* text) { std::snprintf(observation.message, sizeof(observation.message), "%s", text); }
};
// PRODUCTION: void ResetInputQueue(
// PRODUCTION: void SetInputOwner(
// PRODUCTION: void QueueInput(
// PRODUCTION: void ConsumeInput(
State& Store() { static auto* state = new State; return *state; }
// PRODUCTION: CaptureRoute RouteOf(
// PRODUCTION: void Park(
struct LoadReport { char message[768]{}; void Message(const char* text) { std::snprintf(message, sizeof(message), "%s", text); } };
struct PreparedSelection { bool plan = false; std::vector<unsigned> resizeRules; };
struct SelectionLoad { Selection selection; LoadReport report; PreparedSelection prepared; };
void (*duringPrepare)() = nullptr;
std::shared_ptr<NativePresentSource> revocableSource;
bool CaptureReady(const std::shared_ptr<Capture>& capture, LoadReport&) { return capture && !capture->opaque; }
PreparedSelection PrepareSelection(const Selection& selection, LoadReport& report)
{
    if (duringPrepare) duringPrepare();
    if (selection.model == 0) { report.Message("Invalid input"); return {}; }
    return {true, {selection.model}};
}
std::shared_ptr<Session> BuildSession(State& s, const Selection& selection, PreparedSelection&, LoadReport& report)
{
    ++s.loads;
    if (selection.model == 9) { report.Message("Invalid GPU resources"); return {}; }
    auto session = std::make_shared<Session>(s); session->capture = s.capture; session->model = selection.model; return session;
}
void PublishSessionState(State&, Session&, const LoadReport&) {}
void LostCoverage(State&) noexcept;
// PRODUCTION: void ApplySelection(
NativePresentSourcePtr OwnerToken(ID3D11Device* device,ID3D11DeviceContext* context) {
    auto token=std::make_shared<NativePresentSource>(); token->device=device;token->context=context;token->generation=Ids();return token;
}
// PRODUCTION: std::shared_ptr<Capture> Captured(
// PRODUCTION: HashPolicy TextureHashPolicy(
// PRODUCTION: bool AuthorizeTextures(
// PRODUCTION: void RefreshCaptureFlags(
// PRODUCTION: void LostCoverage(
// PRODUCTION: void ConsumeRasterReturn(
// PRODUCTION: void CreationCoverageLocked(
// PRODUCTION: void DeviceCreated(
// PRODUCTION: void CreationCoverage(
// PRODUCTION: CreationHookRequest ClaimCreationHooks(
// PRODUCTION: void CompleteCreationHooks(
// PRODUCTION: void TextureCreated(
// PRODUCTION: void LayoutCreated(
// PRODUCTION: void StreamOutputCoverage(
// PRODUCTION: void StreamOutputTargets(
// PRODUCTION: static void AdvanceStreamOutputs(
// PRODUCTION: void StreamOutputDrawn(
// PRODUCTION: void StreamOutputUnknownDraw(
// PRODUCTION: void StreamOutputCleared(
// PRODUCTION: static void InvalidateReadWrite(
// PRODUCTION: struct DispatchWriteSet
struct DispatchPacket
{
    UINT outputCount = D3D11_1_UAV_SLOT_COUNT;
    std::uint64_t originalWrites = 0;
    std::array<std::shared_ptr<GameResource>, D3D11_1_UAV_SLOT_COUNT> targets{};
};
// PRODUCTION: bool RevokeDispatchTargets(
// PRODUCTION: static void ReportTextureGap(
// PRODUCTION: static bool TextureEventOwner(
// PRODUCTION: static bool OwnsDynamicMap(
// PRODUCTION: static CaptureRoute AdoptDynamicConstantMap(
// PRODUCTION: std::uint64_t VertexMapStarting(
// PRODUCTION: void VertexMapFailed(
// PRODUCTION: void VertexUnmapped(
// PRODUCTION: static void ObserveWrite(
// PRODUCTION: void Written(
#ifndef HISTORICAL_TEXTURE_BODIES
// PRODUCTION: static void ObserveViewWrite(
// PRODUCTION: void DispatchWrites(
#endif
// PRODUCTION: static bool ConstantUnconditional(
// PRODUCTION: CpuContentSubmission CpuContentSubmission::Update(
// PRODUCTION: CpuContentSubmission CpuContentSubmission::Copy(
// PRODUCTION: void ConstantMapped(
// PRODUCTION: static void UnmapWithoutCpuWitness(
// PRODUCTION: CpuContentSubmission CpuContentSubmission::Unmap(
// PRODUCTION: void CpuContentSubmission::Returned(
// PRODUCTION: void OpaqueBoundary(
// PRODUCTION: bool RasterReturnScope::Arm(
// PRODUCTION: RasterReturnScope::~RasterReturnScope(
// PRODUCTION: void RasterReturnScope::Returned(
// PRODUCTION: void RasterReturnScope::Complete(
// PRODUCTION: void InputFrame(
void Present(ID3D11Device*, ID3D11DeviceContext*, UINT, UINT, const NativePresentSourcePtr&, HWND = nullptr) noexcept;
// PRODUCTION: void Present(

struct Device
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context, deferred;
    Device()
    {
        Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
              D3D11_SDK_VERSION, &device, nullptr, &context)), "create WARP owner");
        Check(SUCCEEDED(device->CreateDeferredContext(0, &deferred)), "create same-device deferred context");
    }
};
void Fresh(Device& device)
{
    auto& s = Store(); s.active.reset(); s.retired = {}; s.capture.reset(); s.candidates = {}; s.captureConfirmed = false; captureRouting.Clear();
    s.loaded = s.attempted = 0; ++s.revision; contractRevision = s.revision;
    s.parks = s.loads = 0; s.nativePresentTicket = 0; s.observedRaster.Clear();
    s.selection = {}; s.preparing.reset(); enabled = presentNeeded = true; s.observation = {};
    DeviceCreated(device.device.Get(), device.context.Get(), {}, true, CaptureSource::DeviceCreation,{});
    CreationCoverage(device.device.Get(), true);
    DeviceCreated(device.device.Get(), device.context.Get(), {}, true, CaptureSource::PresentOwner,OwnerToken(device.device.Get(), device.context.Get()));
    Check(s.capture && captureRouting.Read().generation == s.capture->generation && !captureRouting.Lost(), "fresh generation");
}
void WaitForPreparation(State& state)
{
    const auto deadline = GetTickCount64() + 5000;
    Check(bool(state.preparing), "a source Present must dispatch a background request");
    while (!state.preparing->Ready())
    {
        Check(GetTickCount64() < deadline, "background preparation deadline");
        Sleep(1);
    }
}
void ApplyInitial(Device& device)
{
    auto& s = Store();
    const auto source = OwnerToken(device.device.Get(), device.context.Get());
    Present(device.device.Get(), device.context.Get(), 16, 16, source);
    WaitForPreparation(s);
    Present(device.device.Get(), device.context.Get(), 16, 16, source);
    Check(s.active && s.loaded == s.revision, "initial plan applied on its Present");
}
std::shared_ptr<GameResource> TestBuffer(Device& device, const D3D11_BUFFER_DESC& desc, std::uint64_t generation)
{
    struct FixtureLease
    {
        std::shared_ptr<GameResource> metadata = std::make_shared<GameResource>();
        ComPtr<ID3D11Buffer> buffer;
    };
    auto fixture = std::make_shared<FixtureLease>();
    auto game = fixture->metadata;
    game->charge.budget = Store().capture->gameBudget;
    game->bufferDesc = desc;
    Check(SUCCEEDED(device.device->CreateBuffer(&desc, nullptr, &fixture->buffer)), "create real test buffer");
    game->resource.pointer = game->nativeBuffer.pointer = fixture->buffer.Get();
    game->buffer = game->vertexReadOnly = game->capturedInput = true;
    game->readGeneration = generation;
    game->readObject = Ids();
    Check(game->record.CreateBufferDescriptor(game->readObject, generation, desc), "initialize the real buffer identity");
    Check(AttachGameTag(fixture->buffer.Get(), ResourceTag, game), "publish resource generation");
    return {fixture, game.get()};
}
std::shared_ptr<GameResource> Resource(Device& device, const std::shared_ptr<Capture>& capture = Store().capture,
                                      D3D11_USAGE usage = D3D11_USAGE_DEFAULT)
{
    auto game = TestBuffer(device, {16, usage, D3D11_BIND_CONSTANT_BUFFER,
                           usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE : 0u, 0, 0}, capture->generation);
    game->constant = std::make_unique<ConstantContent>();
    game->constant->bytes.resize(1); game->constant->staging.resize(1);
    return game;
}
template<class F> void Busy(F&& call)
{
    // Real contention on another thread; never try_lock a mutex held by self.
    std::lock_guard lock(Store().ownerMutex);
    std::thread thread(std::forward<F>(call)); thread.join();
}
template<class F> void BusyOnOwner(F&& call)
{
    std::binary_semaphore held{0}, done{0};
    std::thread holder([&] { std::lock_guard lock(Store().ownerMutex); held.release(); done.acquire(); });
    held.acquire();
    try { call(); }
    catch (...) { done.release(); holder.join(); throw; }
    done.release(); holder.join();
}
constexpr UINT TextureWidth = 4;
constexpr UINT TextureRowBytes = TextureWidth * sizeof(std::uint32_t);
constexpr std::uint32_t InitialPixel = 0xFF121242u, UpdatedPixel = 0xFFF08241u;
struct TextureProbe
{
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    std::shared_ptr<GameResource> owner;
};
auto TexturePixels(std::uint32_t color)
{
    std::array<std::uint32_t, TextureWidth * TextureWidth> pixels;
    pixels.fill(color);
    return pixels;
}
TextureProbe TestTexture(Device& owner, D3D11_USAGE usage = D3D11_USAGE_DEFAULT)
{
    TextureProbe probe;
    const D3D11_TEXTURE2D_DESC desc{TextureWidth, TextureWidth, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, {1, 0},
        usage, D3D11_BIND_SHADER_RESOURCE, usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE : 0u, 0};
    const auto pixels = TexturePixels(InitialPixel);
    const D3D11_SUBRESOURCE_DATA initial{pixels.data(), TextureRowBytes, 0};
    Check(SUCCEEDED(owner.device->CreateTexture2D(&desc, &initial, &probe.texture)), "create real WARP SRV texture");
    TextureCreated(owner.device.Get(), probe.texture.Get(), &desc, &initial);
    probe.owner = FindGameResource(probe.texture.Get(), Store().capture->generation);
    Check(bool(probe.owner) && !probe.owner->Unavailable(), "creation publishes a usable texture lease");
    Check(SUCCEEDED(owner.device->CreateShaderResourceView(probe.texture.Get(), nullptr, &probe.view)), "create real WARP texture view");
    return probe;
}
void CheckTextureBytes(Device& owner, const TextureProbe& probe, std::uint32_t color)
{
    D3D11_TEXTURE2D_DESC desc{};
    probe.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Check(SUCCEEDED(owner.device->CreateTexture2D(&desc, nullptr, &staging)), "create real staging texture");
    owner.context->CopyResource(staging.Get(), probe.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(SUCCEEDED(owner.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read back real WARP texture");
    const auto expected = TexturePixels(color);
    bool matches = true;
    for (UINT row = 0; row < TextureWidth; ++row)
        matches &= std::memcmp(static_cast<const std::byte*>(mapped.pData) + row * mapped.RowPitch,
            expected.data() + row * TextureWidth, TextureRowBytes) == 0;
    owner.context->Unmap(staging.Get(), 0);
    Check(matches, "WARP reads the actual expected texels");
}
void CheckUnchangedTexture(const TextureProbe& probe, const ResourceIdentity& before)
{
    const auto after = GameIdentity(*probe.owner);
    Check(!probe.owner->Unavailable() && after.knowledge == Knowledge::Known && after.object == before.object &&
        after.deviceGeneration == before.deviceGeneration && after.contentGeneration == before.contentGeneration &&
        after.contentKnown == before.contentKnown && after.hashKnown == before.hashKnown && after.upstreamHash == before.upstreamHash &&
        after.creationHash == before.creationHash, "read or failed Map leaves the exact texture epoch and original identity unchanged");
}
void ArmRaster(Device& owner, RasterReturnScope& receipt)
{
    auto& state = Store();
    auto& active = *state.active;
    std::lock_guard lock(state.ownerMutex);
    active.invocation = Ids();
    active.observedContract = state.loaded;
    active.drawResourceGap = captureRouting.ResourceGapEpoch(active.capture->routeSlot);
    active.drawStreamGap = captureRouting.StreamGapEpoch(active.capture->routeSlot);
    active.drawTextureEpoch = active.capture->gameBudget->textureEpoch.Read();
    active.drawApmiSourceEpoch = active.capture->gameBudget->apmiSourceEpoch.Read();
    active.commands->pending = true;
    Check(receipt.Arm(owner.context.Get(), active.invocation), "arm the original raster receipt");
}
void CoveredTextureWrite(Device& owner, bool contended)
{
    const auto probe = TestTexture(owner), unrelated = TestTexture(owner);
    auto* context = owner.context.Get();
    const auto before = GameIdentity(*probe.owner), unrelatedIdentity = GameIdentity(*unrelated.owner);
    Check(before.contentKnown && before.hashKnown && before.creationHashKnown && before.stableTextureCreationHash,
          "creation captures authentic texels and their legacy match hash");
    auto* view = probe.view.Get();
    context->PSSetShaderResources(4, 1, &view);
    const auto pixels = TexturePixels(UpdatedPixel);
    const auto update = [&] {
        Written(context, probe.texture.Get());
        context->UpdateSubresource(probe.texture.Get(), 0, nullptr, pixels.data(), TextureRowBytes, 0);
    };
    if (contended) BusyOnOwner(update); else update();
    ComPtr<ID3D11ShaderResourceView> bound;
    context->PSGetShaderResources(4, 1, &bound);
    context->ClearState();
    Check(bound.Get() == view, "the real ps-t4 binding survives an ordered upload");
    CheckTextureBytes(owner, probe, UpdatedPixel);
    CheckUnchangedTexture(unrelated, unrelatedIdentity);
    const auto after = GameIdentity(*probe.owner);
    Check(!captureRouting.Lost() && !probe.owner->Unavailable() && !probe.owner->CoverageUnknown(),
          "an observed immediate-owner upload is not a coverage gap even with ownerMutex held");
    Check(after.knowledge == Knowledge::Known && after.object == before.object &&
        after.contentGeneration == before.contentGeneration + 1 && !after.contentKnown &&
        !probe.owner->streamTextureValid.load(), "the new texture version cannot certify the pre-upload bytes or stream");
    Check(after.creationHashKnown && after.hashKnown && after.stableTextureCreationHash &&
        after.creationHash == before.creationHash && after.upstreamHash == before.upstreamHash,
        "track_texture_updates=0 retains only the legitimate creation hash");
}
void FailedTextureMap(Device& owner, bool contended, bool foreignThread = false)
{
    const auto probe = TestTexture(owner);
    const auto before = GameIdentity(*probe.owner);
    auto* context = owner.context.Get();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    HRESULT result = S_OK;
    bool pending = false;
    const auto attempt = [&] {
        const auto ticket = VertexMapStarting(context, probe.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD);
        pending = ticket == Store().capture->generation && probe.owner->Mapped() && probe.owner->Unavailable();
        result = context->Map(probe.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (FAILED(result)) VertexMapFailed(context, probe.texture.Get(), 0, ticket);
        else
        {
            ConstantMapped(context, probe.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped, result, ticket, false);
            context->Unmap(probe.texture.Get(), 0);
            VertexUnmapped(context, probe.texture.Get(), 0);
        }
    };
    if (foreignThread) Busy(attempt); else if (contended) BusyOnOwner(attempt); else attempt();
    Check(FAILED(result), "WARP rejects WRITE_DISCARD on a DEFAULT texture");
    CheckTextureBytes(owner, probe, InitialPixel);
    Check(pending && !captureRouting.Lost() && !probe.owner->CoverageUnknown(), "failed Map closes its latch without losing coverage");
    CheckUnchangedTexture(probe, before);
    Check(probe.owner->streamTextureValid.load() && AuthorizeTextures(context), "failed Map does not revoke streaming after its return");
}
void CoveredTextureRead(Device& owner)
{
    const auto probe = TestTexture(owner);
    const auto before = GameIdentity(*probe.owner);
    auto* context = owner.context.Get();
    D3D11_FEATURE_DATA_D3D11_OPTIONS2 options{};
    const bool defaultMap = SUCCEEDED(owner.device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS2, &options, sizeof(options))) &&
        options.MapOnDefaultTextures;
    bool realMap = false;
    BusyOnOwner([&] {
        const auto ticket = VertexMapStarting(context, probe.texture.Get(), 0, D3D11_MAP_READ);
        Check(ticket && probe.owner->Mapped() && probe.owner->Unavailable() && !AuthorizeTextures(context) &&
            GameIdentity(*probe.owner).knowledge == Knowledge::Unknown, "pending READ excludes texture use");
        realMap = defaultMap && SUCCEEDED(context->Map(probe.texture.Get(), 0, D3D11_MAP_READ, 0, nullptr));
        ConstantMapped(context, probe.texture.Get(), 0, D3D11_MAP_READ, 0, nullptr, S_OK, ticket, false);
        Check(probe.owner->Mapped() && probe.owner->Unavailable() && !AuthorizeTextures(context), "successful READ receipt stays mapped");
        auto receipt = CpuContentSubmission::Unmap(context, probe.texture.Get(), 0, true);
        Check(!receipt && probe.owner->Mapped(), "pre-Unmap cannot release the driver's mapped interval");
        if (realMap) context->Unmap(probe.texture.Get(), 0);
        VertexUnmapped(context, probe.texture.Get(), 0);
        receipt.Returned();
    });
    CheckTextureBytes(owner, probe, InitialPixel);
    CheckUnchangedTexture(probe, before);
    Check(probe.owner->streamTextureValid.load() && AuthorizeTextures(context), "read-only Unmap restores streaming without a new hash");
    std::printf("READ source: %s\n", realMap ? "real WARP default Map" : "synthetic successful receipt; real WARP staging readback");
}
void CoveredTextureMapWrite(Device& owner)
{
    const auto probe = TestTexture(owner, D3D11_USAGE_DYNAMIC);
    auto* context = owner.context.Get();
    const auto before = probe.owner->textureEvents.Read().Revision();
    bool pending = false, active = false, preReturn = false;
    BusyOnOwner([&] {
        const auto ticket = VertexMapStarting(context, probe.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD);
        pending = ticket && probe.owner->Mapped() && probe.owner->Unavailable();
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto result = context->Map(probe.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (FAILED(result)) VertexMapFailed(context, probe.texture.Get(), 0, ticket);
        Check(SUCCEEDED(result), "WARP returns real writable texture storage");
        ConstantMapped(context, probe.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped, result, ticket, false);
        active = probe.owner->Mapped() && probe.owner->Unavailable();
        const auto pixels = TexturePixels(UpdatedPixel);
        for (UINT row = 0; row < TextureWidth; ++row)
            std::memcpy(static_cast<std::byte*>(mapped.pData) + row * mapped.RowPitch,
                pixels.data() + row * TextureWidth, TextureRowBytes);
        auto receipt = CpuContentSubmission::Unmap(context, probe.texture.Get(), 0, true);
        preReturn = !receipt && probe.owner->Mapped();
        context->Unmap(probe.texture.Get(), 0);
        VertexUnmapped(context, probe.texture.Get(), 0);
        receipt.Returned();
    });
    CheckTextureBytes(owner, probe, UpdatedPixel);
    Check(pending && active && preReturn && !probe.owner->Unavailable() && !captureRouting.Lost(),
          "covered WRITE Map is withheld until real Unmap without permanently poisoning the texture");
    Check(probe.owner->textureEvents.Read().Revision() == before + 1 && !GameIdentity(*probe.owner).contentKnown,
          "real WRITE Map advances exactly one revision and cannot invent a CPU witness");
}
void TextureOwnerAndGeneration(Device& owner)
{
    auto* context = owner.context.Get();
    const auto old = TestTexture(owner);
    const auto stale = Store().capture->generation;
    Fresh(owner);
    ApplyInitial(owner);
    const auto current = TestTexture(owner);
    const auto before = GameIdentity(*current.owner);
    const auto route = RouteOf(*Store().capture);
    const auto gap = captureRouting.ResourceGapEpoch(route.slot);
    BusyOnOwner([&] {
        Written(context, old.texture.Get());
        VertexMapFailed(context, current.texture.Get(), 0, stale);
    });
    Check(!FindGameResource(old.texture.Get(), route.generation) && !captureRouting.Lost(route) &&
        captureRouting.ResourceGapEpoch(route.slot) == gap, "stale generation cannot claim a new capture's texture or event");
    CheckUnchangedTexture(current, before);
    Busy([&] { Written(context, current.texture.Get()); });
    Check(captureRouting.FirstLoss(route) == CaptureLoss::WriteOwnership, "wrong immediate thread is not a local known texture event");
    Fresh(owner);
    ApplyInitial(owner);
    const auto foreignContext = TestTexture(owner);
    BusyOnOwner([&] { Written(owner.deferred.Get(), foreignContext.texture.Get()); });
    Check(captureRouting.FirstLoss(captureRouting.Read()) == CaptureLoss::WriteOwnership, "deferred context cannot certify a texture event");
}
void GenuineTextureGap(Device& owner)
{
    const auto probe = TestTexture(owner);
    const auto route = RouteOf(*Store().capture);
    MissedResourceEvent(route, *probe.owner, owner.context.Get(), CaptureLoss::MapContention, CaptureLoss::MapOwnership);
    Check(probe.owner->Unavailable() && probe.owner->CoverageUnknown() && GameIdentity(*probe.owner).knowledge == Knowledge::Unknown,
          "an actual loss of per-texture coverage remains fail-closed");
    OpaqueBoundary(owner.deferred.Get(), CaptureLoss::FinishCommandList);
    Check(captureRouting.FirstLoss(route) == CaptureLoss::FinishCommandList, "unknown deferred replay still invalidates the capture");
}
void UnpairedTextureSuccess(Device& owner)
{
    const auto probe = TestTexture(owner);
    auto* context = owner.context.Get();
    const auto route = RouteOf(*Store().capture);
    ConstantMapped(context, probe.texture.Get(), 0, D3D11_MAP_READ, 0, nullptr, S_OK, route.generation, false);
    Check(captureRouting.FirstLoss(route) == CaptureLoss::MapOwnership && probe.owner->CoverageUnknown() && !AuthorizeTextures(context),
          "an unpaired Map success cannot certify a texture or a streaming route");
}
void TextureRasterEpoch(Device& owner)
{
    const auto probe = TestTexture(owner);
    auto* context = owner.context.Get();
    RasterReturnScope receipt(context);
    ArmRaster(owner, receipt);
    const auto pixels = TexturePixels(UpdatedPixel);
    BusyOnOwner([&] {
        Written(context, probe.texture.Get());
        context->UpdateSubresource(probe.texture.Get(), 0, nullptr, pixels.data(), TextureRowBytes, 0);
        receipt.Returned();
    });
    {
        std::lock_guard lock(Store().ownerMutex);
        ConsumeRasterReturn(Store());
    }
    const auto& active = *Store().active;
    Check(!captureRouting.Lost() && !probe.owner->CoverageUnknown() && !active.commands->pending && !active.commands->accepted &&
          active.commands->discarded == 1, "a known texture write rejects a stale raster receipt without losing the capture");
}
bool TextureEventTracking(Device& owner)
{
    fixtureGame = Game::StarRail;
    unsigned failed = 0;
    const auto run = [&](const char* name, auto&& test) {
        try
        {
            Fresh(owner);
            ApplyInitial(owner);
            test();
            std::printf("PASS texture: %s\n", name);
        }
        catch (const std::exception& error)
        {
            ++failed;
            std::fprintf(stderr, "FAIL texture: %s: %s\n", name, error.what());
        }
    };
    run("covered ps-t4 Write", [&] { CoveredTextureWrite(owner, false); });
    run("contended immediate-owner ps-t4 Write", [&] { CoveredTextureWrite(owner, true); });
    run("real failed Map", [&] { FailedTextureMap(owner, false); });
    run("real failed Map with ownerMutex held", [&] { FailedTextureMap(owner, true); });
    run("real failed Map from non-owner thread is non-mutating", [&] { FailedTextureMap(owner, true, true); });
    run("covered READ success receipt and WARP readback", [&] { CoveredTextureRead(owner); });
    run("contended writable WARP Map through real Unmap", [&] { CoveredTextureMapWrite(owner); });
    run("wrong thread, context and stale generation", [&] { TextureOwnerAndGeneration(owner); });
    run("genuine resource gap and opaque replay", [&] { GenuineTextureGap(owner); });
    run("unpaired Map success is a genuine gap", [&] { UnpairedTextureSuccess(owner); });
    run("covered Write invalidates a prepared raster receipt", [&] { TextureRasterEpoch(owner); });
    fixtureGame = Game::Genshin;
    return failed == 0;
}
void RasterReturnContention(Device& main)
{
    RasterReturnReceipt slot;
    const auto old = slot.Arm(1);
    slot.Clear();
    const auto current = slot.Arm(1);
    slot.Publish(old, true);
    Check(old && current && !slot.Take().ticket, "late draw return cannot complete a new session's first invocation");
    slot.Publish(current, true);
    Check(slot.Take().returned, "only the current scope closes the reused invocation");
    Fresh(main); ApplyInitial(main);
    auto& s = Store(); auto& active = *s.active;
    auto* context = main.context.Get();
    const auto source = OwnerToken(main.device.Get(), context);
    const auto present = [&] { Present(main.device.Get(), context, 16, 16, source); };
    const auto arm = [&](RasterReturnScope& receipt) { ArmRaster(main, receipt); };
    RasterReturnScope completed(context);
    arm(completed);
    present();
    Check(active.commands->pending && active.commands->accepted == 0, "unreturned draw cannot commit");
    BusyOnOwner([&] { completed.Returned(); });
    Check(!captureRouting.Lost() && active.commands->pending, "contended return must preserve coverage and defer commit");
    std::thread foreign(present); foreign.join();
    Check(active.commands->pending, "foreign Present cannot consume the completion");
    present(); present();
    Check(!s.observedRaster && active.commands->accepted == 1 && s.observation.executed == 1,
          "serial Present applies the contended return once");

    auto cancelled = std::make_unique<RasterReturnScope>(context);
    arm(*cancelled);
    BusyOnOwner([&] { cancelled.reset(); });
    present();
    Check(!captureRouting.Lost() && !s.observedRaster && active.commands->accepted == 1 && active.commands->discarded == 1,
          "contended cancellation discards only its own journal");

    RasterReturnScope stale(context);
    arm(stale);
    BusyOnOwner([&] { stale.Returned(); });
    contractRevision.store(s.loaded + 1);
    present();
    Check(active.commands->accepted == 1 && active.commands->discarded == 2, "changed contract rejects a delayed return");

    RasterReturnScope revoked(context);
    arm(revoked);
    BusyOnOwner([&] { revoked.Returned(); });
    OpaqueBoundary(context, CaptureLoss::ExecuteCommandList);
    present();
    Check(captureRouting.Lost() && !active.accepting && !s.observedRaster && active.commands->discarded == 3,
          "actual capture loss still quarantines and discards the pending journal");
}
void StreamBindingContention(Device& main)
{
    Fresh(main); auto& s = Store(); auto& capture = *s.capture;
    auto* context = main.context.Get(); const auto route = RouteOf(capture);
    auto ordinary = Resource(main);
    const auto resourceEpoch = captureRouting.ResourceGapEpoch(route.slot);
    StreamOutputCoverage(main.device.Get(), context, true);
    auto producer = TestBuffer(main, {256, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_VERTEX_BUFFER, 0, 0, 0},
                               capture.generation);
    producer->gpuBuffer = true; producer->capturedInput = producer->vertexReadOnly = false;
    producer->soRouteSlot = capture.routeSlot; producer->readGeneration = capture.generation;
    auto* buffer = producer->nativeBuffer.Get();
    const auto bind = [&](UINT count, ID3D11Buffer* const* targets, const UINT* offsets) {
        context->SOSetTargets(count, targets, offsets);
        StreamOutputTargets(context, count, targets, offsets);
    };
    const auto actualBinding = [&] {
        ComPtr<ID3D11Buffer> actual;
        context->SOGetTargets(1, &actual);
        return actual;
    };
    constexpr UINT start = 0, append = UINT(-1);
    bind(1, &buffer, &start);
    Check(capture.streamTargets[0] == producer && producer->soCursorKnown && streamCaptureLive, "offset bind is recorded");

    constexpr char gsSource[] = "struct V { float4 p : SV_Position; };"
        "[maxvertexcount(1)] void main(point V input[1], inout PointStream<V> output) { output.Append(input[0]); }";
    ComPtr<ID3DBlob> code, errors;
    Check(SUCCEEDED(D3DCompile(gsSource, sizeof(gsSource), nullptr, nullptr, nullptr, "main", "gs_5_0", 0, 0,
                              &code, &errors)), "compile SO geometry shader");
    D3D11_SO_DECLARATION_ENTRY entry{0, "SV_Position", 0, 0, 4, 0};
    constexpr UINT stride = 16;
    ComPtr<ID3D11GeometryShader> gs;
    Check(SUCCEEDED(main.device->CreateGeometryShaderWithStreamOutput(code->GetBufferPointer(), code->GetBufferSize(),
              &entry, 1, &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &gs)), "create SO geometry shader");
    auto shader = std::make_shared<Shader>();
    shader->identity.generation = capture.generation;
    shader->stream.qualified = true; shader->stream.maxVertices = shader->stream.instances = 1;
    shader->stream.strides[0] = stride;
    Check(AttachGameTag<const Shader>(gs.Get(), ShaderTag, std::move(shader)), "attach real geometry shader metadata");
    context->GSSetShader(gs.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    StreamOutputDrawn(context, 3, 1, "Draw");
    Check(GameIdentity(*producer).gpuOrdered && producer->soCursorUpper == 48, "bounded draw receipt uses actual SO geometry and offset");
    const auto writtenRevision = producer->gpuRevision;
    context->GSSetShader(nullptr, nullptr, 0);
    StreamOutputDrawn(context, 3, 1, "Draw");
    Check(producer->gpuRevision == writtenRevision && producer->soCursorUpper == 48 && GameIdentity(*producer).gpuOrdered,
          "bound SO target without a GS preserves the last writer and its range");
    context->GSSetShader(gs.Get(), nullptr, 0);
    bind(0, nullptr, nullptr);
    Check(!streamCaptureLive && GameIdentity(*producer).gpuOrdered, "observed unbind preserves earlier write receipt");

    // The render owner itself loses this observation to a CPU-only lock
    // holder, including before a render session has been constructed.
    const auto beforeMiss = captureRouting.StreamGapEpoch(route.slot);
    BusyOnOwner([&] { bind(1, &buffer, &append); });
    Check(captureRouting.FirstLoss(route) == CaptureLoss::None && actualBinding().Get() == producer->nativeBuffer.Get() && !streamCaptureLive,
          "missed bind leaves real nonempty SO and does not invent a tracked binding or quarantine");
    Check(captureRouting.StreamGapEpoch(route.slot) == beforeMiss + 1 && !GameIdentity(*producer).gpuOrdered,
          "gap invalidates prepared work and even producer receipts from previously unbound buffers");
    BusyOnOwner([&] { bind(0, nullptr, nullptr); });
    Check(!actualBinding() && !captureRouting.Lost() && !GameIdentity(*producer).gpuOrdered && !ordinary->Unavailable() &&
          captureRouting.ResourceGapEpoch(route.slot) == resourceEpoch, "missed unbind permits only real-empty raster, not old producer reads");

    ApplyInitial(main);
    Check(s.active && s.active->accepting, "nonterminal SO gap leaves session eligible");
    bind(1, &buffer, &append);
    StreamOutputDrawn(context, 3, 1, "Draw");
    Check(capture.streamTargets[0] == producer && !producer->soCursorKnown && !GameIdentity(*producer).gpuOrdered,
          "authentic append does not restore lost cursor or producer proof");
    bind(1, &buffer, &start);
    Check(producer->soCursorKnown && !GameIdentity(*producer).gpuOrdered, "explicit offset restores only cursor");
    StreamOutputDrawn(context, 2, 1, "Draw");
    Check(GameIdentity(*producer).gpuOrdered && producer->soCursorUpper == 32, "new bounded write restores producer proof");
    BusyOnOwner([&] { StreamOutputUnknownDraw(context, "DrawAuto"); });
    StreamOutputDrawn(context, 1, 1, "Draw");
    Check(!captureRouting.Lost() && !GameIdentity(*producer).gpuOrdered && producer->soCursorUpper == 32,
          "lost draw receipt cannot advance old binding after the gap");
    BusyOnOwner([&] { context->ClearState(); StreamOutputCleared(context); });
    Check(!captureRouting.Lost() && !actualBinding() && !GameIdentity(*producer).gpuOrdered,
          "contended ClearState neither revives old producer nor quarantines");

    bind(1, &buffer, &start);
    context->GSSetShader(gs.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    StreamOutputDrawn(context, 2, 1, "Draw");
    bind(0, nullptr, nullptr);
    Check(GameIdentity(*producer).gpuOrdered, "SO producer has a fresh proof before the resource write gap");
    const auto beforeWrite = captureRouting.ResourceGapEpoch(route.slot);
    const auto streamEpoch = captureRouting.StreamGapEpoch(route.slot);
    std::array<unsigned char, 256> written{}; written.fill(0x73);
    BusyOnOwner([&] {
        Written(context, producer->resource.Get());
        context->UpdateSubresource(buffer, 0, nullptr, written.data(), 0, 0);
    });
    Check(!captureRouting.Lost() && s.active->accepting && producer->CoverageUnknown() && !ordinary->Unavailable() &&
          captureRouting.ResourceGapEpoch(route.slot) == beforeWrite + 1 && captureRouting.StreamGapEpoch(route.slot) == streamEpoch,
          "an exact GPU write gap revokes only its destination and invalidates in-progress raster");
    Check(!GameIdentity(*producer).gpuOrdered, "the old SO receipt cannot resolve as a GPU read after a keyed write gap");
    const auto beforeRebind = producer->gpuRevision;
    bind(1, &buffer, &start);
    StreamOutputDrawn(context, 1, 1, "Draw");
    Check(capture.streamTargets[0] == producer && actualBinding().Get() == producer->nativeBuffer.Get() &&
          producer->gpuRevision == beforeRebind && !GameIdentity(*producer).gpuOrdered,
          "a poisoned target remains visible as bound but cannot publish a new SO receipt");
    bind(0, nullptr, nullptr);
    ComPtr<ID3D11Buffer> readback;
    const D3D11_BUFFER_DESC readDesc{UINT(written.size()), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    Check(SUCCEEDED(main.device->CreateBuffer(&readDesc, nullptr, &readback)), "create SO write readback");
    context->CopyResource(readback.Get(), buffer);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map SO write readback");
    const bool exact = std::memcmp(mapped.pData, written.data(), written.size()) == 0;
    context->Unmap(readback.Get(), 0);
    Check(exact, "missed MI write tracking does not suppress the actual GPU write");

    const auto dispatch = TestBuffer(main, {256, D3D11_USAGE_DEFAULT,
        D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE, 0, 0, 0}, route.generation);
    dispatch->gpuBuffer = true;
    dispatch->vertexReadOnly = dispatch->capturedInput = false;
    dispatch->PublishDispatchWrite(1, 1, 256, 16, true, {11, 12});
    const auto current = [&] { return dispatch->HasDispatchWrite(1, 1); };
    Check(current(), "the prior compute output was qualified before the write gap");
    const auto beforeUnrelatedGap = captureRouting.ResourceGapEpoch(route.slot);
    BusyOnOwner([&] { Written(context, ordinary->resource.Get()); });
    Check(captureRouting.ResourceGapEpoch(route.slot) == beforeUnrelatedGap + 1 && current(),
          "an unrelated write gap cannot revoke a completed compute output");
    const auto beforeDispatchGap = captureRouting.ResourceGapEpoch(route.slot);
    BusyOnOwner([&] {
        Written(context, dispatch->resource.Get());
        context->UpdateSubresource(dispatch->nativeBuffer.Get(), 0, nullptr, written.data(), 0, 0);
    });
    Check(!dispatch->Unavailable() && dispatch->dispatchGapReported.load() && !GameIdentity(*dispatch).gpuOrdered &&
        captureRouting.ResourceGapEpoch(route.slot) == beforeDispatchGap + 1 && !current(),
        "a missing compute write revokes the old receipt without losing the creation identity for an exact next dispatch");
    InvalidateReadWrite(capture, *dispatch);
    dispatch->PublishDispatchWrite(1, 1, 256, 16, true, {11, 12});
    Check(current() && !dispatch->HasDispatchWrite(1, 2) && !dispatch->HasDispatchWrite(2, 1),
          "an exact new dispatch restores its object only for the current frame and session");

    Busy([&] { StreamOutputTargets(context, 0, nullptr, nullptr); });
    Check(captureRouting.FirstLoss(route) == CaptureLoss::StreamOwner, "wrong render thread remains fatal even when mutex is busy");
    Present(main.device.Get(), context, 16, 16, OwnerToken(main.device.Get(), context));
    Check(s.active && !s.active->accepting && capture.opaque, "true authority loss still quarantines");
}
void DeviceAndPresent(Device& main, Device& auxiliary)
{
    Fresh(main);
    const auto retained=Store().capture;
    auto revoked=std::const_pointer_cast<NativePresentSource>(OwnerToken(auxiliary.device.Get(),auxiliary.context.Get()));
    revoked->live.store(false);
    DeviceCreated(auxiliary.device.Get(),auxiliary.context.Get(),{},true,CaptureSource::PresentOwner,revoked);
    Check(Store().capture==retained,"revoked acquired source cannot confirm/discard newer capture");

    Fresh(main); auto& s = Store(); auto capture = s.capture;
    ApplyInitial(main);
    auto active = s.active; const auto parks = s.parks;
    DeviceCreated(auxiliary.device.Get(), auxiliary.context.Get(), {}, true, CaptureSource::DeviceCreation,{});
    Check(s.capture == capture && s.active == active && s.parks == parks && active->accepting, "auxiliary creation cannot park/replace owner");
    Check(!DeviceEvent(auxiliary.device.Get()), "confirmed owner does not register auxiliary candidates");
    const auto oldRevision = s.loaded; ++s.revision;
    Present(auxiliary.device.Get(), auxiliary.context.Get(), 16, 16, OwnerToken(auxiliary.device.Get(),auxiliary.context.Get()));
    Check(s.loaded == oldRevision && s.loads == 1 && s.parks == parks && s.active == active, "foreign Present cannot consume reload");
    Check(active->retireCalls == 1 && !active->saves && !s.observation.inputConsumed, "foreign Present only polls retained packet owner");
    Present(main.device.Get(), main.context.Get(), 16, 16, OwnerToken(main.device.Get(),main.context.Get()));
    WaitForPreparation(s);
    Present(main.device.Get(), main.context.Get(), 16, 16, OwnerToken(main.device.Get(),main.context.Get()));
    Check(s.loaded == s.revision && s.loads == 2 && s.active != active, "primary Present loads pending revision");
    Check(s.active->preparations == 3, "primary Present prepares its actual plan");
    auto migrating = s.active;
    migrating->userState.dirty = true;
    s.nativePresentTicket = 31;
    DeviceCreated(auxiliary.device.Get(), auxiliary.context.Get(), {}, true, CaptureSource::PresentOwner,OwnerToken(auxiliary.device.Get(), auxiliary.context.Get()));
    Check(s.capture == capture && s.active == migrating && !migrating->saves && mapCaptureLive, "open native pair blocks migration before save/observation changes");
    s.nativePresentTicket = 0;
    Busy([&] {}); // establish ordinary contention without migrating on it
    std::thread other([&] {
        DeviceCreated(auxiliary.device.Get(), auxiliary.context.Get(), {}, true, CaptureSource::PresentOwner,OwnerToken(auxiliary.device.Get(), auxiliary.context.Get()));
    }); other.join();
    Check(s.capture == capture && !migrating->saves && mapCaptureLive, "wrong serial thread cannot save/migrate interpreter");
    migrating->saveSucceeds = false;
    DeviceCreated(auxiliary.device.Get(), auxiliary.context.Get(), {}, true, CaptureSource::PresentOwner,OwnerToken(auxiliary.device.Get(), auxiliary.context.Get()));
    Check(s.capture == capture && s.active == migrating && migrating->userState.Dirty() && mapCaptureLive, "failed state save retains old capture and observation");
    migrating->saveSucceeds = true;
    DeviceCreated(auxiliary.device.Get(), auxiliary.context.Get(), {}, true, CaptureSource::PresentOwner,OwnerToken(auxiliary.device.Get(), auxiliary.context.Get()));
    Check(s.capture != capture && s.capture->device.Get() == auxiliary.device.Get() && !s.loaded, "explicit selected Present can migrate owner");
    Check(migrating->saves == 2 && !migrating->userState.Dirty(), "selected Present saves dirty semantic owner before migration");
    captureRouting.Lose(RouteOf(*capture), CaptureLoss::WriteContention);
    Check(!captureRouting.Lost(), "old owner failure cannot poison migrated capture");
    const auto current = s.capture;
    DeviceCreated(auxiliary.device.Get(), main.context.Get(), {}, true, CaptureSource::PresentOwner,OwnerToken(auxiliary.device.Get(), main.context.Get()));
    Check(s.capture == current, "mismatched activation device/context refused");
}
void LiveSelection(Device& device)
{
    Fresh(device);
    ApplyInitial(device);
    auto& s = Store();
    auto source = OwnerToken(device.device.Get(), device.context.Get());
    const auto present = [&] { Present(device.device.Get(), device.context.Get(), 16, 16, source); };
    auto original = s.active;
    const auto first = s.loaded;
    const auto queue = [&](unsigned model) { s.selection.model = model; ++s.revision; };
    const auto apply = [&] { present(); WaitForPreparation(s); present(); };
    queue(0); apply();
    Check(s.active == original && original->accepting && contractRevision == first && s.attempted == s.revision &&
          s.capture->resizeRules == std::vector{1u}, "failed CPU candidate preserves the applied session and creation policy");
    const auto builds = s.loads;
    present();
    Check(s.loads == builds, "failed request is not rebuilt every frame");
    queue(9); apply();
    Check(s.active == original && original->accepting && s.capture->resizeRevision == first &&
          s.attempted == s.revision, "failed resource build cannot publish any candidate state");
    queue(2);
    static std::binary_semaphore started{0}, release{0};
    duringPrepare = [] {
        auto& state = Store();
        std::unique_lock owner(state.ownerMutex, std::try_to_lock);
        Check(owner.owns_lock(), "CPU compilation releases capture owner lock");
        owner.unlock();
        started.release();
        release.acquire();
    };
    present();
    Check(started.try_acquire_for(std::chrono::seconds(5)), "CPU worker reached the blocking fixture");
    queue(3);
    present();
    const bool renderedWhileWaiting = s.active == original && original->accepting && !s.preparing->Ready();
    release.release();
    Check(renderedWhileWaiting, "source Present returns with the old owner while the worker is blocked");
    WaitForPreparation(s); duringPrepare = nullptr; present();
    Check(s.active == original && contractRevision == first && s.attempted < s.revision,
          "superseded candidate cannot replace old plan or consume newer request");
    revocableSource = std::const_pointer_cast<NativePresentSource>(source);
    const auto prepared = original->preparations;
    duringPrepare = [] { revocableSource->live.store(false); };
    present(); WaitForPreparation(s); duringPrepare = nullptr;
    const auto beforeRevoked = original->preparations;
    present();
    Check(s.active == original && original->preparations == beforeRevoked && beforeRevoked >= prepared && s.attempted < s.revision,
          "source revoked during preparation cannot publish or advance semantic state");
    revocableSource.reset();
    source = OwnerToken(device.device.Get(), device.context.Get());
    using PacketState = Session::PacketState;
    original->packets.front().state = PacketState::Fenced;
    for (auto& slot : s.retired)
    {
        slot = std::make_shared<Session>(s);
        slot->packets.front().state = PacketState::Fenced;
    }
    present();
    Check(s.active == original && original->accepting, "full retirement queue keeps old plan accepting");
    s.retired.front()->packets.front().state = PacketState::Empty;
    present();
    Check(s.active != original && s.active->model == 3 && !original->accepting && s.retired.front() == original &&
          s.capture->resizeRevision == s.loaded && contractRevision == s.loaded, "new selection publishes together and retains the exact old GPU owner");
    queue(1); apply();
    Check(s.active->model == 1 && s.capture->resizeRules == std::vector{1u}, "selected model returns to A on the original capture");
    s.selection.enabled = false; ++s.revision; enabled = false; contractRevision = 0;
    present();
    Check(!s.active && !s.capture && s.loaded == 0 && s.retired.front() == original && NeedsPresent(),
          "disable clears semantic owner while continuing authentic retirement");
}
void Events(Device& main, Device& auxiliary)
{
    Fresh(main); auto capture = Store().capture; auto game = Resource(main);
    const auto generation = capture->generation;
    const auto streamRevision = capture->streamRevision;
    streamCaptureLive = true;
    Busy([&] {
        OpaqueBoundary(auxiliary.context.Get(), CaptureLoss::ExecuteCommandList);
        StreamOutputTargets(auxiliary.context.Get(), 0, nullptr, nullptr);
    StreamOutputDrawn(auxiliary.context.Get(), 3, 1, "Draw");
    StreamOutputUnknownDraw(auxiliary.context.Get(), "DrawAuto");
        StreamOutputCleared(auxiliary.context.Get());
        Written(auxiliary.context.Get(), game->resource.Get());
        VertexMapFailed(auxiliary.context.Get(), game->resource.Get(), 0, generation);
    });
    Check(!captureRouting.Lost() && !capture->opaque && capture->streamRevision == streamRevision, "foreign callbacks ignore primary mutex contention and SO state");
    capture->streamTargets[0] = game;
    Busy([&] { StreamOutputCleared(main.deferred.Get()); });
    Check(!captureRouting.Lost() && capture->streamTargets[0] == game &&
        capture->streamRevision == streamRevision, "deferred ClearState does not touch immediate bindings even under contention");
    StreamOutputCleared(main.context.Get());
    Check(!captureRouting.Lost() && !capture->streamTargets[0] && !streamCaptureLive &&
        capture->streamRevision == streamRevision + 1, "immediate ClearState forgets bindings without revoking resource coverage");
    OpaqueBoundary(main.deferred.Get(), CaptureLoss::FinishCommandList);
    Check(captureRouting.Lost(), "same-device unknown replay remains fatal");
    Fresh(main); game = Resource(main); capture = Store().capture;
    Written(main.deferred.Get(), game->resource.Get());
    Check(captureRouting.Lost(), "same-device foreign-context captured write remains fatal");
    Fresh(main); capture = Store().capture; streamCaptureLive = true;
    StreamOutputTargets(main.deferred.Get(), 0, nullptr, nullptr);
    Check(captureRouting.Lost() && capture->streamRevision == 1, "foreign context cannot overwrite primary SO snapshot");
    Fresh(main); game = Resource(main); capture = Store().capture;
    Written(main.context.Get(), game->resource.Get());
    Check(!captureRouting.Lost() && game->record.Snapshot().contentGeneration == 2 && capture->vertexReadRevision == 2, "primary write revokes actual resource identity");
    Busy([&] { Written(main.context.Get(), game->resource.Get()); });
    Check(!captureRouting.Lost() && game->CoverageUnknown(), "a known primary write gap revokes its exact resource");
}
void ProvisionalOrder(Device& main, Device& auxiliary)
{
    Fresh(main);
    auto& s = Store(); s.capture.reset(); s.candidates = {}; s.captureConfirmed = false; captureRouting.Clear();
    DeviceCreated(auxiliary.device.Get(), auxiliary.context.Get(), {}, true, CaptureSource::DeviceCreation,{});
    CreationCoverage(auxiliary.device.Get(), true);
    const auto first = s.capture;
    DeviceCreated(main.device.Get(), main.context.Get(), {}, true, CaptureSource::DeviceCreation,{});
    CreationCoverage(main.device.Get(), true);
    const auto route = DeviceEvent(main.device.Get());
    auto provisional = Captured(s, route);
    Check(provisional && provisional != first && !s.captureConfirmed, "second creation registers a separate provisional owner");
    const auto initialCreation = ClaimCreationHooks(main.device.Get(), main.context.Get(), false);
    Check(initialCreation.revision == s.revision && initialCreation.generation == provisional->generation,
          "initializer gets a creation installation attempt");
    CompleteCreationHooks(main.device.Get(), main.context.Get(), initialCreation, NO_ERROR);
    // The selected routes must be the exact same registry used by all production
    // shader/layout/buffer creation callbacks, not a replay of copied metadata.
    Check(ContextEvent(main.context.Get()) == route && DeviceEvent(main.device.Get()) == route, "creation/context route finds main before first Present");
    constexpr char vertex[] = "float4 main(float4 position:POSITION):SV_Position{return position;}";
    ComPtr<ID3DBlob> code, errors;
    Check(SUCCEEDED(D3DCompile(vertex, sizeof(vertex), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, &errors)), "compile real layout shader");
    D3D11_INPUT_ELEMENT_DESC element{"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
    ComPtr<ID3D11InputLayout> layout;
    Check(SUCCEEDED(main.device->CreateInputLayout(&element, 1, code->GetBufferPointer(), code->GetBufferSize(), &layout)), "create real provisional WARP input layout");
    Check(!FindGameLayout(layout.Get(), provisional->generation), "unobserved layout has no admissible metadata");
    LayoutCreated(main.device.Get(), layout.Get(), &element, 1, code->GetBufferPointer(), code->GetBufferSize());
    const auto layoutOwner = FindGameLayout(layout.Get(), provisional->generation);
    Check(layoutOwner && !layoutOwner->failure && layoutOwner->slots == 1 && !FindGameLayout(layout.Get(), first->generation),
          "production LayoutCreated records main candidate before its first Present and rejects a foreign generation");
    Check(layoutOwner->registers.size() == 1 && layoutOwner->registers.front().index == 0 &&
          layoutOwner->registers.front().component == D3D_REGISTER_COMPONENT_FLOAT32 && layoutOwner->registers.front().mask == 15,
          "real layout creation records POSITION's register and components");
    auto different = element; different.AlignedByteOffset = 16;
    LayoutCreated(main.device.Get(), layout.Get(), &different, 1, nullptr, 0);
    Check(FindGameLayout(layout.Get(), provisional->generation) == layoutOwner && layoutOwner->elements.front().offset == 0,
          "duplicate creation forwarding cannot replace the original immutable description");
    ComPtr<ID3D11InputLayout> transient;
    Check(SUCCEEDED(main.device->CreateInputLayout(&different, 1, code->GetBufferPointer(), code->GetBufferSize(), &transient)) &&
          transient != layout, "create distinct unbound WARP layout");
    LayoutCreated(main.device.Get(), transient.Get(), &different, 1, nullptr, 0);
    const std::weak_ptr<const Layout> transientOwner = FindGameLayout(transient.Get(), provisional->generation);
    Check(!transientOwner.expired(), "unbound live layout owns its metadata");
    transient.Reset();
    Check(transientOwner.expired(), "destroying an unbound layout releases its metadata");
    auto game = Resource(main, provisional);
    auto copied = Resource(main, provisional);
    auto dynamic = Resource(main, provisional, D3D11_USAGE_DYNAMIC);
    const auto generation = provisional->generation;
    CreationCoverage(main.device.Get(), false);
    Check(!provisional->creations && !captureRouting.Lost(route) && mapCaptureLive,
          "creation coverage loss before policy publication preserves tracked writes");
    Written(main.context.Get(), game->resource.Get());
    Check(game->record.Snapshot().contentGeneration == 2 && !captureRouting.Lost(route), "provisional writes revoke original bytes before promotion");
    std::array<std::uint8_t, 16> input{}; input.fill(43);
    auto update = CpuContentSubmission::Update(main.context.Get(), game->resource.Get(), 0, nullptr, input.data(), 0);
    Check(bool(update), "prepare non-first provisional constant update");
    main.context->UpdateSubresource(game->resource.Get(), 0, nullptr, input.data(), 0, 0);
    update.Returned();
    Check(game->constant->published == game->constant->revision && !game->constant->pending &&
          !std::memcmp(game->constant->Data(), input.data(), input.size()), "non-first provisional Update publishes authentic return");
    Written(main.context.Get(), copied->resource.Get());
    auto copy = CpuContentSubmission::Copy(main.context.Get(), copied->resource.Get(), game->resource.Get(),
                                           0, 0, 0, 0, 0, nullptr, 0, true);
    Check(bool(copy), "prepare non-first provisional constant copy");
    main.context->CopyResource(copied->resource.Get(), game->resource.Get());
    copy.Returned();
    Check(copied->constant->published == copied->constant->revision && !copied->constant->pending &&
          !std::memcmp(copied->constant->Data(), input.data(), input.size()), "non-first provisional Copy publishes authentic return");
    const auto ticket = VertexMapStarting(main.context.Get(), dynamic->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    const auto mappedResult = main.context->Map(dynamic->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    Check(ticket && SUCCEEDED(mappedResult), "map real provisional dynamic constant buffer");
    ConstantMapped(main.context.Get(), dynamic->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped, mappedResult, ticket, false);
    Check(constantMapCount == 1, "non-first provisional Map retains writeback owner");
    std::memcpy(mapped.pData, input.data(), input.size());
    auto unmap = CpuContentSubmission::Unmap(main.context.Get(), dynamic->resource.Get(), 0, true);
    main.context->Unmap(dynamic->resource.Get(), 0);
    VertexUnmapped(main.context.Get(), dynamic->resource.Get(), 0);
    Check(bool(unmap) && !constantMapCount, "non-first provisional Unmap freezes authentic bytes");
    unmap.Returned();
    Check(dynamic->constant->published == dynamic->constant->revision && !dynamic->constant->pending &&
          !std::memcmp(dynamic->constant->Data(), input.data(), input.size()), "non-first provisional Unmap publishes authentic return");
    OpaqueBoundary(auxiliary.context.Get(), CaptureLoss::ExecuteCommandList);
    Check(captureRouting.Lost(RouteOf(*first)) && !captureRouting.Lost(route), "provisional failures belong to their own slot");
    Present(auxiliary.device.Get(), auxiliary.context.Get(), 16, 16, OwnerToken(auxiliary.device.Get(),auxiliary.context.Get()));
    Check(!s.loads && !s.captureConfirmed, "unconfirmed auxiliary Present cannot load interpreter");
    DeviceCreated(main.device.Get(), main.context.Get(), {}, true, CaptureSource::PresentOwner,OwnerToken(main.device.Get(), main.context.Get()));
    Check(s.capture == provisional && s.capture->generation == generation && s.captureConfirmed, "selected Present promotes existing creation history without a new generation");
    Check(FindGameResource(game->resource.Get(), s.capture->generation) == game && game->record.Snapshot().contentGeneration == 2, "promotion preserves resource identity and actual write history");
    Check(FindGameLayout(layout.Get(), s.capture->generation) == layoutOwner, "promotion retains actual creation observer's layout owner");
    Check(copied->constant->generation == generation && dynamic->constant->generation == generation &&
          !std::memcmp(copied->constant->Data(), input.data(), input.size()) &&
          !std::memcmp(dynamic->constant->Data(), input.data(), input.size()), "promotion preserves completed provisional constant contents");
    Check(!DeviceEvent(auxiliary.device.Get()) && !captureRouting.Lost(), "unselected candidate loss cannot poison promoted main");
    const auto firstPresent = ClaimCreationHooks(main.device.Get(), main.context.Get(), true);
    Check(firstPresent.revision == initialCreation.revision && firstPresent.generation == initialCreation.generation,
          "first selected Present can recertify the same capture");
    CompleteCreationHooks(main.device.Get(), main.context.Get(), firstPresent, NO_ERROR);
    Check(provisional->creations && !captureRouting.Lost(route) &&
          !ClaimCreationHooks(main.device.Get(), main.context.Get(), true).revision,
          "successful recertification restores future observation once");
    ApplyInitial(main);
    Check(provisional->creationPolicyPublished, "first session publishes the creation policy");
    CreationCoverage(main.device.Get(), false);
    CreationCoverage(main.device.Get(), true);
    Check(captureRouting.FirstLoss(route) == CaptureLoss::CreationHooks,
          "coverage loss after policy publication remains terminal despite restored coverage");
    const auto warningsBefore = coverageWarnings;
    LostCoverage(s);
    Check(provisional->opaque && !s.active->accepting && coverageWarnings == warningsBefore + 1,
          "policy loss quarantines and logs the active capture");
    LostCoverage(s);
    Check(coverageWarnings == warningsBefore + 1, "repeated observation does not log the same loss again");
    CaptureRouting isolated;
    isolated.Publish({16, 24, 1});
    isolated.Publish({32, 40, 2, 1});
    isolated.Lose(CaptureRoute{32, 40, 2, 1}, CaptureLoss::ContextHooks);
    Check(!isolated.Lost(), "newer auxiliary generation failure cannot poison earlier selected capture");
    isolated.LoseAll(CaptureLoss::TrackingDisabled);
    Check(isolated.Lost(isolated.Read(0)) && isolated.Lost(isolated.Read(1)), "global observation disable invalidates every provisional capture");
}
void StaleMapsAndReturns(Device& main)
{
    Fresh(main); auto game = Resource(main); auto oldCapture = Store().capture;
    std::array<std::uint8_t, 16> input{}; input.fill(73);
    Written(main.context.Get(), game->resource.Get());
    auto pending = CpuContentSubmission::Update(main.context.Get(), game->resource.Get(), 0, nullptr, input.data(), 0);
    Check(bool(pending), "prepare real production CPU-content transaction");
    Fresh(main); auto currentGame = Resource(main);
    const auto generation = Store().capture->generation;
    Check(generation > oldCapture->generation, "replacement uses a fresh generation with identical context keys");
    Busy([&] { VertexMapFailed(main.context.Get(), currentGame->resource.Get(), 0, oldCapture->generation); });
    Check(!captureRouting.Lost(), "stale Map failure rejected before mutex contention");
    Busy([&] { pending.Returned(); });
    Check(!captureRouting.Lost(), "retained old CPU return cannot poison replacement under contention");
    Busy([&] { Written(main.context.Get(), game->resource.Get()); });
    Check(!captureRouting.Lost(), "process-lifetime stale resource key cannot revoke new generation");
    // Mandatory CPU writeback precedes owner/config loss, including mutex busy.
    auto dynamic = currentGame;
    dynamic->bufferDesc.Usage = D3D11_USAGE_DYNAMIC;
    dynamic->bufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    const auto ticket = VertexMapStarting(main.context.Get(), dynamic->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD);
    std::array<std::uint8_t, 16> driver{};
    D3D11_MAPPED_SUBRESOURCE mapped{driver.data(), 0, 0};
    ConstantMapped(main.context.Get(), dynamic->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped, S_OK, ticket, false);
    Check(mapped.pData != driver.data() && constantMapCount == 1, "production Map owns pending CPU shadow");
    std::memset(mapped.pData, 91, driver.size());
    auto heldCapture = Store().capture;
    Fresh(main);
    Busy([&] { auto returned = CpuContentSubmission::Unmap(main.context.Get(), dynamic->resource.Get(), 0, true); });
    Check(driver.front() == 91 && driver.back() == 91 && constantMapCount == 0, "old Unmap performs mandatory writeback before busy/owner checks");
    Check(!captureRouting.Lost(), "old Unmap contention cannot revoke the new capture");
}
void ConstantWitnessContention(Device& main)
{
    Fresh(main); auto& s = Store();
    ApplyInitial(main);
    auto source = Resource(main), target = Resource(main);
    auto* context = main.context.Get();
    std::array<std::uint8_t, 16> bytes{}; bytes.fill(19);
    const auto known = [](const GameResource& game) {
        const auto& cb = *game.constant;
        return !game.Unavailable() && !cb.pending && cb.published && cb.published == cb.revision && cb.begin == 0 && cb.end == 16;
    };
    const auto write = [&](GameResource& game, bool contendReturn) {
        Written(context, game.resource.Get());
        auto receipt = CpuContentSubmission::Update(context, game.resource.Get(), 0, nullptr, bytes.data(), 0);
        Check(bool(receipt), "known write has a prepared CPU witness");
        context->UpdateSubresource(game.resource.Get(), 0, nullptr, bytes.data(), 0, 0);
        if (contendReturn) Busy([&] { receipt.Returned(); }); else receipt.Returned();
    };
    write(*source, false); write(*target, false);
    Check(known(*source) && known(*target), "exact prior images exist before contention");
    bytes.fill(47);
    Written(context, target->resource.Get());
    bool prepared = true;
    Busy([&] { prepared = bool(CpuContentSubmission::Update(context, target->resource.Get(), 0, nullptr, bytes.data(), 0)); });
    context->UpdateSubresource(target->resource.Get(), 0, nullptr, bytes.data(), 0, 0);
    Check(!prepared && !known(*target) && known(*source) && !captureRouting.Lost(),
          "Update witness contention does not publish stale bytes or revoke capture");
    write(*target, false);
    Written(context, target->resource.Get());
    prepared = true;
    Busy([&] { prepared = bool(CpuContentSubmission::Copy(context, target->resource.Get(), source->resource.Get())); });
    context->CopyResource(target->resource.Get(), source->resource.Get());
    Check(!prepared && !known(*target) && known(*source) && !captureRouting.Lost(),
          "Copy witness contention only drops the destination image");
    write(*target, true);
    Check(target->constant->pending && !known(*target) && !captureRouting.Lost(),
          "busy real write return cannot publish or revoke the whole capture");
    bytes.fill(61); write(*target, false);
    Check(known(*target) && !std::memcmp(target->constant->Data(), bytes.data(), bytes.size()),
          "next exact write recovers only its own bytes");

    auto dynamic = Resource(main, s.capture, D3D11_USAGE_DYNAMIC);
    ComPtr<ID3D11Buffer> staging;
    const D3D11_BUFFER_DESC stagingDesc{16,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    Check(SUCCEEDED(main.device->CreateBuffer(&stagingDesc, nullptr, &staging)), "create real GPU readback buffer");
    for (bool contendMap : {true, false})
    {
        const auto ticket = VertexMapStarting(context, dynamic->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto result = context->Map(dynamic->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        Check(ticket && SUCCEEDED(result), "real dynamic Map succeeded");
        void* driver = mapped.pData;
        const auto map = [&] { ConstantMapped(context, dynamic->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped, result, ticket, false); };
        if (contendMap) Busy(map); else map();
        Check((mapped.pData == driver) == contendMap, "only a prepared Map uses the CPU shadow");
        bytes.fill(contendMap ? 107 : 143);
        std::memcpy(mapped.pData, bytes.data(), bytes.size());
        prepared = false;
        if (contendMap) prepared = bool(CpuContentSubmission::Unmap(context, dynamic->resource.Get(), 0, true));
        else Busy([&] { prepared = bool(CpuContentSubmission::Unmap(context, dynamic->resource.Get(), 0, true)); });
        context->Unmap(dynamic->resource.Get(), 0);
        VertexUnmapped(context, dynamic->resource.Get(), 0);
        Check(!prepared && !dynamic->mapped && !known(*dynamic) && !constantMapCount && !captureRouting.Lost(),
              "busy Map or Unmap witness does not publish or retain a shadow mapping");
        context->CopyResource(staging.Get(), dynamic->resource.Get());
        D3D11_MAPPED_SUBRESOURCE readback{};
        Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &readback)), "map real GPU readback");
        const bool equal = std::memcmp(readback.pData, bytes.data(), bytes.size()) == 0;
        context->Unmap(staging.Get(), 0);
        Check(equal, "optional witness loss still writes the exact GPU contents");
    }
    Present(main.device.Get(), context, 16, 16, OwnerToken(main.device.Get(), context));
    Check(s.active && s.active->accepting && !s.capture->opaque && known(*target),
          "optional witness loss leaves the active session and unrelated content eligible");
    BusyOnOwner([&] { Written(context, target->resource.Get()); });
    Check(!captureRouting.Lost() && !known(*target) && known(*source), "exact write gap revokes only the target");
}
void DefaultConstantBindingContention(Device& main)
{
    Fresh(main);
    ApplyInitial(main);
    const auto route = RouteOf(*Store().capture);
    auto* context = main.context.Get();
    ComPtr<ID3D11DeviceContext1> ranged;
    Check(SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&ranged))), "get real ranged constant context");
    constexpr UINT width = 4864, first = 288, count = 16;
    const D3D11_BUFFER_DESC desc{width, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    auto makeConstant = [&] {
        auto game = TestBuffer(main, desc, route.generation);
        game->capturedInput = false;
        game->constant = std::make_unique<ConstantContent>();
        game->constant->bytes.resize(width / 16);
        game->constant->staging.resize(width / 16);
        return game;
    };
    const auto source = makeConstant(), target = makeConstant();
    auto* buffer = source->nativeBuffer.Get();
    std::array<UINT, width / sizeof(UINT)> image{};
    const auto update = [&] {
        Written(context, buffer);
        auto receipt = CpuContentSubmission::Update(context, buffer, 0, nullptr, image.data(), 0);
        context->UpdateSubresource(buffer, 0, nullptr, image.data(), 0, 0);
        return receipt;
    };
    const auto stillBound = [&] {
        ComPtr<ID3D11Buffer> bound;
        UINT offset = 0, length = 0;
        ranged->CSGetConstantBuffers1(0, 1, &bound, &offset, &length);
        return bound.Get() == buffer && offset == first && length == count;
    };
    image[first * 4] = 19;
    update().Returned();
    ranged->CSSetConstantBuffers1(0, 1, &buffer, &first, &count);
    Check(stillBound() && !source->Unavailable() && source->constant->published, "initial GPU window and CPU copy are both current");
    const auto epoch = captureRouting.ResourceGapEpoch(route.slot);
    image[first * 4] = 47;
    BusyOnOwner([&] { Check(!update(), "the contended write has no CPU witness"); });
    Check(stillBound() && !source->Unavailable() && !captureRouting.Lost(route),
          "the owned 256-byte GPU constant window survives a missed CPU write witness");
    Check(captureRouting.ResourceGapEpoch(route.slot) == epoch + 1, "an earlier prepared packet cannot survive the write");
    const auto copy = [&] {
        Written(context, target->resource.Get());
        return CpuContentSubmission::Copy(context, target->resource.Get(), buffer);
    };
    Check(!copy(), "the pre-contention CPU image is not a copy source");

    ComPtr<ID3D11Buffer> staging;
    const D3D11_BUFFER_DESC readDesc{width, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    Check(SUCCEEDED(main.device->CreateBuffer(&readDesc, nullptr, &staging)), "create b0 readback");
    context->CopyResource(staging.Get(), buffer);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read the actual b0 after contention");
    const auto value = static_cast<const UINT*>(mapped.pData)[first * 4];
    context->Unmap(staging.Get(), 0);
    Check(value == 47, "the retained window sees the new GPU bytes");

    image[first * 4] = 61;
    auto overtaken = update();
    Check(bool(overtaken), "prepare an exact CPU receipt");
    image[first * 4] = 73;
    BusyOnOwner([&] { Check(!update(), "the newer contended write has no CPU receipt"); });
    overtaken.Returned();
    Check(!copy(), "a superseded receipt cannot publish the old GPU contents");
    image[first * 4] = 89;
    update().Returned();
    auto recovered = copy();
    Check(bool(recovered), "a new exact write restores the CPU witness");
    context->CopyResource(target->resource.Get(), buffer);
    recovered.Returned();
    Check(target->constant->published &&
          !std::memcmp(target->constant->Data(), image.data(), width), "recovered CPU witness contains only the current bytes");
    Busy([&] { Written(context, buffer); });
    Check(captureRouting.FirstLoss(route) == CaptureLoss::WriteOwnership, "foreign-thread writes still invalidate coverage");
    context->ClearState();
}
void ResourceTrackingContention(Device& main)
{
    Fresh(main); auto& s = Store();
    auto* context = main.context.Get();
    Present(main.device.Get(), context, 16, 16, OwnerToken(main.device.Get(), context));
    auto unrelated = Resource(main);
    const auto route = RouteOf(*s.capture);
    auto lastEpoch = captureRouting.ResourceGapEpoch(route.slot);
    ComPtr<ID3D11Buffer> staging;
    const D3D11_BUFFER_DESC readDesc{16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    Check(SUCCEEDED(main.device->CreateBuffer(&readDesc, nullptr, &staging)), "create staging for the real Map writeback");
    for (unsigned stage = 0; stage != 3; ++stage)
    {
        auto target = Resource(main, s.capture, D3D11_USAGE_DYNAMIC);
        std::uint64_t ticket = 0;
        if (!stage) BusyOnOwner([&] { ticket = VertexMapStarting(context, target->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD); });
        else ticket = VertexMapStarting(context, target->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD);
        if (stage == 1)
        {
            Check(ticket && target->mapped, "failed Map had a pending tracking latch");
            BusyOnOwner([&] { VertexMapFailed(context, target->resource.Get(), 0, ticket); });
        }
        else
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto hr = context->Map(target->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
            Check(SUCCEEDED(hr) && bool(ticket) == (stage == 2), "real Map forwarded with or without an MI witness");
            if (ticket) ConstantMapped(context, target->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped, hr, ticket, false);
            std::array<unsigned char, 16> bytes{};
            bytes.fill(static_cast<unsigned char>(0x71 + stage));
            std::memcpy(mapped.pData, bytes.data(), bytes.size());
            auto receipt = CpuContentSubmission::Unmap(context, target->resource.Get(), 0, true);
            context->Unmap(target->resource.Get(), 0);
            if (stage == 2) BusyOnOwner([&] { VertexUnmapped(context, target->resource.Get(), 0); });
            else VertexUnmapped(context, target->resource.Get(), 0);
            if (receipt) receipt.Returned();
            Check(!target->constant->published && !constantMapCount, "unknown map never publishes or retains a CPU shadow");
            context->CopyResource(staging.Get(), target->resource.Get());
            Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read GPU bytes after the gap");
            const bool equal = std::memcmp(mapped.pData, bytes.data(), bytes.size()) == 0;
            context->Unmap(staging.Get(), 0);
            Check(equal, "the exact driver bytes survive the lost CPU record");
        }
        const auto epoch = captureRouting.ResourceGapEpoch(route.slot);
        Check(target->Unavailable() && target->CoverageUnknown() && !unrelated->Unavailable() && epoch > lastEpoch,
              "exact Map gap invalidates a prepared epoch and only the affected resource");
        constexpr std::array mapEvents{ResourceEventOp::MapStart, ResourceEventOp::MapFailed, ResourceEventOp::Unmap};
        Check(target->firstCoverageGap.Read().reason == CaptureLoss::MapContention &&
              target->firstCoverageGap.Read().operation == mapEvents[stage], "first failure identifies the exact missing map stage");
        lastEpoch = epoch;
        Present(main.device.Get(), context, 16, 16, OwnerToken(main.device.Get(), context));
        Check(!captureRouting.Lost(route) && s.active && s.active->accepting, "exact Map gap does not quarantine the active capture");
    }
    Busy([&] { Written(context, unrelated->resource.Get()); });
    Check(captureRouting.FirstLoss(route) == CaptureLoss::WriteOwnership && !unrelated->CoverageUnknown(),
          "wrong immediate thread cannot claim a local resource gap");
    Fresh(main);
    auto foreign = Resource(main);
    Busy([&] { Written(main.deferred.Get(), foreign->resource.Get()); });
    Check(captureRouting.FirstLoss(captureRouting.Read()) == CaptureLoss::WriteOwnership,
          "another context cannot claim a local immediate-resource gap");
}
void ApmiGapDiagnostics(Device& owner)
{
#ifndef HISTORICAL_TEXTURE_BODIES
    Fresh(owner); ApplyInitial(owner);
    auto* context = owner.context.Get();
    const auto route = RouteOf(*Store().capture);
    constexpr UINT bind = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    const auto pose = TestBuffer(owner, {10496, D3D11_USAGE_DEFAULT, bind, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 64}, route.generation);
    const auto raw = TestBuffer(owner, {43440, D3D11_USAGE_DEFAULT, bind, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0}, route.generation);
    for (const auto& input : {pose, raw})
    {
        input->gpuBuffer = true; input->capturedInput = input->vertexReadOnly = false;
        Check(!input->Unavailable() && input->firstCoverageGap.Read().reason == CaptureLoss::None,
              "UAV-capable creation is not a coverage loss");
    }
    constexpr char source[] = "RWStructuredBuffer<float4x4> pose : register(u5); [numthreads(1,1,1)] void main() { pose[0] = (float4x4)1; }";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3D11ComputeShader> shader;
    ComPtr<ID3D11UnorderedAccessView> output;
    Check(SUCCEEDED(D3DCompile(source, sizeof(source), nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, nullptr)) &&
          SUCCEEDED(owner.device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)) &&
          SUCCEEDED(owner.device->CreateUnorderedAccessView(pose->resource.Get(), nullptr, &output)), "create a real WARP pose writer");
    auto tracked = std::make_shared<Shader>(); tracked->identity.generation = route.generation; tracked->computeOutputs = 1ull << 5;
    Check(AttachGameTag<const Shader>(shader.Get(), ShaderTag, tracked), "track the producer's sparse UAV register");
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetUnorderedAccessViews(5, 1, output.GetAddressOf(), nullptr);
    dispatchCaptureLive.store(true);
    BusyOnOwner([&] { DispatchWrites(context); context->Dispatch(1, 1, 1); });
    context->ClearState();
    Check(pose->CoverageUnknown() && !pose->Mapped() && !raw->CoverageUnknown() && !captureRouting.Lost(route),
          "a missed dispatch invalidates only its bound destination");
    BusyOnOwner([&] { Written(context, pose->resource.Get()); Written(context, raw->resource.Get()); });
    const auto poseGap = pose->firstCoverageGap.Read(), rawGap = raw->firstCoverageGap.Read();
    Check(poseGap.reason == CaptureLoss::WriteContention && poseGap.operation == ResourceEventOp::DispatchUav && poseGap.uavSlot == 5 &&
          rawGap.reason == CaptureLoss::WriteContention && rawGap.operation == ResourceEventOp::ResourceWrite && rawGap.uavSlot == -1 &&
          pose->readObject != raw->readObject, "independent resources retain their own first event without relabeling repeated gaps");
    auto& budget = *Store().capture->gameBudget;
    for (unsigned index = 2; index < 16; ++index) Check(budget.TraceShaderGap(), "bounded diagnostics admit remaining samples");
    Check(!budget.TraceShaderGap() && pose->firstCoverageGap.Read().uavSlot == 5, "sample exhaustion cannot erase per-resource evidence");
#endif
}
void ApmiKnownOwnerWrites(Device& main)
{
    Fresh(main); ApplyInitial(main);
    const auto& capture = Store().capture;
    const auto route = RouteOf(*capture);
    const D3D11_BUFFER_DESC desc{43440, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
        0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0};
    const D3D11_BUFFER_DESC structured{10496, D3D11_USAGE_DEFAULT, desc.BindFlags, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 64};
    Check(ApmiSourceWrites::Eligible(Game::AzurPromilia, desc) && ApmiSourceWrites::Eligible(Game::AzurPromilia, structured) &&
        !ApmiSourceWrites::Eligible(Game::Genshin, desc), "Only opted-in APMI raw and structured copy sources qualify");
    auto other = desc;
    for (const auto flag : {D3D11_BIND_VERTEX_BUFFER, D3D11_BIND_INDEX_BUFFER, D3D11_BIND_STREAM_OUTPUT, D3D11_BIND_CONSTANT_BUFFER})
    { other.BindFlags = desc.BindFlags | flag; Check(!ApmiSourceWrites::Eligible(Game::AzurPromilia, other), "Additional binding authority stays out"); }
    other = desc; other.MiscFlags |= D3D11_RESOURCE_MISC_SHARED;
    Check(!ApmiSourceWrites::Eligible(Game::AzurPromilia, other), "Shared copy sources stay out");
    other = desc; other.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Check(!ApmiSourceWrites::Eligible(Game::AzurPromilia, other), "CPU-readable sources stay out");
    other = desc; other.ByteWidth = gimi::ApmiCopyByteLimit + 4;
    Check(!ApmiSourceWrites::Eligible(Game::AzurPromilia, other), "The copy budget still bounds source classification");
    const auto raw = TestBuffer(main, desc, route.generation);
    raw->gpuBuffer = true; raw->capturedInput = raw->vertexReadOnly = false;
    raw->apmiSource.revision.Advance();
    Check(raw->record.CreateBuffer(raw->readObject, route.generation, desc, {}), "Record the original copy-source creation identity");
    const auto before = GameIdentity(*raw);
    auto* context = main.context.Get();
    const auto gap = captureRouting.ResourceGapEpoch(route.slot);
    RasterReturnScope receipt(context); ArmRaster(main, receipt);
    const UINT untouched = 0x76543210;
    const D3D11_BOX partial{4, 0, 0, 8, 1, 1};
    BusyOnOwner([&] { Written(context, raw->resource.Get()); context->UpdateSubresource(raw->resource.Get(), 0, &partial, &untouched, 0, 0); });
    const auto after = GameIdentity(*raw);
    Check(!raw->Unavailable() && !captureRouting.Lost(route) && after.contentGeneration == before.contentGeneration + 1 &&
        after.creationHashKnown && after.creationHash == before.creationHash && captureRouting.ResourceGapEpoch(route.slot) == gap &&
        !after.gpuOrdered && !after.contentKnown && !after.hashKnown,
        "An observed owner write to an APMI GPU copy source advances its revision without a coverage gap");
    receipt.Returned(); ConsumeRasterReturn(Store());
    Check(Store().active->commands->discarded && !Store().active->commands->accepted, "A prepared draw cannot survive the source write");
    DispatchPacket packet; packet.originalWrites = (1ull << 2) | (1ull << 5);
    packet.targets[2] = packet.targets[5] = raw;
    auto expected = capture->gameBudget->apmiSourceEpoch.Read();
    Check(RevokeDispatchTargets(*capture, packet, &expected) && expected == capture->gameBudget->apmiSourceEpoch.Read() &&
        GameIdentity(*raw).contentGeneration == after.contentGeneration + 1, "An intercepted dispatch revokes aliased output slots exactly once");
#ifndef HISTORICAL_TEXTURE_BODIES
    constexpr char code[] = "RWByteAddressBuffer output : register(u3); [numthreads(1,1,1)] void main() { output.Store(0, 99); }";
    ComPtr<ID3DBlob> blob; ComPtr<ID3D11ComputeShader> shader; ComPtr<ID3D11UnorderedAccessView> output;
    D3D11_UNORDERED_ACCESS_VIEW_DESC view{}; view.Format = DXGI_FORMAT_R32_TYPELESS; view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    view.Buffer.NumElements = desc.ByteWidth / 4; view.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    Check(SUCCEEDED(D3DCompile(code, sizeof(code), nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, &blob, nullptr)) &&
        SUCCEEDED(main.device->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader)) &&
        SUCCEEDED(main.device->CreateUnorderedAccessView(raw->resource.Get(), &view, &output)), "Create sparse WARP writer");
    auto owner = std::make_shared<Shader>(); owner->identity.generation = route.generation; owner->computeOutputs = 1ull << 3;
    Check(AttachGameTag<const Shader>(shader.Get(), ShaderTag, owner), "Track the native WARP writer's declared UAV");
    context->CSSetShader(shader.Get(), nullptr, 0); context->CSSetUnorderedAccessViews(3, 1, output.GetAddressOf(), nullptr);
    dispatchCaptureLive.store(true);
    BusyOnOwner([&] { DispatchWrites(context); context->Dispatch(1, 1, 1); });
    context->ClearState();
    const auto updated = GameIdentity(*raw);
    Check(!raw->Unavailable() && updated.contentGeneration == after.contentGeneration + 2 && !updated.contentKnown && !updated.gpuOrdered,
        "Fallback dispatch under contention advances the same revision without proving a full write");
    ComPtr<ID3D11Buffer> staging;
    const D3D11_BUFFER_DESC readDesc{desc.ByteWidth, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    Check(SUCCEEDED(main.device->CreateBuffer(&readDesc, nullptr, &staging)), "Allocate a WARP readback witness");
    context->CopyResource(staging.Get(), raw->resource.Get()); D3D11_MAPPED_SUBRESOURCE read{};
    Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &read)), "Map the actual WARP result");
    const auto* words = static_cast<const UINT*>(read.pData); const bool preserved = words[0] == 99 && words[1] == untouched;
    context->Unmap(staging.Get(), 0); Check(preserved, "The real dispatch changed only its first word");
#endif
    BusyOnOwner([&] { VertexMapStarting(context, raw->resource.Get(), 0, D3D11_MAP_WRITE_DISCARD); });
    Written(context, raw->resource.Get());
    Check(raw->CoverageUnknown() && GameIdentity(*raw).knowledge == Knowledge::Unknown, "An observed later write cannot repair lost Map coverage");
    Busy([&] { Written(context, raw->resource.Get()); });
    Check(captureRouting.FirstLoss(route) == CaptureLoss::WriteOwnership, "Foreign writes still lose the owner contract");
}
void DynamicSkinningInputContention(Device& main)
{
    Fresh(main);
    ApplyInitial(main);
    auto* context = main.context.Get();
    const auto route = RouteOf(*Store().capture);
    constexpr UINT width = 96;
    auto target = TestBuffer(main, {width, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE,
        D3D11_CPU_ACCESS_WRITE, 0, 0}, route.generation);
    target->capturedInput = false;
    target->dynamicMap.Init(true);
    auto* buffer = target->nativeBuffer.Get();
    const D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_SRV_DIMENSION_BUFFER, {0, 6}};
    ComPtr<ID3D11ShaderResourceView> view;
    Check(SUCCEEDED(main.device->CreateShaderResourceView(buffer, &srvDesc, &view)), "create short skinning SRV");
    ComPtr<ID3D11Buffer> readback;
    const D3D11_BUFFER_DESC readDesc{width, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    Check(SUCCEEDED(main.device->CreateBuffer(&readDesc, nullptr, &readback)), "create skinning readback");
    constexpr std::array<unsigned char, 3> markers{0x31, 0x62, 0x93};
    for (unsigned upload = 0; upload < markers.size(); ++upload)
    {
        const auto marker = markers[upload];
        std::uint64_t ticket = 0;
        const auto epoch = captureRouting.ResourceGapEpoch(route.slot);
        const auto start = [&] { ticket = VertexMapStarting(context, buffer, 0, D3D11_MAP_WRITE_DISCARD); };
        if (upload == 1) BusyOnOwner(start); else start();
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Check(SUCCEEDED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)), "real skinning Map");
        std::memset(mapped.pData, marker, width);
        const bool trackedBeforeUnmap = ticket && target->Mapped() && !target->CoverageUnknown() &&
            captureRouting.ResourceGapEpoch(route.slot) != epoch;
        const auto finish = [&] {
            auto receipt = CpuContentSubmission::Unmap(context, buffer, 0, true);
            context->Unmap(buffer, 0);
            VertexUnmapped(context, buffer, 0);
        };
        if (upload == 1) finish(); else BusyOnOwner(finish);
        Check(trackedBeforeUnmap && !target->Unavailable() && target->dynamicMap.Readable() &&
              !captureRouting.Lost(route), "contended skinning upload preserves its exact GPU Map interval");
        context->CopyResource(readback.Get(), buffer);
        Check(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read real skinning upload");
        const auto* bytes = static_cast<const unsigned char*>(mapped.pData);
        const bool current = std::all_of(bytes, bytes + width, [marker](auto byte) { return byte == marker; });
        context->Unmap(readback.Get(), 0);
        Check(current, "skinning reader sees fresh driver bytes, not the previous upload");
    }
}
void DynamicConstantContention(Device& main)
{
    Fresh(main);
    auto& s = Store();
    auto* context = main.context.Get();
    ApplyInitial(main);
    const auto route = RouteOf(*s.capture);
    for (const UINT width : {160u, 192u})
    {
        auto cb = TestBuffer(main, {width, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER,
            D3D11_CPU_ACCESS_WRITE, 0, 0}, route.generation);
        cb->dynamicConstant = true;
        cb->capturedInput = false;
        cb->constant = std::make_unique<ConstantContent>();
        cb->constant->bytes.resize(width / 16);
        cb->constant->staging.resize(width / 16);
        auto* buffer = cb->resource.Get();
        std::uint64_t ticket = 0;
        BusyOnOwner([&] { ticket = VertexMapStarting(context, buffer, 0, D3D11_MAP_WRITE_DISCARD); });
        Check(ticket && cb->Unavailable(), "contended Map starts the GPU interval before driver entry");
        BusyOnOwner([&] { VertexMapFailed(context, buffer, 0, ticket); });
        Check(!cb->Mapped() && !cb->dynamicMap.Readable() && !cb->CoverageUnknown(),
            "failed first Map returns to unknown without poisoning the resource");

        ComPtr<ID3D11Buffer> readback;
        const D3D11_BUFFER_DESC readDesc{width, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
        Check(SUCCEEDED(main.device->CreateBuffer(&readDesc, nullptr, &readback)), "create exact CB readback");
        for (unsigned n = 0; n < 3; ++n)
        {
            const auto oldEpoch = captureRouting.ResourceGapEpoch(route.slot);
            const auto begin = [&] { ticket = VertexMapStarting(context, buffer, 0, D3D11_MAP_WRITE_DISCARD); };
            if (n == 1) BusyOnOwner(begin);
            else begin();
            Check(ticket && cb->Unavailable() && captureRouting.ResourceGapEpoch(route.slot) != oldEpoch,
                "Map revokes prepared work before the real call");
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto hr = context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
            Check(SUCCEEDED(hr), "real dynamic constant Map");
            ConstantMapped(context, buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped, hr, ticket, false);
            const auto marker = static_cast<unsigned char>(0x80 + n);
            std::memset(mapped.pData, marker, width);
            CpuContentSubmission receipt;
            const auto freeze = [&] { receipt = CpuContentSubmission::Unmap(context, buffer, 0, true); };
            if (n == 2) BusyOnOwner(freeze);
            else freeze();
            Check(cb->Unavailable() && !cb->dynamicMap.Readable(), "CPU preparation cannot close the GPU interval");
            context->Unmap(buffer, 0);
            BusyOnOwner([&] { VertexUnmapped(context, buffer, 0); });
            if (receipt) receipt.Returned();
            Check(!cb->Unavailable() && cb->dynamicMap.Readable() && !captureRouting.Lost(route) &&
                !constantMapCount, "contended Unmap return preserves the live GPU reader");
            Check((cb->CpuWitnessCurrent() && cb->constant->published != 0 && !cb->constant->pending) == (n == 0),
                "a missed CPU witness cannot expose the previous sequence");
            context->CopyResource(readback.Get(), buffer);
            Check(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read driver CB bytes");
            const auto* data = static_cast<const unsigned char*>(mapped.pData);
            const bool exact = std::all_of(data, data + width, [marker](auto byte) { return byte == marker; });
            context->Unmap(readback.Get(), 0);
            Check(exact, "the complete game byte range reached the driver through each contention case");
        }
        if (width == 192)
        {
            std::thread wrongOwner([&] {
                ticket = VertexMapStarting(context, buffer, 0, D3D11_MAP_WRITE_DISCARD);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (SUCCEEDED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
                {
                    context->Unmap(buffer, 0);
                    VertexUnmapped(context, buffer, 0);
                }
            });
            wrongOwner.join();
            Check(!ticket && captureRouting.FirstLoss(route) == CaptureLoss::MapOwnership,
                "real foreign-thread Map does not obtain GPU read authority");
        }
    }
}
void PublicationRace()
{
    CaptureRouting routes;
    std::atomic_bool go{false}, done{false}, bad{false};
    std::atomic<unsigned> snapshots{0};
    std::thread reader([&] {
        while (!go.load()) std::this_thread::yield();
        while (!done.load()) if (const auto r = routes.Read())
        { ++snapshots; if (r.device != r.generation * 16 || r.context != r.device + 8) bad = true; }
    });
    std::thread failure([&] {
        while (!go.load()) std::this_thread::yield();
        while (!done.load()) routes.Lose(routes.Read(), CaptureLoss::WriteContention);
    });
    routes.Publish({16, 24, 1});
    go = true;
    while (!snapshots.load()) std::this_thread::yield();
    for (std::uint64_t generation = 2; generation <= 100000; ++generation)
        routes.Publish({generation * 16, generation * 16 + 8, generation});
    done = true; reader.join(); failure.join();
    Check(!bad && snapshots > 0, "concurrent ingress sees complete generation/device/context snapshots");
    routes.Publish({1600016, 1600024, 100001});
    const auto current = routes.Read();
    routes.Lose(99999, current.slot, CaptureLoss::FinishCommandList);
    Check(!routes.Lost() && routes.FirstLoss(current) == CaptureLoss::None,
          "late failure does not poison later publication");
    routes.Lose(current, CaptureLoss::SwapDeviceContextState);
    routes.Lose(current, CaptureLoss::ExecuteCommandList);
    routes.Lose(1, current.slot, CaptureLoss::ContextHooks);
    Check(routes.Lost() && routes.FirstLoss(current) == CaptureLoss::SwapDeviceContextState,
          "repeat and stale failures preserve the first cause of this generation");
    const CaptureRoute auxiliary{16, 24, 100002, 1};
    routes.Publish(auxiliary);
    routes.Lose(auxiliary, CaptureLoss::FinishCommandList);
    Check(routes.FirstLoss(auxiliary) == CaptureLoss::FinishCommandList &&
          routes.FirstLoss(current) == CaptureLoss::SwapDeviceContextState,
          "reason stays with its publication slot");
    routes.Clear(); Check(!routes.Read() && !routes.Lost(), "disabled publication admits no events");
}
void InputAuthority(Device& main)
{
    Fresh(main);
    auto& s = Store();
    struct Window
    {
        HWND handle = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", nullptr, WS_POPUP, 0, 0, 16, 16,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        ~Window() { if (handle) DestroyWindow(handle); }
    } first, second;
    Check(first.handle && second.handle, "create distinct same-process input roots");
    auto source = OwnerToken(main.device.Get(), main.context.Get());
    auto present = [&](HWND hwnd) { Present(main.device.Get(), main.context.Get(), 16, 16, source, hwnd); };
    present(first.handle);
    WaitForPreparation(s);
    present(first.handle);
    auto native = s.active;
    native->plan->enabled = true;
    std::uint64_t generation = 0;
    auto sample = [&](HWND hwnd, bool down, bool allow = true, bool focus = true) {
        OptiInput::KeyboardFrame frame;
        frame.generation = ++generation; frame.owner = hwnd; frame.thread = GetCurrentThreadId();
        frame.valid = true; frame.focused = focus; frame.down[VK_F1] = down;
        InputFrame(frame, allow);
    };
    sample(first.handle, false); // first usable sample establishes a baseline
    sample(second.handle, true);
    Check(native->accepting && !native->inputCount && !native->commands->pressed && s.inputInbox.rejected,
          "unrelated window cannot drive keys or shut down the interpreter");
    std::thread sampler([&] { sample(first.handle, true); }); sampler.join();
    Check(native->inputCount == 1 && !native->commands->pressed,
          "other-thread same-window snapshot queues without executing");
    present(first.handle);
    Check(native->commands->pressed == 1 && !native->inputCount, "serial Present consumes real edge exactly once");
    sample(first.handle, false);
    sample(first.handle, true, false); sample(first.handle, true, true, false);
    Check(native->commands->pressed == 1, "menu and background snapshots do not fire cycles");
    Check(s.observedRaster.Arm(10), "reserve the raster interpreter");
    sample(first.handle, true);
    Check(native->inputCount == 1 && native->commands->pressed == 1, "pending raster cannot consume a key edge");
    s.observedRaster.Clear();
    present(second.handle);
    Check(native->accepting && !native->inputCount && native->commands->pressed == 1,
          "native window transition drops queued old-window edges");
    sample(second.handle, true); sample(second.handle, true);
    Check(native->commands->pressed == 1, "held key on new window only seeds the edge baseline");
    sample(second.handle, false); sample(second.handle, true);
    Check(native->commands->pressed == 2 && native->accepting, "fresh press after handoff is accepted");

    sample(second.handle, false);
    s.nativePresentTicket = 11;
    for (unsigned i = 0; i <= native->inputPackets.size(); ++i) sample(second.handle, true);
    Check(native->inputCount == 1 && native->accepting, "overflow drops backlog without shutting down MI");
    s.nativePresentTicket = 0;
    present(second.handle);
    Check(native->commands->pressed == 2, "overflow baseline does not replay a pressed key");
    sample(second.handle, false); sample(second.handle, true);
    Check(native->commands->pressed == 3, "keys recover after overflow");
    Busy([&] { sample(second.handle, false); sample(second.handle, true); sample(second.handle, false); });
    Check(native->commands->pressed == 3, "contended producer cannot interpret its samples");
    present(second.handle); present(second.handle);
    Check(native->commands->pressed == 4, "contended short press and release survive until native consumption exactly once");
    Busy([&] { sample(second.handle, true); });
    present(first.handle); present(second.handle);
    Check(native->commands->pressed == 4, "pending ingress does not survive an owner switch");
    const auto releases = native->commands->releasedHolds;
    s.nativePresentTicket = 12;
    Busy([&] { for (unsigned i = 0; i < 65; ++i) sample(second.handle, true); });
    sample(second.handle, true);
    Check(native->commands->releasedHolds == releases, "inbox overflow cannot release holds inside native PRE/POST");
    s.nativePresentTicket = 0;
    present(second.handle);
    Check(native->commands->releasedHolds == releases + 1 && native->commands->pressed == 4,
          "inbox overflow releases holds and seeds a new baseline once");
    std::const_pointer_cast<NativePresentSource>(source)->live.store(false);
    sample(second.handle, false); sample(second.handle, true);
    Check(native->commands->pressed == 4 && !native->inputCount && native->accepting && !captureRouting.Lost(),
          "revoked Present source cannot authorize input or revoke graphics capture");
}
int main(int argc, char** argv)
{
    try
    {
        if (argc == 2 && std::strcmp(argv[1], "--texture-only") == 0)
        {
            Device owner;
            return TextureEventTracking(owner) ? 0 : 1;
        }
        CheckWindowCollision();
        Device main, auxiliary;
        RasterReturnContention(main); StreamBindingContention(main);
        DeviceAndPresent(main, auxiliary); LiveSelection(main); Events(main, auxiliary); ProvisionalOrder(main, auxiliary);
        StaleMapsAndReturns(main); ConstantWitnessContention(main); DefaultConstantBindingContention(main);
        ResourceTrackingContention(main); ApmiGapDiagnostics(main);
        ApmiKnownOwnerWrites(main); DynamicConstantContention(main); DynamicSkinningInputContention(main);
        InputAuthority(main); PublicationRace();
        if (!TextureEventTracking(main)) return 1;
        std::printf("PASS: %u production routing/content checks; 100000 concurrent publications\n", checks);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL after %u checks: %s\n", checks, error.what()); return 1;
    }
}
