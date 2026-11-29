// SPDX-License-Identifier: GPL-3.0-or-later
// Included only by the isolated actual-DLL host. No production GPU readbacks.
#include "../../runtime/F6PresentationProbe.h"
#include <d3d11_1.h>
#include <vector>
#include <fstream>
#include <dwmapi.h>

namespace PresentationHost
{
using namespace F6PresentationProbe;
struct Picture { uint64_t hash; std::array<unsigned, 4> hud, center; };
unsigned serial = 0, eval = 0, writes = 0, sentinelWrites = 0, sources = 0;
bool sentinel = false, rawOnly = false;
bool requireStable = false, haveSourceNr = false;
bool finishedBridge = false, sawFinishedWrite = false, sawFinishedSubmission = false;
Stage expectedBridgeStage = Stage::RawCopy;
uint64_t bridgeChainIdentity = 0, bridgeColourIdentity = 0;
const char* change = "unchanged";
Picture raw {}, filtered {};
Picture sourceNr {};

uint64_t Identity(IUnknown* object)
{
    ComPtr<IUnknown> identity;
    Hr(object->QueryInterface(IID_PPV_ARGS(&identity)), "fixture canonical COM identity");
    return reinterpret_cast<uintptr_t>(identity.Get());
}

void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER barrier {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

void WINAPI Observe(const Sample* sample)
{
    Check(sample && sample->color && sample->queue, "probe borrows actual FG color and queue");
    const bool sourceStage = sample->stage == Stage::SourceOutput;
    if (finishedBridge) {
        Check(sample->stage == expectedBridgeStage, "same Present must provide RawCopy, AfterNr, then FgInput; no SourceOutput");
        if (sample->stage == Stage::RawCopy) {
            bridgeChainIdentity = Identity(sample->chain);
            bridgeColourIdentity = Identity(sample->color);
        } else {
            Check(bridgeChainIdentity == Identity(sample->chain) && bridgeColourIdentity == Identity(sample->color),
                "all stages must observe the same endpoint and backbuffer");
        }
        expectedBridgeStage = sample->stage == Stage::RawCopy ? Stage::AfterNr :
            sample->stage == Stage::AfterNr ? Stage::FgInput : Stage::RawCopy;
    }
    ComPtr<ID3D12Resource> actual;
    if (sourceStage) actual = sample->color;
    else Hr(sample->chain->GetBuffer(sample->fgIndex, IID_PPV_ARGS(&actual)), "query actual FG buffer");
    Check(actual.Get() == sample->color, "probe observes FG buffer, not wrapper DX11 GetBuffer");
    ComPtr<ID3D12Device> device;
    Hr(sample->queue->GetDevice(IID_PPV_ARGS(&device)), "probe queue device");
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "probe allocator");
    Hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
        IID_PPV_ARGS(&list)), "probe list");
    const auto desc = actual->GetDesc();
    Check(desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM, "probe exact RGBA8 target");

    // A labeled test writer makes a lost publication unambiguous even if the
    // installed NR model cannot run in this synthetic scene. It is not NR proof.
    ComPtr<ID3D12DescriptorHeap> heap;
    const auto arrival = sourceStage ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_PRESENT;
    if (sentinel && sourceStage) {
        D3D12_DESCRIPTOR_HEAP_DESC hd {}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 1;
        Hr(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)), "sentinel RTV heap");
        const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(actual.Get(), nullptr, rtv);
        Transition(list.Get(), actual.Get(), arrival, D3D12_RESOURCE_STATE_RENDER_TARGET);
        const float mark[] {0.75f, 0.125f, 0.5f, 1};
        list->ClearRenderTargetView(rtv, mark, 0, nullptr);
        Transition(list.Get(), actual.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, arrival);
        ++sentinelWrites;
    }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp {}; UINT64 bytes = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, nullptr, nullptr, &bytes);
    D3D12_HEAP_PROPERTIES hp {}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd {}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = bytes;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> readback;
    Hr(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr, IID_PPV_ARGS(&readback)), "probe readback");
    Transition(list.Get(), actual.Get(), arrival, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION from {}, to {};
    from.pResource = actual.Get(); from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.pResource = readback.Get(); to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint = fp;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Transition(list.Get(), actual.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, arrival);
    Hr(list->Close(), "close probe");
    if (sample->fence) Hr(sample->queue->Wait(sample->fence, sample->value), "order exact raw-copy producer");
    ID3D12CommandList* batch[] {list.Get()}; sample->queue->ExecuteCommandLists(1, batch);
    ComPtr<ID3D12Fence> fence; Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "probe fence");
    Hr(sample->queue->Signal(fence.Get(), 1), "signal probe's own real queue");
    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr); Check(event != nullptr, "probe event");
    Hr(fence->SetEventOnCompletion(1, event), "probe event registration");
    const auto waited = WaitForSingleObject(event, 30000); CloseHandle(event);
    Check(waited == WAIT_OBJECT_0, "probe own actual queue completed");
    void* data = nullptr; const D3D12_RANGE range {0, size_t(bytes)};
    Hr(readback->Map(0, &range, &data), "map FG input readback");
    const auto* pixels = static_cast<const unsigned char*>(data) + fp.Offset;
    Picture picture {14695981039346656037ull, {}, {}};
    for (UINT y = 0; y < desc.Height; ++y)
        for (UINT x = 0; x < UINT(desc.Width) * 4; ++x) {
            picture.hash ^= pixels[size_t(y) * fp.Footprint.RowPitch + x]; picture.hash *= 1099511628211ull;
        }
    for (unsigned c = 0; c < 4; ++c) {
        picture.hud[c] = pixels[32ull * fp.Footprint.RowPitch + 32 * 4 + c];
        picture.center[c] = pixels[size_t(desc.Height / 2) * fp.Footprint.RowPitch + (desc.Width / 2) * 4 + c];
    }
    const D3D12_RANGE none {0, 0}; readback->Unmap(0, &none);
    if (sourceStage) {
        ++sources;
        writes += sample->nrResult == 1;
        haveSourceNr = sentinel || sample->nrResult == 1;
        sourceNr = picture;
    }
    if (sample->stage == Stage::RawCopy) {
        raw = picture;
        if (serial % 4 == 0 && haveSourceNr && eval != 13)
            Check(raw.hash == sourceNr.hash, "actual SR source NR pixels survive original DX11 copyback and game composition");
    }
    if (sample->stage == Stage::AfterNr) {
        filtered = picture;
        if (!finishedBridge)
            Check(sample->nrResult == 0 && filtered.hash == raw.hash, "Present has no independent NR writer");
    }
    if (finishedBridge) {
        if (sample->stage == Stage::AfterNr) {
            sawFinishedWrite = sample->nrResult == 1;
            sawFinishedSubmission = sample->fence != nullptr || sample->value != 0;
            if (sawFinishedWrite) {
                Check(sample->fence && sample->value && sample->value != UINT64_MAX, "NR write has its actual queue fence");
                const auto done = sample->fence->GetCompletedValue();
                Check(done != UINT64_MAX && done >= sample->value, "actual NR fence completed before the readback");
                std::printf("bridge-write evaluate=%u present=%u owner=%llu color=%llu queue=%llu fence=%llu fenceValue=%llu changed=%u\n",
                    eval, serial, Identity(sample->chain), Identity(sample->color), Identity(sample->queue),
                    Identity(sample->fence), sample->value, unsigned(filtered.hash != raw.hash));
            } else {
                Check(sample->nrResult == 0 && filtered.hash == raw.hash,
                    "NR NoWrite leaves this exact copied source unchanged");
            }
        }
        if (sample->stage == Stage::FgInput) {
            Check((sample->nrResult == 1) == sawFinishedWrite && picture.hash == filtered.hash,
                "writeback bytes survive to the actual pre-Present input resource");
        }
        return;
    }
    if (sample->stage == Stage::FgInput) {
        // Opti's own composition is between these observations. Preserve both
        // hashes; an overlay delta is not an NR publication failure.
        if (serial % 4 == 0) {
            if (haveSourceNr) sourceNr = picture;
        }
        if (requireStable && serial % 4 == 1 && haveSourceNr)
            Check(picture.center == sourceNr.center, "unchanged second Present must retain this source's completed NR pixels");
        if (eval == 13) Check(sample->nrResult != 1 && std::abs(int(picture.center[0]) - 64) <= 1 &&
            picture.center[1] == 0 && std::abs(int(picture.center[2]) - 128) <= 1,
            "invalid B keeps its current raw scene, never A's NR");
        if (serial % 4 == 2 && eval <= 12) {
            Check(picture.hud[0] == 0 && picture.hud[1] == 255 && picture.hud[2] == 0,
                "new game HUD remains current over this source NR");
            if (haveSourceNr) Check(picture.center == sourceNr.center, "HUD-only update retains scene NR pixels");
        }
        if (serial % 4 == 3 && eval <= 12)
            Check(picture.center[0] == 0 && picture.center[1] == 0 && picture.center[2] == 255,
                "whole-scene change remains current without replaying a previous NR picture");
    }
    std::printf("sample eval=%u present=%u change=%s stage=%u dx11=%u fg=%u color=%p queue=%p fence=%p:%llu nr=%u hash=%016llx hud=%u,%u,%u center=%u,%u,%u\n",
        eval, serial, change, unsigned(sample->stage), sample->dx11Index, sample->fgIndex, sample->color,
        sample->queue, sample->fence, static_cast<unsigned long long>(sample->value), sample->nrResult,
        static_cast<unsigned long long>(picture.hash), picture.hud[0], picture.hud[1], picture.hud[2],
        picture.center[0], picture.center[1], picture.center[2]);
}

