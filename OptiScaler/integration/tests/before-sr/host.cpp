// Real pinned ReShade core, WARP and production owned-stage implementation.
// Hidden test windows only; no game, injector, user preset or launcher access.
#include "pch.h"
#include <integration/HoYoShade.h>
#include <integration/HoYoShadeExternalState.h>
#include <integration/HoYoShadeFilterTiming.h>
#include <integration/HoYoShadeIndirectSignature.h>
#include <runtime/NativeObjectContracts.h>
#include <d3dcompiler.h>
#include <integration/HoYoShadeNaturalAssociation.h>
#include <integration/HoYoShadeApi.h>
#include <integration/HoYoShadeBridgeDepth.h>
#include <integration/HoYoShadeDepth.h>
#include <integration/HoYoShadeEditor.h>
#include <integration/HoYoShadeOwnedRuntime.h>
#include <d3d11_4.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <cstring>
#include <source_location>
using Microsoft::WRL::ComPtr;
namespace api = reshade::api;
unsigned checks = 0;
#ifdef F6_TEST_MXAO_GATHER
constexpr unsigned Width = 1280, Height = 800;
#else
constexpr unsigned Width = 192, Height = 128;
#endif
class ListAlias final : public ID3D12CommandList
{
    ComPtr<ID3D12GraphicsCommandList> native;
    std::atomic<ULONG> refs{1};
public:
    unsigned identityQueries = 0;
    explicit ListAlias(ID3D12GraphicsCommandList* list) : native(list) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** output) override {
        ++identityQueries;
        if (!output) return E_POINTER;
        *output = nullptr;
        if (iid == NativeObjectContracts::Streamline) return native->QueryInterface(__uuidof(IUnknown),output);
        if (iid != __uuidof(IUnknown) && iid != __uuidof(ID3D12Object) && iid != __uuidof(ID3D12DeviceChild) && iid != __uuidof(ID3D12CommandList)) return E_NOINTERFACE;
        *output = static_cast<ID3D12CommandList*>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { const auto count = --refs; if (!count) delete this; return count; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT* size, void* data) override { return native->GetPrivateData(guid,size,data); }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT size, const void* data) override { return native->SetPrivateData(guid,size,data); }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown* data) override { return native->SetPrivateDataInterface(guid,data); }
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR name) override { return native->SetName(name); }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID iid, void** out) override { return native->GetDevice(iid,out); }
    D3D12_COMMAND_LIST_TYPE STDMETHODCALLTYPE GetType() override { return native->GetType(); }
};
void Check(bool ok, const char* message) { std::atomic_ref{checks}.fetch_add(1, std::memory_order_relaxed); if (!ok) throw std::runtime_error(message); }
void Hr(HRESULT hr, const std::source_location& at = std::source_location::current()) { if (FAILED(hr)) { std::printf("HRESULT %08lx at %s:%u %s\n", hr, at.file_name(), at.line(), at.function_name()); throw std::runtime_error("WARP operation failed"); } }
template<class Function> Function Export(HMODULE module, const char* name) {
    auto value = reinterpret_cast<Function>(GetProcAddress(module, name)); Check(value != nullptr, name); return value;
}
HMODULE LoadPinnedCore(const std::filesystem::path& root) {
    wchar_t path[32768]{};
    const auto length = GetEnvironmentVariableW(L"F6_TEST_RESHADE_CORE_PATH", path, DWORD(std::size(path)));
    Check(length && length < std::size(path), "explicit pinned core path is required");
    const std::filesystem::path corePath(path);
    Check(corePath.is_absolute() && std::filesystem::is_regular_file(corePath), "pinned core path must be an absolute file");
    Check(root.is_absolute() && std::filesystem::is_regular_file(root / "ReShade.ini"), "fixture must have its own ReShade.ini");
    Check(SetEnvironmentVariableW(L"RESHADE_BASE_PATH_OVERRIDE", root.c_str()), "set private ReShade base directory");
    for (const auto name : {L"RESHADE_DISABLE_GRAPHICS_HOOK", L"RESHADE_DISABLE_LOADING_CHECK",
                           L"RESHADE_DISABLE_INPUT_HOOK", L"RESHADE_DISABLE_NETWORK_HOOK"})
        Check(SetEnvironmentVariableW(name, L"1"), "set fixture hook isolation");
    const auto core = LoadLibraryW(corePath.c_str());
    if (!core) std::printf("LoadLibrary error %lu\n", GetLastError());
    Check(core != nullptr, "load pinned core in place");
    const auto loadedLength = GetModuleFileNameW(core, path, DWORD(std::size(path)));
    Check(loadedLength && loadedLength < std::size(path) && std::filesystem::equivalent(path, corePath),
          "loaded core has the requested identity path");
    char base[32768]{};
    size_t baseLength = sizeof(base);
    Export<HoYoShade::CoreApi::GetBasePath>(core, "ReShadeGetBasePath")(base, &baseLength);
    Check(*base && baseLength < sizeof(base) && std::filesystem::equivalent(std::filesystem::u8path(base), root),
          "pinned core uses the fixture directory, not its installation directory");
    std::printf("pinned core loaded in place: %ls; fixture base: %ls\n", corePath.c_str(), root.c_str());
    return core;
}
void Wait(ID3D12Fence* fence, uint64_t value, const std::source_location& at = std::source_location::current()) {
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr); Check(event != nullptr, "completion event");
    Hr(fence->SetEventOnCompletion(value, event));
    const auto result = WaitForSingleObject(event, 10000); CloseHandle(event);
    const auto completed = fence->GetCompletedValue();
    if (result != WAIT_OBJECT_0 || completed == UINT64_MAX || completed < value)
        std::printf("Wait failed at %s:%u result=%lu completed=%llu want=%llu\n",
                    at.file_name(), at.line(), result, completed, value);
    Check(result == WAIT_OBJECT_0 && completed != UINT64_MAX && completed >= value, "actual GPU completion");
}
struct TestDepthReader final : HoYoShade::Depth::Reader {
    HoYoShade::Depth::Access expected;
    ComPtr<ID3D12Resource> resource;
    ComPtr<ID3D12Fence> completion;
    uint64_t completedValue = 0;
    bool quarantined = false;
    bool Validate(const HoYoShade::Depth::Access& a) const noexcept override {
        return !quarantined && a.resource == resource.Get() && a.queue == expected.queue &&
            a.readyFence == expected.readyFence && a.readyValue == expected.readyValue &&
            a.owner == expected.owner && a.generation == expected.generation && a.frame == expected.frame && a.epoch == expected.epoch;
    }
    bool BindCompletion(ID3D12Fence* fence, uint64_t value) noexcept override {
        if (!fence || !value || value == UINT64_MAX || fence->GetCompletedValue() == UINT64_MAX || completion) return false;
        completion = fence; completedValue = value; return true;
    }
    void Quarantine() noexcept override { quarantined = true; }
};
unsigned DirectDepthValue(unsigned x, unsigned y, unsigned pattern) {
    return 16 + (4 * y / Height) * 24 + (x >= Width / 2 ? 12 : 0) + (pattern & 1) * 8;
}
struct Host {
    ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D11Device> device11; ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> inputColor11;
    ComPtr<ID3D11ShaderResourceView> inputView11;
    ComPtr<IDXGISwapChain1> chain; HWND window = nullptr;
    ComPtr<ID3D12InfoQueue> info;
    ComPtr<ID3D12Device> device; ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator; ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> color, upload, readback, depth[2], depthUpload, observedNormals, observedMxaoDepth;
    bool useDepth = false, typelessInput = false, partialInput = false, reversedInput = false;
    bool directDepthProbe = false, shareDepthRead = false, inputDepthFlipped = false, bottomUpUpload = false;
    unsigned char alpha = 255, red = 32;
    bool ownedFormatsTyped = true;
    unsigned ownedFormatObservations = 0;
    unsigned privateTargetFrames = 0, externalTargetFrames = 0;
    unsigned pattern = 0; ComPtr<ID3D12Fence> done;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}; uint64_t serial = 0;
    api::effect_runtime* natural = nullptr;
    using Update = void (*)(api::effect_runtime*); Update update = nullptr;
    using Destroy = void (*)(api::effect_runtime*); Destroy destroy = nullptr;
    explicit Host(HMODULE core, const std::filesystem::path& config, bool depthEnabled = false, bool typeless = false,
        bool createNatural = true, bool hardware = false)
        : useDepth(depthEnabled), typelessInput(typeless) {
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        if (hardware) {
            ComPtr<IDXGIFactory6> preferences;
            Hr(factory.As(&preferences));
            Hr(preferences->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)));
            DXGI_ADAPTER_DESC1 identity{}; Hr(adapter->GetDesc1(&identity));
            Check(!(identity.Flags & DXGI_ADAPTER_FLAG_SOFTWARE), "real hardware adapter");
            std::printf("depth probe adapter=%ls vendor=%04x device=%04x\n", identity.Description, identity.VendorId, identity.DeviceId);
        } else Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
        constexpr D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0};
        Hr(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, levels, 1, D3D11_SDK_VERSION, &device11, nullptr, &context));
        if (typelessInput) {
            D3D11_TEXTURE2D_DESC input{};
            input.Width = Width; input.Height = Height;
            input.MipLevels = input.ArraySize = input.SampleDesc.Count = 1;
            input.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS; input.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            Hr(device11->CreateTexture2D(&input, nullptr, &inputColor11));
            D3D11_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            view.Texture2D.MipLevels = 1;
            Hr(device11->CreateShaderResourceView(inputColor11.Get(), &view, &inputView11));
        }
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
        Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        device.As(&info);
        D3D12_COMMAND_QUEUE_DESC q{}; Hr(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
        Hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))); Hr(list->Close());
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&done)));
        WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"F6BeforeSrWarp";
        RegisterClassW(&wc); window = CreateWindowExW(0, wc.lpszClassName, L"F6 GPU fixture", WS_POPUP, 0, 0, Width, Height, nullptr, nullptr, wc.hInstance, nullptr);
        Check(window != nullptr, "hidden source window");
        DXGI_SWAP_CHAIN_DESC1 sc{}; sc.Width = Width; sc.Height = Height; sc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sc.SampleDesc.Count = 1; sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sc.BufferCount = 2; sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        Hr(factory->CreateSwapChainForHwnd(device11.Get(), window, &sc, nullptr, nullptr, &chain));
        ComPtr<ID3D11Device> chainDevice; Hr(chain->GetDevice(IID_PPV_ARGS(&chainDevice)));
        std::printf("natural creation api=%x device=%p chain_device=%p context=%p chain=%p config=%s\n",
            static_cast<unsigned>(api::device_api::d3d11), device11.Get(), chainDevice.Get(), context.Get(), chain.Get(), config.string().c_str()); std::fflush(stdout);
        auto create = Export<HoYoShade::CoreApi::CreateEffectRuntime>(core, "ReShadeCreateEffectRuntime");
        update = Export<Update>(core, "ReShadeUpdateAndPresentEffectRuntime"); destroy = Export<Destroy>(core, "ReShadeDestroyEffectRuntime");
        if (createNatural) {
            const auto created = create(api::device_api::d3d11, chainDevice.Get(), context.Get(), chain.Get(), config.string().c_str(), &natural);
            std::printf("natural creation result=%d runtime=%p error=%lu\n", created, natural, GetLastError()); std::fflush(stdout);
            Check(created && natural, "real DX11 natural runtime");
        }
        HoYoShade::RegisterBridgeSource(this, chain.Get(), device11.Get());
        D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{}; desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; desc.Width = Width; desc.Height = Height;
        desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1; desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        if (typelessInput) desc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&color)));
        if (useDepth) {
            auto depthDesc = desc; depthDesc.Format = DXGI_FORMAT_R32_FLOAT;
            for (auto& input : depth) Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
                &depthDesc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&input)));
        }
        uint64_t bytes = 0; device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &bytes);
        desc = {}; desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width = bytes; desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)));
        if (useDepth) Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&depthUpload)));
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)));
    }
    ~Host() { HoYoShade::ForgetBridgeSource(this); if (natural) destroy(natural); if (window) DestroyWindow(window); }
    void Begin() { Hr(allocator->Reset()); Hr(list->Reset(allocator.Get(), nullptr)); HoYoShade::ExternalState::Reset(list.Get(),nullptr); }
    void Submit(bool wait = true) {
        const auto closed=list->Close();
        if(FAILED(closed) && info) {
            for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<unsigned char> bytes(size);auto* message=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
                if(SUCCEEDED(info->GetMessage(i,message,&size)) && message->Severity<=D3D12_MESSAGE_SEVERITY_WARNING)std::fprintf(stderr,"D3D12 %s\n",message->pDescription);}
        }
        Hr(closed);
        ID3D12CommandList* commands[]{list.Get()};
        auto use=HoYoShade::ExternalBatch::Submissions().Begin(queue.Get(),1,commands);
        queue->ExecuteCommandLists(1, commands);
        if(use) use.Submitted(queue.Get());
        Hr(queue->Signal(done.Get(), ++serial));
        if (wait) Wait(done.Get(), serial);
    }
    void Upload(bool wait = true, bool leaveOpen = false) {
        unsigned char* mapped = nullptr; Hr(upload->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
        for (unsigned y = 0; y < Height; ++y) for (unsigned x = 0; x < Width; ++x) {
            auto* p = mapped + y * footprint.Footprint.RowPitch + x * 4;
            p[0] = red; p[1] = p[2] = 32; p[3] = alpha;
        }
        upload->Unmap(0, nullptr); Begin();
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{}; src.pResource = upload.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; src.PlacedFootprint = footprint;
        dst.pResource = color.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        if (useDepth) {
            unsigned char* depthBytes = nullptr; Hr(depthUpload->Map(0, nullptr, reinterpret_cast<void**>(&depthBytes)));
            for (unsigned y = 0; y < Height; ++y) for (unsigned x = 0; x < Width; ++x) {
                const auto sourceY = bottomUpUpload ? Height - 1 - y : y;
                const float value = directDepthProbe ? DirectDepthValue(x, sourceY, pattern) / 255.0f :
                    (((x < Width/3) != (y < Height/2)) != bool(pattern & 1) ? 0.25f : 0.75f);
                std::memcpy(depthBytes + y*footprint.Footprint.RowPitch + x*4, &value, 4);
            }
            depthUpload->Unmap(0, nullptr);
            src.pResource = depthUpload.Get(); src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32_FLOAT;
            dst.pResource = depth[pattern & 1].Get(); list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }
        if(!leaveOpen) Submit(wait);
    }
    void QueueRead(bool wait) {
        Begin(); D3D12_TEXTURE_COPY_LOCATION src{}, dst{}; src.pResource = color.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = readback.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = footprint;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Submit(wait);
    }
    unsigned Read() {
        QueueRead(true);
        return ReadPixels();
    }
    unsigned ReadPixels() {
        unsigned char* mapped = nullptr; Hr(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped))); const auto red = mapped[0];
        for (unsigned y = 0; y < Height; ++y) for (unsigned x = 0; x < Width; ++x) {
            auto* p = mapped + y * footprint.Footprint.RowPitch + x * 4;
            Check(p[0] == red, "effect covers every SR input pixel");
            if (typelessInput && !useDepth) Check(p[1] == 32 && p[2] == 32 && p[3] == alpha,
                "typed working copies preserve untouched channels and source alpha");
        }
        readback->Unmap(0, nullptr); return red;
    }
    void CheckPartialColor() {
        Begin(); D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = color.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = readback.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = footprint; list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr); Submit();
        unsigned char* mapped = nullptr; Hr(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
        for (unsigned y = 0; y < Height; ++y) for (unsigned x = 0; x < Width; ++x) {
            auto* p = mapped + y * footprint.Footprint.RowPitch + x * 4;
            const auto expected = x >= 8 && x < Width - 8 && y >= 3 && y < Height - 3 ? 64 : 32;
            Check(p[0] == expected && p[1] == 32 && p[2] == 32 && p[3] == alpha,
                "bounded typeless copyback touches only the selected rectangle and preserves alpha");
        }
        readback->Unmap(0, nullptr);
    }
    void ObserveTextures(api::effect_runtime* runtime, api::resource_view rtv) {
        if (!rtv.handle || runtime->get_device()->get_api() != api::device_api::d3d12 ||
            runtime->get_device()->get_native() != reinterpret_cast<uint64_t>(device.Get())) return;
        if (runtime->get_device()->get_resource_from_view(rtv) == runtime->get_current_back_buffer()) ++privateTargetFrames;
        else ++externalTargetFrames;
        if (typelessInput) {
            const auto desc = runtime->get_device()->get_resource_desc(runtime->get_current_back_buffer());
            ownedFormatsTyped &= desc.texture.format == api::format::r8g8b8a8_unorm;
            ++ownedFormatObservations;
        }
        runtime->enumerate_texture_variables(nullptr, [&](auto* r, auto variable) {
            char name[256]{}; r->get_texture_variable_name(variable,name);
            const std::string_view key(name);
            if (key.ends_with("ZSrc")) {
                char effect[256]{}; r->get_texture_variable_effect_name(variable,effect);
                if (std::string_view(effect) == "MartysMods_MXAO.fx") {
                    api::resource_view srv{}, srgb{}; r->get_texture_binding(variable,&srv,&srgb);
                    const auto resource = r->get_device()->get_resource_from_view(srv);
                    observedMxaoDepth = reinterpret_cast<ID3D12Resource*>(resource.handle);
                }
            }
            if (!key.ends_with("NormalsTexV4") || key.ends_with("GeoNormalsTexV4")) return;
            api::resource_view srv{}, srgb{}; r->get_texture_binding(variable,&srv,&srgb);
            const auto resource = r->get_device()->get_resource_from_view(srv);
            static unsigned reports=0;
            if(reports++<8){char effect[256]{};r->get_texture_variable_effect_name(variable,effect);std::printf("LP normal observation effect=%s name=%s resource=%llx\n",effect,name,resource.handle);}
            if (resource.handle) observedNormals = reinterpret_cast<ID3D12Resource*>(resource.handle);
        });
    }
    uint64_t ReadNormals() {
        Check(observedNormals != nullptr,"actual LP normals resource reflected");
        const auto desc=observedNormals->GetDesc();
        Check(desc.Format==DXGI_FORMAT_R16G16_UNORM && desc.Width==Width && desc.Height==Height,"LP normals texture contract");
        Begin(); D3D12_RESOURCE_BARRIER barrier{}; barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource=observedNormals.Get(); barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore=HoYoShade::Depth::ShaderRead; barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1,&barrier);
        D3D12_TEXTURE_COPY_LOCATION src{},dst{}; src.pResource=observedNormals.Get(); src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource=readback.Get(); dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint=footprint;
        dst.PlacedFootprint.Footprint.Format=desc.Format; list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter); list->ResourceBarrier(1,&barrier); Submit();
        unsigned char* mapped=nullptr; Hr(readback->Map(0,nullptr,reinterpret_cast<void**>(&mapped)));
        uint64_t hash=14695981039346656037ull; unsigned nonzero=0;
        for(unsigned y=0;y<Height;++y)for(unsigned x=0;x<Width*4;++x){auto v=mapped[y*footprint.Footprint.RowPitch+x];nonzero+=v!=0;hash=(hash^v)*1099511628211ull;}
        std::printf("LP normals nonzero=%u hash=%llx first=%u,%u,%u,%u\n",nonzero,hash,mapped[0],mapped[1],mapped[2],mapped[3]);
        readback->Unmap(0,nullptr); Check(nonzero>Width*Height,"LP normals contain real GPU data");
        return hash;
    }
    unsigned MxaoDarkenedPixels(unsigned sourceRed) {
        unsigned char* mapped=nullptr; Hr(readback->Map(0,nullptr,reinterpret_cast<void**>(&mapped))); unsigned darkened=0;
        for(unsigned y=0;y<Height;++y)for(unsigned x=0;x<Width;++x){const auto r=mapped[y*footprint.Footprint.RowPitch+x*4];darkened+=r<sourceRed;}
        readback->Unmap(0,nullptr);
        std::printf("MXAO darkened=%u source_red=%u\n", darkened, sourceRed);
        return darkened;
    }
    void CheckMxaoPixels() {
        QueueRead(true);
        Check(MxaoDarkenedPixels(red)>0,"actual MXAO darkens SR input pixels with supplied depth");
    }
    unsigned MxaoDepthMismatches(bool mirrored) {
        Check(observedMxaoDepth != nullptr, "compiled MXAO ZSrc reflected");
        const auto desc = observedMxaoDepth->GetDesc();
        Check(desc.Format == DXGI_FORMAT_R16_FLOAT && desc.Width == Width && desc.Height == Height,
            "MXAO depth uses current render extent");
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT depthFootprint{};
        device->GetCopyableFootprints(&desc, 0, 1, 0, &depthFootprint, nullptr, nullptr, nullptr);
        Begin();
        D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {observedMxaoDepth.Get(), 0, HoYoShade::Depth::ShaderRead, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = observedMxaoDepth.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = readback.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = depthFootprint;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(1, &barrier); Submit();
        unsigned char* mapped = nullptr; Hr(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
        unsigned mismatches = 0;
        constexpr unsigned tiles = 4;
        for (unsigned y = 0; y < Height; ++y) for (unsigned x = 0; x < Width; ++x) {
            const unsigned tiledX = x % tiles * (Width / tiles) + x / tiles;
            const unsigned tiledY = y % tiles * (Height / tiles) + y / tiles;
            uint16_t bits = 0;
            std::memcpy(&bits, mapped + tiledY * depthFootprint.Footprint.RowPitch + 2 * tiledX, sizeof(bits));
            const auto sceneY = mirrored ? Height - 1 - y : y;
            const float effective = 1.0f - DirectDepthValue(x, sceneY, pattern) / 255.0f;
            const float expected = 1.0f + 1000.0f * effective / (1000.0f - 999.0f * effective);
            const float actual = DirectX::PackedVector::XMConvertHalfToFloat(bits);
            if (!(std::abs(actual - expected) < 0.02f) && ++mismatches == 1)
                std::printf("MXAO ZSrc first mismatch at %u,%u expected=%f actual=%f\n", x, y, expected, actual);
        }
        readback->Unmap(0, nullptr);
        return mismatches;
    }
    void CheckDepthPixels(bool reversed = false, bool flipped = false) {
        Begin(); D3D12_TEXTURE_COPY_LOCATION src{}, dst{}; src.pResource = color.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = readback.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = footprint;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr); Submit();
        unsigned char* mapped = nullptr; Hr(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
        for (unsigned y = 0; y < Height; ++y) for (unsigned x = 0; x < Width; ++x) {
            const auto sourceY = flipped ? Height - 1 - y : y;
            const auto expected = ((((x < Width/3) != (sourceY < Height/2)) != bool(pattern & 1)) != reversed) ? 64u : 191u;
            Check(mapped[y*footprint.Footprint.RowPitch+x*4] == expected, "same-frame asymmetric depth pixels and Y orientation");
        }
        readback->Unmap(0, nullptr);
    }
    void CheckDirectDepthPixels(bool compiledFlip, bool missing = false) {
        QueueRead(true);
        unsigned char* mapped = nullptr; Hr(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
        for (unsigned y = 0; y < Height; ++y) for (unsigned x = 0; x < Width; ++x) {
            const auto* pixel = mapped + y * footprint.Footprint.RowPitch + x * 4;
            const auto raw = DirectDepthValue(x, Height - 1 - y, pattern);
            const auto scene = 255 - DirectDepthValue(x, compiledFlip ? y : Height - 1 - y, pattern);
            Check(pixel[0] == (missing ? 0 : raw), "ReShade reads the physically flipped current depth texture");
            Check(pixel[1] == (missing ? 0 : scene), "compiled Y and reversed-Z macros address current scene depth");
            Check(pixel[2] == (missing ? 0 : 255), "depth uniforms are valid during effect draw and clear when depth is absent");
        }
        readback->Unmap(0, nullptr);
    }
    void NaturalPixels(bool suppress, bool expectedSuppression, bool worker = false) {
        // The exported update invokes the real runtime draw. Event facts are
        // supplied explicitly because this host disables backend interception.
        ComPtr<ID3D11Texture2D> back = reinterpret_cast<ID3D11Texture2D*>(natural->get_current_back_buffer().handle);
        ComPtr<ID3D11RenderTargetView> rtv; Hr(device11->CreateRenderTargetView(back.Get(), nullptr, &rtv));
        constexpr float clear[]{32.0f / 255, 32.0f / 255, 32.0f / 255, 1};
        context->ClearRenderTargetView(rtv.Get(), clear);
        bool suppressed = false;
        if (suppress) {
            const auto invoke = [&] { suppressed = HoYoShade::Testing::BeforePresent(natural, chain.Get()); };
            if (worker) { std::thread thread(invoke); thread.join(); } else invoke();
        }
        Check(suppressed == expectedSuppression, "exact registered source placement, including worker delivery");
        update(natural);
        D3D11_TEXTURE2D_DESC desc{}; back->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = desc.MiscFlags = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging; Hr(device11->CreateTexture2D(&desc, nullptr, &staging));
        context->CopyResource(staging.Get(), back.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{}; Hr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        const auto expected = expectedSuppression ? 32u : 64u;
        std::printf("natural probe suppression=%d worker=%d actual_red=%u expected=%u effects_enabled=%d\n",
            suppressed, worker, static_cast<unsigned char*>(mapped.pData)[0], expected, natural->get_effects_state()); std::fflush(stdout);
        for (unsigned y = 0; y < Height; ++y) for (unsigned x = 0; x < Width; ++x) {
            const auto red=static_cast<unsigned char*>(mapped.pData)[y * mapped.RowPitch + x * 4];
            if(red!=expected) std::fprintf(stderr,"natural pixel mismatch x=%u y=%u red=%u expected=%u size=%ux%u\n",
                x,y,red,expected,desc.Width,desc.Height);
            Check(red == expected,"natural Present pixels obey BeforeSR placement");
        }
        context->Unmap(staging.Get(), 0);
        std::printf("natural suppression=%d worker=%d red=%u\n", suppressed, worker, expected); std::fflush(stdout);
    }
    enum class Input { Normal, MissingDepth, WrongFrame, WrongFormat, ReverseZ, UnknownColor,
        WrongColorResource, WrongColorFrame, WrongColorView, MissingColorDeclaration, NeoSourceValues };
    HoYoShade::StageResult Filter(uint64_t frame, Input fixture = Input::Normal, bool wait = true) {
        HoYoShade::BeginBeforeSrSource(context.Get(), 1);
        HoYoShade::NaturalAssociation::Source::Scope source(HoYoShade::CaptureBridgeSource(device11.Get(), 1));
        Check(source.Get() != nullptr, "current source proof"); HoYoShade::BindNaturalSource(source.Get());
        const auto& identity = source.Get()->Observation(); HoYoShade::ColorEndpoint endpoint;
        endpoint.stage = HoYoShade::Stage::BeforeSr; endpoint.color = color.Get(); endpoint.queue = queue.Get(); endpoint.ready = {queue.Get(), done.Get(), serial};
        endpoint.width = Width; endpoint.height = Height; endpoint.stateKnown = true; endpoint.sdr = fixture != Input::UnknownColor;
        endpoint.state = D3D12_RESOURCE_STATE_COMMON; endpoint.stream = 1; endpoint.generation = identity.generation; endpoint.frame = identity.frame;
        endpoint.naturalSource = source.Get(); endpoint.naturalContract = HoYoShade::NaturalSourceContract::BeforeSrInput;
        endpoint.naturalDevice = identity.sourceDevice; endpoint.naturalBackbuffer = identity.buffer;
        if (typelessInput) {
            // Independent real-core fixture declaration. Producer query and
            // SharedInputRead identity admission are covered by BeforeSrInputTests.
            D3D11_TEXTURE2D_DESC storage{}; inputColor11->GetDesc(&storage);
            D3D11_SHADER_RESOURCE_VIEW_DESC view{}; inputView11->GetDesc(&view);
            if (fixture == Input::WrongColorView) view.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            const auto formats = HoYoShade::ColorContract::ResolveInput(storage.Format, view.Format, color->GetDesc().Format);
            if (partialInput) {
                endpoint.colorX = 8; endpoint.colorY = 3;
                endpoint.width = Width - 16; endpoint.height = Height - 6;
            }
            if (fixture != Input::MissingColorDeclaration)
                endpoint.declaredInput = HoYoShade::ColorContract::DeclaredInput::Bind(formats, endpoint);
            if (fixture == Input::WrongColorResource) endpoint.declaredInput.color = upload.Get();
            if (fixture == Input::WrongColorFrame) ++endpoint.declaredInput.frame;
        }
        if (fixture == Input::NeoSourceValues) {
            const auto storage = color->GetDesc().Format;
            endpoint.sdr = false;
            endpoint.colorMode = HoYoShade::ColorMode::SourceValuesBeforeSr;
            endpoint.requiresNeoSourceValues = true;
            endpoint.declaredInput = HoYoShade::ColorContract::DeclaredInput::Bind(
                HoYoShade::ColorContract::ResolveInput(storage, DXGI_FORMAT_R8G8B8A8_UNORM, storage,
                    HoYoShade::ColorContract::Domain::SourceValues), endpoint);
        }
        std::shared_ptr<TestDepthReader> reader;
        if (useDepth && fixture != Input::MissingDepth) {
            auto& input = endpoint.depth; input.resource = depth[pattern & 1].Get(); input.typedFormat = DXGI_FORMAT_R32_FLOAT;
            input.width = Width; input.height = Height; input.stateKnown = input.directionKnown = true;
            input.reversed = reversedInput || fixture == Input::ReverseZ;
            input.sharedShaderRead = shareDepthRead;
            input.yFlipped = inputDepthFlipped;
            if (fixture == Input::WrongFormat) input.typedFormat = DXGI_FORMAT_R16_UNORM;
            input.queue = queue.Get(); input.readyFence = done.Get(); input.readyValue = serial;
            input.owner = endpoint.stream; input.generation = endpoint.generation; input.frame = endpoint.frame; input.epoch = 1;
            reader = std::make_shared<TestDepthReader>(); reader->resource = input.resource; reader->expected = input;
            input.reader = reader;
            if (fixture == Input::WrongFrame) ++input.frame;
        }
        auto result = HoYoShade::RenderStage(endpoint);
        if (wait && result.Submitted()) Wait(result.completion.fence.Get(), result.completion.value);
        if (result.depthAvailable) Check(reader && reader->completion == result.completion.fence && !reader->quarantined &&
            reader->completedValue == result.completion.value, "real depth reader completion");
        std::printf("attempt=%llu reason=%s submitted=%d effects=%d\n", frame, HoYoShade::Text(result.reason), result.Submitted(), result.EffectsExecuted()); std::fflush(stdout);
        return result;
    }
};
unsigned dx11Inits = 0, dx12Inits = 0, liveRuntimes = 0, peakRuntimes = 0, destroys = 0;
unsigned managedReloads = 0;
unsigned allRuntimeReloads = 0;
api::effect_runtime* managedRuntime = nullptr;
void RuntimeInit(api::effect_runtime* r) {
    ++liveRuntimes;
    peakRuntimes = (std::max)(peakRuntimes, liveRuntimes);
    if (r->get_device()->get_api() == api::device_api::d3d11) ++dx11Inits;
    if (r->get_device()->get_api() == api::device_api::d3d12) { ++dx12Inits; managedRuntime = r; }
}
void RuntimeDestroy(api::effect_runtime*) { --liveRuntimes; ++destroys; }
void RuntimeReload(api::effect_runtime* r) { ++allRuntimeReloads; if (r == managedRuntime) ++managedReloads; }
Host* observedHost = nullptr;
void Finished(api::effect_runtime* runtime,api::command_list*,api::resource_view rtv,api::resource_view) { if(observedHost) observedHost->ObserveTextures(runtime,rtv); }

void CheckMxaoDepth(Host& host) {
    using HoYoShade::Depth::Transform;
    host.directDepthProbe = host.reversedInput = host.shareDepthRead = true;
    D3D11_TEXTURE2D_DESC sourceDesc{};
    sourceDesc.Width = Width; sourceDesc.Height = Height; sourceDesc.Format = DXGI_FORMAT_R32_FLOAT;
    sourceDesc.MipLevels = sourceDesc.ArraySize = sourceDesc.SampleDesc.Count = 1;
    ComPtr<ID3D11Texture2D> ngxDepth, differentNgxDepth;
    Hr(host.device11->CreateTexture2D(&sourceDesc, nullptr, &ngxDepth));
    Hr(host.device11->CreateTexture2D(&sourceDesc, nullptr, &differentNgxDepth));
    auto bridge = std::make_shared<interop::SharedInputRead>(+[]() noexcept {});
    bridge->sourceDepth11 = ngxDepth; bridge->depth = host.depth[0];
    bridge->queue = host.queue; bridge->ready = host.done;
    bridge->readyValue = bridge->stream = bridge->generation = bridge->frame = bridge->cacheFrame = 1;
    const auto admit = [&](ID3D11Resource* original, ID3D12Resource* translated) {
        return HoYoShade::Depth::FromBridge(bridge, original, translated, Width, Height, true, true);
    };
    Check(admit(ngxDepth.Get(), host.depth[0].Get()).resource == host.depth[0].Get(), "exact current NGX bridge depth admitted");
    Check(!admit(differentNgxDepth.Get(), host.depth[0].Get()).resource, "same-sized unrelated original NGX depth rejected");
    Check(!admit(ngxDepth.Get(), host.depth[1].Get()).resource, "same-sized unrelated translated NGX depth rejected");
    uint64_t frame = 0;
    const auto settle = [&](bool compiledFlip, bool mirrored, unsigned priorReloads = 0) {
        const auto deadline = GetTickCount64() + 60000;
        while (GetTickCount64() < deadline) {
            host.observedMxaoDepth.Reset();
            host.Upload();
            const auto result = host.Filter(++frame);
            Check(!result.Uncertain(), "MXAO depth runs on the owned queue");
            if (result.EffectsExecuted() && managedReloads > priorReloads) {
                Check(result.techniques == 1 && result.depthAvailable, "actual MXAO samples current depth");
                const bool filterFlip = HoYoShade::Testing::filterDepthFlipY;
                const bool transform = (host.inputDepthFlipped != filterFlip) != compiledFlip;
                Check(result.depthTransform == (transform ? Transform::FlipY : Transform::None) &&
                    result.depthSamplesSource == transform, "MXAO uses the expected direct or copied depth direction");
                const unsigned mismatches = host.MxaoDepthMismatches(mirrored);
                std::printf("MXAO ZSrc pattern=%u source_y=%d filter_y=%d shader_y=%d mirrored=%d mismatches=%u of %u\n",
                    host.pattern, host.inputDepthFlipped, filterFlip, compiledFlip, mirrored, mismatches, Width * Height);
                Check(mismatches == 0, "actual MXAO depth pixels match the expected scene orientation");
                return;
            }
            Sleep(10);
        }
        throw std::runtime_error("MXAO did not compile and execute");
    };
    settle(true, false);
    host.bottomUpUpload = host.inputDepthFlipped = true;
    host.pattern = 1;
    HoYoShade::Testing::filterDepthFlipY = true;
    settle(true, true);
    HoYoShade::Testing::filterDepthFlipY = false;
    settle(true, false);
    const auto priorReload = managedReloads;
    managedRuntime->set_preprocessor_definition_for_effect("MartysMods_MXAO.fx", "RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN", "0");
    managedRuntime->reload_effect_next_frame("MartysMods_MXAO.fx");
    host.pattern = 0;
    settle(false, false, priorReload);
    if (host.info) for (UINT64 index = 0; index < host.info->GetNumStoredMessages(); ++index) {
        SIZE_T size = 0; Hr(host.info->GetMessage(index, nullptr, &size));
        std::vector<unsigned char> storage(size);
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        Hr(host.info->GetMessage(index, message, &size));
        if (message->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) std::fprintf(stderr, "D3D12 %s\n", message->pDescription);
        Check(message->Severity > D3D12_MESSAGE_SEVERITY_ERROR, "MXAO depth D3D12 validation");
    }
    HoYoShade::RetirePhysicalOutput(1);
    std::printf("PASS real MXAO ZSrc provenance: %u checks\n", checks);
}

void CheckDirectDepth(Host& host) {
    using HoYoShade::Depth::Transform;
    host.directDepthProbe = host.reversedInput = true;
    uint64_t frame = 0;
    const auto settle = [&](bool compiledFlip) {
        host.inputDepthFlipped = !compiledFlip;
        for (const bool direct : {true, false}) {
            host.shareDepthRead = direct;
            host.pattern = direct ? 0 : 1;
            const auto deadline = GetTickCount64() + 60000;
            for (;;) {
                host.Upload();
                const auto result = host.Filter(++frame, Host::Input::Normal, false);
                Check(!result.Uncertain() && !result.attempt.naturalSuppressed && GetTickCount64() < deadline,
                    "owned current-frame depth reaches the SR input without suppressing a donor");
                if (!result.EffectsExecuted()) { Sleep(10); continue; }
                Check(result.depthAvailable && result.depthSamplesSource == direct && result.depthTransform == Transform::FlipY,
                    "production records exact FlipY through the selected direct or copy path");
                host.CheckDirectDepthPixels(compiledFlip);
                break;
            }
        }
    };
    settle(false);
    const auto priorReload = managedReloads;
    managedRuntime->set_preprocessor_definition("RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN", "1");
    managedRuntime->reload_effect_next_frame(nullptr);
    settle(true);
    Check(managedReloads > priorReload, "opposite shader convention used a real reload");
    host.Upload();
    const auto missing = host.Filter(++frame, Host::Input::MissingDepth, false);
    Check(missing.EffectsExecuted() && !missing.depthAvailable, "missing current depth cannot reuse the previous binding");
    host.CheckDirectDepthPixels(true, true);
    if (host.info) for (UINT64 index = 0; index < host.info->GetNumStoredMessages(); ++index) {
        SIZE_T size = 0; Hr(host.info->GetMessage(index, nullptr, &size)); std::vector<unsigned char> storage(size);
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        Hr(host.info->GetMessage(index, message, &size));
        if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) std::fprintf(stderr, "D3D12 %s\n", message->pDescription);
        Check(message->Severity > D3D12_MESSAGE_SEVERITY_ERROR, "direct depth D3D12 validation");
    }
    HoYoShade::RetirePhysicalOutput(1);
    Check(dx12Inits == 1 && destroys == 1 && liveRuntimes == 0, "depth resources retire with one owned runtime");
    std::printf("PASS BeforeSR direct and copied FlipY depth pixels: %u checks\n", checks);
}

ID3D12Fence* nextBatchGate = nullptr;
HRESULT SignalBehindGate(ID3D12CommandQueue* queue, ID3D12Fence* fence, uint64_t value) {
    if (auto* gate = std::exchange(nextBatchGate, nullptr)) {
        const auto hr = queue->Wait(gate, 1);
        if (FAILED(hr)) return hr;
    }
    return queue->Signal(fence, value);
}

enum class BacklogCase { Callback, Timeout, CompetingFrame, BridgeResize, ResizeRejected, ColorModeChanged };
HANDLE waitingForBatch = nullptr;
void NotifyWaitingForBatch() noexcept { SetEvent(waitingForBatch); }
bool changedDuringSignal = false;
HRESULT ChangeColorModeAtSignal(ID3D12CommandQueue* queue, ID3D12Fence* fence, uint64_t value) {
    changedDuringSignal = HoYoShade::Editor::SetSourceValues(false);
    return queue->Signal(fence, value);
}

void CheckBacklog(Host& host, uint64_t frame, bool mxao, BacklogCase test = BacklogCase::Callback) {
    if (host.info) host.info->ClearStoredMessages();
    ComPtr<ID3D12Fence> gate;
    Hr(host.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)));
    ComPtr<ID3D12CommandAllocator> readAllocators[2];
    for (auto& allocator : readAllocators)
        Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
    auto uploadAllocator = host.allocator;
    auto firstReadback = host.readback;
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_READBACK;
    const auto desc = firstReadback->GetDesc();
    ComPtr<ID3D12Resource> secondReadback;
    Hr(host.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr, IID_PPV_ARGS(&secondReadback)));

    const auto observed = host.privateTargetFrames;
    const auto savedPattern = host.pattern;
    const auto savedRed = host.red;
    const unsigned char firstRed = mxao ? 156 : 41;
    const unsigned char secondRed = mxao ? 204 : 83;
    host.red = firstRed;
    host.pattern = 0;
    host.Upload(); // The existing upload slot is now free for the second producer.
    HoYoShade::OwnedRuntime::Testing::SetHooks({.signal = SignalBehindGate});
    nextBatchGate = gate.Get();
    const auto first = host.Filter(frame, Host::Input::Normal, false);
    HoYoShade::OwnedRuntime::Testing::SetHooks({});
    nextBatchGate = nullptr;
    Check(first.EffectsExecuted() && !first.completion.IsComplete(), "first filter batch in flight behind its real fence");
    host.allocator = readAllocators[0];
    host.QueueRead(false);
    host.allocator = uploadAllocator;
    host.red = secondRed;
    host.pattern = 1;
    host.Upload(false);
    const bool timeout = test == BacklogCase::Timeout;
    const bool revoked = test == BacklogCase::BridgeResize || test == BacklogCase::ColorModeChanged;
    bool changedWhileWaiting = false;
    std::unique_ptr<void, decltype(&CloseHandle)> waiting(CreateEventW(nullptr, TRUE, FALSE, nullptr), CloseHandle);
    Check(bool(waiting), "backlog overlap event");
    bool overlapped = false;
    HoYoShade::StageResult competing;
    std::jthread release;
    if (!timeout) {
        waitingForBatch = waiting.get();
        HoYoShade::Testing::SetBeforeSrWaitHook(NotifyWaitingForBatch);
        release = std::jthread([&] {
            overlapped = WaitForSingleObject(waiting.get(), 1000) == WAIT_OBJECT_0;
            if (overlapped) {
                if (test == BacklogCase::CompetingFrame)
                    competing = host.Filter(frame + 2, Host::Input::Normal, false);
                else if (test == BacklogCase::BridgeResize || test == BacklogCase::ResizeRejected) {
                    HoYoShade::BridgeSourceResize resize(&host);
                    resize.Complete(test == BacklogCase::BridgeResize ? S_OK : DXGI_ERROR_WAS_STILL_DRAWING);
                } else if (test == BacklogCase::ColorModeChanged) {
                    changedWhileWaiting = HoYoShade::Editor::SetSourceValues(true) && HoYoShade::Editor::SetSourceValues(false);
                } else {
                    // A producer submit callback must return before the gate
                    // signals, even while the next Evaluate is waiting.
                    ID3D12CommandList* lists[]{host.list.Get()};
                    HoYoShade::NotifyNativeSubmit(host.queue.Get(), 1, lists);
                }
            }
            gate->Signal(1);
        });
    }
    const auto start = std::chrono::steady_clock::now();
    const auto second = host.Filter(frame + 1, Host::Input::Normal, false);
    const auto secondMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    double repeatMs = 0;
    if (timeout) {
        const auto repeatStart = std::chrono::steady_clock::now();
        const auto repeat = host.Filter(frame + 2, Host::Input::Normal, false);
        repeatMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - repeatStart).count();
        Hr(gate->Signal(1));
        Check(!repeat.Submitted() && !repeat.Uncertain() && repeat.reason == HoYoShade::Reason::EffectBatchPending,
            "an already timed-out batch is still in flight");
        Check(secondMs < 180 && repeatMs < 40, "an overdue batch spends one bounded wait, then only polls");
    } else {
        release.join();
        HoYoShade::Testing::SetBeforeSrWaitHook(nullptr);
        waitingForBatch = nullptr;
        Check(overlapped, "interleaving ran during the unlocked GPU wait");
        if (test == BacklogCase::ColorModeChanged) Check(changedWhileWaiting, "color mode toggles twice during wait");
        if (test == BacklogCase::CompetingFrame)
            Check(!competing.Submitted() && !competing.Uncertain() &&
                competing.reason == HoYoShade::Reason::EffectBatchPending,
                "competing request never acquires the in-flight instance");
    }
    host.allocator = readAllocators[1];
    host.readback = secondReadback;
    host.QueueRead(true);
    const unsigned b = mxao ? host.MxaoDarkenedPixels(secondRed) : host.ReadPixels();
    host.readback = firstReadback;
    const unsigned a = mxao ? host.MxaoDarkenedPixels(firstRed) : host.ReadPixels();
    host.allocator = uploadAllocator;
    host.red = savedRed;
    host.pattern = savedPattern;
    std::printf("backlog pixels: mxao=%d case=%u frame_A=%u frame_B=%u wait_ms=%.3f repeat_ms=%.3f\n",
        mxao, static_cast<unsigned>(test), a, b, secondMs, repeatMs);
    if (timeout || revoked) {
        Check(a == unsigned(firstRed) + 32 && b == secondRed && !second.Submitted() && !second.Uncertain() &&
            second.reason == (revoked ? HoYoShade::Reason::SelectionPending : HoYoShade::Reason::EffectBatchPending),
            "timeout or revoked admission leaves the second source untouched");
        host.Upload();
        Check(host.Filter(frame + 3).EffectsExecuted() && host.Read() == unsigned(host.red) + 32,
            "current source recovers on the next completed batch");
    } else {
        Check(second.EffectsExecuted() && host.privateTargetFrames == observed + 2 &&
            (mxao ? first.depthAvailable && second.depthAvailable && a > 0 && b > 0
                  : a == unsigned(firstRed) + 32 && b == unsigned(secondRed) + 32),
            "backlog preserves both independently filtered source frames");
    }
    if (host.info) for (UINT64 i = 0; i < host.info->GetNumStoredMessages(); ++i) {
        SIZE_T size = 0;
        Hr(host.info->GetMessage(i, nullptr, &size));
        std::vector<unsigned char> bytes(size);
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
        Hr(host.info->GetMessage(i, message, &size));
        if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) std::fprintf(stderr, "%s\n", message->pDescription);
        Check(message->Severity > D3D12_MESSAGE_SEVERITY_ERROR, "backlog has no D3D12 validation error");
    }
}
enum class OrderPolicy { Allow, VetoOwned, RewriteOwned };
OrderPolicy orderPolicy = OrderPolicy::Allow;
unsigned vetoedOrders = 0, rewrittenOrders = 0;
bool ChangeOrder(api::effect_runtime* runtime, size_t count, api::effect_technique* techniques) {
    if (!observedHost || runtime == observedHost->natural || count != 2) return false;
    if (orderPolicy == OrderPolicy::VetoOwned) { ++vetoedOrders; return true; }
    if (orderPolicy == OrderPolicy::RewriteOwned) { ++rewrittenOrders; std::swap(techniques[0], techniques[1]); }
    return false;
}
std::filesystem::path EditorSavePath(const std::filesystem::path& root) {
    return root / "editor-state" / "filters" / "editor-saved.ini";
}
void CheckEditor(Host& host, const std::filesystem::path& root, bool reopen) {
    namespace E = HoYoShade::Editor;
    constexpr const char* mxao = "MartysMods_MXAO.fx";
    constexpr const char* amount = "MXAO_SSAO_AMOUNT";
    constexpr const char* quality = "MXAO_GLOBAL_SAMPLE_QUALITY_PRESET";
    constexpr const char* aoType = "MXAO_AO_TYPE";
    constexpr const char* normalsMode = "MXAO_USE_LAUNCHPAD_NORMALS";
    const auto saved = EditorSavePath(root);
    const auto text = [](const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary); return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const auto original = text(root / "preset.ini");
    // A bright source exposes lower-strength profiles without changing their
    // user-supplied effect parameters or the geometry used in this fixture.
    if (original != "Techniques=\n") host.red = 192;
    uint64_t frame = 0;
    const auto tick = [&](Host::Input input = Host::Input::Normal) {
        host.Upload();
        auto result = host.Filter(++frame, input);
        Check(!result.Uncertain() && !result.attempt.naturalSuppressed, "editor retains sole runtime ownership");
        return result;
    };
    const auto until = [&](auto predicate, const char* label) {
        const uint64_t deadline = GetTickCount64() + 65000;
        for (;;) {
            (void)E::Read();
            const auto result = tick();
            auto editor = E::Read();
            if (predicate(editor, result)) return editor;
            if (GetTickCount64() >= deadline || editor.result == E::Result::Rejected ||
                editor.result == E::Result::IoError || editor.result == E::Result::NoEffects || editor.result == E::Result::LoadTimeout) {
                std::fprintf(stderr, "editor action outcome=%u available=%d busy=%d catalog=%d\n",
                    unsigned(editor.result), editor.available, editor.busy, editor.view && editor.view->catalogReady);
                Check(false, label);
            }
            Sleep(10);
        }
    };
    const auto ready = [](const auto& editor, const auto&) { return editor.view && !editor.busy; };
    const auto request = [&](E::Status editor, E::Action action, const char* effect = "", const char* name = "",
                             bool enabled = false, int direction = 0, E::Value value = {}, const char* text = "") {
        Check(E::Request({action, editor.view->lifetime, editor.view->topology, effect, name, text,
            std::move(value), direction, enabled}), "editor accepts a revision-qualified command");
        return until(ready, "editor finishes the requested command");
    };
    const auto parameter = [](const E::Status& status, std::string_view name) -> const E::Uniform& {
        for (const auto& item : status.view->uniforms) if (item.name == name) return item;
        throw std::runtime_error(std::string(name) + " was not reflected by the real core");
    };
    const auto checkMetadata = [&](const E::Status& editor) {
        const auto& q = parameter(editor, quality);
        Check(q.widget == "combo" && q.label == "Sample Quality" && q.category == "Global" && !q.tooltip.empty() &&
            q.choices == std::vector<std::string>{"Low", "Medium", "High", "Very High", "Ultra", "Extreme", "IDGAF"},
            "core reflects all seven named options in index order, without an empty final option");
        const auto& help = parameter(editor, "HELP1");
        Check(help.choices.empty() && help.help.find("MXAO_USE_LAUNCHPAD_NORMALS") != std::string::npos,
            "core reflects documentation without treating it as a selectable option");
    };
    const auto definition = [](const E::Status& status, std::string_view name) -> const E::Definition& {
        for (const auto& item : status.view->definitions) if (item.name == name) return item;
        throw std::runtime_error(std::string(name) + " was not discovered in the selected effect");
    };
    const auto liveDefinition = [&](const char* name) -> std::optional<std::string> {
        char value[64]{}; size_t length = sizeof(value);
        if (managedRuntime->get_preprocessor_definition_for_effect(mxao, name, value, &length) && length < sizeof(value))
            return value;
        return {};
    };
    const auto intensity = [&](const E::Status& editor) { return std::get<std::vector<float>>(parameter(editor, amount).value).at(0); };
    const auto qualityIndex = [&](const E::Status& editor) { return std::get<std::vector<int32_t>>(parameter(editor, quality).value).at(0); };
    const auto filtered = [&] {
        return until([](const auto& editor, const auto& result) {
            return editor.view && editor.view->catalogReady && !editor.busy && result.techniques == 2 && result.depthAvailable && result.EffectsExecuted();
        }, "current depth is used by both ordered effects");
    };
    const auto checkPrivateQueue = [&] {
        Check(managedRuntime && managedRuntime->get_hwnd() == nullptr &&
            managedRuntime->get_command_queue()->get_native() != reinterpret_cast<uint64_t>(host.queue.Get()),
            "managed runtime has no window and does not borrow the SR/FG queue");
    };
    if (reopen) {
        const auto editor = request(filtered(), E::Action::SelectEffect, mxao);
        Check(editor.sourceValues, "saved colour policy loaded on new process startup");
        checkMetadata(editor);
        Check(intensity(editor) == 0.5f && qualityIndex(editor) == 2, "saved slider and combo index restored by the real core");
        Check(definition(editor, aoType).defaultValue == "0" && !definition(editor, aoType).overrideValue &&
            !liveDefinition(aoType) && definition(editor, normalsMode).overrideValue == "1" && liveDefinition(normalsMode) == "1",
            "the cleared override stays cleared and the selected normal definition survives another process");
        host.CheckMxaoPixels();
        checkPrivateQueue();
    } else {
        auto editor = until(ready, "editor available from ordinary empty preset");
        Check(editor.available && !editor.view->catalogReady && host.Read() == host.red, "empty preset leaves the source unchanged");
        checkPrivateQueue();
        Check(E::Request({E::Action::EnableMxao}), "queue MXAO preset from empty catalog");
        editor = filtered();
        Check(editor.sourceValues && editor.view->mxaoSelected, "one-click MXAO selects the pair and Neo source values");
        host.CheckMxaoPixels();
        Check(host.privateTargetFrames >= 2 && host.externalTargetFrames == 0,
            "warmup and actual filter use the owned swapchain target without an external permutation");
        const auto reloadCount = managedReloads;
        editor = request(editor, E::Action::EnableMxao);
        Check(editor.result == E::Result::Applied && managedReloads == reloadCount,
            "repeat enable preserves the live preset and already compiled effects");
        for (unsigned i = 0; i < 8; ++i) {
            const auto result = tick();
            Check(result.EffectsExecuted() && result.depthAvailable && managedReloads == reloadCount,
                "repeat enable keeps delivering current depth without reloading");
        }
        const auto missing = tick(Host::Input::MissingDepth);
        Check(!missing.Submitted() && missing.reason == HoYoShade::Reason::RequiredDepthUnavailable &&
            host.Read() == host.red, "a real missing depth frame preserves the source");
        Check(tick().EffectsExecuted(), "next certified depth frame resumes MXAO without a reload");
        // A pending producer must not get pulled into the preset reload's
        // CPU wait. The gate opens only after the request returns, or via the
        // watchdog to let the prior shared-queue implementation fail cleanly.
        ComPtr<ID3D12Fence> releaseProducer;
        Hr(host.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&releaseProducer)));
        Hr(host.queue->Wait(releaseProducer.Get(), 1));
        host.Begin(); host.Submit(false);
        Check(E::Request({E::Action::Reload}), "enqueue hot reload while the consumer queue is busy");
        const auto reloadsBefore = managedReloads;
        const auto whileBlocked = [&](uint64_t gate, auto&& action) {
            std::atomic<bool> watchdogFired{false};
            std::jthread watchdog([&](std::stop_token stop) {
                const auto deadline = GetTickCount64() + 3000;
                while (!stop.stop_requested() && GetTickCount64() < deadline) Sleep(5);
                watchdogFired.store(!stop.stop_requested());
                releaseProducer->Signal(gate);
            });
            action(watchdogFired);
            const bool producerStillBlocked = host.done->GetCompletedValue() < host.serial;
            watchdog.request_stop(); watchdog.join();
            return producerStillBlocked && !watchdogFired.load();
        };
        bool bypassed = true;
        const bool reloadedWhileBlocked = whileBlocked(1, [&](const auto& watchdogFired) {
            do {
                const auto pendingReload = host.Filter(++frame, Host::Input::Normal, false);
                bypassed &= !pendingReload.Uncertain() && !pendingReload.EffectsExecuted();
                Sleep(5);
            } while (managedReloads == reloadsBefore && !watchdogFired.load());
        });
        Check(reloadedWhileBlocked && bypassed && managedReloads > reloadsBefore,
            "live preset reload bypasses the busy SR/FG queue");
        Wait(host.done.Get(), host.serial);
        editor = filtered();
        // The effect queue may read only after the producer; the consumer
        // copy below depends on the queued return wait, without a CPU wait on
        // the effect fence in the fixture. Force a real descriptor rebind.
        managedRuntime->update_texture_bindings("DEPTH", {0}, {0});
        Hr(host.queue->Wait(releaseProducer.Get(), 2));
        host.Upload(false);
        const auto produced = host.serial;
        HoYoShade::StageResult orderedFrame;
        bool filterPending = false;
        const bool reboundWhileBlocked = whileBlocked(2, [&](const auto&) {
            orderedFrame = host.Filter(++frame, Host::Input::Normal, false);
            filterPending = orderedFrame.completion.fence &&
                orderedFrame.completion.fence->GetCompletedValue() < orderedFrame.completion.value;
        });
        Check(reboundWhileBlocked, "rebinding current depth returns before the producer fence");
        Wait(host.done.Get(), produced); // safe to reuse the producer allocator; not the effect completion
        Check(orderedFrame.EffectsExecuted() && orderedFrame.depthAvailable, "two-queue frame binds current depth");
        Check(filterPending, "filter submission has not passed the producer fence");
        host.CheckMxaoPixels();
        const auto normals = host.ReadNormals();
        host.pattern = 1;
        editor = filtered();
        host.CheckMxaoPixels();
        Check(host.ReadNormals() != normals, "Launchpad follows the changed current depth");
        editor = request(editor, E::Action::Move, mxao, "MartysMods_MXAO", true, -1);
        Check(editor.result == E::Result::Applied && !tick().EffectsExecuted() && host.Read() == host.red,
            "invalid Launchpad order bypasses filter output");
        editor = request(editor, E::Action::Move, mxao, "MartysMods_MXAO", true, 1);
        editor = request(editor, E::Action::Toggle, mxao, "MartysMods_MXAO", false);
        Check(editor.result == E::Result::Applied && tick().techniques < 2 && host.Read() == host.red,
            "turning MXAO off preserves input pixels");
        editor = request(editor, E::Action::SelectEffect, mxao);
        checkMetadata(editor);
        editor = request(editor, E::Action::Set, mxao, quality, false, 0, std::vector<int32_t>{2});
        Check(editor.result == E::Result::Applied && qualityIndex(editor) == 2, "edit the selected combo index while MXAO is disabled");
        const auto queueIntensity = [&](float value) {
            return E::Request({E::Action::Set, editor.view->lifetime, editor.view->topology,
                mxao, amount, "", std::vector<float>{value}});
        };
        const auto& slider = parameter(editor, amount);
        Check(slider.widget == "drag" && slider.min == 0.0 && slider.max == 1.0,
            "MXAO intensity declares a bounded drag control");
        Check(queueIntensity(0.2f) && queueIntensity(0.9f) && queueIntensity(0.5f),
            "successive slider values are accepted before the next render");
        const auto pending = E::Read();
        Check(pending.busy && pending.uniformEdit && pending.uniformEdit->name == amount &&
            std::get<std::vector<float>>(pending.uniformEdit->value) == std::vector<float>{0.5f},
            "the live editor sees the newest pending value");
        Check(E::SavePreset() == E::SaveResult::Pending && !std::filesystem::exists(saved),
            "save can be requested before the slider is applied and does not publish old data");
        editor = until(ready, "editor applies the latest slider value");
        Check(editor.result == E::Result::Applied && !editor.uniformEdit && intensity(editor) == 0.5f,
            "the real core publishes the last slider value while MXAO is disabled");
        Check(E::ReadPresetSave() == E::SaveResult::Saved && text(saved).find("MXAO_SSAO_AMOUNT = 0.5") != std::string::npos &&
            text(saved).find("MXAO_GLOBAL_SAMPLE_QUALITY_PRESET = 2") != std::string::npos,
            "disabled effect parameters are written under the original shader keys");
        editor = request(editor, E::Action::Toggle, mxao, "MartysMods_MXAO", true);
        Check(definition(editor, aoType).defaultValue == "0" && definition(editor, normalsMode).defaultValue == "0" &&
            definition(editor, normalsMode).overrideValue == "1" && liveDefinition(normalsMode) == "1",
            "both named MXAO fields expose source defaults and the current effect-scoped override");
        const auto beforeEdit = text(saved);
        Check(E::Request({E::Action::SetDefinition, editor.view->lifetime, editor.view->topology, mxao, aoType, "1"}),
            "queue a change to a discovered compile definition");
        Check(E::SavePreset() == E::SaveResult::Pending && text(saved) == beforeEdit,
            "saving a compile definition waits for compilation");
        editor = filtered();
        Check(E::ReadPresetSave() == E::SaveResult::Saved && editor.result == E::Result::Applied &&
            definition(editor, aoType).overrideValue == "1" && liveDefinition(aoType) == "1" && intensity(editor) == 0.5f &&
            text(saved).find("MXAO_AO_TYPE=1") != std::string::npos,
            "successful recompile publishes the new definition and retains live uniforms");
        editor = request(editor, E::Action::SetDefinition, mxao, aoType);
        Check(editor.result == E::Result::Applied && !definition(editor, aoType).overrideValue && !liveDefinition(aoType),
            "clearing a definition removes only the effect override in the real core");
        Check(E::SavePreset() == E::SaveResult::Saved && text(saved).find("MXAO_USE_LAUNCHPAD_NORMALS=1") != std::string::npos &&
            text(saved).find("MXAO_AO_TYPE=") == std::string::npos, "settled values save without waiting for another frame");
        Check(text(root / "preset.ini") == original, "original launcher preset was not edited");
    }
    host.Begin(); host.Submit(); HoYoShade::RetirePhysicalOutput(1);
    Check(liveRuntimes == 0 && peakRuntimes == 1, "private runtime retires on its queue");
    std::printf("PASS BeforeSR editor reopen=%d frames=%llu checks=%u\n", reopen, frame, checks);
}
#include "ExternalDownstream.inl"
#include "ExternalPreview.inl"
int main(int argc, char** argv) {
    try {
        Check(argc >= 2 && argc <= 4, "sandbox path argument");
        const bool single = argc >= 3 && std::string_view(argv[2]).starts_with("single-");
        const bool external = single && std::string_view(argv[2]).starts_with("single-external-");
        const bool externalMxao = external && std::string_view(argv[2])=="single-external-mxao";
        const bool externalPreview = external && std::string_view(argv[2]) == "single-external-preview";
        const auto variant = argc == 4 ? std::string_view(argv[3]) : std::string_view{};
        const bool ring = variant == "ring-2" || variant == "ring-3";
        if (externalPreview || (externalMxao && ring))
            Check(SetEnvironmentVariableW(L"F6_TEST_EXTERNAL_LANE_COUNT", ring ? (variant == "ring-2" ? L"2" : L"3") : L"1"), "set fixture lane capacity");
        const bool singleDepth = single && std::string_view(argv[2]) == "single-depth";
        const bool directDepth = single && std::string_view(argv[2]) == "single-direct-depth";
        const bool mxaoDepth = single && std::string_view(argv[2]) == "single-mxao-depth";
        const bool unassistedMxao = single && std::string_view(argv[2]) == "single-mxao-unassisted";
        const bool singleMxao = unassistedMxao || (single && std::string_view(argv[2]) == "single-mxao");
        const bool backlog = single && std::string_view(argv[2]) == "single-backlog";
        const bool reopenEditor = single && std::string_view(argv[2]) == "single-editor-reopen";
        const bool editor = reopenEditor || (single && std::string_view(argv[2]) == "single-editor");
        const bool singleSelection = single && std::string_view(argv[2]) == "single-selection";
        const bool depthMode = argc >= 3 && std::string_view(argv[2]) == "depth";
        const bool cacheMode = argc >= 3 && std::string_view(argv[2]) == "selection-cache";
        const bool launchpadMode = argc >= 3 && std::string_view(argv[2]) == "launchpad";
        const bool partialInput = argc == 4 && std::string_view(argv[3]) == "typeless-partial";
        const bool reversedInput = argc == 4 && std::string_view(argv[3]) == "typeless-reversed";
        const bool typelessInput = reversedInput || partialInput || (argc == 4 && std::string_view(argv[3]) == "typeless");
        const bool hardware = (directDepth || mxaoDepth) && argc == 4 && std::string_view(argv[3]) == "hardware";
        const auto root = std::filesystem::absolute(argv[1]);
        const auto core = LoadPinnedCore(root);
        if (editor || backlog || (externalMxao && ring) || (external && !externalMxao && !externalPreview)) Check(HoYoShade::Testing::PrepareHostEditor((root / "ReShade.ini").string().c_str(), root.string().c_str(),
            EditorSavePath(root).string().c_str()), "prepare the normal managed editor with a sandbox save path");
        Check(HoYoShade::Testing::ConnectHost(GetModuleHandleW(nullptr), (root / (single ? "ReShade.ini" : "natural.ini")).string().c_str(), HoYoShade::Stage::BeforeSr, single), "real API20 identity handshake");
        auto subscribe = Export<HoYoShade::CoreApi::RegisterEvent>(core, "ReShadeRegisterEvent");
        if (single) {
            subscribe(reshade::addon_event::init_effect_runtime, reinterpret_cast<void*>(RuntimeInit));
            subscribe(reshade::addon_event::destroy_effect_runtime, reinterpret_cast<void*>(RuntimeDestroy));
            subscribe(reshade::addon_event::reshade_reloaded_effects, reinterpret_cast<void*>(RuntimeReload));
        }
        Host host(core, root / (single ? "ReShade.ini" : "natural.ini"),
            external || depthMode || launchpadMode || singleDepth || directDepth || singleMxao || mxaoDepth || editor, typelessInput, !single, hardware);
        if (directDepth) { CheckDirectDepth(host); return 0; }
        if (externalPreview || (externalMxao && ring)) {
            if (ring)
                CheckZenlessExternalRing(host, variant == "ring-2" ? 2 : 3, externalMxao);
            else
                CheckExternalPreview(host, HoYoShade::ExternalIdentity::IsZenlessProcess());
            return 0;
        }
        if(external) {
            Downstream downstream(host);
            unsigned succeeded=0;
            bool discarded=false,disabled=false,replayed=false,delayed=false,reloaded=false;
            ComPtr<ID3D12CommandAllocator> altAllocator=host.allocator;
            ComPtr<ID3D12GraphicsCommandList> altList=host.list;
            Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(host.allocator.ReleaseAndGetAddressOf())));
            Hr(host.device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,host.allocator.Get(),nullptr,IID_PPV_ARGS(host.list.ReleaseAndGetAddressOf())));
            Hr(host.list->Close());
            const unsigned targetFrames=externalMxao ? 3 : 8;
            for(unsigned frame=0;frame<240*targetFrames && succeeded<targetFrames;++frame) {
                std::swap(host.allocator,altAllocator); std::swap(host.list,altList);
                host.pattern=frame; host.red=128;
                host.Upload(true,true);
                auto barrier=[&](ID3D12Resource* r,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after) {
                    D3D12_RESOURCE_BARRIER b{}; b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                    b.Transition={r,0,before,after}; host.list->ResourceBarrier(1,&b);
                };
                const auto read=(frame & 1) ? D3D12_RESOURCE_STATE_GENERIC_READ :
                    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
                constexpr auto depthRead=D3D12_RESOURCE_STATE_COPY_SOURCE;
                auto* depth=host.depth[frame&1].Get();
                barrier(host.color.Get(),D3D12_RESOURCE_STATE_COPY_DEST,read);
                barrier(depth,D3D12_RESOURCE_STATE_COPY_DEST,depthRead);
                HoYoShade::ExternalSrInput input{host.color.Get(),depth,0,0,0,0,Width,Height,true,false,19};
                if(succeeded>=3 && succeeded<7) input.stream+=succeeded-2;
                const bool flip=!externalMxao && succeeded==1;
                HoYoShade::Testing::filterDepthFlipY=flip;
                if(succeeded==1 && !disabled) {
                    HoYoShade::Testing::EnableHost(false);
                    Check(!HoYoShade::RecordExternalBeforeSr(host.list.Get(),input),"disabled BeforeSR records no filter");
                    HoYoShade::Testing::EnableHost(true); disabled=true;
                }
                downstream.Bind(host,frame);
                ComPtr<ID3D12CommandList> caller; caller.Attach(new ListAlias(host.list.Get()));
                const bool applied=HoYoShade::RecordExternalBeforeSr(succeeded==2 ? static_cast<ID3D12CommandList*>(host.list.Get()) : caller.Get(),input);
                caller.Reset();
                if(applied && !discarded) {
                    Hr(host.list->Close()); host.Begin(); Hr(host.list->Close()); discarded=true;
                    continue; // No Execute. Reset released the unsubmitted effect generation.
                }
                downstream.Consume(host);
                barrier(host.color.Get(),read,D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION src{host.color.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
                D3D12_TEXTURE_COPY_LOCATION dst{host.readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                dst.PlacedFootprint=host.footprint;
                host.list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
                if(applied && !delayed) {
                    ComPtr<ID3D12Fence> blocker; Hr(host.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&blocker)));
                    Hr(host.queue->Wait(blocker.Get(),1)); host.Submit(false);
                    Hr(altAllocator->Reset()); Hr(altList->Reset(altAllocator.Get(),nullptr)); HoYoShade::ExternalState::Reset(altList.Get(),nullptr);
                    Check(!HoYoShade::ExternalState::InputReadState(altList.Get(),host.color.Get()),"reset list cannot inherit input state");
                    const bool changed=HoYoShade::RecordExternalBeforeSr(altList.Get(),input);
                    Hr(blocker->Signal(1)); Wait(host.done.Get(),host.serial); Hr(altList->Close());
                    Check(!changed,"pending game queue protects runtime from a second recording"); delayed=true;
                } else host.Submit();
                downstream.Verify(host,frame);
                if(applied && !replayed) {
                    ComPtr<ID3D12CommandQueue> other;
                    const D3D12_COMMAND_QUEUE_DESC desc{}; Hr(host.device->CreateCommandQueue(&desc,IID_PPV_ARGS(&other)));
                    ComPtr<ID3D12CommandAllocator> unrelatedAlloc, idleResetAlloc;
                    ComPtr<ID3D12GraphicsCommandList> unrelatedList;
                    Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&unrelatedAlloc)));
                    Hr(host.device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,unrelatedAlloc.Get(),nullptr,IID_PPV_ARGS(&unrelatedList)));
                    Hr(unrelatedList->Close());
                    Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&idleResetAlloc)));
                    ComPtr<ID3D12CommandList> alias; alias.Attach(new ListAlias(host.list.Get()));
                    ComPtr<ID3D12CommandList> unrelated; unrelated.Attach(new ListAlias(unrelatedList.Get()));
                    ID3D12CommandList* wrong[]{unrelated.Get()};
                    Check(!HoYoShade::ExternalBatch::Submissions().Begin(other.Get(),1,wrong),"same device does not identify a recording");
                    ID3D12CommandList* forwarded[]{unrelated.Get(),alias.Get()};
                    auto tail=HoYoShade::ExternalBatch::Submissions().Begin(other.Get(),2,forwarded);
                    Check(tail.Count()==1 && !tail.Complete(),"only the still-executable generation is tracked for replay");
                    ID3D12CommandList* actual[]{unrelatedList.Get(),host.list.Get()};
                    ComPtr<ID3D12Fence> replayGate, replayDone;
                    Hr(host.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&replayGate)));
                    Hr(host.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&replayDone)));
                    Hr(other->Wait(replayGate.Get(),1)); other->ExecuteCommandLists(2,actual); tail.Submitted(other.Get());
                    Hr(other->Signal(replayDone.Get(),1));
                    Hr(host.list->Reset(idleResetAlloc.Get(),nullptr)); HoYoShade::ExternalState::Reset(alias.Get(),nullptr);
                    Hr(host.list->Close()); alias.Reset();
                    const bool pendingAfterReset=!tail.Complete();
                    Hr(replayGate->Signal(1)); Wait(replayDone.Get(),1);
                    Check(pendingAfterReset && tail.Complete(),"alias Reset closes replay only after the second queue fence completes");
                    downstream.Verify(host,frame);
                    replayed=true;
                    Check(managedRuntime!=nullptr,"live external runtime");
                    managedRuntime->reload_effect_next_frame(nullptr); reloaded=true;
                }
                if(applied) {
                    if(externalMxao) Check(host.MxaoDarkenedPixels(128)>0,"external MXAO shades source input");
                    else {
                        unsigned char* pixels=nullptr; Hr(host.readback->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
                        for(UINT y=0;y<Height;++y) for(UINT x=0;x<Width;++x) {
                            const auto sy=flip ? Height-1-y : y;
                            const unsigned expected=(((x<Width/3)!=(sy<Height/2))!=bool(frame&1)) ? 64 : 191;
                            if(pixels[y*host.footprint.Footprint.RowPitch+4*x]!=expected) std::fprintf(stderr,"first mismatch frame=%u xy=%u,%u actual=%u expected=%u\n",frame,x,y,pixels[y*host.footprint.Footprint.RowPitch+4*x],expected);
                            Check(pixels[y*host.footprint.Footprint.RowPitch+4*x]==expected,"external depth and orientation");
                        }
                        host.readback->Unmap(0,nullptr);
                    }
                    ++succeeded;
                } else if(frame%40==0) std::printf("external pending frame=%u\n",frame);
                host.Begin(); Hr(host.list->Close());
                Sleep(8);
            }
            Check(succeeded==targetFrames && discarded && disabled && replayed && reloaded && delayed,"owner rotation, discard, disabled frame and replay complete");
            host.Begin(); Hr(host.list->Close());
            ComPtr<ID3D12GraphicsCommandList> abandoned;
            Hr(host.device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,host.allocator.Get(),nullptr,IID_PPV_ARGS(&abandoned)));
            Check(HoYoShade::ExternalState::Blocked(abandoned.Get())==HoYoShade::Reason::ExternalResetPending,"new list needs an observed Reset");
            if (!externalMxao) {
                namespace E = HoYoShade::Editor;
                HoYoShade::ExternalSrInput input{host.color.Get(),host.depth[0].Get(),0,0,0,0,Width,Height,true,false,19};
                const auto await = [&](HoYoShade::Reason reason) {
                    const auto deadline = GetTickCount64()+8000;
                    do {
                        (void)E::Read();
                        Check(!HoYoShade::RecordExternalBeforeSr(abandoned.Get(),input),"untouched game list while waiting or inactive");
                        const auto latest = HoYoShade::ReadStatus().latest;
                        const auto edit = E::Read();
                        if (latest.reason==reason && edit.view && !edit.busy) return edit.view;
                        Sleep(8);
                    } while (GetTickCount64()<deadline);
                    throw std::runtime_error(HoYoShade::Text(reason));
                };
                const auto toggle = [&](const auto& view, bool enabled) {
                    Check(E::Request({E::Action::Toggle,view->lifetime,view->topology,"DepthProbe.fx","DepthProbe",{}, {},0,enabled}),
                        "editor accepts last technique toggle");
                };
                toggle(await(HoYoShade::Reason::ExternalResetPending),false);
                toggle(await(HoYoShade::Reason::EffectsInactive),true);
                await(HoYoShade::Reason::ExternalResetPending);
            }
            Hr(abandoned->Close()); Hr(abandoned->Reset(host.allocator.Get(),nullptr));
            HoYoShade::ExternalState::ResetNative(abandoned.Get(),nullptr);
            Check(HoYoShade::ExternalState::Ready(abandoned.Get()),"abandoned list has a lifetime watch");
            D3D12_RESOURCE_BARRIER transition{};
            transition.Transition={host.color.Get(),0,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
            abandoned->ResourceBarrier(1,&transition);
            Check(HoYoShade::ExternalState::InputReadState(abandoned.Get(),host.color.Get())==transition.Transition.StateAfter,
                  "only observed subresource zero supplies an input state");
            D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
            auto scratchDesc=host.color->GetDesc();
            ComPtr<ID3D12Resource> transient;
            Hr(host.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&scratchDesc,
                D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&transient)));
            D3D12_RESOURCE_BARRIER churn{};
            churn.Transition={transient.Get(),0,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_GENERIC_READ};
            for (unsigned round=0;round<12;++round) {
                abandoned->ResourceBarrier(1,&churn);
                Check(HoYoShade::ExternalState::InputReadState(abandoned.Get(),transient.Get())==D3D12_RESOURCE_STATE_GENERIC_READ,
                      "remember the complete generic read state");
                std::swap(churn.Transition.StateBefore,churn.Transition.StateAfter);
                abandoned->ResourceBarrier(1,&churn);
                std::swap(churn.Transition.StateBefore,churn.Transition.StateAfter);
            }
            Check(HoYoShade::ExternalState::InputReadState(abandoned.Get(),host.color.Get())==transition.Transition.StateAfter,
                  "temporary read states reuse empty slots without evicting a live input");
            std::swap(transition.Transition.StateBefore,transition.Transition.StateAfter);
            transition.Flags=D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY;
            abandoned->ResourceBarrier(1,&transition);
            Check(!HoYoShade::ExternalState::InputReadState(abandoned.Get(),host.color.Get()),"open split barrier invalidates input evidence");
            transition.Flags=D3D12_RESOURCE_BARRIER_FLAG_END_ONLY;
            abandoned->ResourceBarrier(1,&transition);
            Check(HoYoShade::ExternalState::InputReadState(abandoned.Get(),host.color.Get())==D3D12_RESOURCE_STATE_COPY_SOURCE,"completed split yields its exact read state");
            const D3D12_RESOURCE_DESC predicateDesc{D3D12_RESOURCE_DIMENSION_BUFFER,0,sizeof(UINT64),1,1,1,
                DXGI_FORMAT_UNKNOWN,{1,0},D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
            ComPtr<ID3D12Resource> predicate;
            Hr(host.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&predicateDesc,
                D3D12_RESOURCE_STATE_PREDICATION,nullptr,IID_PPV_ARGS(&predicate)));
            unsigned blocker = 0;
            abandoned->SetPredication(predicate.Get(),0,D3D12_PREDICATION_OP_EQUAL_ZERO);
            Check(HoYoShade::ExternalState::Blocked(abandoned.Get(),&blocker)==HoYoShade::Reason::ExternalBindingsUnknown && blocker==55,
                  "active predication blocks the external stage and identifies the setter");
            bool recorded = false;
            const auto record = [](ID3D12GraphicsCommandList *, void *context) {
                return *static_cast<bool *>(context) = true;
            };
            Check(!HoYoShade::ExternalState::WithRestoredState(abandoned.Get(),record,&recorded) && !recorded,
                  "active predication keeps the external recorder untouched");
            abandoned->SetPredication(nullptr,0,D3D12_PREDICATION_OP_EQUAL_ZERO);
            Check(!HoYoShade::ExternalState::Blocked(abandoned.Get(),&blocker) && !blocker &&
                      HoYoShade::ExternalState::InputReadState(abandoned.Get(),host.color.Get())==D3D12_RESOURCE_STATE_COPY_SOURCE,
                  "explicit predication clear reopens admission without losing exact input evidence");
            Check(HoYoShade::ExternalState::WithRestoredState(abandoned.Get(),record,&recorded) && recorded,
                  "cleared predication allows restoration-wrapped recording");
            ComPtr<ID3D12CommandAllocator> bundleAllocator;
            ComPtr<ID3D12GraphicsCommandList> bundle;
            Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_BUNDLE,IID_PPV_ARGS(&bundleAllocator)));
            Hr(host.device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_BUNDLE,bundleAllocator.Get(),nullptr,IID_PPV_ARGS(&bundle)));
            Hr(bundle->Close());
            abandoned->ExecuteBundle(bundle.Get());
            abandoned->SetPredication(nullptr,0,D3D12_PREDICATION_OP_EQUAL_ZERO);
            Check(HoYoShade::ExternalState::Blocked(abandoned.Get(),&blocker)==HoYoShade::Reason::ExternalBindingsUnknown && blocker==27,
                  "clearing predication does not erase the first unknown binding mutation");
            auto unused=std::make_shared<HoYoShade::ExternalBatch::Recording>(abandoned.Get());
            Check(HoYoShade::ExternalBatch::Submissions().Arm(unused),"arm unsubmitted recording");
            ComPtr<ID3D12CommandList> temporary; temporary.Attach(new ListAlias(abandoned.Get()));
            temporary.Reset(); Check(!unused->Complete(),"dropping the caller alias does not retire the generation");
            Hr(abandoned->Close());
            Check(!unused->Complete(),"Close leaves the generation replayable");
            {
                using namespace HoYoShade::ExternalBatch;
                Monitor monitor;
                auto lost = std::make_shared<Recording>(abandoned.Get());
                Check(monitor.Arm(lost),"arm test monitor");
                auto *alias = new ListAlias(host.list.Get());
                ComPtr<ID3D12CommandList> aliasOwner;
                aliasOwner.Attach(alias);
                ID3D12CommandList *batch[]{alias, abandoned.Get()};
                auto reserved = monitor.Begin(host.queue.Get(), 2, batch);
                Check(reserved.Contains(lost),"unrelated wrapper before native target does not hide the recorded list");
                Check(lost->State() == Progress::Lost,"missing preparation quarantines submission");
                monitor.Reset(abandoned.Get());
                bool sealed = true;
                Check(lost->State(&sealed) == Progress::Lost && !sealed,"reset does not seal an in-flight reservation");
                Check(!monitor.Arm(unused),"lost reservation blocks replacement");
                reserved.Submitted(nullptr);
                const auto priorQueries = alias->identityQueries;
                Check(!monitor.Begin(host.queue.Get(), 1, batch) && alias->identityQueries == priorQueries,"sealed lost monitor bypasses wrapper QI");
                Check(!monitor.Arm(unused) && lost->State() == Progress::Lost,"lost generation is never collectible or replaceable");

                const auto checkTimingIdentity = [&](ID3D12GraphicsCommandList* wrapped, bool unique) {
                    auto use = std::make_shared<Recording>(abandoned.Get());
                    use->Prepared(host.done.Get(), host.serial);
                    ComPtr<ID3D12CommandList> wrappedList;
                    wrappedList.Attach(new ListAlias(wrapped));
                    ID3D12CommandList* observed[]{wrappedList.Get(), abandoned.Get()};
                    Check(use->Begin(host.queue.Get(), 2, observed), "batch contains the native target");
                    use->Submitted(host.queue.Get());
                    Check((use->TimingQueue(false).Get() == host.queue.Get()) == unique,
                          "only a unique native recording identifies an unambiguous timing queue");
                };
                checkTimingIdentity(host.list.Get(), true);
                checkTimingIdentity(abandoned.Get(), false);
            }
            abandoned.Reset();
            Check(unused->Complete() && !unused->Executed(),"native list destruction closes an unsubmitted generation");
            HoYoShade::CoreApi apiBridge{};
            apiBridge.accepted=true;
            apiBridge.registerAddon=Export<HoYoShade::CoreApi::RegisterAddon>(core,"ReShadeRegisterAddon");
            apiBridge.unregisterAddon=Export<HoYoShade::CoreApi::UnregisterAddon>(core,"ReShadeUnregisterAddon");
            apiBridge.registerEvent=subscribe;
            apiBridge.unregisterEvent=Export<HoYoShade::CoreApi::UnregisterEvent>(core,"ReShadeUnregisterEvent");
            HoYoShade::OwnedRuntime::Binding stale{};
            stale.owner=19; stale.device=host.device.Get(); stale.queue=host.queue.Get(); stale.factory=host.factory.Get();
            stale.width=Width; stale.height=Height; stale.format=DXGI_FORMAT_R8G8B8A8_UNORM; stale.configPathUtf8="ReShade.ini";
            for(auto generation : {uint64_t{1},UINT64_MAX}) {
                if(externalMxao && generation==1) continue;
                stale.generation=generation;
                HoYoShade::OwnedRuntime::Lease rejected;
                Check(HoYoShade::OwnedRuntime::AcquireForRender(stale,core,apiBridge,rejected)==HoYoShade::OwnedRuntime::Status::StaleGeneration && !rejected,
                    "delayed or unannounced generation cannot acquire a recycled owner");
            }
            if(host.info) for(UINT64 i=0;i<host.info->GetNumStoredMessagesAllowedByRetrievalFilter();++i) {
                SIZE_T size=0; Hr(host.info->GetMessage(i,nullptr,&size)); std::vector<unsigned char> storage(size);
                auto* m=reinterpret_cast<D3D12_MESSAGE*>(storage.data()); Hr(host.info->GetMessage(i,m,&size));
                if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR) std::fprintf(stderr,"D3D12 %s\n",m->pDescription);
                Check(m->Severity>D3D12_MESSAGE_SEVERITY_ERROR,"external D3D12 validation");
            }
            std::printf("PASS external BeforeSR mxao=%u frames=%u checks=%u\n",externalMxao,succeeded,checks);
            return 0;
        }
        host.partialInput = partialInput;
        host.reversedInput = reversedInput;
        if (typelessInput && !host.useDepth) host.alpha = 91;
        if (cacheMode) {
            const auto initialized = HoYoShade::Testing::ReadSelectionCache(host.natural);
            Check(initialized.available && initialized.revision && initialized.topology,
                "real init callback publishes its selection lifetime before any reload");
        }
        observedHost=&host;
        auto registerEvent=Export<HoYoShade::CoreApi::RegisterEvent>(core,"ReShadeRegisterEvent");
        registerEvent(reshade::addon_event::reshade_finish_effects,reinterpret_cast<void*>(Finished));
        if (mxaoDepth) { CheckMxaoDepth(host); return 0; }
        if (cacheMode) registerEvent(reshade::addon_event::reshade_reorder_techniques,reinterpret_cast<void*>(ChangeOrder));
        if (editor) { CheckEditor(host, root, reopenEditor); return 0; }
        if (single) {
            unsigned executed = 0;
            uint64_t firstNormals = 0;
            const auto deadline = GetTickCount64() + 60000;
            for (unsigned f = 1; GetTickCount64() < deadline && executed < 2; ++f) {
                host.pattern = executed; host.Upload();
                auto result = host.Filter(f);
                Check(!result.Uncertain() && !result.attempt.naturalSuppressed, "single owner never suppresses a donor");
                if (!result.EffectsExecuted()) { Sleep(10); continue; }
                if (singleDepth) { Check(result.depthAvailable, "current DEPTH bound"); host.CheckDepthPixels(reversedInput); }
                else if (singleMxao) {
                    Check(result.depthAvailable && result.techniques == (unassistedMxao ? 1 : 2),
                        "MXAO uses current F6 depth with or without Launchpad");
                    host.CheckMxaoPixels();
                    if (!unassistedMxao) {
                        const auto normals = host.ReadNormals();
                        if (executed) Check(normals != firstNormals, "single-runtime LP normals follow the current changed depth");
                        else firstNormals = normals;
                        std::printf("single MXAO depth_pattern=%u normals=%llx\n", host.pattern, normals);
                    }
                }
                else if (partialInput) host.CheckPartialColor();
                else Check(host.Read() == (singleSelection ? 128u : 64u), "probe changed every current SR input pixel exactly once");
                ++executed;
            }
            Check(executed == 2, "two filtered source pictures without a DX11 donor");
            if (unassistedMxao) {
                host.shareDepthRead = host.inputDepthFlipped = true;
                host.Upload();
                const auto direct = host.Filter(150, Host::Input::Normal, false);
                Check(direct.EffectsExecuted() && direct.techniques == 1 && direct.depthSamplesSource &&
                    direct.depthTransform == HoYoShade::Depth::Transform::FlipY, "actual MXAO uses current direct FlipY depth");
                host.CheckMxaoPixels();
                host.shareDepthRead = host.inputDepthFlipped = false;
            }
            if (backlog) {
                CheckBacklog(host, 100, false);
                CheckBacklog(host, 200, false, BacklogCase::Timeout);
                CheckBacklog(host, 300, false, BacklogCase::CompetingFrame);
                CheckBacklog(host, 400, false, BacklogCase::BridgeResize);
                CheckBacklog(host, 500, false, BacklogCase::ResizeRejected);
                CheckBacklog(host, 600, false, BacklogCase::ColorModeChanged);
                Check(HoYoShade::Editor::SetSourceValues(true), "opt in before admission");
                host.Upload();
                HoYoShade::OwnedRuntime::Testing::SetHooks({.signal = ChangeColorModeAtSignal});
                const auto admitted = host.Filter(700, Host::Input::NeoSourceValues);
                HoYoShade::OwnedRuntime::Testing::SetHooks({});
                Check(changedDuringSignal && admitted.Submitted() && !admitted.Uncertain() && admitted.EffectsExecuted() &&
                    host.Read() == unsigned(host.red) + 32, "policy edit at submit cannot revoke committed color");
                host.Upload();
                const auto denied = host.Filter(701, Host::Input::NeoSourceValues);
                Check(!denied.Submitted() && !denied.Uncertain() && host.Read() == host.red,
                    "a previously admitted Neo color record cannot use an opt-in after it is turned off");
                host.Upload();
                Check(host.Filter(702).EffectsExecuted() && host.Read() == unsigned(host.red) + 32,
                    "the next declared SDR frame still records after the opt-in is turned off");
                std::printf("PASS real-core BeforeSR backlog: %u checks\n", checks);
                return 0;
            }
            if (singleMxao && !unassistedMxao) CheckBacklog(host, 100, true);
            if (!singleDepth && !singleMxao && !singleSelection && !partialInput) {
                Check(managedRuntime != nullptr, "observed single color runtime");
                const auto probe = managedRuntime->find_technique("Probe.fx", "Probe");
                const auto roundtrip = managedRuntime->find_technique("Probe.fx", "SrgbRoundtrip");
                Check(probe.handle && roundtrip.handle, "explicit sRGB sampling and writeback technique");
                managedRuntime->set_technique_state(probe, false);
                managedRuntime->set_technique_state(roundtrip, true);
                host.red = 128;
                const auto end = GetTickCount64() + 60000;
                for (uint64_t frame = 10000;; ++frame) {
                    host.Upload(); const auto result = host.Filter(frame);
                    Check(!result.Uncertain() && GetTickCount64() < end, "explicit sRGB selection becomes ready");
                    if (result.EffectsExecuted()) {
                        Check(host.Read() == 128, "middle gray survives exactly one sRGB decode/encode pair");
                        break;
                    }
                    Check(host.Read() == 128, "pending sRGB selection preserves current middle gray");
                    Sleep(10);
                }
                host.red = 32;
            }
            if (singleSelection) {
                uint64_t frame = 300;
                const auto settle = [&](unsigned expected) {
                    const auto end = GetTickCount64() + 60000;
                    for (;;) {
                        host.Upload(); const auto result = host.Filter(frame++);
                        Check(!result.Uncertain(), "single selection remains a known transaction");
                        if (result.EffectsExecuted()) {
                            const auto actual = host.Read();
                            std::printf("single selection red=%u expected=%u\n", actual, expected);
                            Check(actual == expected, "single runtime uses live order and uniform values"); break;
                        }
                        Check(host.Read() == 32 && GetTickCount64() < end, "pending single selection keeps current raw input");
                        Sleep(10);
                    }
                };
                Check(managedRuntime != nullptr, "observed the actual unique DX12 runtime");
                auto add = managedRuntime->find_technique("CacheProbe.fx", "Add");
                Check(add.handle != 0, "real single-runtime technique handle");
                managedRuntime->set_technique_state(add, false); settle(64);
                managedRuntime->set_technique_state(add, true); settle(128);
                const auto uniform = managedRuntime->find_uniform_variable("CacheProbe.fx", "AddRed");
                const float value = 16.0f / 255;
                managedRuntime->set_uniform_value_float(uniform, &value, 1); settle(96);
                managedRuntime->set_effects_state(false);
                host.Upload(); Check(!host.Filter(frame++).EffectsExecuted() && host.Read() == 32, "disabled single core leaves raw input");
                managedRuntime->set_effects_state(true); settle(96);
                std::vector<api::effect_technique> order;
                managedRuntime->enumerate_techniques("CacheProbe.fx", [&](auto*, auto t) { order.push_back(t); });
                Check(order.size() == 2, "two actual single-runtime techniques");
                std::reverse(order.begin(), order.end());
                managedRuntime->reorder_techniques(order.size(), order.data()); settle(80);
                const auto topology = HoYoShade::Testing::ReadSelectionCache(managedRuntime).topology;
                managedRuntime->reload_effect_next_frame("CacheProbe.fx");
                const auto reloadDeadline = GetTickCount64() + 60000;
                api::effect_uniform_variable refreshed{};
                for (;;) {
                    host.Upload(); const auto result = host.Filter(frame++);
                    Check(!result.Uncertain() && GetTickCount64() < reloadDeadline, "single reload replaces handles before recording source commands");
                    const auto cache = HoYoShade::Testing::ReadSelectionCache(managedRuntime);
                    if (cache.topology > topology && cache.reloadObserved) {
                        refreshed = managedRuntime->find_uniform_variable("CacheProbe.fx", "AddRed");
                        if (refreshed.handle) break;
                    }
                    Sleep(10);
                }
                Check(refreshed.handle != 0, "fresh single-runtime uniform after real reload");
                settle(128); // First completed effect init reapplies the on-disk preset.
                managedRuntime->set_uniform_value_float(refreshed, &value, 1);
                order = {managedRuntime->find_technique("CacheProbe.fx", "Add"), managedRuntime->find_technique("CacheProbe.fx", "Scale")};
                managedRuntime->reorder_techniques(order.size(), order.data()); settle(96);
            }
            if (singleDepth || singleMxao) {
                host.Upload(); auto mismatch = host.Filter(191, Host::Input::WrongFrame);
                Check(!mismatch.depthAvailable, "wrong-frame DEPTH never bound");
                if (singleMxao) Check(!mismatch.EffectsExecuted() && host.Read() == 32, "MXAO missing input leaves raw SR pixels");
                for (const auto input : {Host::Input::MissingDepth, Host::Input::WrongFormat}) {
                    host.Upload(); auto rejected = host.Filter(192 + unsigned(input), input);
                    Check(!rejected.depthAvailable, "missing or incompatible depth never binds stale input");
                    if (singleMxao) Check(!rejected.EffectsExecuted() && host.Read() == 32, "required MXAO depth rejects before writeback");
                }
                if (!reversedInput) {
                    host.Upload(); auto reversed = host.Filter(199, Host::Input::ReverseZ);
                    Check(reversed.depthAvailable && reversed.EffectsExecuted(), "current BeforeSR depth adapts to the compiled Z direction");
                    if (singleDepth) host.CheckDepthPixels(true);
                }
                if (singleDepth) {
                    for (bool flipped : {true, false}) {
                        HoYoShade::Testing::filterDepthFlipY = flipped;
                        host.Upload();
                        const auto result = host.Filter(flipped ? 200 : 201);
                        Check(result.depthAvailable && result.EffectsExecuted(), "filter flip toggle keeps current depth");
                        host.CheckDepthPixels(host.reversedInput, flipped);
                    }
                    const auto beforeReload = managedReloads;
                    host.reversedInput = !host.reversedInput;
                    managedRuntime->set_preprocessor_definition("RESHADE_DEPTH_INPUT_IS_REVERSED", host.reversedInput ? "1" : "0");
                    managedRuntime->reload_effect_next_frame(nullptr);
                    const auto end = GetTickCount64() + 60000;
                    for (unsigned f = 500;; ++f) {
                        host.Upload(); const auto changed = host.Filter(f);
                        Check(!changed.Uncertain() && GetTickCount64() < end, "direction reload preserves known lifetime");
                        if (changed.depthAvailable && changed.EffectsExecuted()) {
                            Check(managedReloads > beforeReload, "new depth direction waits for the real compile callback");
                            host.CheckDepthPixels(host.reversedInput); break;
                        }
                        Sleep(10);
                    }
                    host.reversedInput = !host.reversedInput;
                    host.Upload(); const auto adapted = host.Filter(699);
                    Check(adapted.depthAvailable && adapted.EffectsExecuted(), "other source direction adapts after real reload");
                    host.CheckDepthPixels(host.reversedInput);
                }
            }
            Check(dx11Inits == 0 && dx12Inits == 1 && liveRuntimes == 1, "both native devices, one real runtime");
            Check(peakRuntimes == 1, "single runtime throughout compilation and rendering");
            host.Begin(); host.Submit(); // An actual same-queue marker also covers idle warmup submissions.
            HoYoShade::RetirePhysicalOutput(1);
            Check(destroys == 1 && liveRuntimes == 0, "only owned runtime retires after its real fence");
            if (singleSelection) {
                {
                    HoYoShade::BridgeSourceResize resize(&host);
                    DXGI_SWAP_CHAIN_DESC1 desc{}; Hr(host.chain->GetDesc1(&desc));
                    const auto hr = host.chain->ResizeBuffers(desc.BufferCount, Width + 8, Height + 4, desc.Format, desc.Flags);
                    resize.Complete(hr); Hr(hr);
                }
                const auto end = GetTickCount64() + 60000;
                for (unsigned f = 800;; ++f) {
                    host.Upload(); const auto next = host.Filter(f);
                    Check(!next.Uncertain() && GetTickCount64() < end, "new source generation recovers after actual swapchain resize");
                    if (next.EffectsExecuted()) { Check(host.Read() == 128, "new runtime reads the existing preset after resize"); break; }
                    Sleep(10);
                }
                Check(dx12Inits == 2 && liveRuntimes == 1 && peakRuntimes == 1, "replacement starts only after the prior runtime retires");
                host.Upload(); Check(!host.Filter(999, Host::Input::WrongColorFrame).EffectsExecuted() && host.Read() == 32,
                    "wrong-frame declaration cannot reuse the replacement runtime's prior input");
                host.Begin(); host.Submit(); HoYoShade::RetirePhysicalOutput(1);
                Check(destroys == 2 && liveRuntimes == 0, "replacement retires with its own queue completion");
            }
            std::printf("PASS single BeforeSR: dx11_inits=%u dx12_inits=%u destroys=%u filtered_frames=%u checks=%u\n", dx11Inits,dx12Inits,destroys,executed,checks);
            return 0;
        }
        bool executed = false;
        bool warmupObserved = false;
        const auto compilationDeadline = GetTickCount64() + 60000;
        for (unsigned frame = 1; GetTickCount64() < compilationDeadline; ++frame) {
            host.update(host.natural); host.Upload();
            const auto result = host.Filter(frame);
            if (result.Uncertain()) throw std::runtime_error("owned stage became uncertain");
            if (launchpadMode && result.inputWarmup && result.recordedTechniques) {
                Check(result.Submitted() && result.depthAvailable && !result.EffectsExecuted(),"first IPC batch is depth-bound private warmup");
                Check(host.Read()==32,"IPC warmup leaves SR input unchanged"); warmupObserved=true;
            }
            if (result.EffectsExecuted()) {
                if (launchpadMode) { Check(warmupObserved,"LP/MXAO applied only after real warmup fence"); host.CheckMxaoPixels(); executed=true; break; }
                if (depthMode) { host.CheckDepthPixels(); executed = true; break; }
                const auto expected = cacheMode ? 128u : 64u;
                if (partialInput) host.CheckPartialColor();
                else {
                    const auto red = host.Read(); std::printf("filtered input red=%u expected=%u\n", red, expected);
                    Check(red == expected, "real ReShade effects copied back before SR");
                }
                executed = true; break;
            }
            Sleep(10);
        }
        Check(executed, "owned BeforeSR effect executed");
        if (typelessInput) {
            Check(host.ownedFormatObservations && host.ownedFormatsTyped &&
                host.color->GetDesc().Format == DXGI_FORMAT_R8G8B8A8_TYPELESS,
                "actual source stays typeless while real owned swapchain stays typed");
            for (auto invalid : {Host::Input::UnknownColor, Host::Input::WrongColorResource,
                Host::Input::WrongColorFrame, Host::Input::WrongColorView, Host::Input::MissingColorDeclaration}) {
                host.update(host.natural); host.Upload(); const auto result = host.Filter(650, invalid);
                Check(!result.Submitted() && !result.EffectsExecuted() && !result.depthAvailable && host.Read() == 32,
                    "unqualified typeless input is untouched before effects or DEPTH binding");
            }
        }
        if (cacheMode) {
            const auto loaded = HoYoShade::Testing::ReadSelectionCache(host.natural);
            Check(loaded.available && loaded.reloadObserved && loaded.graphBuilds,
                "real effect reload publishes cache authority and a complete selection graph");
            uint64_t nextFrame = 1000;
            const auto frame = [&] {
                host.update(host.natural); host.Upload();
                const auto result = host.Filter(nextFrame++);
                Check(!result.Uncertain(), "selection changes retain a known GPU transaction");
                return result;
            };
            const auto settle = [&](unsigned expected) {
                bool applied = false;
                for (unsigned n = 0; n < 300; ++n) {
                    if (frame().EffectsExecuted()) { applied = true; break; }
                    Check(host.Read() == 32, "unconfirmed owned mapping never writes filtered input");
                    Sleep(10);
                }
                Check(applied && host.Read() == expected, "owned mapping recovers the actual live order and values");
            };
            const auto stable = [&](unsigned expected) {
                const auto before = HoYoShade::Testing::ReadSelectionCache(host.natural);
                for (unsigned n = 0; n < 16; ++n)
                    Check(frame().EffectsExecuted(), "stable owned stage continues to execute every frame");
                const auto after = HoYoShade::Testing::ReadSelectionCache(host.natural);
                Check(after.available && after.revision == before.revision && after.topology == before.topology,
                    "ordinary real Present callbacks retain the same selection lifetime");
                Check(after.graphBuilds == before.graphBuilds && after.snapshots == before.snapshots,
                    "stable selection performs no repeated graph build or private snapshot IO");
                Check(after.topologyCached && after.uniformsCached,
                    "production Capture reuses complete topology and uniform reflection");
                Check(after.uniforms == 1 && after.ownedRevision && after.ownedReloadObserved &&
                    after.mappingComplete && after.mappingCached,
                    "owned reentrant lifecycle authorizes a cached nonempty uniform mapping");
                Check(host.Read() == expected, "cached owned execution retains correct pixels");
                return after;
            };
            stable(128);
            const auto techniquesInOrder = [&] {
                std::vector<api::effect_technique> techniques;
                host.natural->enumerate_techniques("CacheProbe.fx", [&](auto*, auto technique) { techniques.push_back(technique); });
                Check(techniques.size() == 2, "private probe has two order-sensitive techniques");
                return techniques;
            };
            auto techniques = techniquesInOrder();
            host.natural->set_technique_state(techniques.front(), false);
            settle(64);
            const auto disabled = HoYoShade::ReadStatus();
            Check(disabled.natural.countsKnown && disabled.natural.enabledTechniques == 1,
                "cached reflection still observes the live technique disable");
            stable(64);
            host.natural->set_technique_state(techniques.front(), true);
            settle(128);
            const auto enabled = HoYoShade::ReadStatus();
            Check(enabled.natural.countsKnown && enabled.natural.enabledTechniques == 2,
                "cached reflection still observes the live technique enable");

            const auto beforeUniform = stable(128);
            const auto uniform = host.natural->find_uniform_variable("CacheProbe.fx", "AddRed");
            Check(uniform.handle != 0, "probe reflects an actual static float uniform");
            const float value = 16.0f / 255;
            host.natural->set_uniform_value_float(uniform, &value, 1);
            settle(96);
            const auto afterUniform = stable(96);
            Check(afterUniform.graphBuilds == beforeUniform.graphBuilds && afterUniform.snapshots == beforeUniform.snapshots,
                "cached static uniform values stay live without reflection or preset IO");

            const auto beforeOrder = afterUniform;
            std::reverse(techniques.begin(), techniques.end());
            orderPolicy = OrderPolicy::VetoOwned;
            host.natural->reorder_techniques(techniques.size(), techniques.data());
            const auto requestedOrder = HoYoShade::Testing::ReadSelectionCache(host.natural);
            Check(requestedOrder.revision > beforeOrder.revision && requestedOrder.topology == beforeOrder.topology,
                "real order request advances selection revision without claiming new topology");
            Check(techniquesInOrder() == techniques, "real natural techniques actually changed order");
            for (unsigned n = 0; n < 3; ++n)
                Check(!frame().EffectsExecuted() && host.Read() == 32, "vetoed owned BEFORE request grants no rendering authority");
            Check(vetoedOrders != 0, "another real addon vetoed the owned reorder request");
            orderPolicy = OrderPolicy::Allow;
            settle(80);
            const auto reordered = stable(80);
            Check(reordered.graphBuilds == beforeOrder.graphBuilds + 1,
                "order invalidation rebuilds exactly once before returning to cached reflection");
            std::reverse(techniques.begin(), techniques.end());
            orderPolicy = OrderPolicy::RewriteOwned;
            host.natural->reorder_techniques(techniques.size(), techniques.data());
            for (unsigned n = 0; n < 3; ++n)
                Check(!frame().EffectsExecuted() && host.Read() == 32, "rewritten owned BEFORE request grants no rendering authority");
            Check(rewrittenOrders != 0, "another real addon rewrote the owned reorder request");
            orderPolicy = OrderPolicy::Allow;
            settle(96);
            const auto restored = stable(96);
            host.natural->reload_effect_next_frame("CacheProbe.fx");
            bool reloaded = false;
            for (unsigned n = 0; n < 300; ++n) {
                frame();
                const auto current = HoYoShade::Testing::ReadSelectionCache(host.natural);
                if (current.topology > restored.topology && HoYoShade::ReadStatus().natural.captureReady) {
                    reloaded = true; break;
                }
                Sleep(10);
            }
            Check(reloaded, "a second real reload revokes the old topology and captures the new graph");
            // Re-query the post-reload handle and continue owned rendering.
            const auto reloadedUniform = host.natural->find_uniform_variable("CacheProbe.fx", "AddRed");
            Check(reloadedUniform.handle != 0, "reload publishes a fresh real uniform handle");
            host.natural->set_uniform_value_float(reloadedUniform, &value, 1);
            settle(96);
            const auto finalCache = stable(96);
            auto* destroyed = host.natural;
            host.destroy(host.natural); host.natural = nullptr;
            const auto retired = HoYoShade::Testing::ReadSelectionCache(destroyed);
            Check(!retired.available && !retired.revision && !retired.topology,
                "real destroy callback removes both natural selection and event lifetime");
            std::printf("PASS real-core selection cache: %u checks, graph_builds=%llu snapshots=%llu; no game/performance acceptance\n",
                checks, finalCache.graphBuilds, finalCache.snapshots);
            return 0;
        }
        if (launchpadMode) {
            const auto first=host.ReadNormals(); host.pattern=1; host.update(host.natural); host.Upload();
            const auto result=host.Filter(701); Check(result.EffectsExecuted() && result.depthAvailable,"LP/MXAO next frame current input");
            const auto next=host.ReadNormals(); Check(first!=next,"LP normals follow changed asymmetric depth");
            host.update(host.natural); host.Upload();
            const auto missing=host.Filter(702, Host::Input::MissingDepth); Check(!missing.EffectsExecuted() && host.Read()==32,"LP/MXAO missing depth leaves SR input unchanged");
            host.update(host.natural); host.Upload();
            const auto mismatch=host.Filter(703, Host::Input::WrongFrame); Check(!mismatch.EffectsExecuted() && host.Read()==32,"LP/MXAO mismatched frame rejected");
            std::printf("PASS real LP/MXAO WARP: %u checks, normals=%llx/%llx; no game/performance acceptance\n",checks,first,next);return 0;
        }
        if (depthMode) {
            for (unsigned frame = 241; frame < 249; ++frame) {
                host.pattern = frame & 1; host.update(host.natural); host.Upload();
                const auto result = host.Filter(frame); Check(result.EffectsExecuted() && result.depthAvailable, "alternating source depth remains available");
                host.CheckDepthPixels();
            }
            host.update(host.natural); host.Upload();
            const auto wrongFormat = host.Filter(249, Host::Input::WrongFormat);
            Check(!wrongFormat.depthAvailable, "mismatched typed depth view cannot become DEPTH");
            host.update(host.natural); host.Upload();
            const auto unknown = host.Filter(250, Host::Input::UnknownColor);
            Check(!unknown.Submitted() && host.Read() == 32, "unknown input transfer rejected before depth rendering");
            bool reverseObserved = false;
            for (unsigned frame = 251; frame < 600; ++frame) {
                host.update(host.natural); host.Upload();
                const auto result = host.Filter(frame, Host::Input::ReverseZ);
                if (result.EffectsExecuted() && result.depthAvailable) {
                    host.CheckDepthPixels(true); reverseObserved = true; break;
                }
                Sleep(10); // Allow the private core's depth-semantics reload to finish.
            }
            Check(reverseObserved, "real depth shader consumes reverse Z after private reload");
            std::printf("PASS real core same-frame depth: %u checks; WARP, no game/performance acceptance\n", checks); return 0;
        }
        // The natural runtime's startup splash is independent GUI work. Let
        // its five-second display expire before comparing every effect pixel.
        Sleep(5200);
        host.update(host.natural); // finish any owned-stage suppression epoch
        host.NaturalPixels(false, false);
        host.NaturalPixels(true, true);
        host.NaturalPixels(true, true, true);
        {
            HoYoShade::BridgeSourceResize resize(&host);
            host.NaturalPixels(true, false);
        }
        HoYoShade::ForgetBridgeSource(&host);
        host.NaturalPixels(true, false);
        HoYoShade::RegisterDirectChain(host.chain.Get(), &host);
        host.NaturalPixels(true, true, true);
        {
            HoYoShade::DirectResizeScope resize(host.chain.Get(), &host);
            Check(SUCCEEDED(resize.Result()), "idle direct resize reservation");
            host.NaturalPixels(true, false);
            resize.Complete(S_OK);
        }
        host.NaturalPixels(true, true);
        HoYoShade::ForgetDirectChain(host.chain.Get(), &host);
        host.NaturalPixels(true, false);
        HoYoShade::RegisterBridgeSource(&host, host.chain.Get(), host.device11.Get());
        HoYoShade::Testing::EnableHost(false); host.Upload();
        Check(!host.Filter(241).Submitted() && host.Read() == 32, "off leaves unfiltered SR input");
        std::printf("PASS real ReShade BeforeSR WARP: %u checks; no NGX/game/display acceptance\n", checks);
        return 0;
    } catch (const std::exception& error) { std::fprintf(stderr, "FAIL: %s\n", error.what()); return 1; }
}
