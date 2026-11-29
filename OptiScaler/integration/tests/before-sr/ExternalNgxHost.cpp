#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <nvsdk_ngx.h>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <string_view>
using Microsoft::WRL::ComPtr;
static void Require(bool ok, const char *name)
{
    if (!ok)
        throw std::runtime_error(name);
}
static void Hr(HRESULT result)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "HRESULT %08lx\n", result);
        throw std::runtime_error("D3D12 operation");
    }
}
static void Ngx(NVSDK_NGX_Result result, const char *name)
{
    if (result != NVSDK_NGX_Result_Success)
    {
        std::fprintf(stderr, "NGX %08x\n", unsigned(result));
        throw std::runtime_error(name);
    }
}
template <typename T> T Export(HMODULE mod, const char *name)
{
    auto f = GetProcAddress(mod, name);
    Require(f != nullptr, name);
    return reinterpret_cast<T>(f);
}
struct IndirectDraw
{
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12CommandSignature> signature;
    ComPtr<ID3D12Resource> argument;

    void Init(ID3D12Device *device)
    {
        const D3D12_ROOT_SIGNATURE_DESC roots{};
        ComPtr<ID3DBlob> blob;
        Hr(D3D12SerializeRootSignature(&roots, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
        Hr(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)));
        const auto compile = [](std::string_view hlsl, const char *profile) {
            ComPtr<ID3DBlob> shader;
            Hr(D3DCompile(hlsl.data(), hlsl.size(), nullptr, nullptr, nullptr, "main", profile, 0, 0, &shader, nullptr));
            return shader;
        };
        const auto vertex = compile("float4 main(uint id:SV_VertexID):SV_Position {"
                                    "return float4(float2((id<<1)&2,id&2)*float2(2,-2)+float2(-1,1),0,1);}", "vs_5_0");
        const auto pixel = compile("float4 main():SV_Target { return float4(.4,.01,.7,1); }", "ps_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
        desc.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        Hr(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline)));
        const D3D12_INDIRECT_ARGUMENT_DESC type{D3D12_INDIRECT_ARGUMENT_TYPE_DRAW};
        const D3D12_COMMAND_SIGNATURE_DESC commands{sizeof(D3D12_DRAW_ARGUMENTS), 1, &type};
        Hr(device->CreateCommandSignature(&commands, nullptr, IID_PPV_ARGS(&signature)));
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = sizeof(D3D12_DRAW_ARGUMENTS);
        buffer.Height = buffer.MipLevels = buffer.DepthOrArraySize = buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
                                           D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&argument)));
        D3D12_DRAW_ARGUMENTS *data = nullptr;
        Hr(argument->Map(0, nullptr, reinterpret_cast<void **>(&data)));
        *data = {3, 1, 0, 0};
        argument->Unmap(0, nullptr);
    }

    void Record(ID3D12GraphicsCommandList *list, D3D12_CPU_DESCRIPTOR_HANDLE target, UINT extent) const
    {
        const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(extent), static_cast<float>(extent), 0, 1};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(extent), static_cast<LONG>(extent)};
        list->SetPipelineState(pipeline.Get());
        list->SetGraphicsRootSignature(root.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(1, &target, FALSE, nullptr);
        list->ExecuteIndirect(signature.Get(), 1, argument.Get(), 0, nullptr, 0);
    }
};
int main(int argc, char** argv)
{
    try
    {
        bool packed = false, indirect = false, expectBlocked = false;
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view mode = argv[index];
            if (mode == "packed") packed = true;
            else if (mode == "indirect-action") indirect = true;
            else if (mode == "expect-slot59-blocked") expectBlocked = true;
            else Require(false, "unknown fixture argument");
        }
        Require(!expectBlocked || indirect, "slot59 baseline requires indirect action");
        const auto dll = LoadLibraryW(L".\\OptiScaler.dll");
        Require(dll != nullptr, "load F6");
        const auto init =
            Export<NVSDK_NGX_Result (*)(unsigned long long, const wchar_t *, ID3D12Device *, NVSDK_NGX_Version,
                                        const NVSDK_NGX_FeatureCommonInfo *)>(dll, "NVSDK_NGX_D3D12_Init_Ext");
        const auto allocate =
            Export<decltype(&NVSDK_NGX_D3D12_AllocateParameters)>(dll, "NVSDK_NGX_D3D12_AllocateParameters");
        const auto create = Export<decltype(&NVSDK_NGX_D3D12_CreateFeature)>(dll, "NVSDK_NGX_D3D12_CreateFeature");
        const auto evaluate =
            Export<decltype(&NVSDK_NGX_D3D12_EvaluateFeature)>(dll, "NVSDK_NGX_D3D12_EvaluateFeature");
        ComPtr<IDXGIFactory4> factory;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; ++i)
        {
            DXGI_ADAPTER_DESC1 desc{};
            Hr(adapter->GetDesc1(&desc));
            if (desc.VendorId == 0x10de)
                break;
        }
        Require(adapter != nullptr, "NVIDIA hardware adapter");
        ComPtr<ID3D12Device> device;
        Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        ComPtr<ID3D12CommandQueue> queue;
        D3D12_COMMAND_QUEUE_DESC q{};
        Hr(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        ComPtr<ID3D12CommandAllocator> alloc;
        Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)));
        ComPtr<ID3D12GraphicsCommandList> cmd;
        Hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&cmd)));
        ComPtr<ID3D12Fence> done;
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&done)));
        UINT64 seq = 0;
        auto submit = [&] {
            Hr(cmd->Close());
            ID3D12CommandList *lists[]{cmd.Get()};
            queue->ExecuteCommandLists(1, lists);
            Hr(queue->Signal(done.Get(), ++seq));
            HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            Hr(done->SetEventOnCompletion(seq, ev));
            auto wait = WaitForSingleObject(ev, 10000);
            CloseHandle(ev);
            Require(wait == WAIT_OBJECT_0 && done->GetCompletedValue() != UINT64_MAX, "hardware completion");
            Hr(alloc->Reset());
            Hr(cmd->Reset(alloc.Get(), nullptr));
        };
        auto barrier = [&](ID3D12Resource *r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
            D3D12_RESOURCE_BARRIER b{};
            b.Transition = {r, 0, from, to};
            cmd->ResourceBarrier(1, &b);
        };
        constexpr UINT width = 512, output = 1024;
        constexpr auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        auto texture = [&](DXGI_FORMAT format, UINT dim, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width = d.Height = dim;
            d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
            d.Format = format;
            d.Flags = flags;
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            ComPtr<ID3D12Resource> r;
            Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r)));
            return r;
        };
        std::array resources{
            texture(packed ? DXGI_FORMAT_R8G8B8A8_TYPELESS : DXGI_FORMAT_R8G8B8A8_UNORM, width,
                    D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, read),
            texture(packed ? DXGI_FORMAT_R32G8X24_TYPELESS : DXGI_FORMAT_R32_FLOAT, width,
                    packed ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, read),
            texture(DXGI_FORMAT_R16G16_FLOAT, width, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, read)};
        auto target = texture(DXGI_FORMAT_R8G8B8A8_UNORM, output, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                              D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        ComPtr<ID3D12DescriptorHeap> rt;
        D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 3};
        Hr(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&rt)));
        std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 3> views{};
        ComPtr<ID3D12DescriptorHeap> ds;
        if (packed)
        {
            const D3D12_DESCRIPTOR_HEAP_DESC dsHeap{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1};
            Hr(device->CreateDescriptorHeap(&dsHeap, IID_PPV_ARGS(&ds)));
            D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
            dsv.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
            device->CreateDepthStencilView(resources[1].Get(), &dsv, ds->GetCPUDescriptorHandleForHeapStart());
        }
        for (UINT i = 0; i < 3; ++i)
        {
            views[i] = rt->GetCPUDescriptorHandleForHeapStart();
            views[i].ptr += i * device->GetDescriptorHandleIncrementSize(desc.Type);
            if (packed && i == 1) continue;
            D3D12_RENDER_TARGET_VIEW_DESC rtv{};
            rtv.Format = i == 0 ? DXGI_FORMAT_R8G8B8A8_UNORM : resources[i]->GetDesc().Format;
            rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(resources[i].Get(), &rtv, views[i]);
        }
        D3D12_RESOURCE_DESC b{};
        b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        b.Width = output * output * 4;
        b.Height = b.DepthOrArraySize = b.MipLevels = b.SampleDesc.Count = 1;
        b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        ComPtr<ID3D12Resource> result;
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                           IID_PPV_ARGS(&result)));
        Ngx(init(0x1337, L".", device.Get(), NVSDK_NGX_Version_API, nullptr), "init");
        IndirectDraw draw;
        if (indirect) draw.Init(device.Get());
        NVSDK_NGX_Parameter *p = nullptr;
        Ngx(allocate(&p), "allocate");
        p->Set(NVSDK_NGX_Parameter_Width, width);
        p->Set(NVSDK_NGX_Parameter_Height, width);
        p->Set(NVSDK_NGX_Parameter_OutWidth, output);
        p->Set(NVSDK_NGX_Parameter_OutHeight, output);
        p->Set(NVSDK_NGX_Parameter_PerfQualityValue, NVSDK_NGX_PerfQuality_Value_MaxPerf);
        p->Set(NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags,
               int(NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure));
        NVSDK_NGX_Handle *handle = nullptr;
        Ngx(create(cmd.Get(), NVSDK_NGX_Feature_SuperSampling, p, &handle), "create SR");
        Require(handle != nullptr, "SR handle");
        submit();
        p->Set(NVSDK_NGX_Parameter_Color, resources[0].Get());
        p->Set(NVSDK_NGX_Parameter_Depth, resources[1].Get());
        p->Set(NVSDK_NGX_Parameter_MotionVectors, resources[2].Get());
        p->Set(NVSDK_NGX_Parameter_Output, target.Get());
        p->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width, width);
        p->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height, width);
        p->Set(NVSDK_NGX_Parameter_Reset, 1);
        p->Set(NVSDK_NGX_Parameter_MV_Scale_X, 1.f);
        p->Set(NVSDK_NGX_Parameter_MV_Scale_Y, 1.f);
        p->Set(NVSDK_NGX_Parameter_FrameTimeDeltaInMsec, 16.67f);
        p->Set(NVSDK_NGX_Parameter_ExposureTexture, static_cast<ID3D12Resource *>(nullptr));
        p->Set(NVSDK_NGX_Parameter_DLSS_Pre_Exposure, 1.f);
        p->Set(NVSDK_NGX_Parameter_DLSS_Exposure_Scale, 1.f);
        p->Set(NVSDK_NGX_Parameter_Jitter_Offset_X, .25f);
        p->Set(NVSDK_NGX_Parameter_Jitter_Offset_Y, -.125f);
        p->Set(NVSDK_NGX_Parameter_Sharpness, 0.f);
        UINT consecutive = 0;
        unsigned a = 0, bottom = 0;
        bool indirectActive = false;
        ULONGLONG indirectStarted = 0;
        UINT firstPhaseFrame = 0;
        for (UINT frame = 0; frame - firstPhaseFrame < 400; ++frame)
        {
            const float col[]{.4f, .01f, .7f, 1.f}, nearZ[]{.25f, 0, 0, 0}, farZ[]{.75f, 0, 0, 0}, mv[4]{};
            const float sentinel[]{.08f, .2f, .05f, 1.f};
            const float *clear[]{indirectActive ? sentinel : col, nearZ, mv};
            for (UINT i = 0; i < 3; ++i)
            {
                if (packed && i == 1)
                {
                    barrier(resources[i].Get(), read, D3D12_RESOURCE_STATE_DEPTH_WRITE);
                    const auto dsv = ds->GetCPUDescriptorHandleForHeapStart();
                    const D3D12_RECT half{0, width / 2, width, width};
                    cmd->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, nearZ[0], 0, 0, nullptr);
                    cmd->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, farZ[0], 0, 1, &half);
                    barrier(resources[i].Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, read);
                    continue;
                }
                barrier(resources[i].Get(), read, D3D12_RESOURCE_STATE_RENDER_TARGET);
                cmd->ClearRenderTargetView(views[i], clear[i], 0, nullptr);
                if (i == 0 && indirectActive)
                    draw.Record(cmd.Get(), views[i], width);
                if (i == 1)
                {
                    D3D12_RECT half{0, width / 2, width, width};
                    cmd->ClearRenderTargetView(views[i], farZ, 1, &half);
                }
                barrier(resources[i].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, read);
            }
            Ngx(evaluate(cmd.Get(), handle, p, nullptr), "evaluate SR");
            barrier(target.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION src{target.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},
                dst{result.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            dst.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, output, output, 1, output * 4};
            cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            barrier(target.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            submit();
            UINT *pixels;
            Hr(result->Map(0, nullptr, reinterpret_cast<void **>(&pixels)));
            a = pixels[output * output / 4 + output / 2];
            bottom = pixels[3 * output * output / 4 + output / 2];
            result->Unmap(0, nullptr);
            auto matches = [](unsigned c, int green) {
                return abs(int(c & 255) - 102) <= 8 && abs(int(c >> 8 & 255) - green) <= 8 && (c >> 16 & 255) < 8;
            };
            const auto indirectUnfiltered = [](unsigned c) {
                return abs(int(c & 255) - 102) <= 8 && (c >> 8 & 255) < 8 && abs(int(c >> 16 & 255) - 179) <= 8;
            };
            const bool blockedPhase = indirectActive && expectBlocked;
            const bool expected = blockedPhase ? indirectUnfiltered(a) && indirectUnfiltered(bottom)
                                               : matches(a, 64) && matches(bottom, 191);
            consecutive = expected ? (consecutive < 4 ? consecutive + 1 : consecutive) : 0;
            if (frame % 50 == 0 || (consecutive && (!blockedPhase || consecutive < 4)))
                std::printf("%s frame %u upper %08x lower %08x matched %u\n",
                            indirectActive ? "indirect" : "direct", frame, a, bottom, consecutive);
            if (consecutive == 4)
            {
                if (indirect && !indirectActive)
                {
                    std::puts("READY four direct filtered frames; switching the same NGX handle to ExecuteIndirect");
                    indirectActive = true;
                    indirectStarted = GetTickCount64();
                    firstPhaseFrame = frame + 1;
                    consecutive = 0;
                }
                else if (!blockedPhase || GetTickCount64() - indirectStarted >= 2200)
                    break;
            }
            Sleep(10);
        }
        Require(consecutive == 4 && (!indirect || indirectActive) &&
                    (!expectBlocked || GetTickCount64() - indirectStarted >= 2200),
                "real NGX output failed the requested pixel oracle or observation window");
        Ngx(Export<decltype(&NVSDK_NGX_D3D12_ReleaseFeature)>(dll, "NVSDK_NGX_D3D12_ReleaseFeature")(handle),
            "release");
        Ngx(Export<decltype(&NVSDK_NGX_D3D12_DestroyParameters)>(dll, "NVSDK_NGX_D3D12_DestroyParameters")(p),
            "destroy parameters");
        if (expectBlocked)
            std::puts("PASS real DX12 NGX SR output, NR off, four unfiltered indirect frames");
        else
            std::printf("PASS real DX12 NGX SR output, NR off, four successive filtered frames%s\n",
                        indirect ? " after action-only ExecuteIndirect" : "");
        return 0;
    }
    catch (const std::exception &ex)
    {
        std::fprintf(stderr, "FAIL %s\n", ex.what());
        return 1;
    }
}