struct StarRailRecoveryFixture
{
    static inline uint64_t faultFrame = 0;
    static inline unsigned warnings = 0;
    static inline unsigned releaseCalls = 0;
    static inline HWND target = nullptr;
    static inline HWND presentedWindow = nullptr;
    static inline IDXGISwapChain1* source = nullptr;
    static inline bool resizeContended = false;
    static void WINAPI ObserveTarget(const Sample* sample)
    {
        if (sample->stage != Stage::FgInput) return;
        if (source && !resizeContended && eval >= 5)
        {
            HRESULT result = E_UNEXPECTED;
            std::thread window([&] { result = source->ResizeBuffers(1, 1024, 1024, DXGI_FORMAT_R8G8B8A8_UNORM, 0); });
            window.join();
            Check(result == DXGI_ERROR_WAS_STILL_DRAWING, "concurrent source resize returns while present is active");
            resizeContended = true;
        }
        Check(sample->chain && SUCCEEDED(sample->chain->GetHwnd(&presentedWindow)) &&
            presentedWindow == target, "the FG presenter owns the visible fixture window");
    }
    static BOOL WINAPI Fault(StarRailFault stage, uint64_t frame)
    {
        if (stage == StarRailFault::TeardownOff) return TRUE;
        if (stage == StarRailFault::Capability &&
            ((!faultFrame && eval >= 12) || (warnings == 1 && eval == 20 && frame != faultFrame)))
        {
            faultFrame = frame;
            std::printf("test capability unavailable: source=%llu evaluate=%u\n",
                static_cast<unsigned long long>(frame), eval);
            return TRUE;
        }
        if (stage == StarRailFault::RetainedOff && frame == faultFrame && warnings < 2)
        {
            ++warnings;
            return TRUE;
        }
        if (stage == StarRailFault::ReleaseOff)
        {
            Check(frame > faultFrame, "release Off follows the rejected source");
            ++releaseCalls;
            return TRUE;
        }
        return FALSE;
    }

    static void CheckDisplayed(HWND window, COLORREF expected)
    {
        POINT pixel{512,512};
        Check(ClientToScreen(window, &pixel) != FALSE, "fixture sample point");
        const auto deadline = GetTickCount64() + 2000;
        COLORREF observed = CLR_INVALID;
        HWND sampledWindow = nullptr;
        do {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                DispatchMessageW(&message);
            Hr(DwmFlush(), "compositor flush");
            const auto screen = GetDC(nullptr);
            Check(screen != nullptr, "screen DC");
            observed = GetPixel(screen, pixel.x, pixel.y);
            ReleaseDC(nullptr, screen);
            sampledWindow = WindowFromPoint(pixel);
            const auto matches = [&](unsigned want, unsigned actual) {
                return want ? actual >= 180 : actual <= 40;
            };
            if (presentedWindow == window && observed != CLR_INVALID &&
                matches(GetRValue(expected),GetRValue(observed)) &&
                matches(GetGValue(expected),GetGValue(observed)) &&
                matches(GetBValue(expected),GetBValue(observed))) return;
            Sleep(10);
        } while (GetTickCount64() < deadline);
        std::fprintf(stderr, "pixel=(%ld,%ld) actual=%08lx expected=%08lx sampled_window=%p fixture=%p\n",
            pixel.x,pixel.y,observed,expected,static_cast<void*>(sampledWindow),static_cast<void*>(window));
        Check(false, "current source must reach the visible fixture window");
    }
};

void Run(HMODULE module, bool useSentinel, bool stable, bool rawControl = false, bool starRailRecovery = false,
         bool productionResize = false, bool finishedPictureBridge = false)
{
    sentinel = useSentinel;
    rawOnly = rawControl;
    requireStable = stable;
    finishedBridge = finishedPictureBridge;
    std::printf("probe require_stable=%u sentinel=%u\n", requireStable ? 1u : 0u, sentinel ? 1u : 0u);
    if (starRailRecovery)
        Entry<void (WINAPI*)(InjectStarRailFault)>(module, "F6_Test_SetStarRailRecoveryFault")(&StarRailRecoveryFixture::Fault);
    else if (!productionResize)
        Entry<Install>(module, "F6_Test_SetPresentationProbe")(&Observe);
    const auto createFactory = Entry<decltype(&CreateDXGIFactory1)>(module, "CreateDXGIFactory1");
    ComPtr<IDXGIFactory2> factory;
    const auto deadline = GetTickCount64() + 10000;
    for (;;) {
        factory.Reset(); Hr(createFactory(IID_PPV_ARGS(&factory)), "real F6 factory");
        std::ifstream log("OptiScaler.log"); std::string line; bool ready = false;
        while (std::getline(log, line)) if (line.find("hkCreateDXGIFactory1 Caller:") != std::string::npos) ready = true;
        if (ready) break;
        Check(GetTickCount64() < deadline, "F6 factory installation completed"); Sleep(20);
    }
    ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
    Hr(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
        &device, nullptr, &context), "real DX11 device");
    const auto hwnd = CreateWindowExW(starRailRecovery ? WS_EX_TOPMOST | WS_EX_NOACTIVATE : 0,
        L"STATIC", L"F6 isolated presentation fixture", WS_POPUP,
        0, 0, 1024, 1024, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(hwnd != nullptr, "isolated presentation window");
    if (starRailRecovery)
    {
        StarRailRecoveryFixture::target = hwnd;
        Entry<Install>(module, "F6_Test_SetPresentationProbe")(&StarRailRecoveryFixture::ObserveTarget);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        UpdateWindow(hwnd);
    }
    DXGI_SWAP_CHAIN_DESC1 desc {}; desc.Width = desc.Height = 1024; desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = desc.BufferCount = 1; desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    if (productionResize) {
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        desc.BufferCount = 2;
    }
    ComPtr<IDXGISwapChain1> chain;
    Hr(factory->CreateSwapChainForHwnd(device.Get(), hwnd, &desc, nullptr, nullptr, &chain), "actual ForHwnd");
    if (starRailRecovery) StarRailRecoveryFixture::source = chain.Get();
    ComPtr<IDXGISwapChain2> latency;
    HANDLE sourceWait = nullptr;
    if (productionResize) {
        Hr(chain.As(&latency), "latency interface");
        sourceWait = latency->GetFrameLatencyWaitableObject();
        Check(sourceWait != nullptr, "initial source waitable");
        Hr(latency->SetMaximumFrameLatency(2), "source depth");
    }
    MEMORY_BASIC_INFORMATION info {};
    auto** table = *reinterpret_cast<void***>(chain.Get());
    Check(VirtualQuery(table[7], &info, sizeof(info)) && info.AllocationBase == module, "actual F6 wrapper identity");
    ComPtr<ID3D11Texture2D> back; Hr(chain->GetBuffer(0, IID_PPV_ARGS(&back)), "game's actual DX11 buffer");
    ComPtr<ID3D11RenderTargetView> rtv; Hr(device->CreateRenderTargetView(back.Get(), nullptr, &rtv), "game RTV");
    ComPtr<ID3D11DeviceContext1> context1; Hr(context.As(&context1), "HUD-only rectangle writer");
    using Init = NVSDK_NGX_Result (NVSDK_CONV*)(unsigned long long, const wchar_t*, ID3D11Device*, NVSDK_NGX_Version, const NVSDK_NGX_FeatureCommonInfo*);
    Ngx(Entry<Init>(module, "NVSDK_NGX_D3D11_Init_Ext")(0x1337, L".", device.Get(), NVSDK_NGX_Version_API, nullptr), "real NGX init");
    NVSDK_NGX_Parameter* p = nullptr;
    Ngx(Entry<decltype(&NVSDK_NGX_D3D11_AllocateParameters)>(module, "NVSDK_NGX_D3D11_AllocateParameters")(&p), "allocate NGX");
    Frame frame(device.Get(), 512, true);
    p->Set(NVSDK_NGX_Parameter_Width, 512u); p->Set(NVSDK_NGX_Parameter_Height, 512u);
    p->Set(NVSDK_NGX_Parameter_OutWidth, 1024u); p->Set(NVSDK_NGX_Parameter_OutHeight, 1024u);
    p->Set(NVSDK_NGX_Parameter_PerfQualityValue, NVSDK_NGX_PerfQuality_Value_MaxPerf);
    p->Set(NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags, int((productionResize ? 0 : NVSDK_NGX_DLSS_Feature_Flags_AutoExposure) |
        NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted));
    NVSDK_NGX_Handle* handle = nullptr;
    Ngx(Entry<decltype(&NVSDK_NGX_D3D11_CreateFeature)>(module, "NVSDK_NGX_D3D11_CreateFeature")(
        context.Get(), NVSDK_NGX_Feature_SuperSampling, p, &handle), "real SR feature");
    const auto evaluate = Entry<F6EvaluateV1>(module, k_f6_evaluate_v1);
    if (finishedBridge) {
        unsigned consecutiveWrites = 0;
        for (eval = 1; eval <= 24; ++eval) {
            frame.Fill(context.Get(), {256u + eval % 2 * 8u, 512u, 800u});
            frame.Bind(p);
            p->Set(NVSDK_NGX_Parameter_Reset, eval == 1 ? 1 : 0);
            F6EvalReceiptV1 receipt;
            Ngx(evaluate(context.Get(), handle, p, nullptr, eval, &receipt), "fresh bridge SR Evaluate");
            Check(f6_output_status(receipt, eval, handle, context.Get(), frame.output.Get()) == F6OutputStatus::current_output_ordered,
                "finished-picture fixture receives a current SR source");
            context->CopyResource(back.Get(), frame.output.Get());
            ++serial;
            Hr(chain->Present(0, 0), "first Present of current SR source");
            Check(expectedBridgeStage == Stage::RawCopy, "first Present completed the probe sequence");
            consecutiveWrites = sawFinishedWrite ? consecutiveWrites + 1 : 0;
            if (consecutiveWrites >= 4 && filtered.hash != raw.hash) break;
        }
        Check(consecutiveWrites >= 4 && filtered.hash != raw.hash, "warm fixture observed consecutive real NR writes with a changed endpoint");
        ++serial;
        const DXGI_PRESENT_PARAMETERS parameters {};
        Hr(chain->Present1(0, 0, &parameters), "repeat using Present1 with no new Evaluate");
        Check(expectedBridgeStage == Stage::RawCopy && !sawFinishedWrite && !sawFinishedSubmission && filtered.hash == raw.hash,
            "repeat copies current game colour and must not run NR a second time or replay an older picture");
        std::puts("PASS bridge finished-picture writeback and repeat; FG consumer and scanout unknown");
        std::fflush(stdout);
        return;
    }
    if (productionResize) {
        const auto compareObjects = reinterpret_cast<decltype(&CompareObjectHandles)>(
            GetProcAddress(GetModuleHandleW(L"KernelBase.dll"), "CompareObjectHandles"));
        Check(compareObjects != nullptr, "Windows handle comparison API");
        const auto sameWaitObject = [&] {
            const auto handle = latency->GetFrameLatencyWaitableObject();
            const bool same = handle && compareObjects(sourceWait, handle);
            if (handle && handle != sourceWait) CloseHandle(handle);
            return same;
        };
        for (eval = 1; eval <= 20; ++eval) {
            frame.Fill(context.Get(), {256u,512u,800u});
            frame.Bind(p);
            F6EvalReceiptV1 receipt;
            Ngx(evaluate(context.Get(), handle, p, nullptr, eval, &receipt), "production SR Evaluate");
            Check(sameWaitObject(), "same source waitable after SR binding");
            if (eval == 12) {
                context->ClearState(); rtv.Reset(); back.Reset(); context->Flush();
                Hr(chain->ResizeBuffers(2,1024,1024,desc.Format,desc.Flags), "equivalent resize");
                UINT depth = 0;
                Hr(latency->GetMaximumFrameLatency(&depth), "read source depth");
                Check(depth == 2 && sameWaitObject(), "stable source owner after resize");
            }
            Hr(chain->Present(0,0), "post-evaluate Present");
        }
        CloseHandle(sourceWait);
        std::puts("PASS StarRail production resize and 20 source Presents");
        std::fflush(stdout);
        return;
    }
    if (starRailRecovery)
    {
        unsigned before = 0, after = 0, afterSecond = 0;
        for (eval = 1; eval <= 24; ++eval)
        {
            frame.Fill(context.Get(), {256u, 512u, 800u});
            frame.Bind(p);
            p->Set(NVSDK_NGX_Parameter_Reset, eval == 1 ? 1 : 0);
            F6EvalReceiptV1 receipt;
            Ngx(evaluate(context.Get(), handle, p, nullptr, eval, &receipt), "StarRail fixture SR Evaluate");
            const auto oldWarnings = StarRailRecoveryFixture::warnings;
            const bool green = (eval & 1u) != 0;
            const float color[] {0, green ? 1.0f : 0.0f, green ? 0.0f : 1.0f, 1};
            context->ClearRenderTargetView(rtv.Get(), color);
            const auto result = chain->Present(1, 0);
            if (StarRailRecoveryFixture::warnings != oldWarnings)
            {
                Check(result == DXGI_ERROR_INVALID_CALL, "uncertain FG frame vetoes SDK Present");
                continue;
            }
            Check(result == S_OK, "actual StarRail visible Present");
            if (!StarRailRecoveryFixture::warnings) ++before;
            else if (after < 2 || StarRailRecoveryFixture::warnings == 2)
            {
                StarRailRecoveryFixture::CheckDisplayed(hwnd, green ? RGB(0,255,0) : RGB(0,0,255));
                std::printf("displayed base source after warning: evaluate=%u green=%u\n", eval, green);
                if (StarRailRecoveryFixture::warnings == 2) ++afterSecond;
                else ++after;
            }
        }
        Check(StarRailRecoveryFixture::resizeContended && before >= 2 && after == 2 && afterSecond >= 3 && StarRailRecoveryFixture::warnings == 2 &&
            StarRailRecoveryFixture::releaseCalls == 2,
            "second warning stays on visible changing source frames");
        std::puts("PASS StarRail displayed two source frames after retained Off warning");
        return;
    }
    // Several true sources allow an asynchronous NR model to become ready.
    // Each source then has four Presents: identical, identical, HUD-only, scene.
    for (eval = 1; eval <= 12; ++eval) {
        frame.Fill(context.Get(), {128u + eval * 32u, 512u, 800u}); frame.Bind(p);
        p->Set(NVSDK_NGX_Parameter_Reset, eval == 1 ? 1 : 0);
        F6EvalReceiptV1 receipt;
        Ngx(evaluate(context.Get(), handle, p, nullptr, eval, &receipt), "real current SR Evaluate");
        Check(f6_output_status(receipt, eval, handle, context.Get(), frame.output.Get()) == F6OutputStatus::current_output_ordered,
            "current source receipt before Present");
        if (rawOnly) frame.CheckPixels(context.Get(), {128u + eval * 32u, 512u, 800u}, false);
        context->CopyResource(back.Get(), frame.output.Get());
        for (unsigned n = 0; n < 4; ++n) {
            serial = (eval - 1) * 4 + n;
            change = n < 2 ? "unchanged" : n == 2 ? "hud-only" : "whole-scene";
            if (n == 2) { const D3D11_RECT rect {0,0,64,64}; const float hud[] {0,1,0,1}; context1->ClearView(rtv.Get(), hud, &rect, 1); }
            if (n == 3) { const float scene[] {0,0,1,1}; context->ClearRenderTargetView(rtv.Get(), scene); }
            const DXGI_PRESENT_PARAMETERS parameters {};
            Hr(n % 2 ? chain->Present1(0, 0, &parameters) : chain->Present(0, 0), "actual wrapper Present/Present1");
        }
    }
    // A failed attempt must not authorize reuse of A; a later successful C
    // must be observed independently. The backbuffer is deliberately changed.
    eval = 13;
    frame.Fill(context.Get(), {128, 256, 512}); frame.Bind(p);
    p->Set(NVSDK_NGX_Parameter_Color, static_cast<ID3D11Resource*>(nullptr));
    F6EvalReceiptV1 failed;
    const auto failure = evaluate(context.Get(), handle, p, nullptr, eval, &failed);
    std::printf("invalid-B result=%08x status=%u\n", unsigned(failure), unsigned(failed.status));
    Check(failed.status != F6OutputStatus::current_output_ordered, "invalid B has no authoritative current output receipt");
    const float mark[] {0.25f,0,0.5f,1}; context->ClearRenderTargetView(rtv.Get(), mark);
    change = "failed-B";
    for (unsigned n = 0; n < 2; ++n) {
        serial = 48 + n; Hr(chain->Present(0, 0), "raw B Present after failed Evaluate");
    }
    eval = 14;
    frame.Fill(context.Get(), {704, 128, 256}); frame.Bind(p);
    F6EvalReceiptV1 recovered;
    Ngx(evaluate(context.Get(), handle, p, nullptr, eval, &recovered), "successful C after failed B");
    Check(recovered.status == F6OutputStatus::current_output_ordered, "successful C publishes its own current output");
    context->CopyResource(back.Get(), frame.output.Get()); change = "recovered-C";
    for (unsigned n = 0; n < 2; ++n) {
        serial = 52 + n; Hr(chain->Present(0, 0), "C Present after recovery");
    }
    const auto toggleNr = Entry<void (WINAPI*)(BOOL)>(module, "F6_Test_SetNrEnabled");
    const auto evaluateSource = [&](Frame& input, unsigned source, const std::array<UINT,3>& rgb, bool original) {
        eval = source; input.Fill(context.Get(), rgb); input.Bind(p); p->Set(NVSDK_NGX_Parameter_Reset, 0);
        F6EvalReceiptV1 receipt;
        Ngx(evaluate(context.Get(), handle, p, nullptr, eval, &receipt), "current source after toggle or resize");
        Check(receipt.status == F6OutputStatus::current_output_ordered, "current output after toggle or resize");
        if (original) input.CheckPixels(context.Get(), rgb, false);
        context->CopyResource(back.Get(), input.output.Get()); change = "toggle-or-resize";
        for (unsigned n = 0; n < 2; ++n) {
            serial = (source - 1) * 4 + n;
            Hr(chain->Present(0, 0), "repeated current Present after toggle or resize");
        }
    };
    const auto beforeOff = writes;
    toggleNr(FALSE);
    evaluateSource(frame, 15, {128,704,256}, !sentinel);
    Check(writes == beforeOff, "NR off never records the model or replays its prior result");
    toggleNr(!rawOnly && !sentinel);
    evaluateSource(frame, 16, {256,192,704}, rawOnly);
    Check(rawOnly || sentinel || writes > beforeOff, "NR resumes current-source writes after re-enabling");

    // Release every actual DX11 backbuffer reader before the real resize.
    const auto beforeResize = writes;
    rtv.Reset(); back.Reset(); context->Flush();
    Hr(chain->ResizeBuffers(1, 768, 768, DXGI_FORMAT_R8G8B8A8_UNORM, 0), "actual interop ResizeBuffers");
    Hr(chain->GetBuffer(0, IID_PPV_ARGS(&back)), "new actual game backbuffer");
    Ngx(Entry<decltype(&NVSDK_NGX_D3D11_ReleaseFeature)>(module, "NVSDK_NGX_D3D11_ReleaseFeature")(handle), "retire original source feature");
    Frame resized(device.Get(), 384, true);
    p->Set(NVSDK_NGX_Parameter_Width, 384u); p->Set(NVSDK_NGX_Parameter_Height, 384u);
    p->Set(NVSDK_NGX_Parameter_OutWidth, 768u); p->Set(NVSDK_NGX_Parameter_OutHeight, 768u);
    Ngx(Entry<decltype(&NVSDK_NGX_D3D11_CreateFeature)>(module, "NVSDK_NGX_D3D11_CreateFeature")(
        context.Get(), NVSDK_NGX_Feature_SuperSampling, p, &handle), "new source feature for actual resize");
    for (unsigned n = 17; n <= 20; ++n)
        evaluateSource(resized, n, {128 + n * 16,256,704}, rawOnly);
    Check(rawOnly || sentinel || writes > beforeResize,
        "NR resumes current-source writes after successful resize and feature recreation");
    Check(rawOnly ? writes == 0 : sentinel ? sentinelWrites != 0 : writes != 0,
        "test actually observed its declared model or raw control at SR output");
    Check(sources == 19 && writes <= sources, "one current source recording per valid Evaluate; failed B cannot publish");
    std::printf("PASS actual presentation observation checks=%u sources=%u modelWrites=%u resizedWrites=%u testWriter=%u rawControl=%u generatedPixels=unknown\n", checks, sources, writes, writes-beforeResize, sentinelWrites, rawOnly);
    std::puts(rawOnly ? "Raw SR pixels passed actual copyback and repeated Present; generated/display pixels remain unknown." :
        "Source NR pixels passed actual copyback and repeated Present; generated/display pixels remain unknown.");
}
}
