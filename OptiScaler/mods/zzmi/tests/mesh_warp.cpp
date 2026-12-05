#include <mods/zzmi/ZzmiDx12.h>
#include <mods/zzmi/ZzmiMesh.h>
#include <mods/zzmi/ZzmiCapture.h>
#include <mods/zzmi/ZzmiSkinBindings.h>
#include <mods/MiCrc32c.h>
#if !defined(ZZMI_DLL_HOST)
#include <mods/zzmi/ZzmiRecording.h>
#include <mods/zzmi/ZzmiCpuTiming.h>
#include <mods/zzmi/ZzmiShaderParts.h>
#include <mods/zzmi/ZzmiSkinning.h>
#include <mods/zzmi/ZzmiBufferRanges.h>
#include <iomanip>
#include <sstream>
#include <thread>
#endif
#include <menu/input/input_system.h>
#include <d3dx/d3dx12.h>
#include <d3dcompiler.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <fstream>
#include <cstdio>
#include <source_location>
#include <stdexcept>
#include <functional>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <shlobj.h>
#include <detours/detours.h>
#if !defined(ZZMI_DLL_HOST)
#include <mods/MiAuthorization.h>
void gimi::runtime::CheckAuthorizationAtPresent() noexcept {}
#endif

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
namespace
{
void Check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
void Hr(HRESULT hr, const std::source_location& at = std::source_location::current())
{
    if (FAILED(hr)) { std::fprintf(stderr, "%s:%u HRESULT %08lX\n", at.function_name(), at.line(), hr); throw std::runtime_error("D3D12 call failed"); }
}

#if !defined(ZZMI_DLL_HOST)
#include "descriptor_ranges.h"
#endif

decltype(&SHGetKnownFolderPath) folderPath = SHGetKnownFolderPath;
std::wstring privateData;
HRESULT WINAPI KnownFolder(REFKNOWNFOLDERID id, DWORD flags, HANDLE token, PWSTR* out)
{
    if (id != FOLDERID_LocalAppData) return folderPath(id, flags, token, out);
    if (!out) return E_POINTER;
    const auto bytes = (privateData.size() + 1) * sizeof(wchar_t);
    *out = static_cast<PWSTR>(CoTaskMemAlloc(bytes));
    if (!*out) return E_OUTOFMEMORY;
    memcpy(*out, privateData.c_str(), bytes);
    return S_OK;
}

void IsolateLocalData()
{
    privateData = fs::absolute("fixture-local-data").native();
    fs::create_directory(privateData);
    Check(DetourTransactionBegin() == NO_ERROR && DetourUpdateThread(GetCurrentThread()) == NO_ERROR &&
        DetourAttach(reinterpret_cast<PVOID*>(&folderPath), reinterpret_cast<PVOID>(KnownFolder)) == NO_ERROR &&
        DetourTransactionCommit() == NO_ERROR, "Could not isolate F6 package test state");
}

struct Vertex { float x, y, red, green; };
const Vertex original[]{{-1,-1,1,0},{-1,3,1,0},{3,-1,1,0}};
const Vertex mod[]{{-1,-1,0,1},{-1,3,0,1},{3,-1,0,1}};
const unsigned short indices[]{0,1,2,0,1,2};

ComPtr<ID3DBlob> Compile(const char* text, const char* target)
{
    ComPtr<ID3DBlob> blob, errors;
    Hr(D3DCompile(text, strlen(text), nullptr, nullptr, nullptr, "main", target, 0, 0, &blob, &errors)); return blob;
}

struct Fixture
{
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso;
    ComPtr<ID3D12Resource> color, readback, vb, ib;
    ComPtr<ID3D12Resource> originalTexture, computeOutput, computeRead;
    ComPtr<ID3D12DescriptorHeap> gameViews;
    ComPtr<ID3D12RootSignature> computeSignature;
    ComPtr<ID3D12PipelineState> computePso;
    ComPtr<ID3D12DescriptorHeap> rtvs;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    ComPtr<ID3D12Fence> fence;
    UINT64 serial = 0;
    UINT width, height;
    std::uint32_t vsHash = 0, psHash = 0;
    explicit Fixture(bool software = true, UINT targetWidth = 4, UINT targetHeight = 1, const char* vertexShader = nullptr, bool textured = false, bool corpus = false, bool skinned = false, bool streamLibrary = false, bool borrowedStream = false)
        : width(targetWidth), height(targetHeight)
    {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> warp;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory))); if (software) Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        Hr(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
#if !defined(ZZMI_DLL_HOST)
        zzmi::DeviceCreated(device.Get());
#endif
        D3D12_COMMAND_QUEUE_DESC q{}; Hr(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        Hr(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator)));
        D3D12_ROOT_SIGNATURE_DESC sig{}; sig.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 4, 0, 0};
        D3D12_ROOT_PARAMETER param{}; param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param.DescriptorTable = {1, &range}; param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        if (textured) { sig.NumParameters = 1; sig.pParameters = &param; }
        if (skinned)
        {
            param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; param.Descriptor = {2,0};
            param.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; sig.NumParameters = 1; sig.pParameters = &param;
        }
        ComPtr<ID3DBlob> binary; Hr(D3D12SerializeRootSignature(&sig, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr));
        Hr(device->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&root)));
#if !defined(ZZMI_DLL_HOST)
        D3D12_VERSIONED_ROOT_SIGNATURE_DESC rootDesc{}; rootDesc.Version = D3D_ROOT_SIGNATURE_VERSION_1_0; rootDesc.Desc_1_0 = sig;
        zzmi::NoteRootSignature(root.Get(), &rootDesc);
#endif
        auto vs = Compile(vertexShader ? vertexShader : "struct V{float4 p:SV_Position;float2 c:COLOR;};V main(float2 p:POSITION,float2 c:COLOR){V v;v.p=float4(p,0,1);v.c=c;return v;}", "vs_5_0");
        auto ps = Compile(corpus ? "Texture2D<float4> a:register(t4);Texture2D<float4> b:register(t5);float4 main():SV_Target{uint w,h;a.GetDimensions(w,h);int3 p=int3(min(uint2(512,1234),uint2(w-1,h-1)),0);return float4(a.Load(p).r,b.Load(p).r,0,1);}" :
            textured ? "Texture2D<float4> a:register(t4);Texture2D<float4> b:register(t5);float4 main():SV_Target{return float4(a.Load(int3(0,0,0)).r,b.Load(int3(0,0,0)).g,0,1);}" :
            "float4 main(float4 p:SV_Position,float2 c:COLOR):SV_Target{return float4(c,0,1);}", "ps_5_0");
        const D3D12_INPUT_ELEMENT_DESC elements[]{{"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32G32_FLOAT,0,8,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
        const D3D12_INPUT_ELEMENT_DESC skinElements[]{{"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"BLENDWEIGHT",0,DXGI_FORMAT_R32G32B32A32_FLOAT,2,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"BLENDINDICES",0,DXGI_FORMAT_R32G32B32A32_UINT,2,16,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
        const D3D12_INPUT_ELEMENT_DESC previousPosition[]{elements[0],elements[1],
            {"TEXCOORD",4,DXGI_FORMAT_R32G32B32_FLOAT,3,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
        if (borrowedStream)
            vs = Compile("struct V{float4 p:SV_Position;float2 c:COLOR;}; V main(float2 p:POSITION,float2 c:COLOR,float3 prev:TEXCOORD4){V v;v.p=float4(p+prev.xy,0,1);v.c=c;return v;}","vs_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
#if !defined(ZZMI_DLL_HOST)
        vsHash = gimi::ResourceCrc32c(0, vs->GetBufferPointer(), vs->GetBufferSize());
        psHash = gimi::ResourceCrc32c(0, ps->GetBufferPointer(), ps->GetBufferSize());
#endif
        desc.pRootSignature = root.Get(); desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()}; desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.InputLayout = {elements, 2}; desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        if (skinned) desc.InputLayout = {skinElements,3};
        if (borrowedStream) desc.InputLayout = {previousPosition,3};
        desc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT); desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT); desc.SampleMask = UINT_MAX; desc.SampleDesc.Count = 1;
        desc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT); desc.DepthStencilState.DepthEnable = FALSE;
        desc.NumRenderTargets = 1; desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        HRESULT creation;
        if (skinned || streamLibrary)
        {
            ComPtr<ID3D12Device2> newer; Hr(device.As(&newer));
            CD3DX12_PIPELINE_STATE_STREAM stream(desc);
            const D3D12_PIPELINE_STATE_STREAM_DESC streamDesc{sizeof(stream),&stream};
            creation = newer->CreatePipelineState(&streamDesc,IID_PPV_ARGS(&pso));
            if (SUCCEEDED(creation) && streamLibrary)
            {
                CD3DX12_PIPELINE_STATE_STREAM storeStream(desc); D3D12_PIPELINE_STATE_STREAM_DESC loadDesc{sizeof(storeStream),&storeStream};
                ComPtr<ID3D12PipelineLibrary1> library; Hr(newer->CreatePipelineLibrary(nullptr,0,IID_PPV_ARGS(&library)));
                Hr(library->StorePipeline(L"stream",pso.Get()));
                ComPtr<ID3D12PipelineState> regular; Hr(device->CreateGraphicsPipelineState(&desc,IID_PPV_ARGS(&regular)));
                Hr(library->StorePipeline(L"graphics",regular.Get())); regular.Reset(); pso.Reset();
                std::vector<unsigned char> serialized(library->GetSerializedSize()); Hr(library->Serialize(serialized.data(),serialized.size())); library.Reset();
                Hr(newer->CreatePipelineLibrary(serialized.data(),serialized.size(),IID_PPV_ARGS(&library)));
                Hr(library->LoadGraphicsPipeline(L"graphics",&desc,IID_PPV_ARGS(&regular)));
                Hr(library->LoadPipeline(L"stream",&loadDesc,IID_PPV_ARGS(&pso))); library.Reset();
            }
        }
        else creation = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
        if (FAILED(creation))
        {
            ComPtr<ID3D12InfoQueue> messages;
            if (SUCCEEDED(device.As(&messages))) for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index)
            {
                SIZE_T size = 0; messages->GetMessage(index, nullptr, &size);
                std::vector<unsigned char> storage(size); auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
                if (SUCCEEDED(messages->GetMessage(index, message, &size))) std::fprintf(stderr, "%s\n", message->pDescription);
            }
        }
        Hr(creation);
        const auto tex = CD3DX12_RESOURCE_DESC::Tex2D(desc.RTVFormats[0], width, height, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        const CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &tex, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&color)));
        UINT64 bytes = 0; device->GetCopyableFootprints(&tex, 0, 1, 0, &footprint, nullptr, nullptr, &bytes);
        readback = Buffer(D3D12_HEAP_TYPE_READBACK, nullptr, bytes);
        vb = Buffer(D3D12_HEAP_TYPE_UPLOAD, original, sizeof(original)); ib = Buffer(D3D12_HEAP_TYPE_UPLOAD, indices, sizeof(indices));
        D3D12_DESCRIPTOR_HEAP_DESC rtv{}; rtv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; rtv.NumDescriptors = 1;
        Hr(device->CreateDescriptorHeap(&rtv, IID_PPV_ARGS(&rtvs)));
        device->CreateRenderTargetView(color.Get(), nullptr, rtvs->GetCPUDescriptorHandleForHeapStart());
        if (textured)
        {
            const auto originalDesc = CD3DX12_RESOURCE_DESC::Tex2D(DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 1, 1, 0, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
            Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &originalDesc, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&originalTexture)));
            ComPtr<ID3D12DescriptorHeap> initial; Hr(device->CreateDescriptorHeap(&rtv, IID_PPV_ARGS(&initial)));
            const auto redView = initial->GetCPUDescriptorHandleForHeapStart(); device->CreateRenderTargetView(originalTexture.Get(), nullptr, redView);
            Hr(device->CreateCommandList(0, q.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
            const float red[]{1,0,0,1}; list->ClearRenderTargetView(redView, red, 0, nullptr);
            const auto ready = CD3DX12_RESOURCE_BARRIER::Transition(originalTexture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_GENERIC_READ);
            list->ResourceBarrier(1, &ready); Hr(list->Close()); Submit(queue.Get());
            D3D12_DESCRIPTOR_HEAP_DESC shaderHeap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,2,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
            Hr(device->CreateDescriptorHeap(&shaderHeap, IID_PPV_ARGS(&gameViews)));
            auto cpu = gameViews->GetCPUDescriptorHandleForHeapStart(); device->CreateShaderResourceView(originalTexture.Get(), nullptr, cpu);
            cpu.ptr += device->GetDescriptorHandleIncrementSize(shaderHeap.Type); device->CreateShaderResourceView(originalTexture.Get(), nullptr, cpu);
            D3D12_ROOT_PARAMETER csParams[]{param,{}}; csParams[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            csParams[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
            sig.pParameters = csParams; sig.NumParameters = 2;
            Hr(D3D12SerializeRootSignature(&sig,D3D_ROOT_SIGNATURE_VERSION_1,&binary,nullptr));
            Hr(device->CreateRootSignature(0,binary->GetBufferPointer(),binary->GetBufferSize(),IID_PPV_ARGS(&computeSignature)));
            auto cs = Compile("Texture2D<float4> a:register(t4);RWByteAddressBuffer result:register(u0);[numthreads(1,1,1)] void main(){result.Store(0,asuint(a.Load(int3(0,0,0)).r));}", "cs_5_0");
            D3D12_COMPUTE_PIPELINE_STATE_DESC compute{}; compute.pRootSignature = computeSignature.Get(); compute.CS = {cs->GetBufferPointer(),cs->GetBufferSize()};
            Hr(device->CreateComputePipelineState(&compute,IID_PPV_ARGS(&computePso)));
            const auto output = CD3DX12_RESOURCE_DESC::Buffer(4, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
            Hr(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&computeOutput)));
            computeRead = Buffer(D3D12_HEAP_TYPE_READBACK,nullptr,4);
        }
    }
    ComPtr<ID3D12Resource> Buffer(D3D12_HEAP_TYPE type, const void* contents, UINT64 bytes)
    {
        const auto desc = CD3DX12_RESOURCE_DESC::Buffer(bytes); const CD3DX12_HEAP_PROPERTIES heap(type);
        ComPtr<ID3D12Resource> resource;
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            contents ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&resource)));
        if (contents) { void* mapped; Hr(resource->Map(0, nullptr, &mapped)); memcpy(mapped, contents, static_cast<size_t>(bytes)); resource->Unmap(0, nullptr); }
        return resource;
    }
    ComPtr<ID3D12Resource> ModernBuffer(const void* contents, UINT64 bytes, ID3D12Heap* placed = nullptr, UINT64 offset = 0)
    {
        ComPtr<ID3D12Device8> modern; Hr(device.As(&modern));
        D3D12_RESOURCE_DESC1 desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width = bytes; desc.Height = 1;
        desc.DepthOrArraySize = 1; desc.MipLevels = 1; desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> result;
        if (placed) Hr(modern->CreatePlacedResource1(placed,offset,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&result)));
        else
        {
            const CD3DX12_HEAP_PROPERTIES props(D3D12_HEAP_TYPE_UPLOAD);
            Hr(modern->CreateCommittedResource2(&props,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,nullptr,IID_PPV_ARGS(&result)));
        }
        if (contents) { void* data = nullptr; Hr(result->Map(0,nullptr,&data)); memcpy(data,contents,static_cast<size_t>(bytes)); result->Unmap(0,nullptr); }
        return result;
    }
    void Render(const std::function<void(ID3D12GraphicsCommandList*)>& extra = {})
    {
        Hr(allocator->Reset());
        if (list) Hr(list->Reset(allocator.Get(), pso.Get()));
        else Hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pso.Get(), IID_PPV_ARGS(&list)));
        list->SetGraphicsRootSignature(root.Get()); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const auto target = rtvs->GetCPUDescriptorHandleForHeapStart();
        list->OMSetRenderTargets(1, &target, FALSE, nullptr);
        const float black[4]{}; list->ClearRenderTargetView(target, black, 0, nullptr);
        D3D12_VIEWPORT view{0,0,static_cast<float>(width),static_cast<float>(height),0,1}; list->RSSetViewports(1, &view);
        D3D12_INDEX_BUFFER_VIEW iv{ib->GetGPUVirtualAddress(), static_cast<UINT>(ib->GetDesc().Width), DXGI_FORMAT_R16_UINT};
        D3D12_VERTEX_BUFFER_VIEW vv{vb->GetGPUVirtualAddress(), sizeof(original), sizeof(Vertex)};
        list->IASetIndexBuffer(&iv); list->IASetVertexBuffers(0, 1, &vv);
        if (gameViews)
        {
            ID3D12DescriptorHeap* bound[]{gameViews.Get()}; list->SetDescriptorHeaps(1,bound);
            list->SetComputeRootSignature(computeSignature.Get()); list->SetComputeRootDescriptorTable(0,gameViews->GetGPUDescriptorHandleForHeapStart());
            list->SetComputeRootUnorderedAccessView(1,computeOutput->GetGPUVirtualAddress());
            list->SetGraphicsRootDescriptorTable(0,gameViews->GetGPUDescriptorHandleForHeapStart());
        }
        if (extra)
        {
            D3D12_RECT viewport{0,0,static_cast<LONG>(width),static_cast<LONG>(height)}; list->RSSetScissorRects(1, &viewport);
            extra(list.Get());
        }
        else
        {
            D3D12_RECT left{0,0,2,1}; list->RSSetScissorRects(1, &left); list->DrawIndexedInstanced(3,1,0,0,0);
            D3D12_RECT right{2,0,4,1}; list->RSSetScissorRects(1, &right); list->DrawIndexedInstanced(3,1,3,0,0);
        }
        D3D12_RESOURCE_BARRIER transition = CD3DX12_RESOURCE_BARRIER::Transition(color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &transition);
        CD3DX12_TEXTURE_COPY_LOCATION to(readback.Get(), footprint), from(color.Get(), 0);
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        if (gameViews)
        {
            list->SetPipelineState(computePso.Get()); list->Dispatch(1,1,1);
            D3D12_RESOURCE_BARRIER copy = CD3DX12_RESOURCE_BARRIER::Transition(computeOutput.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1,&copy); list->CopyBufferRegion(computeRead.Get(),0,computeOutput.Get(),0,4);
            std::swap(copy.Transition.StateBefore,copy.Transition.StateAfter); list->ResourceBarrier(1,&copy);
        }
        std::swap(transition.Transition.StateBefore, transition.Transition.StateAfter); list->ResourceBarrier(1, &transition);
        Hr(list->Close());
    }
    void Wait(ID3D12CommandQueue* target)
    {
        Hr(target->Signal(fence.Get(), ++serial));
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr); Check(event != nullptr, "Create event");
        Hr(fence->SetEventOnCompletion(serial, event)); const auto wait = WaitForSingleObject(event, 10000); CloseHandle(event);
        Check(wait == WAIT_OBJECT_0, "GPU completion timeout");
    }
    void Submit(ID3D12CommandQueue* target)
    {
        ID3D12CommandList* commands[]{list.Get()}; target->ExecuteCommandLists(1, commands);
        Wait(target);
    }
    void GatedReplay(ID3D12CommandQueue* target)
    {
        ComPtr<ID3D12Fence> gate;
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)));
        Hr(target->Wait(gate.Get(), 1));
        ID3D12CommandList* commands[]{list.Get()}; target->ExecuteCommandLists(1, commands);
        Hr(target->Signal(fence.Get(), ++serial));
        Check(fence->GetCompletedValue() < serial, "Replay unexpectedly completed before gate");
#if !defined(ZZMI_DLL_HOST)
        zzmi::Present(device.Get(), queue.Get());
        Check(zzmi::Observe().submitted == 2 && !zzmi::Observe().completed, "Unfinished second queue was not retained");
#endif
        Hr(gate->Signal(1));
        Hr(fence->SetEventOnCompletion(serial, nullptr));
    }
    std::vector<unsigned char> Image()
    {
        std::vector<unsigned char> pixels(size_t(width)*height*4);
        unsigned char* mapped; Hr(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
        for (UINT row = 0; row < height; ++row)
            memcpy(pixels.data() + size_t(width)*4*row, mapped + footprint.Offset + size_t(row)*footprint.Footprint.RowPitch, size_t(width)*4);
        readback->Unmap(0, nullptr); return pixels;
    }
    void Pixels(bool replaced, bool hidden = false)
    {
        unsigned char* mapped; Hr(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
        const bool passed = mapped[0] == (replaced || hidden ? 0 : 255) && mapped[1] == (replaced ? 255 : 0) &&
            mapped[12] == 255 && mapped[13] == 0;
        std::printf("pixels left=%u,%u right=%u,%u\n", mapped[0],mapped[1],mapped[12],mapped[13]);
        readback->Unmap(0, nullptr); Check(passed, "Wrong native replacement or original pixels");
        ComputePixel();
    }
    void ComputePixel()
    {
        if (computeRead)
        {
            float* result; Hr(computeRead->Map(0,nullptr,reinterpret_cast<void**>(&result)));
            const bool restored = *result == 1.0f; computeRead->Unmap(0,nullptr); Check(restored,"Adjacent compute table not restored");
        }
    }
};

void WriteSceneReplacement(const fs::path& path, const char* hash)
{
    const unsigned short replacementIndices[]{2, 0, 1, 1, 1, 1};
    std::ofstream(path / "scene.ib", std::ios::binary).write(reinterpret_cast<const char*>(replacementIndices), sizeof(replacementIndices));
    std::ofstream(path / "scene.buf", std::ios::binary).write(reinterpret_cast<const char*>(mod), sizeof(mod));
    std::ofstream(path / "part.ini") << "[ResourceSceneIndices]\ntype=Buffer\nformat=R16_UINT\nfilename=scene.ib\n"
        "[ResourceSceneVertices]\ntype=Buffer\nstride=16\nfilename=scene.buf\n"
        "[TextureOverrideSceneSubject]\nhash=" << hash << "\nmatch_first_index=0\nmatch_index_count=3\n"
        "handling=skip\nib=ResourceSceneIndices\nvb0=ResourceSceneVertices\ndrawindexed=3,0,0\n";
}

bool SceneReplacementFrame(Fixture& fixture)
{
    fixture.Render();
    fixture.Submit(fixture.queue.Get());
    const auto pixels = fixture.Image();
    Check(pixels[12] == 255 && pixels[13] == 0, "Adjacent scene lost its original index buffer");
    return pixels[0] == 0 && pixels[1] == 255;
}

#if !defined(ZZMI_DLL_HOST)
void TestRetirement(Fixture& fixture)
{
    zzmi::Retirement retirement;
    const D3D12_COMMAND_QUEUE_DESC desc{};
    ComPtr<ID3D12CommandQueue> foreign;
    Hr(fixture.device->CreateCommandQueue(&desc, IID_PPV_ARGS(&foreign)));
    for (unsigned cycle = 0; cycle < 16; ++cycle)
    {
        auto graphics = std::make_unique<zzmi::AllocatorSeat>();
        auto shared = std::make_unique<zzmi::AllocatorSeat>();
        auto package = std::make_shared<zzmi::MeshPackage>();
        auto variant = std::make_shared<zzmi::MeshVariant>();
        package->variant.store(variant);
        const zzmi::Recording first{graphics->epoch, package, 0, {}};
        zzmi::Recording stale{shared->epoch, package, 0, {}};
        auto packet = std::make_shared<zzmi::SkinPacket>();
        packet->indirect = zzmi::SkinBuffer(fixture.device.Get(), 65536, D3D12_HEAP_TYPE_UPLOAD,
            D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
        Check(static_cast<bool>(packet->indirect), "Cannot allocate a skin arguments page");
        const std::weak_ptr<zzmi::SkinPacket> recorded = packet;
        const std::weak_ptr<const zzmi::MeshVariant> material = variant;
        Check(retirement.Retain(first.epoch, package) && retirement.Retain(stale.epoch, package, variant), "Unable to retain test epochs");
        retirement.RetainPacket(stale.epoch, packet);
        stale.NoteSkin(recorded);
        variant.reset(); package.reset(); packet.reset();

        zzmi::Retirement::Ticket main;
        retirement.Reserve(main, first.epoch);
        retirement.Reserve(main, stale.epoch);
        retirement.Signal(fixture.queue.Get(), main);
        Check(retirement.signals.load() == 2 * cycle + 1 && retirement.submitted.load() == 3 * cycle + 2,
            "One queue submit must share a signal across its epochs");
        fixture.Wait(fixture.queue.Get());

        ComPtr<ID3D12Fence> gate;
        Hr(fixture.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)));
        Hr(foreign->Wait(gate.Get(), 1));
        zzmi::Retirement::Ticket replay;
        retirement.Reserve(replay, stale.epoch);
        retirement.Signal(foreign.Get(), replay);
        graphics.reset();
        shared.reset();
        retirement.Collect();
        Check(retirement.outstanding.load() == 1 && !recorded.expired() && !material.expired(),
            "Game queue completion prematurely retired foreign queue resources");
        Hr(gate->Signal(1));
        fixture.Wait(foreign.Get());
        retirement.Collect();
        Check(retirement.outstanding.load() == 0 && recorded.expired() && material.expired(),
            "Retired allocator epoch still retained resources through its old recording");
    }
    Check(retirement.completed.load() == 32 && retirement.signals.load() == 32, "Incomplete GPU retirement checks");
    std::puts("PASS 16 package lifetimes: 48 epoch uses, 32 queue signals, all old skin packets and materials released");
}

void TestCpuTiming()
{
    zzmi::CpuTiming timing;
    const int source = 0;
    Check(!timing.Advance(&source, true).frame, "Cannot publish before the first timed source interval");
    {
        zzmi::CpuTiming::Scope worker(timing, zzmi::CpuStage::Recording);
        std::jthread concurrent([&] { zzmi::CpuTiming::Scope submit(timing, zzmi::CpuStage::PrepareSubmit); });
        zzmi::CpuTiming::Scope nested(timing, zzmi::CpuStage::Descriptors);
        Check(!nested.DescriptorStats(), "A nested descriptor scope must not produce a sample");
        worker.MarkUseful();
        Sleep(1);
    }
    {
        zzmi::CpuTiming::Scope descriptor(timing, zzmi::CpuStage::Descriptors);
        auto* stats = descriptor.DescriptorStats();
        Check(stats != nullptr, "An armed descriptor scope must expose its counters");
        *stats = {2, 3, 1, 64, 1};
        Check(descriptor.DescriptorStats() == stats && stats->copyCalls == 3, "Reading counters must not reset the scope");
    }
    {
        zzmi::CpuTiming::Scope draw(timing, zzmi::CpuStage::Draw);
        draw.MarkUseful();
        draw.MarkUseful();
        Sleep(1);
    }
    {
        zzmi::CpuTiming::Scope driver(timing, zzmi::CpuStage::Execute);
        Sleep(1);
    }
    for (unsigned call = 0; call < 2 * zzmi::CpuTiming::RouteLockStride; ++call)
    {
        const auto lock = timing.BeginRouteLockSample(call % 2 == 0);
        timing.CompleteRouteLockSample(lock, lock.started + 6);
    }
    std::jthread routeWorker([&] {
        for (unsigned call = 0; call < 7; ++call) timing.BeginRouteLockSample(true);
    });
    routeWorker.join();
    const auto sample = timing.Advance(&source, true);
    Check(sample.frame == 2 && sample.scopes == 5 && sample.Entries(zzmi::CpuStage::Descriptors) == 1 &&
        sample.ModMilliseconds() >= 1 && sample.At(zzmi::CpuStage::Execute) >= 1,
        "Source frame timing double-counted nested work or missed concurrent work");
    Check(sample.Entries(zzmi::CpuStage::PrepareSubmit) == 1 && sample.Useful(zzmi::CpuStage::Recording) == 1 &&
        sample.Entries(zzmi::CpuStage::Draw) == 1 && sample.Useful(zzmi::CpuStage::Draw) == 1 &&
        sample.RecordingMilliseconds() > sample.At(zzmi::CpuStage::Recording), "Recording subtotals or useful entries are incorrect");
    Check(sample.descriptors.createCalls == 2 && sample.descriptors.copyCalls == 3 && sample.descriptors.mirrorWrites == 1 &&
        sample.descriptors.mirrorDescriptors == 64 && sample.descriptorLockWaitMs > 0, "Descriptor work not attributed to the source interval");
    Check(sample.routeLockSamples == 2 && sample.routeLockMaxMs > 0 && sample.routeLockSampleMs == 2 * sample.routeLockMaxMs,
        "Route lock samples must be sparse and separate from mod sidecar durations");
    Check(sample.routeEntries == zzmi::CpuTiming::RouteLockStride + 7 && sample.routeThreads == 2 &&
        sample.routePeakThread == GetCurrentThreadId() &&
        sample.routePeakThreadEntries == zzmi::CpuTiming::RouteLockStride && sample.routeDroppedThreads == 0,
        "Route entry counts must include each worker without counting exits");
    {
        zzmi::CpuTiming::Scope disarmed(timing, zzmi::CpuStage::Descriptors);
        Check(!disarmed.DescriptorStats(), "An unsampled frame must not collect descriptor counters");
    }
    Check(timing.Latest().frame == 2 && !timing.Advance(&source, false).frame && !timing.Latest().frame,
        "Disabling timing did not clear its visible sample");
    timing.BeginRouteLockSample(true);
    timing.Advance(&source, true);
    timing.BeginRouteLockSample(true);
    const auto resumed = timing.Advance(&source, true);
    Check(resumed.routeEntries == 1 && resumed.routeThreads == 1 && resumed.scopes == 0,
        "Route-only samples must publish without counting a stale generation or a disabled call");
    std::puts("PASS source CPU sample combined workers, excluded nested scopes and isolated native Execute");
}
#endif

void WriteMaterial(const fs::path& path, bool full, const char* hash = "0b3d486d")
{
    auto dds = [&](const char* name, std::uint32_t rgba) {
        const std::array<std::uint32_t,33> data{0x20534444,124,0x100f,1,1,4,0,1,
            0,0,0,0,0,0,0,0,0,0,0,32,0x41,0,32,0xff,0xff00,0xff0000,0xff000000,0x1000,0,0,0,0,rgba};
        std::ofstream(path/name,std::ios::binary).write(reinterpret_cast<const char*>(data.data()),sizeof(data));
    };
    dds("black.dds",0xff000000); dds("green.dds",0xff00ff00);
    std::ofstream ini(path / "part.ini"); ini << "[ResourceBlack]\nfilename=black.dds\n[ResourceGreen]\nfilename=green.dds\n[ResourceTint]\n"
        "[TextureOverrideMaterial]\nhash=" << hash << "\nmatch_first_index=0\nmatch_index_count=3\nResourceTint=ref ResourceGreen\n"
        "run=CommandListBind\nResourceTint=null\n[CommandListBind]\nps-t4=ResourceBlack\n";
    if (full) ini << "ps-t5=ResourceTint\n";
}

#if !defined(ZZMI_DLL_HOST)
void Materials(const fs::path& path)
{
    gimi::runtime::Selection selection; selection.enabled = true; selection.ini = gimi::PathUtf8(path);
    zzmi::Configure(selection);
    Fixture fixture(true,4,1,nullptr,true);
    const unsigned short materialIndices[]{0,1,2,0,1,2,0,0};
    fixture.ib = fixture.Buffer(D3D12_HEAP_TYPE_UPLOAD,materialIndices,sizeof(materialIndices));
    char hex[9]; std::snprintf(hex,sizeof(hex),"%08x",zzmi::IndexKey(fixture.ib->GetDesc(),D3D12_HEAP_TYPE_UPLOAD,0,DXGI_FORMAT_R16_UINT));
    WriteMaterial(path, true, hex);
    zzmi::NoteBuffer(fixture.ib.Get(),D3D12_HEAP_TYPE_UPLOAD,false);
    const auto prepare = [&] {
        for (unsigned attempt = 0; attempt < 200; ++attempt)
        {
            zzmi::Present(fixture.device.Get(),fixture.queue.Get());
            const auto status = zzmi::Observe();
            if (status.ready) return;
            Check(status.message == "Uploading native DX12 DDS textures" || status.message == "Preparing native DX12 package on worker", status.message.c_str()); Sleep(5);
        }
        throw std::runtime_error("Texture upload never completed");
    };
    prepare();
    ComPtr<ID3D12CommandAllocator> bundleAllocator;
    ComPtr<ID3D12GraphicsCommandList> bundle;
    Hr(fixture.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_BUNDLE, IID_PPV_ARGS(&bundleAllocator)));
    Hr(fixture.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_BUNDLE, bundleAllocator.Get(), nullptr, IID_PPV_ARGS(&bundle)));
    Hr(bundle->Close());
    const auto unknown = zzmi::Observe();
    fixture.Render([&](ID3D12GraphicsCommandList* list) {
        list->ExecuteBundle(bundle.Get());
        ID3D12DescriptorHeap* heaps[]{fixture.gameViews.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(fixture.computeSignature.Get());
        list->SetPipelineState(fixture.pso.Get());
        list->SetGraphicsRootSignature(fixture.root.Get());
        list->SetGraphicsRootDescriptorTable(0, fixture.gameViews->GetGPUDescriptorHandleForHeapStart());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D12_INDEX_BUFFER_VIEW ib{fixture.ib->GetGPUVirtualAddress(), static_cast<UINT>(fixture.ib->GetDesc().Width), DXGI_FORMAT_R16_UINT};
        D3D12_VERTEX_BUFFER_VIEW vb{fixture.vb->GetGPUVirtualAddress(), sizeof(original), sizeof(Vertex)};
        list->IASetIndexBuffer(&ib);
        list->IASetVertexBuffers(0, 1, &vb);
        list->DrawIndexedInstanced(3, 1, 0, 0, 0);
    });
    Check(zzmi::Observe().materialMisses == unknown.materialMisses + 1,
          "Material replacement accepted incomplete compute tables after bundle");
    fixture.Submit(fixture.queue.Get());
    fixture.ComputePixel();
    const auto before = zzmi::Observe(); fixture.Render();
    Check(zzmi::Observe().recorded == before.recorded + 1, "Textured part did not record");
    zzmi::Configure({}); zzmi::Present(fixture.device.Get(),fixture.queue.Get());
    fixture.Submit(fixture.queue.Get()); fixture.Pixels(true);
    D3D12_COMMAND_QUEUE_DESC desc{}; ComPtr<ID3D12CommandQueue> replay;
    Hr(fixture.device->CreateCommandQueue(&desc,IID_PPV_ARGS(&replay)));
    fixture.Submit(replay.Get()); fixture.Pixels(true);
    WriteMaterial(path,false,hex); zzmi::Configure(selection); prepare();
    const auto misses = zzmi::Observe().materialMisses; fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(false);
    Check(zzmi::Observe().materialMisses == misses + 1, "Incomplete texture table did not reject the complete draw");
    zzmi::Configure({}); zzmi::Present(fixture.device.Get(),fixture.queue.Get());
    for (const auto name : {"green.dds", "black.dds"}) fs::remove(path / name);
    std::printf("PASS: two DDS registers, texture alias, original geometry, missing-slot refusal, compute and graphics table restore, second-queue replay after unload\n");
}

int PhoenixMaterials(const fs::path& path)
{
    gimi::runtime::Selection selection; selection.enabled = true; selection.ini = gimi::PathUtf8(path);
    zzmi::Configure(selection); Fixture fixture(true,4,1,nullptr,true,true);
    zzmi::NoteBuffer(fixture.ib.Get(),D3D12_HEAP_TYPE_UPLOAD,false);
    const auto* header = "[ResourceDiffuse]\nfilename=PhoenixBodyADiffuse3.dds\n[ResourceLight]\nfilename=PhoenixBodyALightMap3.dds\n"
        "[ResourceMaterial]\nfilename=PhoenixBodyAMaterialMap3.dds\n[ResourceNormal]\nfilename=PhoenixBodyANormalMap3.dds\n"
        "[TextureOverridePart]\nhash=0b3d486d\nmatch_first_index=0\nmatch_index_count=3\n";
    for (unsigned choice = 0; choice < 2; ++choice)
    {
        std::ofstream(path/"part.ini") << header << (choice ? "ps-t4=ResourceMaterial\nps-t5=ResourceNormal\n" : "ps-t4=ResourceDiffuse\nps-t5=ResourceLight\n");
        zzmi::Configure(selection);
        for (unsigned attempt = 0;; ++attempt)
        {
            zzmi::Present(fixture.device.Get(),fixture.queue.Get()); const auto status = zzmi::Observe();
            if (status.ready) break;
            Check(status.message == "Uploading native DX12 DDS textures" && attempt < 1000, status.message.c_str()); Sleep(5);
        }
        const auto recorded = zzmi::Observe().recorded; fixture.Render(); fixture.Submit(fixture.queue.Get());
        const auto image = fixture.Image(); Check(zzmi::Observe().recorded == recorded+1 && image[12] == 255 && image[13] == 255,"Corpus material did not replace and restore");
        std::printf("choice=%u red=%u green=%u\n",choice,image[0],image[1]);
    }
    return 0;
}
#endif

#if !defined(ZZMI_DLL_HOST)
struct Window
{
    HWND handle = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"F6 input fixture", WS_POPUP,
                                   0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Window() { Check(handle != nullptr, "Create source window"); }
    ~Window() { DestroyWindow(handle); }
};
struct Keyboard
{
    Window window;
    UINT64 generation = 0;
    void Sample(Fixture& fixture, bool pressed, bool accepting = true, HWND sender = nullptr, bool focused = true, unsigned key = VK_F6, bool ctrl = false)
    {
        OptiInput::KeyboardFrame frame;
        frame.owner = sender ? sender : window.handle; frame.thread = GetCurrentThreadId(); frame.valid = true;
        frame.focused = focused; frame.generation = ++generation; frame.down[key] = pressed; frame.down[VK_CONTROL] = ctrl;
        zzmi::InputFrame(frame, accepting);
        zzmi::Present(fixture.device.Get(), fixture.queue.Get(), window.handle);
    }
};

void PumpPackage(Fixture& fixture, HWND window = nullptr)
{
    const auto deadline = GetTickCount64() + 5000;
    do
    {
        zzmi::Present(fixture.device.Get(), fixture.queue.Get(), window);
        const auto status = zzmi::Observe();
        if (!status.message.starts_with("Preparing native DX12 package") &&
            !status.message.starts_with("Waiting for native DX12 source")) return;
        Sleep(2);
    } while (GetTickCount64() < deadline);
    Check(false, "Native DX12 package preparation timed out");
}

void Variants(Fixture& fixture, const fs::path& path, const gimi::runtime::Selection& selection, const char* hash)
{
    const std::string declarations = "[Constants]\nglobal $outfit=0\n[KeyChoice]\nkey=no_modifiers F6\ntype=cycle\n$outfit=0,1,2\n"
        "[ResourceIndices]\ntype=Buffer\nformat=R16_UINT\nfilename=part.ib\n[ResourceVertices]\ntype=Buffer\nstride=16\nfilename=part.buf\n";
    const std::string body = std::string("[TextureOverridePart]\nhash=") + hash + "\nmatch_first_index=0\nmatch_index_count=3\n"
        "if $outfit != 2\nhandling=skip\nif $outfit == 0 && DRAW_TYPE == 4\nrun=CommandListMesh\nendif\nendif\n"
        "[CommandListMesh]\nib=ResourceIndices\nvb0=ResourceVertices\ndrawindexed=auto\n";
    const auto ini = path / "part.ini";
    std::ofstream(ini) << declarations << body;
    Keyboard keyboard; Window otherWindow;
    const auto apply = [&] {
        zzmi::Configure(selection); PumpPackage(fixture, keyboard.window.handle);
        const auto active = zzmi::Observe(); Check(active.ready, active.message.c_str());
    };
    const auto render = [&](bool replaced, bool hidden = false) {
        fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(replaced, hidden);
    };
    apply(); keyboard.Sample(fixture, true); render(true);
    keyboard.Sample(fixture, false); keyboard.Sample(fixture, true, true, otherWindow.handle); render(true);
    keyboard.Sample(fixture, true, false); keyboard.Sample(fixture, true); render(true);
    keyboard.Sample(fixture, false); keyboard.Sample(fixture, true, true, nullptr, false); keyboard.Sample(fixture, true); render(true);
    keyboard.Sample(fixture, false); fixture.Render(); keyboard.Sample(fixture, true);
    fixture.Submit(fixture.queue.Get()); fixture.Pixels(true);
    render(false, true); keyboard.Sample(fixture, true); render(false, true);
    keyboard.Sample(fixture, false); keyboard.Sample(fixture, true); render(false);
    keyboard.Sample(fixture, false); keyboard.Sample(fixture, true); render(true);

    auto invalidBranch = body;
    invalidBranch.replace(invalidBranch.find("$outfit == 0"), std::string("$outfit == 0").size(), "$outfit <= 1");
    std::ofstream(ini) << declarations << invalidBranch << "drawindexed=3+$outfit,0,0\n";
    apply(); keyboard.Sample(fixture, false); keyboard.Sample(fixture, true);
    const auto invalid = zzmi::Observe();
    Check(!invalid.ready && invalid.message.find("exceeds IB") != std::string::npos, "Invalid second draw did not revoke entire variant");
    render(false); keyboard.Sample(fixture, false); keyboard.Sample(fixture, true); render(false);
    keyboard.Sample(fixture, false); keyboard.Sample(fixture, true); render(true);

    std::ofstream(ini) << declarations << body << "if $outfit==2\nps-t0=ResourceIndices\nendif\n";
    zzmi::Configure(selection); PumpPackage(fixture);
    Check(!zzmi::Observe().ready, "Unreachable unsupported binding silently admitted");
    render(false);
    Check(zzmi::RequestCapture(3) && !zzmi::RequestCapture(0), "Capture token overwritten");
    zzmi::Present(fixture.device.Get(), fixture.queue.Get());
    Check(zzmi::ObserveCapture().phase == zzmi::CapturePhase::Recording, "Capture without a ready mesh did not arm");
    render(false); render(false); zzmi::Present(fixture.device.Get(), fixture.queue.Get());
    const auto report = zzmi::ObserveCapture();
    const auto& first = report.entries[0]; const auto& second = report.entries[1];
    Check(report.phase == zzmi::CapturePhase::Complete && report.size == 2 && !report.unknownViews &&
          first.draw.hash == std::stoul(hash, nullptr, 16) && first.draw.first == 0 && second.draw.first == 3 &&
          first.draw.count == 3 && first.draw.known == 1 && first.draw.strides[0] == sizeof(Vertex) &&
          !first.draw.ambiguous && first.calls == 2 && second.calls == 2, "Wrong native draw identity capture");
    auto twin = fixture.Buffer(D3D12_HEAP_TYPE_UPLOAD, indices, sizeof(indices));
    zzmi::NoteBuffer(twin.Get(), D3D12_HEAP_TYPE_UPLOAD, false);
    Check(zzmi::RequestCapture(3), "Cannot rearm completed capture"); zzmi::Present(fixture.device.Get(), fixture.queue.Get());
    render(false); zzmi::Present(fixture.device.Get(), fixture.queue.Get());
    Check(zzmi::ObserveCapture().entries[0].draw.ambiguous, "Same-shape draw reported as unique");
    Check(zzmi::RequestCapture(99), "Cannot start filtered capture"); zzmi::Present(fixture.device.Get(), fixture.queue.Get());
    render(false); zzmi::Present(fixture.device.Get(), fixture.queue.Get());
    Check(zzmi::ObserveCapture().size == 0, "Wrong-count draw included in capture");
    std::printf("PASS: source interval native IB identity, exact range, VB stride, count filter, ambiguity; missing package left game pixels intact\n");

    auto persistent = declarations;
    persistent.replace(persistent.find("global $outfit"), 6, "global persist");
    std::ofstream(ini) << persistent << body;
    const auto sidecar = path.parent_path().parent_path() / "test-persist.ini";
    gimi::LoadRequest request; request.packages = {path}; std::string error;
    auto session = zzmi::MeshSession::Load(fixture.device.Get(), request, error, sidecar); Check(session != nullptr, error.c_str());
    std::array<bool, 256> keys{}; session->Input(keys, true); keys[VK_F6] = true; session->Input(keys, false);
    Check(session->Refresh(error) && session->Save(true, error), error.c_str()); session.reset();
    session = zzmi::MeshSession::Load(fixture.device.Get(), request, error, sidecar); Check(session != nullptr, error.c_str());
    const auto variant = session->Package()->variant.load(); bool ambiguous = false;
    auto part = variant->Find(static_cast<std::uint32_t>(std::stoul(hash, nullptr, 16)), 0, 3, ambiguous);
    Check(part && part->skip && part->draws.empty(), "Reload did not restore persisted hidden variant");
    fs::remove(sidecar);
    std::printf("PASS: native key cycles, original/hidden/replaced pixels, closed-list replay, owner/menu/focus, invalid variant recovery, persistent reopen\n");
}

std::vector<char> Asset(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate); const auto bytes = file.tellg();
    Check(bytes > 0 && bytes < 8 * 1024 * 1024, "Missing or unexpected corpus asset");
    std::vector<char> data(static_cast<size_t>(bytes));
    Check(static_cast<bool>(file.seekg(0).read(data.data(), static_cast<std::streamsize>(data.size()))), "Cannot read corpus asset"); return data;
}

int PhoenixBodyASkin(const fs::path& first, const fs::path& second, const fs::path& package, bool software)
{
    Fixture fixture(software,256,256);
    gimi::LoadRequest request;
    request.root = package.parent_path();
    request.files.push_back(package);
    std::string diagnostic;
    auto session = zzmi::MeshSession::Load(fixture.device.Get(), request, diagnostic);
    Check(bool(session), diagnostic.c_str());
    const auto mesh = session->Package();
    bool ambiguous = false;
    const auto* part = mesh->variant.load()->Find(0x70fe5af1,0,41253,ambiguous);
    Check(part && !ambiguous && part->draws.size() == 1, "Missing Body A BaseBody");
    const auto& draw = part->draws.front();
    Check(draw.first == 42 && draw.count == 12615 && !draw.base, "Wrong author's Body A subset");
    const auto& rest = mesh->buffers.at(draw.vertices[0]).vertex;
    const auto required = mesh->buffers.at(draw.vertices[2]).requiredBones;
    const auto& packageIndices = mesh->buffers.at(draw.index).index;
    Check(required == 172 && rest.SizeInBytes == 43792*40, "Unexpected Phoenix mesh dimensions");
    const std::array<fs::path,2> folders{first,second};
    std::array<ComPtr<ID3D12Resource>,2> palettes;
    for (UINT i=0; i<2; ++i)
    {
        const auto matrices = Asset(folders[i]/"palette.bin");
        Check(matrices.size()==172*64,"Wrong recorded palette");
        palettes[i]=fixture.ModernBuffer(matrices.data(),matrices.size());
    }
    const auto heap = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
    const auto desc = CD3DX12_RESOURCE_DESC::Buffer(rest.SizeInBytes,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ComPtr<ID3D12Resource> output;
    Hr(fixture.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&output)));
    D3D12_VERTEX_BUFFER_VIEW posed{output->GetGPUVirtualAddress(),rest.SizeInBytes,40};
    auto copy = fixture.Buffer(D3D12_HEAP_TYPE_READBACK,nullptr,rest.SizeInBytes);
    // Project the actual positions with a diagnostic VS. Both oracle and CS use the authored IA slice.
    const auto shader = Compile("struct O{float4 p:SV_Position;float2 c:COLOR;}; O main(float3 p:POSITION){O o;o.p=float4(p.xy*1.6+float2(0,-0.15),0.5,1);o.c=float2(0,1);return o;}","vs_5_0");
    const auto pixel = Compile("float4 main(float4 p:SV_Position,float2 c:COLOR):SV_Target{return float4(c,0,1);}","ps_5_0");
    const D3D12_INPUT_ELEMENT_DESC element{"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC graphics{};
    graphics.pRootSignature=fixture.root.Get(); graphics.InputLayout={&element,1};
    graphics.VS={shader->GetBufferPointer(),shader->GetBufferSize()}; graphics.PS={pixel->GetBufferPointer(),pixel->GetBufferSize()};
    graphics.BlendState=CD3DX12_BLEND_DESC(D3D12_DEFAULT); graphics.RasterizerState=CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    graphics.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    graphics.DepthStencilState=CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT); graphics.DepthStencilState.DepthEnable=FALSE;
    graphics.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    graphics.NumRenderTargets=1; graphics.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM; graphics.SampleDesc.Count=1; graphics.SampleMask=UINT_MAX;
    ComPtr<ID3D12PipelineState> raster;
    Hr(fixture.device->CreateGraphicsPipelineState(&graphics,IID_PPV_ARGS(&raster)));
    ComPtr<ID3D12CommandAllocator> computeAllocator;
    ComPtr<ID3D12GraphicsCommandList> producer;
    Hr(fixture.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&computeAllocator)));
    Hr(fixture.device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,computeAllocator.Get(),nullptr,IID_PPV_ARGS(&producer)));
    Hr(producer->Close());
    const auto render = [&](bool compute, zzmi::SkinPalette bones, const D3D12_VERTEX_BUFFER_VIEW& referenceView) {
        if (compute)
        {
            Hr(computeAllocator->Reset());
            Hr(producer->Reset(computeAllocator.Get(),nullptr));
            auto shortPalette = bones; --shortPalette.matrices;
            bool rejected = false;
            try { mesh->RecordSkin(producer.Get(),draw,shortPalette,posed); } catch (const std::runtime_error&) { rejected = true; }
            Check(rejected,"Short bone palette accepted");
            mesh->RecordSkin(producer.Get(),draw,bones,posed);
            auto readable = CD3DX12_RESOURCE_BARRIER::Transition(output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_COPY_SOURCE);
            producer->ResourceBarrier(1,&readable);
            producer->CopyBufferRegion(copy.Get(),0,output.Get(),0,rest.SizeInBytes);
            Hr(producer->Close());
            ID3D12CommandList* work[]{producer.Get()};
            fixture.queue->ExecuteCommandLists(1,work);
        }
        fixture.Render([&](auto* list) {
            D3D12_RECT rect{0,0,256,256}; list->RSSetScissorRects(1,&rect);
            list->SetPipelineState(raster.Get()); list->IASetIndexBuffer(&packageIndices);
            list->IASetVertexBuffers(0,1,compute ? &posed : &referenceView);
            list->DrawIndexedInstanced(draw.count,1,draw.first,draw.base,0);
            if (compute)
            {
                auto reusable=CD3DX12_RESOURCE_BARRIER::Transition(output.Get(),D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
                    D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                list->ResourceBarrier(1,&reusable);
            }
        });
        fixture.Submit(fixture.queue.Get());
        return fixture.Image();
    };
    const auto verifyPose = [&](UINT frame) {
    const auto expected = Asset(folders[frame] / "reference.bin");
    Check(expected.size() == rest.SizeInBytes, "Wrong reference size");
    auto reference = fixture.ModernBuffer(expected.data(),expected.size());
    const D3D12_VERTEX_BUFFER_VIEW referenceView{reference->GetGPUVirtualAddress(),rest.SizeInBytes,40};
    const zzmi::SkinPalette bones{palettes[frame]->GetGPUVirtualAddress(),172};
    const auto oracle=render(false,bones,referenceView), actual=render(true,bones,referenceView);
    unsigned changedPixels=0, green=0;
    for (size_t i=0;i<oracle.size();i+=4)
    {
        green += actual[i+1] > 0;
        changedPixels += actual[i+1] != oracle[i+1];
    }
    Check(green>10 && changedPixels<=2,"BaseBody drawn pixels differ from independent reference");
    void* mapped=nullptr; Hr(copy->Map(0,nullptr,&mapped));
    float maxError=0;
    for(size_t i=0; i<expected.size(); i+=sizeof(float))
    {
        float a,b; std::memcpy(&a,static_cast<const char*>(mapped)+i,4); std::memcpy(&b,expected.data()+i,4);
        const float error=std::abs(a-b);
        Check(std::isfinite(error),"Nonfinite skinned vertex"); maxError=(std::max)(maxError,error);
    }
    copy->Unmap(0,nullptr);
    Check(maxError<0.00001f,"Skinning result differs from independent CPU pose");
    std::printf("PASS BaseBody: %u vertices, %u indices, %u visible pixels, %u differing pixels, maximum float error %.9g\n",
        rest.SizeInBytes/40,draw.count,green,changedPixels,maxError);
    return actual;
    };
    const auto a=verifyPose(0), b=verifyPose(1);
    Check(a!=b && verifyPose(0)==a,"Recorded palette switch did not restore BaseBody pose A");
    return 0;
}

#endif

#if defined(ZZMI_DLL_HOST)
HMODULE LoadF6(std::string_view package, bool enabled = true, bool fgProxy = false, bool wrapFactory = false,
              bool logPackageStatus = false, std::string_view scanRoot = {});
void WaitForDllPackage(Fixture&, IDXGISwapChain1*);

struct OffscreenSwapChain
{
    HWND window = nullptr;
    ComPtr<IDXGISwapChain1> chain;
    ~OffscreenSwapChain() { chain.Reset(); if (window) DestroyWindow(window); }
    void Attach(const Fixture& fixture, bool preserve = false);
};

// The offscreen fixture owns its input sample without changing desktop focus.
struct WardrobeInput
{
    HWND owner = nullptr;
    bool focused = true;
    std::array<bool, 256> keys{};
    float x = 0, y = 0;

    static HWND WINAPI Foreground();
    static BOOL WINAPI Cursor(LPPOINT point);
    static SHORT WINAPI Key(int vk);
    static void Install();
};
WardrobeInput wardrobeInput;
decltype(&GetForegroundWindow) originalForeground = GetForegroundWindow;
decltype(&GetCursorPos) originalCursor = GetCursorPos;
decltype(&GetAsyncKeyState) originalKey = GetAsyncKeyState;
HWND WINAPI WardrobeInput::Foreground()
{
    return wardrobeInput.owner ? (wardrobeInput.focused ? wardrobeInput.owner : nullptr) : originalForeground();
}
BOOL WINAPI WardrobeInput::Cursor(LPPOINT point)
{
    if (!wardrobeInput.owner) return originalCursor(point);
    *point = {static_cast<LONG>(512 * wardrobeInput.x), static_cast<LONG>(512 * wardrobeInput.y)};
    return ClientToScreen(wardrobeInput.owner, point);
}
SHORT WINAPI WardrobeInput::Key(int vk)
{
    if (!wardrobeInput.owner) return originalKey(vk);
    return vk >= 0 && vk < 256 && wardrobeInput.keys[vk] ? SHRT_MIN : 0;
}
void WardrobeInput::Install()
{
    Check(DetourTransactionBegin() == NO_ERROR && DetourUpdateThread(GetCurrentThread()) == NO_ERROR &&
        DetourAttach(reinterpret_cast<PVOID*>(&originalForeground), reinterpret_cast<PVOID>(Foreground)) == NO_ERROR &&
        DetourAttach(reinterpret_cast<PVOID*>(&originalCursor), reinterpret_cast<PVOID>(Cursor)) == NO_ERROR &&
        DetourAttach(reinterpret_cast<PVOID*>(&originalKey), reinterpret_cast<PVOID>(Key)) == NO_ERROR &&
        DetourTransactionCommit() == NO_ERROR, "Could not isolate wardrobe input");
}

std::vector<unsigned char> WardrobePixels(Fixture& fixture, const OffscreenSwapChain& swap)
{
    ComPtr<IDXGISwapChain3> chain;
    Hr(swap.chain.As(&chain));
    ComPtr<ID3D12Resource> target;
    Hr(chain->GetBuffer(chain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&target)));
    const auto desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 bytes = 0;
    fixture.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
    const auto readback = fixture.Buffer(D3D12_HEAP_TYPE_READBACK, nullptr, bytes);
    const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    ComPtr<ID3D12DescriptorHeap> heap;
    Hr(fixture.device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap)));
    const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
    fixture.device->CreateRenderTargetView(target.Get(), nullptr, rtv);
    const auto begin = [&] {
        Hr(fixture.allocator->Reset());
        Hr(fixture.list->Reset(fixture.allocator.Get(), nullptr));
    };
    const auto transition = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        const auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(target.Get(), before, after);
        fixture.list->ResourceBarrier(1, &barrier);
    };
    begin();
    transition(D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const float blue[]{0, 0, 1, 1};
    fixture.list->ClearRenderTargetView(rtv, blue, 0, nullptr);
    transition(D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    Hr(fixture.list->Close());
    fixture.Submit(fixture.queue.Get());
    const DXGI_PRESENT_PARAMETERS full{};
    Hr(chain->Present1(0, 0, &full));
    begin();
    transition(D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    CD3DX12_TEXTURE_COPY_LOCATION from(target.Get(), 0), to(readback.Get(), layout);
    fixture.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    transition(D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    Hr(fixture.list->Close());
    fixture.Submit(fixture.queue.Get());
    std::vector<unsigned char> pixels(size_t(desc.Width) * desc.Height * 4);
    const size_t rowBytes = size_t(desc.Width) * 4;
    unsigned char* mapped = nullptr;
    Hr(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)));
    for (UINT row = 0; row < desc.Height; ++row)
        std::memcpy(pixels.data() + row * rowBytes, mapped + row * size_t(layout.Footprint.RowPitch), rowBytes);
    readback->Unmap(0, nullptr);
    return pixels;
}
#endif

struct BodyAHost
{
#if defined(ZZMI_DLL_HOST)
    OffscreenSwapChain swap;
    explicit BodyAHost(const fs::path& ini, const fs::path& bundled = {})
    {
        Check(bundled.empty(), "Bundled capture replay requires the source-linked test host");
        const auto encoded = fs::absolute(ini).u8string();
        LoadF6({reinterpret_cast<const char*>(encoded.data()), encoded.size()});
    }
    void Attach(const Fixture& fixture, bool preserve = false) { swap.Attach(fixture, preserve); }
    void Boundary(const Fixture&) const { Hr(swap.chain->Present(0, 0)); }
    void Ready(Fixture& fixture, const fs::path&, bool observeLoad = false) const
    {
        if (observeLoad)
        {
            WaitForDllPackage(fixture, swap.chain.Get());
            return;
        }
        for (unsigned frame = 0; frame < 100; ++frame) { Boundary(fixture); Sleep(10); }
    }
#else
    explicit BodyAHost(const fs::path&, const fs::path& bundled = {}) : bundledHost(bundled)
    {
        if (!bundledHost.empty()) IsolateLocalData();
    }
    void Attach(const Fixture&, bool = false) const {}
    void Boundary(const Fixture& fixture) const { zzmi::Present(fixture.device.Get(), fixture.queue.Get()); }
    void Ready(const Fixture& fixture, const fs::path& ini, bool = false) const
    {
        gimi::runtime::Selection selection;
        selection.enabled = true;
        selection.ini = gimi::PathUtf8(ini);
        if (!bundledHost.empty())
        {
            selection.bundledHost = gimi::PathUtf8(bundledHost);
            selection.scanRoot = gimi::PathUtf8(ini.parent_path());
        }
        zzmi::Configure(selection);
        const auto deadline = GetTickCount64() + 10000;
        do
        {
            Boundary(fixture);
            if (zzmi::Observe().ready) return;
            Sleep(5);
        } while (GetTickCount64() < deadline);
        Check(false, zzmi::Observe().message.c_str());
    }
    const fs::path bundledHost;
#endif
};

struct BodyARoots
{
    ComPtr<ID3D12RootSignature> compute, material;

    explicit BodyARoots(ID3D12Device* device, bool textured)
    {
        const auto create = [&](const D3D12_VERSIONED_ROOT_SIGNATURE_DESC& layout, ID3D12RootSignature** root) {
            ComPtr<ID3DBlob> bytes;
            Hr(D3D12SerializeVersionedRootSignature(&layout, &bytes, nullptr));
            Hr(device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(), IID_PPV_ARGS(root)));
#if !defined(ZZMI_DLL_HOST)
            zzmi::NoteRootSignature(*root, &layout);
#endif
        };
        constexpr auto volatileData = D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE | D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
        const D3D12_DESCRIPTOR_RANGE1 inputRanges[]{
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, volatileData, 0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0, 0, volatileData, 3}};
        const D3D12_DESCRIPTOR_RANGE1 outputRange{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, volatileData, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND};
        const D3D12_ROOT_PARAMETER1 tables[]{
            {D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, {2, inputRanges}, D3D12_SHADER_VISIBILITY_ALL},
            {D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, {1, &outputRange}, D3D12_SHADER_VISIBILITY_ALL}};
        D3D12_VERSIONED_ROOT_SIGNATURE_DESC layout{};
        layout.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        layout.Desc_1_1 = {2, tables, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        create(layout, compute.GetAddressOf());

        if (!textured) return;
        const D3D12_DESCRIPTOR_RANGE1 vertexRange{D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0, 0, volatileData, 0};
        const D3D12_DESCRIPTOR_RANGE1 pixelRanges[]{
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, volatileData, 0},
            {D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0, 0, volatileData, 4}};
        const D3D12_DESCRIPTOR_RANGE1 samplerRange{D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 0, 0,
            D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE, 0};
        const D3D12_ROOT_PARAMETER1 parameters[]{
            {D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, {1, &vertexRange}, D3D12_SHADER_VISIBILITY_VERTEX},
            {D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, {2, pixelRanges}, D3D12_SHADER_VISIBILITY_PIXEL},
            {D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, {1, &samplerRange}, D3D12_SHADER_VISIBILITY_PIXEL}};
        layout.Desc_1_1 = {3, parameters, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        create(layout, material.GetAddressOf());
    }
};

std::vector<char> ReadBodyAAsset(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    Check(length > 0 && length < 8 * 1024 * 1024, "Missing or unexpected Body A fixture asset");
    std::vector<char> bytes(static_cast<size_t>(length));
    Check(bool(file.seekg(0).read(bytes.data(), static_cast<std::streamsize>(bytes.size()))), "Cannot read Body A fixture");
    return bytes;
}

using PhoenixBatches = std::vector<std::pair<UINT, UINT>>;
const std::array PhoenixDefaultBatches{PhoenixBatches{{0, 23466}, {23904, 1434}, {58038, 18831}},
    PhoenixBatches{{0, 702}}, PhoenixBatches{{0, 18279}, {18747, 126}},
    PhoenixBatches{{0, 1380}, {1788, 14814}}};
constexpr std::pair<UINT, UINT> PhoenixOriginalRanges[]{{0, 41253}, {41253, 702}, {41955, 14889}, {56844, 16194}};

struct RemielleReplayPart
{
    std::wstring_view name;
    std::uint32_t indexKey;
    UINT first, count, backingBytes;
    const char* texcoords;
    const char* indices;
    std::pair<UINT, UINT> replacement;
};

constexpr RemielleReplayPart RemielleParts[]{
    {L"wings", 0x8ed8eb92, 0, 20472, 40944, "RemielleWingsTexCoord.buf", "RemielleWingsA.ib", {0, 77088}},
    {L"hair-a", 0x3b6d624e, 0, 16590, 56084, "RemielleHairTexCoord.buf", "RemielleHairA.ib", {0, 36678}},
    {L"hair-b", 0x3b6d624e, 16590, 11451, 56084, "RemielleHairTexCoord.buf", "RemielleHairB.ib", {0, 11451}},
};

#if !defined(ZZMI_DLL_HOST)
constexpr D3D12_INPUT_ELEMENT_DESC PhoenixInputLayout[]{
    {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0},
    {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12},
    {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24},
    {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R16G16_FLOAT, 1, 4},
    {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 1, 8},
    {"TEXCOORD", 2, DXGI_FORMAT_R16G16_FLOAT, 1, 16},
    {"TEXCOORD", 3, DXGI_FORMAT_R16G16_FLOAT, 1, 20},
    {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32_FLOAT, 3, 0}};

gimi::LoadRequest NativePackageRequest(const fs::path& ini, const fs::path& bundledHost)
{
    gimi::LoadRequest request;
    if (bundledHost.empty())
    {
        request.root = ini.parent_path();
        request.files.push_back(ini);
    }
    else
    {
        gimi::runtime::Selection selection;
        selection.ini = gimi::PathUtf8(ini);
        selection.bundledHost = gimi::PathUtf8(bundledHost);
        selection.scanRoot = gimi::PathUtf8(ini.parent_path());
        if (const auto* error = gimi::MakeSelectionLoadRequest(selection, gimi::HostGraphicsApi::Dx12, request))
            throw std::runtime_error(error);
    }
    return request;
}

int PhoenixBodyAPackage(const fs::path& ini, wchar_t** shaders, bool software, const fs::path& bundledHost)
{
    Fixture fixture(software);
    const auto request = NativePackageRequest(ini, bundledHost);
    std::string diagnostic;
    const auto state = fs::absolute("phoenix-body-a-fixture-state.ini");
    auto session = zzmi::MeshSession::Load(fixture.device.Get(), request, diagnostic, state);
    Check(bool(session), diagnostic.c_str());
    const auto mesh = session->Package();
    const auto variant = mesh->variant.load();
    Check(mesh->skinning && mesh->hasTextures && variant->palettes.size() == 2, "Missing Body A skinning or materials");
    constexpr unsigned slots[]{0, 0x78, 0x0c};
    std::array<zzmi::MeshVariant::ShaderPass, 3> passes{};
    for (unsigned i = 0; i < std::size(slots); ++i)
    {
        const auto vs = ReadBodyAAsset(shaders[2 * i]);
        const auto ps = ReadBodyAAsset(shaders[2 * i + 1]);
        zzmi::VertexPipeline pipeline{};
        Check(zzmi::ReadVertexContract({vs.data(), vs.size()}, {PhoenixInputLayout, UINT(std::size(PhoenixInputLayout))},
              zzmi::PipelineOrigin::Graphics, pipeline) && pipeline.spansKnown &&
              pipeline.requiredSlots == (i ? 0xbu : 0x3u) && pipeline.required[3].vertexEnd == (i ? 12u : 0u) &&
              pipeline.elements.back().readMask == (i ? 7 : 0), "Unexpected captured Body A vertex inputs");
        const auto textures = zzmi::ReflectPixelTextures({ps.data(), ps.size()});
        Check((textures & slots[i]) == slots[i], "Captured Body A PS lacks a package texture slot");
        const auto psHash = gimi::ResourceCrc32c(0, ps.data(), ps.size());
        passes[i] = {pipeline.shaderHash, psHash};
    }
    const auto checkOutfit = [&](bool shortSleeves) {
        const auto selected = mesh->variant.load();
        const std::vector<std::pair<UINT, UINT>> expected = shortSleeves
            ? std::vector<std::pair<UINT, UINT>>{{0, 23466}, {23904, 1434}, {50919, 2004}, {58038, 9648}}
            : std::vector<std::pair<UINT, UINT>>{{0, 23466}, {23904, 1434}, {58038, 18831}};
        const zzmi::MeshVariant::Palette* color = nullptr;
        const zzmi::MeshPart* depth = nullptr;
        for (size_t i = 0; i < passes.size(); ++i)
        {
            bool ambiguous = false;
            const auto* part = selected->Find(0x70fe5af1, 0, 41253, ambiguous, passes[i]);
            Check(part && !ambiguous && part->skip && part->match.skinnedMesh && part->draws.size() == expected.size() &&
                  part->textured == bool(slots[i]), "Body A pass selected incorrect skinned batches");
            if (!i) depth = part;
            for (size_t j = 0; j < part->draws.size(); ++j)
            {
                const auto& geometry = depth->draws[j];
                const auto& draw = part->draws[j];
                Check(draw.first == expected[j].first && draw.count == expected[j].second && !draw.base,
                      "Body A lost a triangle or merged across an unselected range");
                Check(draw.index == geometry.index && draw.vertices == geometry.vertices && draw.maxVertex == geometry.maxVertex,
                      "Body A passes use different vertex data");
                if (!i) Check(draw.material == gimi::InvalidId, "Depth pass installed a material");
                else
                {
                    const auto& palette = selected->palettes.at(draw.material);
                    Check(palette.mask == slots[i], "Body A pass has incorrect material slots");
                    if (i == 1) color = &palette;
                    else Check(palette.textures[2] == color->textures[3] && palette.textures[3] == color->textures[5],
                               "Outline pass did not use the same diffuse and light textures as color");
                }
            }
        }
        std::printf("PASS Body A %s sleeves: all three passes use %zu contiguous batches\n",
                    shortSleeves ? "short" : "default", expected.size());
    };
    std::array<bool, 256> keys{};
    session->Input(keys, true);
    checkOutfit(false);
    keys[VK_CONTROL] = keys['5'] = true;
    session->Input(keys, false);
    Check(session->Refresh(diagnostic), diagnostic.c_str());
    checkOutfit(true);
    session->Input(keys, false);
    Check(session->Refresh(diagnostic), diagnostic.c_str());
    checkOutfit(true);
    keys['5'] = false;
    session->Input(keys, false);
    keys['5'] = true;
    session->Input(keys, false);
    Check(session->Refresh(diagnostic), diagnostic.c_str());
    checkOutfit(false);
    bool ambiguous = false;
    Check(!variant->Find(0x70fe5af1, 0, 41253, ambiguous) && !ambiguous, "Body A matched an unknown pipeline");
    return 0;
}

int PhoenixBunnyPackage(const fs::path& ini, wchar_t** shaders, bool software, bool menu)
{
    Fixture fixture(software);
    const auto request = NativePackageRequest(ini, {});
    std::string diagnostic;
    const auto state = fs::absolute("phoenix-bunny-fixture-state.ini");
    fs::remove(state);
    auto session = zzmi::MeshSession::Load(fixture.device.Get(), request, diagnostic, state);
    Check(bool(session), diagnostic.c_str());
    const auto mesh = session->Package();
    Check(mesh->skinning && mesh->hasTextures, "Body package does not have skinning and materials");

    const std::array masks{0u, 0x78u, 0x0cu, 0x78u, menu ? 0x01u : 0x1cu};
    std::array<zzmi::MeshVariant::ShaderPass, 5> passes{};
    for (unsigned i = 0; i < passes.size(); ++i)
    {
        const auto vs = ReadBodyAAsset(shaders[2 * i]);
        const auto ps = ReadBodyAAsset(shaders[2 * i + 1]);
        zzmi::VertexPipeline pipeline{};
        Check(zzmi::ReadVertexContract({vs.data(), vs.size()}, {PhoenixInputLayout, UINT(std::size(PhoenixInputLayout))},
              zzmi::PipelineOrigin::Graphics, pipeline) && pipeline.spansKnown && (pipeline.requiredSlots & 1u) &&
              !(pipeline.requiredSlots & ~0xbu) && pipeline.required[3].vertexEnd <= 12,
              "Unexpected captured Phoenix vertex inputs");
        bool primitiveInput = false;
        const auto parts = zzmi::shader::Inspect({reinterpret_cast<const std::uint8_t*>(ps.data()), ps.size()});
        Check(zzmi::shader::Inputs(parts, [&](const char* name, UINT, UINT, UINT) {
            primitiveInput |= !_stricmp(name, "SV_PrimitiveID");
        }) && !primitiveInput, "Captured Phoenix PS does not admit contiguous draw batches");
        Check((zzmi::ReflectPixelTextures({ps.data(), ps.size()}) & masks[i]) == masks[i],
              "Captured Phoenix PS lacks a package texture slot");
        passes[i] = {pipeline.shaderHash, gimi::ResourceCrc32c(0, ps.data(), ps.size())};
    }

    const auto& defaults = PhoenixDefaultBatches;
    const std::array shortSleeves{PhoenixBatches{{0, 23466}, {23904, 1434}, {50919, 2004}, {58038, 9648}},
        defaults[1], defaults[2], PhoenixBatches{{0, 1380}, {1788, 14046}}};
    const std::array noCollar{PhoenixBatches{{0, 23466}, {58038, 18831}}, PhoenixBatches{}, defaults[2], defaults[3]};
    const auto checkOutfit = [&](const char* name, const std::array<PhoenixBatches, 4>& expected, unsigned selectedParts) {
        const auto variant = mesh->variant.load();
        Check(variant->skinRanges.size() == 4, "Unexpected full body rules");
        const zzmi::MeshVariant::Palette* color = nullptr;
        std::array<gimi::Id, 8> streams{};
        unsigned matched = 0;
        for (unsigned part = 0; part < expected.size(); ++part)
        {
            if (!(selectedParts & (1u << part))) continue;
            const auto [first, count] = PhoenixOriginalRanges[part];
            for (unsigned pass = part == 1 ? 3 : 0; pass < (part == 1 ? 5u : 3u); ++pass)
            {
                bool ambiguous = false;
                const auto* rule = variant->Find(0x70fe5af1, first, count, ambiguous, passes[pass]);
                const auto mask = part != 3 && !expected[part].empty() ? masks[pass] : 0u;
                if (!rule || ambiguous || !rule->skip || !rule->match.skinnedMesh ||
                    rule->draws.size() != expected[part].size() || rule->textured != bool(mask))
                {
                    std::fprintf(stderr, "Outfit %s, body %c, pass %u: got %zu batches, expected %zu\n",
                        name, char('A' + part), pass, rule ? rule->draws.size() : 0, expected[part].size());
                    Check(false, "Body rule chose incorrect skinned batches");
                }
                for (size_t i = 0; i < rule->draws.size(); ++i)
                {
                    const auto& draw = rule->draws[i];
                    Check(draw.first == expected[part][i].first && draw.count == expected[part][i].second && !draw.base,
                          "Body rule changed an authored index range");
                    if (!part && !pass && !i) streams = draw.vertices;
                    if (selectedParts & 1) Check(draw.vertices == streams, "Body parts did not share vertex streams");
                    if (!mask)
                    {
                        Check(draw.material == gimi::InvalidId, "Geometry-only rule installed a material");
                        continue;
                    }
                    const auto& palette = variant->palettes.at(draw.material);
                    Check(palette.mask == mask, "Body rule selected the wrong texture slots");
                    if (pass == 1 && !color) color = &palette;
                    if (!color) continue;
                    if (pass == 1 || pass == 3) Check(palette.textures == color->textures, "Color passes use different atlases");
                    else if (pass == 4 && menu) Check(palette.textures[0] == color->textures[6], "Menu mask uses the wrong atlas");
                    else Check(palette.textures[2] == color->textures[3] && palette.textures[3] == color->textures[5] &&
                               (pass != 4 || palette.textures[4] == color->textures[6]), "Outline pass uses the wrong atlas");
                }
                ++matched;
            }
            bool ambiguous = false;
            Check(!variant->Find(0x70fe5af1, first, count, ambiguous) && !ambiguous,
                  "A part matched an unknown graphics pass");
        }
        std::printf("PASS Phoenix %s: %u component/pass pairs\n", name, matched);
    };
    std::array<bool, 256> keys{};
    session->Input(keys, true);
    const auto press = [&](int key) {
        keys[VK_CONTROL] = keys[key] = true;
        session->Input(keys, false);
        Check(session->Refresh(diagnostic), diagnostic.c_str());
        keys[key] = false;
        session->Input(keys, false);
    };
    checkOutfit("default", defaults, 15);
    press('5'); checkOutfit("short sleeves", shortSleeves, 15);
    press('5'); checkOutfit("restored sleeves", defaults, 15);
    press('4'); checkOutfit("hidden collar", noCollar, 15);
    press('4'); checkOutfit("restored collar", defaults, 15);
    auto noLegwear = defaults;
    noLegwear[2].clear();
    press('3'); press('6'); press('7'); checkOutfit("hidden Body C", noLegwear, 4);
    press('7'); press('6'); press('3'); checkOutfit("restored Body C", defaults, 15);
    press('1'); press('1'); press('1'); press('2'); press('5');
    auto noDecorations = defaults;
    noDecorations[3].clear();
    checkOutfit("hidden Body D", noDecorations, 8);
    return 0;
}
#endif

int PhoenixBodyAHooks(const fs::path& capture, const fs::path& first, const fs::path& second, const fs::path& package,
                      bool software, bool motion, std::wstring_view replayPart = {}, const RemielleReplayPart* remielle = nullptr,
                      const fs::path& bundledHost = {})
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const bool replay = remielle || !replayPart.empty();
    const bool wardrobe = replayPart == L"wardrobe";
    const bool hidden = replayPart == L"B-hidden";
    const unsigned part = wardrobe ? 1 : !replayPart.empty() ? static_cast<unsigned>(replayPart.front() - L'A') : 0;
    Check(part < std::size(PhoenixOriginalRanges), "Unknown body part");
    const auto [firstIndex, indexCount] = remielle ? std::pair{remielle->first, remielle->count} : PhoenixOriginalRanges[part];
    const UINT uvStride = remielle ? 20u : 24u;
    const auto partName = remielle ? "Remielle" : "Phoenix";
    const UINT adjacentCount = remielle ? indexCount - 3 : 41250u;
    const UINT adjacentFirst = remielle ? firstIndex : 0;
    auto expectedBatches = remielle ? PhoenixBatches{remielle->replacement} : PhoenixDefaultBatches[part];
    const auto probeIni = package.parent_path() / "BodyAMotion.ini";
    const auto vs = Compile(motion ?
        "cbuffer VSData:register(b0){float4 transform;};"
        "struct V { float4 p:SV_Position; float4 c:COLOR; };"
        "V main(float3 p:POSITION,float4 c:COLOR,float2 uv:TEXCOORD0,float3 prev:TEXCOORD4) { V v;"
        "v.p=float4(p.xy*transform.x+float2(0,transform.y),0.5,1);"
        "v.c=float4(c.z,uv.x,saturate(0.5+(prev.y-p.y)*2.0),1);return v; }" :
        replay ?
        "struct V { float4 p:SV_Position; float4 c:COLOR; };"
        "V main(float3 p:POSITION,float4 c:COLOR,float2 uv:TEXCOORD0,uint id:SV_VertexID) { V v;"
        "v.p=float4(p.xy*1.6+float2(0,-0.15),0.5,1);"
        "v.c=float4(0.3+0.6*c.z,0.5+0.2*uv.x,float(id%97)/97.0,1);return v; }" :
        "struct V { float4 p:SV_Position; float4 c:COLOR; };"
        "V main(float3 p:POSITION,float4 c:COLOR,float2 uv:TEXCOORD0,float3 prev:TEXCOORD4) { V v;"
        "v.p=float4(p.xy*1.6+float2(0,-0.15),0.5,1);v.c=float4(0.3+0.6*c.z,0.5+0.2*uv.x,0,1);return v; }", "vs_5_0");
    const auto ps = Compile(motion ?
        "StructuredBuffer<float4> g:register(t1);Texture2D<float4> mod:register(t3);"
        "cbuffer PSData:register(b0){float4 tint;};SamplerState sampleState:register(s0);"
        "float4 main(float4 p:SV_Position,float4 c:COLOR):SV_Target{"
        "return float4(mod.Sample(sampleState,float2(.5,.5)).r,g[0].x*tint.x,c.z,1);}" :
        "float4 main(float4 p:SV_Position,float4 c:COLOR):SV_Target{return c;}", "ps_5_0");
#if !defined(ZZMI_DLL_HOST)
    if (!motion && !replay)
    {
        const D3D12_INPUT_ELEMENT_DESC historyOnly{"TEXCOORD", 4, DXGI_FORMAT_R32G32B32_FLOAT, 3, 0,
                                                    D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        zzmi::VertexPipeline unusedHistory;
        Check(zzmi::ReadVertexContract({vs->GetBufferPointer(), vs->GetBufferSize()},
            {&historyOnly, 1}, zzmi::PipelineOrigin::Graphics, unusedHistory) &&
            unusedHistory.elements[0].declaredMask == 7 && unusedHistory.elements[0].readMask == 0 &&
            !(unusedHistory.requiredSlots & 8), "Declared, unread VB3 still required");
    }
#endif
    const auto depthIni = package.parent_path() / (remielle ? "RemielleReplay.ini" : replay ? "BodyReplay.ini" : "BodyADepth.ini");
    const auto hash = [](const auto& stage) { return gimi::ResourceCrc32c(0, stage->GetBufferPointer(), stage->GetBufferSize()); };
    char pass[18]{};
    std::snprintf(pass, sizeof(pass), "%08x:%08x", hash(vs), hash(ps));
    if (!motion)
    {
        const auto bytes = ReadBodyAAsset(package);
        std::ofstream ini(depthIni, std::ios::binary);
        if (replay)
        {
            // Use the authored command lists with one known diagnostic pass for the pixel oracle.
            std::string recipe(bytes.begin(), bytes.end());
            const std::string_view marker = remielle ? "429641FA:0490C717" : "DIAGNOSTIC_PASS";
            unsigned rules = 0;
            for (size_t offset = 0; (offset = recipe.find(marker, offset)) != std::string::npos; offset += sizeof(pass) - 1)
            {
                recipe.replace(offset, marker.size(), pass);
                ++rules;
            }
            Check(rules == (remielle ? 3u : wardrobe ? 1u : 4u), "Missing body replay pass rules");
            ini << recipe;
        }
        else
        {
            ini.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            ini << "\nf6_mesh_passes=" << pass << '\n';
        }
        Check(bool(ini), "Cannot write depth fixture package");
    }
    if (motion)
    {
        const std::array<std::uint32_t, 33> dds{0x20534444,124,0x100f,1,1,4,0,1,
            0,0,0,0,0,0,0,0,0,0,0,32,0x41,0,32,0xff,0xff00,0xff0000,0xff000000,0x1000,0,0,0,0,0xff0000e6};
        std::ofstream texture(probeIni.parent_path() / "motion-red.dds", std::ios::binary);
        Check(bool(texture.write(reinterpret_cast<const char*>(dds.data()), sizeof(dds))), "Cannot write motion fixture texture");
        const auto bytes = ReadBodyAAsset(package);
        std::string recipe(bytes.begin(), bytes.end());
        const auto draw = recipe.find("\ndrawindexed");
        Check(draw != recipe.npos, "Missing Body A fixture draw");
        recipe.insert(draw + 1, "ps-t3=ResourceMotionRed\n");
        std::ofstream ini(probeIni, std::ios::binary);
        ini << recipe << "\nf6_mesh_passes="
            << pass << "\n[ResourceMotionRed]\nfilename=motion-red.dds\n";
        Check(bool(ini), "Cannot write motion fixture package");
    }
    const auto& selectedIni = motion ? probeIni : depthIni;
#if defined(ZZMI_DLL_HOST)
    const bool wingControls = remielle && remielle->name == L"wings";
    if (wardrobe || wingControls) WardrobeInput::Install();
#endif
    BodyAHost host(selectedIni, bundledHost);
    Fixture fixture(software, 256, 256, nullptr, motion);
    host.Attach(fixture, wardrobe || remielle);
#if defined(ZZMI_DLL_HOST)
    if (wardrobe || wingControls) wardrobeInput.owner = host.swap.window;
#endif
    auto* device = fixture.device.Get();
    ComPtr<ID3D12InfoQueue1> diagnostics;
    DWORD diagnosticCookie = 0;
    if (SUCCEEDED(fixture.device.As(&diagnostics)))
        diagnostics->RegisterMessageCallback([](D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity,
            D3D12_MESSAGE_ID messageId, LPCSTR description, void*) {
                if (severity <= D3D12_MESSAGE_SEVERITY_ERROR)
                    std::fprintf(stderr, "D3D12 validation %u: %s\n", static_cast<unsigned>(messageId), description);
            }, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &diagnosticCookie);
    const auto load = [&](const fs::path& filename) {
        const auto bytes = ReadBodyAAsset(filename);
        return fixture.ModernBuffer(bytes.data(), bytes.size());
    };
    const auto rest = load(capture / "rest.bin"), weights = load(capture / "weights.bin");
    const auto countBuffer = load(capture / "count.bin"), gameTex = load(capture / "texcoord.bin");
    const auto posedTex = load(package.parent_path() / (remielle ? remielle->texcoords : "PhoenixBodyTexcoord.buf"));
    const auto replacementIndices = remielle ? std::string(remielle->indices) : std::string("PhoenixBody") + char('A' + part) + ".ib";
    const auto expectedIndices = load(package.parent_path() / replacementIndices);
    const auto uploadIndex = load(capture / "original-ib.bin");
    const std::array palettes{load(first / "palette.bin"), load(second / "palette.bin")};
    const std::array expectedVertices{load(first / "reference.bin"), load(second / "reference.bin")};
    const auto parked = load(capture / "draw-current.bin");
    const auto vbDesc = CD3DX12_RESOURCE_DESC::Buffer(rest->GetDesc().Width, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const auto originalIndexBytes = uploadIndex->GetDesc().Width;
    const auto ibDesc = CD3DX12_RESOURCE_DESC::Buffer(remielle ? remielle->backingBytes : originalIndexBytes);
    const auto placed = [&](const D3D12_RESOURCE_DESC& desc) {
        D3D12_HEAP_DESC layout{};
        layout.Properties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
        layout.SizeInBytes = device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
        layout.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
        ComPtr<ID3D12Heap> heap;
        Hr(device->CreateHeap(&layout, IID_PPV_ARGS(&heap)));
        return heap;
    };
    const std::array vbHeaps{placed(vbDesc), placed(vbDesc), placed(vbDesc)};
    const auto ibHeap = placed(ibDesc);
    std::array<ComPtr<ID3D12Resource>, vbHeaps.size()> gameVertices;
    ComPtr<ID3D12Resource> engineIndex;
    for (unsigned i = 0; i < gameVertices.size(); ++i)
        Hr(device->CreatePlacedResource(vbHeaps[i].Get(), 0, &vbDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&gameVertices[i])));
    Hr(device->CreatePlacedResource(ibHeap.Get(), 0, &ibDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&engineIndex)));
#if !defined(ZZMI_DLL_HOST)
    for (auto& buffer : gameVertices) zzmi::NoteBuffer(buffer.Get(), D3D12_HEAP_TYPE_DEFAULT, true);
    zzmi::NoteBuffer(engineIndex.Get(), D3D12_HEAP_TYPE_DEFAULT, true);
    Check(zzmi::IndexKey(engineIndex->GetDesc(), D3D12_HEAP_TYPE_DEFAULT, 0, DXGI_FORMAT_R16_UINT) ==
          (remielle ? remielle->indexKey : 0x70fe5af1),
          "Captured index buffer identity changed");
#endif
    fixture.Render([&](auto* list) {
        for (const auto& buffer : gameVertices)
        {
            list->CopyBufferRegion(buffer.Get(), 0, parked.Get(), 0, vbDesc.Width);
            const auto ready = CD3DX12_RESOURCE_BARRIER::Transition(buffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
            list->ResourceBarrier(1, &ready);
        }
        list->CopyBufferRegion(engineIndex.Get(), 0, uploadIndex.Get(), 0, originalIndexBytes);
        const auto ready = CD3DX12_RESOURCE_BARRIER::Transition(engineIndex.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDEX_BUFFER);
        list->ResourceBarrier(1, &ready);
    });
    fixture.Submit(fixture.queue.Get());

    const BodyARoots roots(device, motion);
    const auto gameCs = ReadBodyAAsset(capture / "producer.cso");
    Check(gimi::ResourceCrc32c(0, gameCs.data(), gameCs.size()) == 0xed1f63c4, "Unexpected producer bytecode");
    D3D12_COMPUTE_PIPELINE_STATE_DESC compute{};
    compute.pRootSignature = roots.compute.Get();
    compute.CS = {gameCs.data(), gameCs.size()};
    ComPtr<ID3D12PipelineState> producer;
    Hr(device->CreateComputePipelineState(&compute, IID_PPV_ARGS(&producer)));
    // Start a material table at the end of one CPU mirror page.
    constexpr UINT upperColorTable = zzmi::SkinDescriptorHeap::PageSize - 2;
    constexpr UINT lowerColorTable = upperColorTable + 6, sceneComputeTable = lowerColorTable + 6;
    constexpr UINT crowdProducers = 63, crowdTable = sceneComputeTable + 2;
    D3D12_DESCRIPTOR_HEAP_DESC heaps{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
        crowdTable + crowdProducers, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
    ComPtr<ID3D12DescriptorHeap> cpuHeap, shaderHeap;
    Hr(device->CreateDescriptorHeap(&heaps, IID_PPV_ARGS(&cpuHeap)));
    heaps.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    Hr(device->CreateDescriptorHeap(&heaps, IID_PPV_ARGS(&shaderHeap)));
    const UINT increment = device->GetDescriptorHandleIncrementSize(heaps.Type);
    const auto cpu = [&](UINT slot) { return D3D12_CPU_DESCRIPTOR_HANDLE{cpuHeap->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(slot) * increment}; };
    const auto visible = [&](UINT slot) { return D3D12_CPU_DESCRIPTOR_HANDLE{shaderHeap->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(slot) * increment}; };
    const auto gpu = [&](UINT slot) { return D3D12_GPU_DESCRIPTOR_HANDLE{shaderHeap->GetGPUDescriptorHandleForHeapStart().ptr + UINT64(slot) * increment}; };
    const auto srv = [&](UINT slot, ID3D12Resource* resource, UINT stride) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Buffer.NumElements = static_cast<UINT>(resource->GetDesc().Width / stride);
        view.Buffer.StructureByteStride = stride;
        device->CreateShaderResourceView(resource, &view, cpu(slot));
    };
    srv(0, rest.Get(), 40);
    srv(1, weights.Get(), 32);
    srv(2, palettes[0].Get(), 64);
    srv(3, palettes[1].Get(), 64);
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
    uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    uav.Buffer.NumElements = static_cast<UINT>(vbDesc.Width / 40);
    uav.Buffer.StructureByteStride = 40;
    const D3D12_CONSTANT_BUFFER_VIEW_DESC countView{countBuffer->GetGPUVirtualAddress(), 256};
    std::vector<ComPtr<ID3D12Resource>> crowd;
    if (motion)
    {
        const CD3DX12_HEAP_PROPERTIES defaults(D3D12_HEAP_TYPE_DEFAULT);
        crowd.resize(crowdProducers);
        for (UINT index = 0; index < crowdProducers; ++index)
        {
            auto& actor = crowd[index];
            Hr(device->CreateCommittedResource(&defaults, D3D12_HEAP_FLAG_NONE, &vbDesc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                nullptr, IID_PPV_ARGS(&actor)));
#if !defined(ZZMI_DLL_HOST)
            zzmi::NoteBuffer(actor.Get(), D3D12_HEAP_TYPE_DEFAULT, false);
#endif
            device->CreateUnorderedAccessView(actor.Get(), nullptr, &uav, visible(crowdTable + index));
        }
    }

    ComPtr<ID3D12DescriptorHeap> samplerHeap, manualHeap;
    ComPtr<ID3D12Resource> originalTexture, referenceTexture, constantData, changedData, gameStructured;
    if (motion)
    {
        const D3D12_DESCRIPTOR_HEAP_DESC manualDesc{heaps.Type, crowdTable, heaps.Flags};
        Hr(device->CreateDescriptorHeap(&manualDesc, IID_PPV_ARGS(&manualHeap)));
        const D3D12_DESCRIPTOR_HEAP_DESC samplers{D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        Hr(device->CreateDescriptorHeap(&samplers, IID_PPV_ARGS(&samplerHeap)));
        D3D12_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS; sampler.MaxLOD = D3D12_FLOAT32_MAX;
        device->CreateSampler(&sampler, samplerHeap->GetCPUDescriptorHandleForHeapStart());

        const float constants[64]{1.6f, -0.15f}, changed[64]{0.65f}, structured[]{0.8f,0,0,0};
        constantData = fixture.ModernBuffer(constants, sizeof(constants));
        changedData = fixture.ModernBuffer(changed, sizeof(changed));
        gameStructured = fixture.ModernBuffer(structured, sizeof(structured));
        const auto texture = CD3DX12_RESOURCE_DESC::Tex2D(DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 1, 1, 0,
            D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        const CD3DX12_HEAP_PROPERTIES defaults(D3D12_HEAP_TYPE_DEFAULT);
        Hr(device->CreateCommittedResource(&defaults, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_RENDER_TARGET,
            nullptr, IID_PPV_ARGS(&originalTexture)));
        Hr(device->CreateCommittedResource(&defaults, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_RENDER_TARGET,
            nullptr, IID_PPV_ARGS(&referenceTexture)));
        ComPtr<ID3D12DescriptorHeap> textureRtv;
        const D3D12_DESCRIPTOR_HEAP_DESC targetDesc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        Hr(device->CreateDescriptorHeap(&targetDesc, IID_PPV_ARGS(&textureRtv)));
        const auto target = textureRtv->GetCPUDescriptorHandleForHeapStart();
        const D3D12_CPU_DESCRIPTOR_HANDLE referenceTarget{target.ptr + device->GetDescriptorHandleIncrementSize(targetDesc.Type)};
        device->CreateRenderTargetView(originalTexture.Get(), nullptr, target);
        device->CreateRenderTargetView(referenceTexture.Get(), nullptr, referenceTarget);
        fixture.Render([&](auto* list) {
            const float red[]{0.25f,0,0,1};
            const float replacement[]{230.0f/255.0f,0,0,1};
            list->ClearRenderTargetView(target, red, 0, nullptr);
            list->ClearRenderTargetView(referenceTarget, replacement, 0, nullptr);
            const D3D12_RESOURCE_BARRIER ready[]{
                CD3DX12_RESOURCE_BARRIER::Transition(originalTexture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
                CD3DX12_RESOURCE_BARRIER::Transition(referenceTexture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
            list->ResourceBarrier(2, ready);
        });
        fixture.Submit(fixture.queue.Get());

        D3D12_SHADER_RESOURCE_VIEW_DESC nullTexture{};
        nullTexture.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        nullTexture.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullTexture.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullTexture.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(nullptr, &nullTexture, cpu(5));
        srv(6, gameStructured.Get(), 16);
        device->CreateShaderResourceView(nullptr, &nullTexture, cpu(7));
        device->CreateShaderResourceView(originalTexture.Get(), nullptr, cpu(8));
    }
    const D3D12_INPUT_ELEMENT_DESC inputs[]{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R16G16_FLOAT, 1, 4},
        {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32_FLOAT, 3, 0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC graphics{};
    graphics.pRootSignature = motion ? roots.material.Get() : fixture.root.Get();
    graphics.InputLayout = {inputs, 4};
    graphics.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    graphics.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    graphics.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    graphics.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    graphics.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    graphics.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    graphics.DepthStencilState.DepthEnable = FALSE;
    graphics.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    graphics.NumRenderTargets = 1;
    graphics.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    graphics.SampleDesc.Count = 1;
    graphics.SampleMask = UINT_MAX;
    ComPtr<ID3D12PipelineState> raster;
    const auto rasterStatus = device->CreateGraphicsPipelineState(&graphics, IID_PPV_ARGS(&raster));
    if (FAILED(rasterStatus))
    {
        ComPtr<ID3D12InfoQueue> messages;
        if (SUCCEEDED(fixture.device.As(&messages)))
        {
            const auto end = messages->GetNumStoredMessages();
            for (UINT64 index = 0; index < end; ++index)
            {
                SIZE_T size = 0;
                messages->GetMessage(index, nullptr, &size);
                std::vector<unsigned char> storage(size);
                auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
                if (SUCCEEDED(messages->GetMessage(index, message, &size))) std::fprintf(stderr, "%s\n", message->pDescription);
            }
        }
    }
    Hr(rasterStatus);
    ComPtr<ID3D12PipelineState> adjacentPass;
    if (motion)
    {
        const auto sceneShader = Compile(
            "Texture2D<float4> tex:register(t3);SamplerState s:register(s0);"
            "float4 main(float4 p:SV_Position,float4 c:COLOR):SV_Target"
            "{return float4(tex.Sample(s,float2(.5,.5)).r,0.5,c.z,1);}", "ps_5_0");
        graphics.PS = {sceneShader->GetBufferPointer(), sceneShader->GetBufferSize()};
        Hr(device->CreateGraphicsPipelineState(&graphics, IID_PPV_ARGS(&adjacentPass)));
    }

    ComPtr<ID3D12CommandSignature> lateDraw, lateWithVertexBinding;
    ComPtr<ID3D12Resource> lateArguments;
    if (motion)
    {
        D3D12_INDIRECT_ARGUMENT_DESC argument{};
        argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
        const D3D12_COMMAND_SIGNATURE_DESC signature{sizeof(D3D12_DRAW_ARGUMENTS), 1, &argument, 0};
        Hr(device->CreateCommandSignature(&signature, nullptr, IID_PPV_ARGS(&lateDraw)));
        D3D12_INDIRECT_ARGUMENT_DESC changes[]{ {}, argument };
        changes[0].Type = D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW;
        changes[0].VertexBuffer.Slot = 0;
        const D3D12_COMMAND_SIGNATURE_DESC changesVertex{
            sizeof(D3D12_VERTEX_BUFFER_VIEW) + sizeof(D3D12_DRAW_ARGUMENTS), 2, changes, 0};
        Hr(device->CreateCommandSignature(&changesVertex, nullptr, IID_PPV_ARGS(&lateWithVertexBinding)));
        const D3D12_DRAW_ARGUMENTS draw{1, 1, 0, 0};
        lateArguments = fixture.ModernBuffer(&draw, sizeof(draw));
    }

    ComPtr<ID3D12CommandAllocator> computeMemory;
    ComPtr<ID3D12GraphicsCommandList> produce;
    Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&computeMemory)));
    Hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, computeMemory.Get(), nullptr, IID_PPV_ARGS(&produce)));
    Hr(produce->Close());
    ComPtr<ID3D12CommandQueue> foreign;
    const D3D12_COMMAND_QUEUE_DESC queueDesc{};
    Hr(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&foreign)));
    const auto recordProducer = [&](ID3D12Resource* output, bool spawnCrowd = false) {
        Hr(computeMemory->Reset());
        Hr(produce->Reset(computeMemory.Get(), producer.Get()));
        ID3D12DescriptorHeap* bound[]{shaderHeap.Get()};
        produce->SetDescriptorHeaps(1, bound);
        produce->SetComputeRootSignature(roots.compute.Get());
        produce->SetComputeRootDescriptorTable(0, gpu(0));
        if (spawnCrowd)
            for (UINT index = 0; index < crowdProducers; ++index)
            {
                produce->SetComputeRootDescriptorTable(1, gpu(crowdTable + index));
                produce->Dispatch((uav.Buffer.NumElements + 63) / 64, 1, 1);
            }
        produce->SetComputeRootDescriptorTable(1, gpu(4));
        D3D12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(output, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                                                                              D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        produce->ResourceBarrier(1, &barrier);
        produce->Dispatch((uav.Buffer.NumElements + 63) / 64, 1, 1);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        produce->ResourceBarrier(1, &barrier);
        Hr(produce->Close());
    };
    const auto copyDescriptors = [&](UINT pose, ID3D12Resource* output) {
        const D3D12_CPU_DESCRIPTOR_HANDLE sources[]{cpu(0), cpu(1), cpu(pose + 2)};
        const auto start = visible(0);
        constexpr UINT span = 3;
        device->CopyDescriptors(1, &start, &span, 3, sources, nullptr, heaps.Type);
        device->CreateConstantBufferView(&countView, visible(3));
        device->CreateUnorderedAccessView(output, nullptr, &uav, cpu(4));
        device->CopyDescriptorsSimple(1, visible(4), cpu(4), heaps.Type);
    };
    const auto constant = [&](ID3D12DescriptorHeap* heap, UINT slot, ID3D12Resource* buffer) {
        const D3D12_CONSTANT_BUFFER_VIEW_DESC view{buffer->GetGPUVirtualAddress(), 256};
        device->CreateConstantBufferView(&view, {heap->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(slot) * increment});
    };
    const auto materialDescriptors = [&] {
        for (auto* heap : {shaderHeap.Get(), manualHeap.Get()})
        {
            constant(heap, 5, constantData.Get());
            const auto start = heap->GetCPUDescriptorHandleForHeapStart().ptr;
            for (UINT offset : {0u, 1u})
                device->CreateShaderResourceView(fixture.originalTexture.Get(), nullptr,
                    {start + (sceneComputeTable + offset) * SIZE_T(increment)});
            for (const auto table : {upperColorTable, lowerColorTable})
            {
                device->CopyDescriptorsSimple(4, {start + table * SIZE_T(increment)}, cpu(5), heaps.Type);
                constant(heap, table + 4, constantData.Get());
                if (heap == manualHeap.Get())
                    device->CreateShaderResourceView(referenceTexture.Get(), nullptr, {start + (table + 3) * SIZE_T(increment)});
            }
        }
    };
    const auto recordDraw = [&](ID3D12Resource* current, ID3D12Resource* previous,
                                ID3D12Resource* originalIndices,
                                ID3D12Resource* reference = nullptr, ID3D12Resource* referenceHistory = nullptr,
                                bool unknownIndirect = false, ID3D12Resource* unmatchedHistory = nullptr) {
        fixture.Render([&](auto* list) {
            list->SetPipelineState(raster.Get());
            const auto bindDraw = [&](bool posed) {
                auto* vertices = posed ? reference : current;
                auto* texcoords = posed ? posedTex.Get() : gameTex.Get();
                auto* history = posed ? referenceHistory : previous;
                auto* indicesBuffer = posed ? expectedIndices.Get() : originalIndices;
                const D3D12_VERTEX_BUFFER_VIEW views[]{
                    {vertices->GetGPUVirtualAddress(), static_cast<UINT>(vertices->GetDesc().Width), 40},
                    {texcoords->GetGPUVirtualAddress(), static_cast<UINT>(texcoords->GetDesc().Width), uvStride}};
                const auto indexBytes = posed ? indicesBuffer->GetDesc().Width : originalIndexBytes;
                const D3D12_INDEX_BUFFER_VIEW indexView{indicesBuffer->GetGPUVirtualAddress(),
                    static_cast<UINT>(indexBytes), posed ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
                list->IASetVertexBuffers(0, 2, views);
                list->IASetIndexBuffer(&indexView);
                if (!motion && previous)
                {
                    const D3D12_VERTEX_BUFFER_VIEW unusedHistory{previous->GetGPUVirtualAddress(),
                        static_cast<UINT>(previous->GetDesc().Width), 40};
                    list->IASetVertexBuffers(3, 1, &unusedHistory);
                }
                if (!motion) return;
                const D3D12_VERTEX_BUFFER_VIEW previousView{history->GetGPUVirtualAddress(), static_cast<UINT>(history->GetDesc().Width), 40};
                list->IASetVertexBuffers(3, 1, &previousView);
                auto* heap = posed ? manualHeap.Get() : shaderHeap.Get();
                ID3D12DescriptorHeap* bound[]{heap, samplerHeap.Get()};
                list->SetGraphicsRootSignature(roots.material.Get());
                list->SetDescriptorHeaps(2, bound);
                const auto start = heap->GetGPUDescriptorHandleForHeapStart().ptr;
                list->SetGraphicsRootDescriptorTable(0, {start + 5 * UINT64(increment)});
                list->SetGraphicsRootDescriptorTable(1, {start + upperColorTable * UINT64(increment)});
                list->SetGraphicsRootDescriptorTable(2, samplerHeap->GetGPUDescriptorHandleForHeapStart());
                list->SetComputeRootDescriptorTable(0, {start + sceneComputeTable * UINT64(increment)});
            };
            bindDraw(reference != nullptr);
            if (replay)
            {
                const auto viewport = [&](LONG left) {
                    const D3D12_VIEWPORT view{static_cast<float>(left), 0, 128, 256, 0, 1};
                    const D3D12_RECT scissor{left, 0, left + 128, 256};
                    list->RSSetViewports(1, &view);
                    list->RSSetScissorRects(1, &scissor);
                };
                viewport(0);
                if (!reference) list->DrawIndexedInstanced(indexCount, 1, firstIndex, 0, 0);
                else if (!hidden)
                    for (const auto& [firstBatch, countBatch] : expectedBatches)
                        list->DrawIndexedInstanced(countBatch, 1, firstBatch, 0, 0);
                if (reference) bindDraw(false);
                viewport(128);
                list->DrawIndexedInstanced(adjacentCount, 1, adjacentFirst, 0, 0);
                return;
            }
            if (motion)
            {
                D3D12_RECT top{0, 0, 128, 128};
                list->RSSetScissorRects(1, &top);
            }
            list->DrawIndexedInstanced(reference ? 12615u : 41253u, 1, reference ? 42u : 0u, 0, 0);
            if (motion)
            {
                const D3D12_RECT bottom{0, 128, 128, 256};
                list->RSSetScissorRects(1, &bottom);
                const auto lower = [&](ID3D12DescriptorHeap* heap) {
                    const auto start = heap->GetGPUDescriptorHandleForHeapStart().ptr;
                    list->SetGraphicsRootDescriptorTable(1, {start + lowerColorTable * UINT64(increment)});
                };
                lower(reference ? manualHeap.Get() : shaderHeap.Get());
                if (unmatchedHistory)
                {
                    const D3D12_VERTEX_BUFFER_VIEW view{unmatchedHistory->GetGPUVirtualAddress(),
                        static_cast<UINT>(unmatchedHistory->GetDesc().Width), 40};
                    list->IASetVertexBuffers(3, 1, &view);
                }
                list->DrawIndexedInstanced(reference ? 12615u : 41253u, 1, reference ? 42u : 0u, 0, 0);
                D3D12_RECT right{128, 0, 256, 128};
                list->RSSetScissorRects(1, &right);
                if (reference) { bindDraw(false); lower(shaderHeap.Get()); }
                list->DrawIndexedInstanced(41250, 1, 0, 0, 0);
                // Keep the same IB, VB and indexed arguments as the selected
                // part. The neighboring pass has a different shader identity.
                const D3D12_RECT scene{128, 128, 256, 256};
                list->RSSetScissorRects(1, &scene);
                list->SetPipelineState(adjacentPass.Get());
                list->DrawIndexedInstanced(41253, 1, 0, 0, 0);
                list->SetPipelineState(raster.Get());
                // The capture ends with a DRAW-only signature. One triangle-list
                // vertex exercises that signature without changing the image.
                if (originalIndices == engineIndex.Get())
                {
                    list->ExecuteIndirect(lateDraw.Get(), 1, lateArguments.Get(), 0, nullptr, 0);
                    if (unknownIndirect)
                    {
                        // A signature that can modify VB bindings must retain
                        // the conservative path, even with an empty argument stream.
                        list->ExecuteIndirect(lateWithVertexBinding.Get(), 0, lateArguments.Get(), 0, nullptr, 0);
                    }
                }
            }
        });
    };
    const auto submit = [&](ID3D12CommandQueue* queue, std::initializer_list<ID3D12CommandList*> lists) {
        queue->ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.begin());
        fixture.Wait(queue);
    };
    const auto differentPixels = [](const auto& actual, const auto& reference) {
        UINT different = 0;
        for (size_t off = 0; off < actual.size(); off += 4)
            different += std::memcmp(actual.data() + off, reference.data() + off, 4) != 0;
        return different;
    };
    auto* const renderQueue = fixture.queue.Get();
#if defined(ZZMI_DLL_HOST)
    if (wardrobe)
    {
        host.Ready(fixture, selectedIni);
        auto* const current = gameVertices[0].Get();
        const auto body = [&](ID3D12Resource* ib, ID3D12Resource* reference = nullptr) {
            recordDraw(current, gameVertices[1].Get(), ib, reference);
            recordProducer(current);
            copyDescriptors(0, current);
            submit(renderQueue, {produce.Get(), fixture.list.Get()});
            return fixture.Image();
        };
        const auto panel = [&] { return WardrobePixels(fixture, host.swap); };
        const auto changed = [](const auto& pixels) {
            unsigned count = 0;
            for (size_t i = 0; i < pixels.size(); i += 4)
                count += pixels[i] != 0 || pixels[i + 1] != 0 || pixels[i + 2] != 255;
            return count;
        };
        const auto baseline = body(engineIndex.Get());
        Check(differentPixels(baseline, body(uploadIndex.Get(), expectedVertices[0].Get())) <= 2,
              "Baseline Body B did not use the captured pose and author mesh");
        Check(changed(panel()) == 0, "Wardrobe opened before Alt+Shift");
        wardrobeInput.keys[VK_LMENU] = wardrobeInput.keys[VK_LSHIFT] = true;
        body(engineIndex.Get());
        panel(); // The menu input snapshot can be one source boundary behind.
        body(engineIndex.Get());
        const auto opened = panel();
        Check(changed(opened) > 1000, "Alt+Shift did not paint the author's wardrobe");
        wardrobeInput.keys.fill(false);
        wardrobeInput.x = 0.5f - 0.285f / 2 - 0.04944f + 0.02f + 5 * 0.035f;
        wardrobeInput.y = 0.106f + 0.044f;
        body(engineIndex.Get());
        panel();
        const auto click = [&] {
            wardrobeInput.keys[VK_LBUTTON] = true;
            for (unsigned i = 0; i < 3; ++i)
            {
                body(engineIndex.Get());
                panel();
            }
            wardrobeInput.keys[VK_LBUTTON] = false;
            body(engineIndex.Get());
            panel();
            return body(engineIndex.Get());
        };
        wardrobeInput.focused = false;
        Check(click() == baseline, "Unfocused wardrobe changed the mesh");
        wardrobeInput.focused = true;
        body(engineIndex.Get());
        panel();
        Check(click() == baseline, "First collar mode did not retain the authored geometry");
        const auto withoutCollar = click();
        Check(withoutCollar != baseline, "Second collar selection did not replace the mesh");
        unsigned removed = 0;
        for (size_t i = 0; i < baseline.size(); i += 4)
        {
            const bool same = std::memcmp(baseline.data() + i, withoutCollar.data() + i, 4) == 0;
            Check(same || (i / 4 % fixture.width < 128 && withoutCollar[i + 3] == 0), "Adjacent geometry changed with the collar");
            removed += !same;
        }
        Check(removed != 0 && click() == baseline, "Next wardrobe choice did not restore original author mesh");
        Hr(host.swap.chain->ResizeBuffers(2, 640, 360, DXGI_FORMAT_R8G8B8A8_UNORM, 0));
        body(engineIndex.Get());
        const auto resized = panel();
        Check(resized.size() == 640u * 360u * 4 && changed(resized) > 1000, "Wardrobe did not survive swapchain resize");
        Sleep(430);
        Check(changed(panel()) == 0, "Wardrobe remained visible after actor left");
        Hr(device->GetDeviceRemovedReason());
        std::printf("PASS Phoenix wardrobe DLL: panel pixels=%u, removed collar pixels=%u, restored, focus, resize, actor departure, pid=%lu\n",
                    changed(opened), removed, GetCurrentProcessId());
        return 0;
    }
#endif
    if (replay)
    {
        host.Ready(fixture, selectedIni, remielle != nullptr);
        auto* const current = gameVertices[0].Get();
        std::array<std::vector<unsigned char>, 2> replayImages;
        for (UINT pose : {0u, 1u, 0u})
        {
            host.Boundary(fixture);
            recordDraw(current, gameVertices[1].Get(), engineIndex.Get());
            recordProducer(current);
            copyDescriptors(pose, current);
            submit(renderQueue, {produce.Get(), fixture.list.Get()});
            const auto replacement = fixture.Image();

            // Replay the same closed list across a source boundary without a new producer.
            // This must reset the indirect arguments, including a previously hidden draw.
            host.Boundary(fixture);
            fixture.Submit(renderQueue);
            const auto fallback = fixture.Image();

            recordDraw(current, gameVertices[1].Get(), uploadIndex.Get());
            fixture.Submit(renderQueue);
            Check(fallback == fixture.Image(), "Body replay did not return to original geometry");
            Check(fallback != replacement, "Diagnostic shader did not distinguish original and replacement geometry");

            recordDraw(current, gameVertices[1].Get(), uploadIndex.Get(), expectedVertices[pose].Get());
            fixture.Submit(renderQueue);
            const auto reference = fixture.Image();
            const auto difference = differentPixels(replacement, reference);
            const auto limit = remielle ? 12u : 2u;
            if (difference > limit) std::fprintf(stderr, "%s pose %u differs at %u pixels\n", partName, pose, difference);
            Check(difference <= limit, "Body replay differs from the independent index and pose reference");
            if (remielle)
                for (UINT row = 0; row < fixture.height; ++row)
                {
                    const auto offset = (row * fixture.width + fixture.width / 2) * 4;
                    Check(std::memcmp(replacement.data() + offset, fallback.data() + offset, fixture.width * 2) == 0,
                        "Remielle replacement changed the adjacent original draw");
                }
            if (!replayImages[pose].empty())
                Check(replayImages[pose] == replacement, "Body shader did not restore the same pose");
            replayImages[pose] = replacement;
            if (remielle)
                std::printf("PASS %s %ls pose=%u: %u differing pixels, adjacent draw and original fallback matched\n",
                            partName, remielle->name.data(), pose, difference);
            else
                std::printf("PASS %s Body %c %s pose=%u: %u differing pixels, adjacent draw and original fallback matched\n",
                            partName, char('A' + part), hidden ? "hidden" : "visible", pose, difference);
        }
        Check(replayImages[0] != replayImages[1], "Body fixture palettes did not change the image");
#if defined(ZZMI_DLL_HOST)
        if (wingControls)
        {
            const auto frame = [&] {
                host.Boundary(fixture);
                recordDraw(current, gameVertices[1].Get(), engineIndex.Get());
                recordProducer(current);
                copyDescriptors(0, current);
                submit(renderQueue, {produce.Get(), fixture.list.Get()});
                return fixture.Image();
            };
            const auto pressRight = [&] {
                wardrobeInput.keys[VK_LCONTROL] = wardrobeInput.keys[VK_RIGHT] = true;
                frame(); // Present publishes the input sample for the next source boundary.
                const auto selected = frame();
                Check(frame() == selected, "Holding Ctrl+Right repeated the wing switch");
                wardrobeInput.keys.fill(false);
                frame();
                Check(frame() == selected, "Releasing Ctrl+Right changed the wing switch");
                return selected;
            };
            const auto sameAsReference = [&](const auto& actual) {
                recordDraw(current, gameVertices[1].Get(), uploadIndex.Get(), expectedVertices[0].Get());
                fixture.Submit(renderQueue);
                return differentPixels(actual, fixture.Image()) <= 12;
            };
            expectedBatches.emplace_back(77088, 46140);
            frame();
            const auto both = pressRight();
            Check(both != replayImages[0] && sameAsReference(both), "Ctrl+Right did not add the second authored wing");
            expectedBatches.clear();
            const auto none = pressRight();
            Check(none != both && sameAsReference(none), "Ctrl+Right did not hide both wings");
            expectedBatches.push_back(remielle->replacement);
            Check(pressRight() == replayImages[0], "Ctrl+Right did not restore the first wing");
            const auto panel = [&] {
                const auto pixels = WardrobePixels(fixture, host.swap);
                unsigned painted = 0;
                for (size_t i = 0; i < pixels.size(); i += 4)
                    painted += pixels[i] || pixels[i + 1] || pixels[i + 2] != 255;
                return painted;
            };
            Check(panel() == 0, "Shortcut image opened without Ctrl+/");
            wardrobeInput.keys[VK_LCONTROL] = wardrobeInput.keys[VK_OEM_2] = true;
            frame();
            const auto shortcut = panel();
            Check(shortcut > 1000, "Ctrl+/ did not show the shortcut image");
            wardrobeInput.keys.fill(false);
            frame();
            wardrobeInput.keys[VK_LCONTROL] = wardrobeInput.keys[VK_OEM_2] = true;
            frame();
            Check(panel() == 0, "Ctrl+/ did not close the shortcut image");
            std::printf("PASS Remielle Ctrl+Right: one, two, hidden, and restored; Ctrl+/ painted %u pixels\n", shortcut);
        }
#endif
        Hr(device->GetDeviceRemovedReason());
        return 0;
    }
    if (motion)
    {
        // Graphics descriptors can already exist when the package is applied.
        // Keep the tables live across activation and only update the late CBV.
        materialDescriptors();
        host.Ready(fixture, selectedIni);
        const auto frame = [&](const char* test, ID3D12Resource* current, ID3D12Resource* previous,
                               UINT pose, std::optional<UINT> expectedHistory, bool unknownIndirect = false,
                               ID3D12Resource* unmatchedHistory = nullptr) {
            constant(shaderHeap.Get(), upperColorTable + 4, constantData.Get());
            recordDraw(current, previous, engineIndex.Get(), nullptr, nullptr, unknownIndirect, unmatchedHistory);
            recordProducer(current, true);
            copyDescriptors(pose, current);
            // The game may rewrite volatile descriptors between Close and Execute.
            constant(shaderHeap.Get(), upperColorTable + 4, changedData.Get());
            ID3D12CommandList* producerList = produce.Get();
            renderQueue->ExecuteCommandLists(1, &producerList);
            fixture.Submit(renderQueue);
            fixture.ComputePixel();
            const auto actual = fixture.Image();
            constant(manualHeap.Get(), upperColorTable + 4, changedData.Get());
            recordDraw(current, previous, uploadIndex.Get(), expectedHistory ? expectedVertices[pose].Get() : nullptr,
                expectedHistory ? expectedVertices[*expectedHistory].Get() : nullptr, false, unmatchedHistory);
            fixture.Submit(renderQueue);
            fixture.ComputePixel();
            const auto reference = fixture.Image();
            unsigned upperLeft = 0, lowerLeft = 0, right = 0, sameArguments = 0;
            for (size_t off = 0; off < reference.size(); off += 4)
                if (reference[off + 3])
                {
                    const auto pixel = off / 4;
                    if (pixel % fixture.width >= 128)
                    {
                        ++right;
                        sameArguments += pixel / fixture.width >= 128;
                    }
                    else if (pixel / fixture.width < 128)
                    {
                        Check(reference[off + 1] == 133, "Upper Body A draw lost its late CBV contents");
                        ++upperLeft;
                    }
                    else
                    {
                        Check(reference[off + 1] == 255, "Lower Body A draw must use a separate CBV");
                        ++lowerLeft;
                    }
                }
            const auto different = differentPixels(actual, reference);
            std::printf("Body A %s: %u differing pixels, upper-left=%u lower-left=%u right=%u\n", test, different,
                        upperLeft, lowerLeft, right);
            Check(upperLeft && lowerLeft && right > 100 && sameArguments, "Empty Body A or neighboring original draw");
            if (different > (expectedHistory ? 2u : 0u))
            {
#if !defined(ZZMI_DLL_HOST)
                const auto status = zzmi::Observe();
                std::printf("posed=%llu materialMisses=%llu\n",
                    static_cast<unsigned long long>(status.posedDraws), static_cast<unsigned long long>(status.materialMisses));
#endif
                std::array<unsigned, 4> channels{};
                size_t first = actual.size();
                for (size_t off = 0; off < actual.size(); off += 4)
                    for (size_t channel = 0; channel < channels.size(); ++channel)
                        if (actual[off + channel] != reference[off + channel])
                        {
                            ++channels[channel];
                            first = std::min(first, off);
                        }
                if (first != actual.size())
                    std::printf("diff R/G/B/A=%u/%u/%u/%u, first (%u,%u,%u,%u) expected (%u,%u,%u,%u)\n",
                        channels[0], channels[1], channels[2], channels[3],
                        actual[first], actual[first+1], actual[first+2], actual[first+3],
                        reference[first], reference[first+1], reference[first+2], reference[first+3]);
            }
            Check(different <= (expectedHistory ? 2u : 0u), test);
        };
        const auto step = [&](const char* test, UINT current, UINT pose, std::optional<UINT> expectedHistory,
                              bool unknownIndirect = false, ID3D12Resource* unmatchedHistory = nullptr) {
            host.Boundary(fixture);
            frame(test, gameVertices[current].Get(), gameVertices[1 - current].Get(), pose, expectedHistory,
                unknownIndirect, unmatchedHistory);
        };
        step("no history", 0, 0, {});
        step("pose B with A history and material refresh", 1, 1, 0);
        step("pose A with B history", 0, 0, 1);
        step("same model falls back when one draw lacks history", 1, 1, {}, false, gameVertices[2].Get());
#if !defined(ZZMI_DLL_HOST)
        zzmi::Configure({});
        host.Boundary(fixture);
        host.Ready(fixture, selectedIni);
        step("no history after reapplying the package", 0, 0, {});
        step("reapplied package uses existing graphics descriptors", 1, 1, 0);
#endif
        host.Boundary(fixture);
        step("missing previous source frame", 1, 1, {});
        step("history after a gap", 0, 0, 1);

        host.Boundary(fixture);
        recordProducer(gameVertices[0].Get());
        copyDescriptors(1, gameVertices[0].Get());
        submit(foreign.Get(), {produce.Get()});
        frame("foreign queue rewrote history", gameVertices[1].Get(), gameVertices[0].Get(), 1, {});
        step("history after a foreign write", 0, 0, 1);

        ComPtr<ID3D12Resource> alias;
        Hr(device->CreatePlacedResource(vbHeaps[0].Get(), 0, &vbDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&alias)));
#if !defined(ZZMI_DLL_HOST)
        zzmi::NoteBuffer(alias.Get(), D3D12_HEAP_TYPE_DEFAULT, true);
#endif
        Check(alias->GetGPUVirtualAddress() == gameVertices[0]->GetGPUVirtualAddress(), "History alias changed its address");
        step("overlapping history owner", 1, 1, {});
        alias.Reset();
        step("history after alias release", 0, 0, 1);

        // A placed buffer can keep its GPUVA across object lifetimes.
        const auto retiredAddress = gameVertices[0]->GetGPUVirtualAddress();
        gameVertices[0].Reset();
        Hr(device->CreatePlacedResource(vbHeaps[0].Get(), 0, &vbDesc, D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr, IID_PPV_ARGS(&gameVertices[0])));
#if !defined(ZZMI_DLL_HOST)
        zzmi::NoteBuffer(gameVertices[0].Get(), D3D12_HEAP_TYPE_DEFAULT, true);
#endif
        Check(gameVertices[0]->GetGPUVirtualAddress() == retiredAddress, "Rebuilt history changed its address");
        fixture.Render([&](auto* list) {
            const auto activated = CD3DX12_RESOURCE_BARRIER::Aliasing(nullptr, gameVertices[0].Get());
            list->ResourceBarrier(1, &activated);
            list->CopyBufferRegion(gameVertices[0].Get(), 0, parked.Get(), 0, vbDesc.Width);
            const auto ready = CD3DX12_RESOURCE_BARRIER::Transition(gameVertices[0].Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
            list->ResourceBarrier(1, &ready);
        });
        fixture.Submit(renderQueue);
        step("same-address history recreation", 1, 1, {});
        step("history after recreation", 0, 0, 1);
        step("unknown indirect after draw", 1, 1, 0, true);
        step("unknown indirect invalidated history", 0, 0, {});
        step("history after unknown indirect", 1, 1, 0);
#if defined(ZZMI_DLL_HOST)
        wchar_t replayProfile[2]{};
        if (GetEnvironmentVariableW(L"F6_ZZMI_REPLAY_PROFILE", replayProfile, 2) == 1 && replayProfile[0] == L'1')
        {
            constexpr unsigned sampleFrames = 128;
            for (unsigned index = 0; index < sampleFrames; ++index)
            {
                const auto pose = index % 2;
                auto* current = gameVertices[pose].Get();
                host.Boundary(fixture);
                recordDraw(current, gameVertices[1 - pose].Get(), engineIndex.Get());
                recordProducer(current, true);
                copyDescriptors(pose, current);
                submit(renderQueue, {produce.Get(), fixture.list.Get()});
                fixture.ComputePixel();
            }
            host.Boundary(fixture);
            std::printf("PASS %u timed Body A source frames with adjacent compute preserved\n", sampleFrames);
        }
#endif
        fixture.Wait(renderQueue);
        Hr(device->GetDeviceRemovedReason());
        std::puts("PASS Body A motion and mixed material: pose history, volatile CBV, fallback, adjacent graphics and compute restoration");
        return 0;
    }
    std::array<std::vector<unsigned char>, 2> oracle;
    auto* current = gameVertices[0].Get();
    for (UINT pose = 0; pose < oracle.size(); ++pose)
    {
        recordDraw(current, gameVertices[1].Get(), uploadIndex.Get(), expectedVertices[pose].Get());
        fixture.Submit(renderQueue);
        oracle[pose] = fixture.Image();
    }
    Check(oracle[0] != oracle[1], "Pose fixture must distinguish bone palettes");
    recordDraw(current, gameVertices[1].Get(), engineIndex.Get());
    fixture.Submit(renderQueue);
    const auto fallback = fixture.Image();
    host.Ready(fixture, selectedIni);
    for (UINT pose : {0u, 1u, 0u})
    {
        host.Boundary(fixture);
        recordDraw(current, gameVertices[1].Get(), engineIndex.Get());
        recordProducer(current);
        copyDescriptors(pose, current);
#if !defined(ZZMI_DLL_HOST)
        const auto before = zzmi::Observe().posedDraws;
#endif
        submit(renderQueue, {produce.Get(), fixture.list.Get()});
#if !defined(ZZMI_DLL_HOST)
        Check(zzmi::Observe().posedDraws == before + 1, "Hook did not submit a posed draw");
#endif
        const auto different = differentPixels(fixture.Image(), oracle[pose]);
        Check(different <= 2, "Hook-rendered BaseBody differs from the IA reference");
        std::printf("PASS hook A/B/A: pose=%u, %u differing pixels\n", pose, different);
    }
    recordDraw(current, gameVertices[1].Get(), engineIndex.Get());
    fixture.Submit(foreign.Get());
    const auto latestOriginal = fixture.Image();
    Check(latestOriginal != oracle[0], "Foreign queue selected a replacement");
    host.Boundary(fixture);
    fixture.Submit(renderQueue);
    Check(fixture.Image() == latestOriginal, "New frame reused the prior palette");

    recordProducer(current);
    copyDescriptors(1, current);
    submit(renderQueue, {fixture.list.Get(), produce.Get()});
    Check(fixture.Image() == latestOriginal, "Reverse submission changed original pixels");
    fixture.Submit(renderQueue);
    Check(differentPixels(fixture.Image(), oracle[1]) <= 2, "The same recording did not recover when resubmitted in order");
    fixture.Submit(foreign.Get());
    Check(fixture.Image() != oracle[1], "Foreign replay reused active arguments");
    Check(fallback != oracle[0], "Fallback image did not differ from the replacement");
    Hr(device->GetDeviceRemovedReason());
    std::puts("PASS hook fallback: missing producer, reverse order, foreign queue and replay");
    return 0;
}

#if !defined(ZZMI_DLL_HOST)
int PhoenixWardrobe(const fs::path& ini)
{
    Fixture fixture;
    gimi::LoadRequest request;
    request.root = ini.parent_path();
    request.files.push_back(ini);
    const auto state = fs::absolute("phoenix-wardrobe-state.ini");
    fs::remove(state);
    std::string why;
    const auto load = [&] {
        auto next = zzmi::MeshSession::Load(fixture.device.Get(), request, why, state);
        Check(next && next->Package()->hasPresent, why.c_str());
        if (const auto& fence = next->Package()->uploaded)
        {
            Hr(fence->SetEventOnCompletion(1, nullptr));
            Check(fence->GetCompletedValue() == 1, "Wardrobe textures did not finish uploading");
            zzmi::MaterialUpload::Collect();
        }
        return next;
    };
    auto session = load();
    struct Frame
    {
        unsigned draws = 0;
        bool submit = true;
    } frame;
    gimi::NativePresentValues values;
    auto fact = [&](gimi::NativeValue key, float value) {
        values.values[static_cast<unsigned>(key)] = value;
        values.known |= gimi::NativeValueBit(key);
    };
    fact(gimi::NativeValue::PackageVisible, 1);
    fact(gimi::NativeValue::ResolutionWidth, 1600);
    fact(gimi::NativeValue::ResolutionHeight, 900);
    fact(gimi::NativeValue::Time, 0.517f);
    fact(gimi::NativeValue::CursorX, -1);
    fact(gimi::NativeValue::CursorY, -1);
    auto present = [&](bool paints) {
        frame.draws = 0;
        const auto submit = [](void* opaque, const gimi::BatchView& batch, const gimi::IniParameterImage&) {
            auto& frame = *static_cast<Frame*>(opaque);
            for (unsigned i = 0; i < batch.count; ++i)
                frame.draws += batch.actions[i].op == gimi::ActionOp::BackbufferDraw;
            return frame.submit;
        };
        Check(session->PresentOverlay(values, &frame, submit, why) == frame.submit, why.c_str());
        Check((frame.draws != 0) == paints, "Unexpected wardrobe panel visibility");
        Check(session->Refresh(why), why.c_str());
    };
    auto key = [&](bool alt, bool shift, bool mouse, bool del = false) {
        std::array<bool, 256> down{};
        down[VK_MENU] = alt; down[VK_SHIFT] = shift; down[VK_LBUTTON] = mouse; down['X'] = del;
        session->Input(down, false);
    };
    auto show = [&] {
        present(false);
        key(true, true, false);
        present(true);
        key(false, false, false);
        present(true);
    };
    auto click = [&](float x, float y, bool del = false) {
        fact(gimi::NativeValue::CursorX, x);
        fact(gimi::NativeValue::CursorY, y);
        key(del, false, true, del);
        present(true);
        key(false, false, false);
        present(true);
    };
    using Batch = std::array<unsigned, 3>;
    auto geometry = [&] {
        std::vector<Batch> batches;
        const auto variant = session->Package()->variant.load();
        for (const auto& [hash, parts] : variant->parts)
            for (const auto& part : parts)
            {
                batches.push_back({hash, static_cast<unsigned>(part.match.firstIndex), static_cast<unsigned>(part.draws.size())});
                for (const auto& draw : part.draws)
                    batches.push_back({draw.count, draw.first, static_cast<unsigned>(draw.base)});
            }
        return batches;
    };
    constexpr float x = 0.5f - 0.285f / 2 - 0.04944f;
    constexpr float y = 0.106f;
    constexpr float contentOffset = 0.044f * 1600 / 900;
    constexpr float content = y + contentOffset;
    constexpr float extras = y + (0.03f + 0.01f + 0.03f * 0.66f * 2 - 0.009f) * 1600 / 900;
    show();
    const auto dressed = geometry();
    constexpr float shiftX = 0.08f, shiftY = 0.1f;
    fact(gimi::NativeValue::CursorX, x + 0.12f);
    fact(gimi::NativeValue::CursorY, y + 0.02f);
    key(false, false, true);
    present(true);
    fact(gimi::NativeValue::CursorX, x + 0.12f + shiftX);
    fact(gimi::NativeValue::CursorY, y + 0.02f + shiftY);
    present(true);
    key(false, false, false);
    present(true);
    click(x + shiftX + 0.02f, y + shiftY + contentOffset);
    Check(geometry() != dressed, "Drag did not move the wardrobe hit boxes");
    click(x + shiftX + 0.024f, extras + shiftY);
    Check(geometry() == dressed, "Dress did not use the moved wardrobe hit box");
    // Reopen with the original panel position before checking all controls.
    session = load();
    show();
    for (unsigned i = 0; i < 8; ++i)
    {
        const auto before = geometry();
        click(x + 0.02f + i * 0.035f, content);
        Check(geometry() != before, "Wardrobe selector did not change mesh ranges");
    }
    const auto saved = geometry();
    Check(saved != dressed, "Wardrobe did not change outfit");
    click(x + 0.054f, extras);
    click(x + 0.069f, extras);
    click(x + 0.084f, extras);
    Check(session->Save(true, why), why.c_str());
    click(x + 0.024f, extras);
    Check(geometry() == dressed, "Dress did not restore original author values");
    click(x + 0.039f, extras);
    Check(geometry() != dressed && geometry() != saved, "Undress did not select another variant");
    click(x + 0.009f, extras);
    Check(geometry() != dressed, "Randomize did not select another variant");
    Check(session->Save(true, why), why.c_str());
    session.reset();
    session = load();
    show();
    for (const float offset : {0.054f, 0.069f, 0.084f})
    {
        click(x + 0.024f, extras);
        Check(geometry() == dressed, "Dress failed after reopen");
        click(x + offset, extras);
        Check(geometry() == saved, "Preset failed after reopen");
        click(x + offset, extras, true);
    }
    Check(session->Save(true, why), why.c_str());
    session.reset();
    session = load();
    show();
    for (const float offset : {0.054f, 0.069f, 0.084f})
    {
        click(x + 0.024f, extras);
        click(x + offset, extras);
        Check(geometry() == dressed, "Deleted preset survived reopen");
    }
    const auto beforeRefusal = session->Package()->variant.load();
    fact(gimi::NativeValue::CursorX, x + 0.02f);
    fact(gimi::NativeValue::CursorY, content);
    key(false, false, true);
    frame.submit = false;
    present(true);
    Check(session->Package()->variant.load() == beforeRefusal, "Refused overlay committed an outfit change");
    key(false, false, false);
    frame.submit = true;
    present(true);
    fact(gimi::NativeValue::PackageVisible, 0);
    present(false);
    fact(gimi::NativeValue::PackageVisible, 1);
    present(false);
    fixture.Wait(fixture.queue.Get());
    std::puts("PASS Phoenix wardrobe: drag, eight mesh selectors, randomize, dress, undress, three slots across reopen, rollback, and visibility");
    return 0;
}

int PhoenixCollar(const fs::path& ini)
{
    Fixture fixture;
    gimi::LoadRequest request;
    request.root = ini.parent_path();
    request.files.push_back(ini);
    std::string diagnostic;
    auto session = zzmi::MeshSession::Load(fixture.device.Get(), request, diagnostic);
    Check(bool(session), diagnostic.c_str());
    std::array<bool, 256> keys{};
    session->Input(keys, true);
    const auto check = [&](bool visible) {
        Check(session->Refresh(diagnostic), diagnostic.c_str());
        const auto variant = session->Package()->variant.load();
        bool ambiguous = false;
        const auto* part = variant->Find(0x70fe5af1, 41253, 702, ambiguous);
        Check(!ambiguous && part && part->skip && part->match.originalPasses.size() == 2, "Missing Body B rule");
        const auto& ranges = part->originalRanges;
        Check(visible ? ranges.size() == 1 && ranges[0].first == 0 && ranges[0].count == 702 : ranges.empty(),
              "Body B collar did not emit the expected original range");
    };
    check(true);
    for (const bool visible : {false, true})
    {
        keys[VK_CONTROL] = keys['4'] = true;
        session->Input(keys, false); check(visible);
        session->Input(keys, false); check(visible);
        keys.fill(false);
        session->Input(keys, false); check(visible);
    }
    std::puts("PASS Phoenix Body B native package: Ctrl+4 selects 234 -> 0 -> 234 original triangles");
    return 0;
}


int PhoenixBodyD(const fs::path& path)
{
    const char* shader = "struct V{float4 p:SV_Position;float2 c:COLOR;};"
        "V main(float2 p:POSITION,float2 z:COLOR){V v;v.p=float4(p.x*4,(z.x-1.07)*4.2,0,1);v.c=float2(0,1);return v;}";
    Fixture fixture(true, 192, 160, shader);
    const std::vector<unsigned short> originalIndices(56844 + 16194);
    fixture.ib = fixture.Buffer(D3D12_HEAP_TYPE_UPLOAD, originalIndices.data(), originalIndices.size() * sizeof(unsigned short));
    const auto pos = Asset(path / "PhoenixBodyPosition.buf"), indicesD = Asset(path / "PhoenixBodyD.ib");
    auto vb = fixture.Buffer(D3D12_HEAP_TYPE_UPLOAD, pos.data(), pos.size());
    auto ib = fixture.Buffer(D3D12_HEAP_TYPE_UPLOAD, indicesD.data(), indicesD.size());
    const D3D12_VERTEX_BUFFER_VIEW vertices{vb->GetGPUVirtualAddress(), static_cast<UINT>(pos.size()), 40};
    const D3D12_INDEX_BUFFER_VIEW indicesView{ib->GetGPUVirtualAddress(), static_cast<UINT>(indicesD.size()), DXGI_FORMAT_R32_UINT};
    const auto reference = [&](int choice) {
        fixture.Render([&](auto list) {
            list->IASetIndexBuffer(&indicesView); list->IASetVertexBuffers(0, 1, &vertices);
            if (choice != 2) { list->DrawIndexedInstanced(1380,1,0,0,0); list->DrawIndexedInstanced(14046,1,1788,0,0); }
            if (choice != 1) list->DrawIndexedInstanced(768,1,15834,0,0);
        });
        fixture.Submit(fixture.queue.Get()); return fixture.Image();
    };
    const std::array oracle{reference(0), reference(1), reference(2)};
    Check(oracle[0] != oracle[1] && oracle[0] != oracle[2] && oracle[1] != oracle[2], "Corpus oracle must distinguish all three geometries");
    const auto hash = zzmi::IndexKey(fixture.ib->GetDesc(), D3D12_HEAP_TYPE_UPLOAD, 0, DXGI_FORMAT_R16_UINT);
    char hex[9]; std::snprintf(hex, sizeof(hex), "%08x", hash);
    const auto source = Asset(path / "native-body-d.template");
    std::string recipe(source.begin(), source.end());
    const auto marker = recipe.find("DXIA_KEY"); Check(marker != recipe.npos, "Missing fixture IB identity field");
    recipe.replace(marker, 8, hex);
    std::ofstream(path / "native-body-d.ini", std::ios::binary) << recipe;
    Keyboard keyboard;
    gimi::runtime::Selection selection; selection.enabled = true; selection.ini = gimi::PathUtf8(path / "native-body-d.ini");
    zzmi::Configure(selection); zzmi::NoteBuffer(fixture.ib.Get(), D3D12_HEAP_TYPE_UPLOAD, false);
    PumpPackage(fixture, keyboard.window.handle);
    const auto active = zzmi::Observe(); Check(active.ready, active.message.c_str()); keyboard.Sample(fixture,false);
    for (size_t choice = 0; choice < oracle.size(); ++choice)
    {
        if (choice) { keyboard.Sample(fixture,true); keyboard.Sample(fixture,false); }
        const auto before = zzmi::Observe().recorded;
        fixture.Render([](auto list) { list->DrawIndexedInstanced(16194,1,56844,0,0); });
        fixture.Submit(fixture.queue.Get()); const auto image = fixture.Image();
        Check(zzmi::Observe().recorded == before + 1 && image == oracle[choice], "Phoenix Body D pixels differ from direct source-range oracle");
        size_t green = 0; for (size_t index = 1; index < image.size(); index += 4) if (image[index] == 255) ++green;
        Check(green != 0, "Empty corpus output"); std::printf("BodyD choice=%zu green=%zu reference_equal=true\n", choice, green);
    }
    std::printf("PASS Phoenix Body D draw slice, 3/3 WARP reference images; fixture identity=%s, not a game capture\n", hex); return 0;
}
int PhoenixPoses(const fs::path& path)
{
    constexpr UINT first = 56844, count = 16194, boneCount = 172;
    const char* shader = "cbuffer Pose:register(b2){float4 bones[172];};struct V{float4 p:SV_Position;float2 c:COLOR;};"
        "V main(float3 p:POSITION,float4 w:BLENDWEIGHT,uint4 i:BLENDINDICES){float3 t=bones[i.x].xyz*w.x+bones[i.y].xyz*w.y+bones[i.z].xyz*w.z+bones[i.w].xyz*w.w;"
        "p+=t;V v;v.p=float4(p.x*4,(p.z-1.07)*4.2,0,1);v.c=float2(0,1);return v;}";
    Fixture fixture(true,192,160,shader,false,false,true);
    auto positions = Asset(path / "PhoenixBodyPosition.buf"); const auto blends = Asset(path / "PhoenixBodyBlend.buf");
    const auto meshIndices = Asset(path / "PhoenixBodyD.ib");
    Check(positions.size()%40 == 0 && blends.size() == 32*(positions.size()/40) && meshIndices.size() == 21018*4,"Unexpected Phoenix pose streams");
    const auto read = [](const auto& bytes, size_t offset, auto& value) { std::memcpy(&value,bytes.data()+offset,sizeof(value)); };
    const UINT ranges[][2]{{0,1380},{1788,14046},{15834,768}};
    std::vector<bool> used(positions.size()/40); std::array<bool,boneCount> activeBones{};
    for (const auto& range : ranges) for (UINT index = range[0]; index < range[0]+range[1]; ++index)
    {
        UINT vertex; read(meshIndices,size_t(index)*4,vertex); Check(vertex < used.size(),"Phoenix vertex out of range"); used[vertex] = true;
    }
    using Bone = std::array<float,4>;
    std::array<std::array<Bone,boneCount>,2> poses{};
    for (unsigned index = 0; index < boneCount; ++index) poses[1][index][0] = index >= 156 ? 0.09f : -0.035f;
    const std::array<ComPtr<ID3D12Resource>,2> palettes{fixture.ModernBuffer(poses[0].data(),sizeof(poses[0])),fixture.ModernBuffer(poses[1].data(),sizeof(poses[1]))};
    const auto cpuPose = [&](unsigned pose) {
        auto result = positions;
        for (size_t vertex = 0; vertex < used.size(); ++vertex) if (used[vertex])
        {
            float sum = 0, offset = 0, position; read(positions,vertex*40,position);
            for (unsigned lane = 0; lane < 4; ++lane)
            {
                float weight; UINT bone; read(blends,vertex*32+lane*4,weight); read(blends,vertex*32+16+lane*4,bone);
                Check(std::isfinite(weight) && weight >= 0 && (weight == 0 || bone < boneCount),"Invalid active blend influence");
                if (weight > 0) { activeBones[bone] = true; offset += weight * poses[pose][bone][0]; }
                sum += weight;
            }
            Check(std::abs(sum-1.0f) < 0.00001f,"Non-unit source weights"); position += offset;
            std::memcpy(result.data()+vertex*40,&position,sizeof(position));
        }
        return fixture.ModernBuffer(result.data(),result.size());
    };
    const auto referenceIndex = fixture.ModernBuffer(meshIndices.data(),meshIndices.size());
    const auto referenceBlend = fixture.ModernBuffer(blends.data(),blends.size());
    const auto heap = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
    const auto bufferDesc = CD3DX12_RESOURCE_DESC::Buffer(blends.size());
    ComPtr<ID3D12Resource> copiedBlend;
    Hr(fixture.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&bufferDesc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&copiedBlend)));
    zzmi::NoteBuffer(copiedBlend.Get(),D3D12_HEAP_TYPE_DEFAULT,false);
    const D3D12_INDEX_BUFFER_VIEW meshIB{referenceIndex->GetGPUVirtualAddress(),static_cast<UINT>(meshIndices.size()),DXGI_FORMAT_R32_UINT};
    const D3D12_VERTEX_BUFFER_VIEW blendVB{referenceBlend->GetGPUVirtualAddress(),static_cast<UINT>(blends.size()),32};
    const auto reference = [&](unsigned pose) {
        auto posed = cpuPose(pose);
        const D3D12_VERTEX_BUFFER_VIEW posVB{posed->GetGPUVirtualAddress(),static_cast<UINT>(positions.size()),40};
        fixture.Render([&](auto list) {
            list->SetGraphicsRootConstantBufferView(0,palettes[0]->GetGPUVirtualAddress());
            list->IASetVertexBuffers(0,1,&posVB); list->IASetVertexBuffers(2,1,&blendVB); list->IASetIndexBuffer(&meshIB);
            for (const auto& range : ranges) list->DrawIndexedInstanced(range[1],1,range[0],0,0);
        });
        fixture.Submit(fixture.queue.Get()); return fixture.Image();
    };
    zzmi::Configure({}); const std::array oracle{reference(0),reference(1)};
    Check(std::count(used.begin(),used.end(),true) == 4897 && std::count(activeBones.begin(),activeBones.end(),true) == 37 && oracle[0] != oracle[1],"Pose oracle has wrong coverage or identical outputs");
    const std::vector<unsigned short> originalIndices(first + count);
    fixture.ib = fixture.ModernBuffer(originalIndices.data(),originalIndices.size()*2);
    const auto hash = zzmi::IndexKey(fixture.ib->GetDesc(),D3D12_HEAP_TYPE_UPLOAD,0,DXGI_FORMAT_R16_UINT);
    char hex[9]; std::snprintf(hex,sizeof(hex),"%08x",hash);
    const auto body = Asset(path / "native-body-d.template"); std::string recipe(body.begin(),body.end());
    recipe.replace(recipe.find("DXIA_KEY"),8,hex); recipe.insert(recipe.find("run=CommandListPhoenixBodyD"),"vb2=ResourcePhoenixBodyBlend\n");
    const auto blendSection = Asset(path / "native-blend.template"); recipe.append(blendSection.data(),blendSection.size());
    const auto ini = path / "posed.ini"; std::ofstream(ini,std::ios::binary) << recipe;
    gimi::runtime::Selection selection; selection.enabled = true; selection.ini = gimi::PathUtf8(ini);
    zzmi::Configure(selection); PumpPackage(fixture); Check(zzmi::Observe().ready,zzmi::Observe().message.c_str());
    const unsigned sequence[]{0u,1u,0u};
    for (unsigned frame = 0; frame < std::size(sequence); ++frame)
    {
        const auto pose = sequence[frame]; const UINT64 copyBytes = frame == 0 ? blends.size() : frame == 1 ? 32 : 0;
        Check(zzmi::RequestCapture(count),"Cannot arm pose capture"); zzmi::Present(fixture.device.Get(),fixture.queue.Get());
        const auto before = zzmi::Observe().recorded;
        fixture.Render([&](auto list) {
            list->SetGraphicsRootConstantBufferView(0,palettes[pose]->GetGPUVirtualAddress());
            if (copyBytes)
            {
                if (frame) { const auto toCopy = CD3DX12_RESOURCE_BARRIER::Transition(copiedBlend.Get(),D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,D3D12_RESOURCE_STATE_COPY_DEST); list->ResourceBarrier(1,&toCopy); }
                list->CopyBufferRegion(copiedBlend.Get(),0,referenceBlend.Get(),0,copyBytes);
                const auto toRead = CD3DX12_RESOURCE_BARRIER::Transition(copiedBlend.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
                list->ResourceBarrier(1,&toRead);
            }
            const D3D12_VERTEX_BUFFER_VIEW sourceBlend{copiedBlend->GetGPUVirtualAddress(),blendVB.SizeInBytes,32};
            list->IASetVertexBuffers(2,1,&sourceBlend); list->DrawIndexedInstanced(count,1,first,0,0);
        }); fixture.Submit(fixture.queue.Get()); zzmi::Present(fixture.device.Get(),fixture.queue.Get());
        const auto image = fixture.Image(); const auto report = zzmi::ObserveCapture();
        const auto& row = report.entries[0];
        Check(report.size == 1 && row.vertices && row.vertices->size == 1 && !row.unlistedVertexCalls && row.vertices->samples[0].calls == 1,"Missing pose variant");
        const auto& vertices = row.vertices->samples[0].draw;
        const auto& contract = vertices.pipeline; const auto& observed = vertices.streams[2];
        Check(before+1 == zzmi::Observe().recorded && contract && contract->origin == zzmi::PipelineOrigin::Stream &&
            contract->signature != zzmi::SignatureSource::Unknown && contract->bindings == zzmi::BindingSource::Reflection && contract->elements.size() == 3 && contract->elements[1].name == "BLENDWEIGHT" &&
            contract->elements[1].slot == 2 && contract->elements[1].readMask && contract->elements[2].format == DXGI_FORMAT_R32G32B32A32_UINT &&
            contract->elements[2].readMask && contract->resources.size() == 1 && contract->resources[0].first == 2 && contract->resources[0].bufferBytes == boneCount*16 &&
            observed.resource && observed.bytes == blends.size() && observed.heap == D3D12_HEAP_TYPE_DEFAULT &&
            observed.fullCopy == (frame == 0) && (frame || (observed.copySource && observed.copySource != observed.resource && observed.copyBytes == copyBytes)) &&
            observed.transition == (copyBytes != 0) && (!copyBytes || (observed.before == D3D12_RESOURCE_STATE_COPY_DEST && observed.after == D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER)),
            "Wrong current VS/input/pose binding, full/partial copy or inherited recording");
        size_t differences = 0, green = 0;
        for (size_t offset = 1; offset < image.size(); offset+=4) { differences += image[offset] != oracle[pose][offset]; green += image[offset] == 255; }
        std::printf("posed=%u drawn=%zu referenceDifferences=%zu usedVertices=4897 activeBones=37 vs=%08X\n",pose,green,differences,contract->shaderHash);
        Check(green > 1000 && differences <= 4,"Phoenix replacement did not follow the current vs-b2 pose");
    }
    std::puts("PASS Phoenix Body D A/B/A poses: original blend weights and replacement vertex streams, current host palette, CPU reference; not game skinning"); return 0;
}
const D3D12_INPUT_ELEMENT_DESC probeLayout[]{
    {"position",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
    {"BLENDINDICES",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
    {"TEXCOORD",4,DXGI_FORMAT_R32G32B32_FLOAT,3,0,D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};

void CheckStrippedVertex(D3D12_SHADER_BYTECODE shader, bool dxil)
{
    zzmi::VertexPipeline pipeline{};
    Check(zzmi::ReadVertexContract(shader,{probeLayout,3},zzmi::PipelineOrigin::Graphics,pipeline),"Stripped VS was not recorded");
    Check(pipeline.signature == (dxil ? zzmi::SignatureSource::ISG1 : zzmi::SignatureSource::ISGN) &&
        pipeline.elements[0].readMask == 7 && pipeline.elements[0].declaredMask == 7 && pipeline.elements[1].declaredMask == 0 &&
        pipeline.elements[1].readMask == 0 && pipeline.elements[2].readMask == 1,"Stripped VS position, absent blend or previous-position signature incorrect");
    if (dxil)
        Check(pipeline.bindings == zzmi::BindingSource::PSV0 && pipeline.resources.size() == 1 && pipeline.resources[0].registerClass == 'b' &&
            pipeline.resources[0].space == 1 && pipeline.resources[0].first == 3 && pipeline.resources[0].count == 1 && !pipeline.resources[0].bufferBytes,
            "Stripped DXIL register range not recovered independently of name and size");
    else Check(pipeline.bindings == zzmi::BindingSource::Unknown && pipeline.resources.empty(),"Stripped DXBC incorrectly claimed known resources");
    auto parts = zzmi::shader::Inspect({static_cast<const std::uint8_t*>(shader.pShaderBytecode),shader.BytecodeLength});
    Check(!parts.resourceDefinitions && !parts.signature.empty(),"Not a stripped signature fixture");
    parts.signature = parts.signature.first(9);
    Check(!zzmi::shader::Inputs(parts,[](const char*,UINT,UINT,UINT){}),"Truncated input signature accepted");
    if (dxil)
    {
        parts.validation = parts.validation.first(7);
        Check(!zzmi::shader::RegisterRanges(parts,[](char,UINT,UINT,UINT){}),"Truncated binding table accepted");
    }
    std::printf("PASS stripped %s: POSITION xyz, absent BLENDINDICES, TEXCOORD4 x; %s\n",dxil ? "DXIL/ISG1" : "DXBC/ISGN",dxil ? "PSV0 b3 space1, CB size unknown" : "bindings unknown");
}

void CheckVertexVariants()
{
    zzmi::CaptureWindow window;
    const auto pipeline = std::make_shared<zzmi::VertexPipeline>();
    const auto other = std::make_shared<zzmi::VertexPipeline>();
    zzmi::DrawIdentity identity; identity.count = 16194; identity.known = 15;
    auto device = reinterpret_cast<ID3D12Device*>(1);
    Check(window.Request(identity.count),"Request variants");
    const auto token = window.Boundary(device,nullptr); window.Begin(token,device);
    zzmi::VertexDraw vertices; vertices.pipeline = pipeline;
    const auto record = [&] { window.Observe(token,identity,{},0,vertices); };
    record(); vertices.pipeline = other; record(); vertices.pipeline = pipeline; record();
    for (UINT resource = 1; resource <= 7; ++resource) { vertices.streams[0].resource = resource; record(); }
    vertices.streams[0].resource = 1; record();
    identity.known = 31; record(); record();
    Check(!window.Report().entries[0].vertices,"Mutable variants published before boundary");
    window.Boundary(device,nullptr); const auto snapshot = window.Report(); window.Cancel();
    const auto& first = snapshot.entries[0]; const auto& second = snapshot.entries[1];
    Check(snapshot.size == 2 && first.calls == 11 && first.unlistedVertexCalls == 1 && second.calls == 2 && !second.unlistedVertexCalls &&
        first.vertices && second.vertices && first.vertices->size == 8 && second.vertices->size == 1 &&
        first.vertices->samples[0].draw.pipeline == pipeline && first.vertices->samples[0].calls == 2 &&
        first.vertices->samples[1].draw.pipeline == other && first.vertices->samples[1].calls == 1 &&
        first.vertices->samples[2].draw.streams[0].resource == 1 && first.vertices->samples[2].calls == 2 && second.vertices->samples[0].calls == 2,
        "Mixed PSOs, view changes or overflow changed draw groups or lost counts");
    std::puts("PASS mixed capture: PSO A/B/A, same PSO with different VBs, bounded overflow, independent second hide group and immutable result");
}

void OriginalTriangleSwitches(const fs::path& adapter, const fs::path& path)
{
    constexpr UINT first = 56844, count = 16194, bytes = (first + count) * 2;
    Fixture fixture(true, 32, 8);
    const std::array<std::array<UINT, 3>, 5> groups{{{0, 6042, 1}, {6042, 588, 2}, {6630, 1380, 0}, {8010, 180, 2}, {8190, 8004, 1}}};
    std::vector<unsigned short> indexData(first + count);
    for (const auto& [offset, length, part] : groups)
        for (UINT index = 0; index < length; ++index) indexData[first + offset + index] = static_cast<unsigned short>(3 * part + index % 3);
    D3D12_HEAP_DESC heapDesc{}; heapDesc.Properties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
    heapDesc.SizeInBytes = 4 * D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT; heapDesc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    ComPtr<ID3D12Heap> heap; Hr(fixture.device->CreateHeap(&heapDesc, IID_PPV_ARGS(&heap)));
    auto placed = fixture.ModernBuffer(indexData.data(), bytes, heap.Get());
    std::ostringstream hash, pair;
    hash << std::hex << std::setw(8) << std::setfill('0') << zzmi::IndexKey(placed->GetDesc(), D3D12_HEAP_TYPE_UPLOAD, 0, DXGI_FORMAT_R16_UINT);
    pair << std::hex << std::setfill('0') << std::setw(8) << fixture.vsHash << ':' << std::setw(8) << fixture.psHash;
    std::ifstream input(adapter);
    std::string text{std::istreambuf_iterator<char>(input), {}};
    const auto replace = [](std::string& body, const char* field, const std::string& value) {
        const auto begin = body.find(field); Check(begin != body.npos, "Missing adapter field");
        body.replace(begin, body.find('\n', begin) - begin, std::string(field) + value);
    };
    replace(text, "hash = ", hash.str()); replace(text, "f6_original_passes = ", pair.str());
    const auto ini = path / "ranges.ini";
    const auto write = [&](const std::string& contents) { std::ofstream(ini) << contents; };
    write(text);
    gimi::runtime::Selection selection; selection.enabled = true; selection.ini = gimi::PathUtf8(ini);
    Keyboard keyboard;
    const auto present = [&] { zzmi::Present(fixture.device.Get(), fixture.queue.Get(), keyboard.window.handle); };
    const auto load = [&] { zzmi::Configure(selection); PumpPackage(fixture, keyboard.window.handle); };
    const auto pose = [&](float shift) {
        std::array<Vertex, 9> vertices{};
        for (UINT group = 0; group < 3; ++group)
        {
            const auto left = -0.98f + group * 0.65f + shift;
            vertices[group * 3] = {left, -0.85f, 1, 0};
            vertices[group * 3 + 1] = {left, 0.85f, 1, 0};
            vertices[group * 3 + 2] = {left + 0.46f, -0.85f, 1, 0};
        }
        return fixture.ModernBuffer(vertices.data(), sizeof(vertices));
    };
    auto vertices = pose(0);
    const auto frame = [&](std::optional<unsigned> reference = {}, bool strip = false, const std::function<void()>& afterBind = {}) {
        fixture.Render([&](auto* list) {
            const D3D12_VERTEX_BUFFER_VIEW vb{vertices->GetGPUVirtualAddress(), 9 * sizeof(Vertex), sizeof(Vertex)};
            const D3D12_INDEX_BUFFER_VIEW ib{placed->GetGPUVirtualAddress(), bytes, DXGI_FORMAT_R16_UINT};
            list->IASetVertexBuffers(0, 1, &vb); list->IASetIndexBuffer(&ib);
            if (strip) list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            if (afterBind) afterBind();
            if (reference)
            {
                for (const auto& [offset, length, part] : groups) if (*reference & (1u << part))
                    list->DrawIndexedInstanced(length, 1, first + offset, 0, 0);
            }
            else list->DrawIndexedInstanced(count, 1, first, 0, 0);
        });
        fixture.Submit(fixture.queue.Get()); return fixture.Image();
    };
    for (const char* bad : {"drawindexed = 3, 1, 0", "drawindexed = 3, 16194, 0", "drawindexed = 3, 0, 0", "drawindexed = auto", "drawindexed = 3, 0, 1"})
    {
        write(text + '\n' + bad + '\n'); load(); Check(!zzmi::Observe().ready, "Invalid original range admitted");
    }
    write(text); load(); Check(zzmi::Observe().ready, zzmi::Observe().message.c_str());
    const auto capture = [&] {
        Check(zzmi::RequestCapture(count), "Cannot capture original ranges"); present(); frame(); present();
        const auto report = zzmi::ObserveCapture();
        Check(report.size == 1 && report.entries[0].canHide && zzmi::HasOriginalRanges(report.entries[0].draw), "Cannot bind original ranges");
        Check(zzmi::SetOriginalRanges(report.sequence, 0, true), "Cannot select original ranges"); return report.sequence;
    };
    const auto press = [&](unsigned key) {
        keyboard.Sample(fixture, false); keyboard.Sample(fixture, true, true, nullptr, true, key, true); keyboard.Sample(fixture, false);
    };
    press('2'); const auto full = frame(7); Check(frame() == full, "Placed ranges activated without owner selection");
    auto sequence = capture();
    unsigned visible = 5;
    std::array<std::vector<unsigned char>, 8> images;
    for (unsigned step = 0; step < 8; ++step)
    {
        const unsigned mask = 5 ^ (step ^ (step >> 1));
        if (const auto change = visible ^ mask) press('1' + (change == 1 ? 0 : change == 2 ? 1 : 2));
        visible = mask;
        images[mask] = frame(mask);
        Check(frame() == images[mask], "Original triangle choice disagrees with GPU reference");
    }
    for (unsigned left = 0; left < images.size(); ++left)
        for (unsigned right = 0; right < left; ++right) Check(images[left] != images[right], "Fixture masks must have distinct pixels");
    vertices = pose(0.12f);
    const auto animated = frame(visible); Check(animated != images[visible] && frame() == animated, "Original ranges lost current game pose");
    const auto beforeStrip = zzmi::ObserveCapture().rangeCalls;
    auto strip = frame({}, true); Check(zzmi::ObserveCapture().rangeCalls == beforeStrip, "Triangle strip admitted");
    ComPtr<ID3D12Resource> alias;
    auto unedited = frame(7);
    Check(frame({}, false, [&] { alias = fixture.ModernBuffer(nullptr, 64, heap.Get(), D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT); }) == unedited,
          "Overlap acquired after IASetIndexBuffer was not rejected"); alias.Reset();
    Check(zzmi::SetOriginalRanges(sequence, 0, false) && frame({}, true) == strip && frame() == unedited, "Disarming did not restore original");
    Check(zzmi::SetOriginalRanges(sequence, 0, true), "Cannot reselect original IB");
    placed.Reset(); placed = fixture.ModernBuffer(indexData.data(), bytes, heap.Get());
    Check(frame() == unedited, "Original ranges followed reused GPU address");
    auto wrong = text; replace(wrong, "f6_original_passes = ", "00000000:00000000"); write(wrong); load(); press('2'); capture();
    Check(frame() == unedited && !zzmi::ObserveCapture().rangeCalls, "Wrong graphics pass admitted");
    zzmi::Configure({}); fs::remove(ini);
    std::puts("PASS original ranges: 8 distinct masks, changing game pose, exact PSO, owner selection, alias, same VA, strip and invalid ranges");
}

void FilteredBufferCapture(Fixture& fixture)
{
    constexpr UINT first = 56844, count = 16194, bytes = (first + count) * sizeof(unsigned short);
    constexpr UINT64 offset = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    Check(zzmi::BufferRanges::IndexViewIssue({}) == zzmi::ViewIssue::NoBinding &&
        zzmi::BufferRanges::IndexViewIssue({offset, 0, DXGI_FORMAT_UNKNOWN}) == zzmi::ViewIssue::NoBinding &&
        zzmi::BufferRanges::IndexViewIssue({offset, bytes, DXGI_FORMAT_UNKNOWN}) == zzmi::ViewIssue::InvalidFormat &&
        zzmi::BufferRanges::IndexViewIssue({offset, bytes, DXGI_FORMAT_R16_UINT}) == zzmi::ViewIssue::None &&
        zzmi::BufferRanges::IndexViewIssue({offset, bytes, DXGI_FORMAT_R32_UINT}) == zzmi::ViewIssue::None,
        "Invalid view fast path changed capture classification");
    zzmi::Configure({});
    auto committed = fixture.ModernBuffer(nullptr, bytes);
    const std::vector<unsigned short> contents(first + count);
    auto unobserved = fixture.Buffer(D3D12_HEAP_TYPE_UPLOAD,contents.data(),bytes);
    D3D12_HEAP_DESC desc{}; desc.Properties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
    desc.SizeInBytes = offset * 4; desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    ComPtr<ID3D12Heap> heap; Hr(fixture.device->CreateHeap(&desc,IID_PPV_ARGS(&heap)));
    auto placed = fixture.ModernBuffer(nullptr,bytes,heap.Get());
    auto alias = fixture.ModernBuffer(nullptr,bytes,heap.Get(),offset);
    gimi::runtime::Selection selection; selection.enabled = true; zzmi::Configure(selection);
    const auto sample = [&](ID3D12Resource* buffer, unsigned calls) {
        Check(zzmi::RequestCapture(count),"Cannot arm filtered capture"); zzmi::Present(fixture.device.Get(),fixture.queue.Get());
        fixture.Render([&](ID3D12GraphicsCommandList* list) {
            const D3D12_INDEX_BUFFER_VIEW view{buffer->GetGPUVirtualAddress(), bytes, DXGI_FORMAT_R16_UINT};
            list->IASetIndexBuffer(&view); list->DrawIndexedInstanced(3,1,0,0,0);
            for (unsigned call = 0; call < calls; ++call) list->DrawIndexedInstanced(count,1,first,0,0);
        });
        zzmi::Present(fixture.device.Get(),fixture.queue.Get());
        const auto report = zzmi::ObserveCapture();
        Check(report.phase == zzmi::CapturePhase::Complete && report.filterCount == count && !report.overflowCalls,"Bad source interval");
        return report;
    };
    auto report = sample(unobserved.Get(),7);
    Check(!report.size && report.unknownViews == 7 && report.missingSize == 1 && report.missing[0].calls == 7 &&
        report.missing[0].draw.issue == zzmi::ViewIssue::Untracked && report.missing[0].draw.first == first &&
        report.missing[0].draw.count == count && report.missing[0].draw.viewBytes == bytes && report.missing[0].draw.strides[0] == sizeof(Vertex),
        "Unresolved matching calls did not retain the actual IA and draw parameters");
    report = sample(committed.Get(),2);
    Check(report.size == 1 && !report.unknownViews && !report.entries[0].draw.placed && report.entries[0].calls == 2 &&
        report.entries[0].draw.hash == zzmi::IndexKey(committed->GetDesc(),D3D12_HEAP_TYPE_UPLOAD,0,DXGI_FORMAT_R16_UINT),
        "Early Device8 committed buffer not resolved after enabling MI");
    report = sample(placed.Get(),2);
    Check(!report.size && report.unknownViews == 2 && report.missing[0].draw.issue == zzmi::ViewIssue::Aliased,"Partially overlapping placed resource got an identity");
    alias.Reset(); report = sample(placed.Get(),7);
    Check(report.size == 1 && !report.unknownViews && report.entries[0].draw.placed && report.entries[0].calls == 7,
        "Live placed buffer remained hidden by expired alias");
    std::printf("PASS count=16194 first=56844: 7 unknown calls retain IA, 2 early committed calls resolved, overlapping placed refused, 7 placed calls identified after alias release\n");
}
void CheckRecordingCopyTransitions(Fixture& fixture)
{
    constexpr auto bytes = static_cast<UINT>(sizeof(original));
    auto source = fixture.ModernBuffer(original, bytes);
    auto destination = fixture.Buffer(D3D12_HEAP_TYPE_DEFAULT, nullptr, bytes);
    zzmi::NoteBuffer(source.Get(), D3D12_HEAP_TYPE_UPLOAD, false);
    zzmi::NoteBuffer(destination.Get(), D3D12_HEAP_TYPE_DEFAULT, false);
    zzmi::NoteBuffer(fixture.ib.Get(), D3D12_HEAP_TYPE_UPLOAD, false);
    for (const bool copy : {true, false})
    {
        Check(zzmi::RequestCapture(3), "Cannot arm recording history capture");
        zzmi::Present(fixture.device.Get(), fixture.queue.Get());
        fixture.Render([&](auto* list) {
            if (copy)
            {
                list->CopyBufferRegion(destination.Get(), 0, source.Get(), 0, bytes);
                const auto uav = CD3DX12_RESOURCE_BARRIER::UAV(nullptr);
                const auto begin = CD3DX12_RESOURCE_BARRIER::Transition(destination.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                    D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY);
                const D3D12_RESOURCE_BARRIER end[] {uav, CD3DX12_RESOURCE_BARRIER::Transition(destination.Get(),
                    D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                    D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_BARRIER_FLAG_END_ONLY)};
                list->ResourceBarrier(1, &uav);
                list->ResourceBarrier(1, &begin);
                list->ResourceBarrier(static_cast<UINT>(std::size(end)), end);
            }
            const D3D12_VERTEX_BUFFER_VIEW view{destination->GetGPUVirtualAddress(), bytes, sizeof(Vertex)};
            list->IASetVertexBuffers(0, 1, &view);
            list->DrawIndexedInstanced(3, 1, 0, 0, 0);
        });
        fixture.Submit(fixture.queue.Get());
        fixture.Pixels(false);
        zzmi::Present(fixture.device.Get(), fixture.queue.Get());
        const auto report = zzmi::ObserveCapture();
        const auto& row = report.entries[0];
        Check(report.size == 1 && row.vertices && row.vertices->size == 1, "Missing recording history sample");
        const auto& stream = row.vertices->samples[0].draw.streams[0];
        Check(stream.resource && stream.fullCopy == copy && stream.transition == copy, "Copy or split barrier history was lost or carried over Reset");
        if (copy)
            Check(stream.copySource && stream.copySource != stream.resource && stream.copyBytes == bytes &&
                stream.before == D3D12_RESOURCE_STATE_COPY_DEST && stream.after == D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                "Mixed barrier batch did not record the completed transition and copied range");
    }
    std::puts("PASS recording history: full copy, ignored UAV barriers, split transition end, and clean Reset");
}
void PreviewPlacedDraw(Fixture& fixture)
{
    constexpr UINT first = 56844, count = 16194, bytes = (first + count) * sizeof(unsigned short);
    std::vector<unsigned short> data(first + count);
    for (size_t index = 0; index < data.size(); ++index) data[index] = static_cast<unsigned short>(index % 3);
    D3D12_HEAP_DESC heapDesc{}; heapDesc.Properties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
    heapDesc.SizeInBytes = 4 * D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT; heapDesc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    ComPtr<ID3D12Heap> heap; Hr(fixture.device->CreateHeap(&heapDesc,IID_PPV_ARGS(&heap)));
    auto placed = fixture.ModernBuffer(data.data(),bytes,heap.Get());
    struct Padded { Vertex vertex; float padding[6]; };
    const Padded vertices[]{{original[0],{}},{original[1],{}},{original[2],{}}};
    auto vertex = fixture.ModernBuffer(vertices,sizeof(vertices));
    gimi::runtime::Selection selection; selection.enabled = true; zzmi::Configure(selection);
    const auto present = [&] { zzmi::Present(fixture.device.Get(),fixture.queue.Get()); };
    const auto frame = [&](bool expectHidden, unsigned calls = 1, UINT extraStride = 32, const std::function<void()>& afterBind = {}, bool observeSlot4 = false) {
        fixture.Render([&](ID3D12GraphicsCommandList* list) {
            const D3D12_INDEX_BUFFER_VIEW indexView{placed->GetGPUVirtualAddress(),bytes,DXGI_FORMAT_R16_UINT};
            const auto location = vertex->GetGPUVirtualAddress();
            const D3D12_VERTEX_BUFFER_VIEW views[]{{location,sizeof(vertices),40},{location,sizeof(vertices),24},
                {location,sizeof(vertices),extraStride},{location,sizeof(vertices),40}};
            list->IASetIndexBuffer(&indexView); list->IASetVertexBuffers(0,4,views);
            if (observeSlot4)
            {
                const D3D12_VERTEX_BUFFER_VIEW unbound{};
                list->IASetVertexBuffers(4,1,&unbound);
            }
            if (afterBind) afterBind();
            D3D12_RECT left{0,0,2,1}; list->RSSetScissorRects(1,&left);
            for (unsigned call = 0; call < calls; ++call) list->DrawIndexedInstanced(count,1,first,0,0);
            D3D12_RECT right{2,0,4,1}; list->RSSetScissorRects(1,&right); list->DrawIndexedInstanced(3,1,0,0,0);
        });
        fixture.Submit(fixture.queue.Get()); fixture.Pixels(false,expectHidden);
    };
    for (const bool slot4First : {false,true})
    {
        Check(zzmi::RequestCapture(count),"Cannot arm two-group capture"); present();
        for (bool slot4 : {slot4First,!slot4First}) frame(false,slot4 ? 2u : 1u,32,{},slot4);
        present(); const auto captured = zzmi::ObserveCapture();
        const unsigned plainRow = slot4First ? 1u : 0u, slot4Row = 1u - plainRow;
        const auto& plain = captured.entries[plainRow]; const auto& extra = captured.entries[slot4Row];
        auto withoutSlot4 = extra.draw; withoutSlot4.known &= ~(1u << 4);
        Check(captured.phase == zzmi::CapturePhase::Complete && captured.size == 2 && !captured.unknownViews && !captured.overflowCalls &&
            plain.canHide && extra.canHide && plain.calls == 1 && extra.calls == 2 && plain.draw.known == 0x0f && extra.draw.known == 0x1f &&
            plain.draw.placed && plain.draw == withoutSlot4,"Same IB and strides must yield two rows for the observed slot masks");
        for (const auto selected : {plainRow,slot4Row})
        {
            Check(zzmi::SetDrawHidden(captured.sequence,selected,true),"Could not select one of two equal-range rows");
            frame(selected == plainRow); frame(selected == slot4Row,2,32,{},true);
            Check(zzmi::ObserveCapture().hiddenCalls == (selected == plainRow ? 1u : 2u),"Preview affected the other equal-range group");
        }
        Check(zzmi::SetDrawHidden(captured.sequence,slot4Row,false),"Could not clear two-group preview");
        frame(false); frame(false,2,32,{},true);
    }
    std::puts("PASS equal-range placed draws: 0F and 1F observed slots hide independently in both capture orders; both restore");
    Check(zzmi::RequestCapture(count),"Cannot arm placed draw preview capture"); present(); frame(false,7); present();
    const auto report = zzmi::ObserveCapture();
    Check(report.phase == zzmi::CapturePhase::Complete && report.size == 1 && report.entries[0].calls == 7 &&
        report.entries[0].canHide && report.entries[0].draw.known == 15 && report.entries[0].draw.placed &&
        report.entries[0].draw.viewBytes == bytes && !report.hiddenRow,"Wrong placed draw row for preview");
    Check(!zzmi::SetDrawHidden(report.sequence + 1,0,true) && !zzmi::SetDrawHidden(report.sequence,1,true) &&
        zzmi::SetDrawHidden(report.sequence,0,true),"Preview accepted stale selection or rejected captured row");
    const auto replacements = zzmi::Observe().recorded;
    frame(true,7); frame(false,1,28);
    ComPtr<ID3D12Resource> alias;
    frame(false,1,32,[&] { alias = fixture.ModernBuffer(nullptr,64,heap.Get(),D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT); });
    alias.Reset(); frame(true);
    Check(zzmi::ObserveCapture().hiddenCalls == 8 && zzmi::Observe().recorded == replacements,"Preview counts mixed skips, misses or MOD replacements");
    Check(zzmi::SetDrawHidden(report.sequence,0,false),"Could not restore selected draw");
    fixture.Submit(fixture.queue.Get()); fixture.Pixels(false,true);
    frame(false);
    Check(zzmi::SetDrawHidden(report.sequence,0,true),"Cannot re-arm preview");
    const auto address = placed->GetGPUVirtualAddress();
    placed.Reset(); placed = fixture.ModernBuffer(data.data(),bytes,heap.Get());
    Check(placed->GetGPUVirtualAddress() == address,"Fixture did not reuse the same heap address"); frame(false);
    Check(!zzmi::ObserveCapture().entries[0].canHide && !zzmi::SetDrawHidden(report.sequence,0,true),"Preview migrated to recreated same-address resource");
    Check(zzmi::RequestCapture(count),"Cannot recapture"); present(); frame(false);
    placed.Reset(); placed = fixture.ModernBuffer(data.data(),bytes,heap.Get()); frame(false); present();
    const auto mixed = zzmi::ObserveCapture();
    Check(!mixed.hiddenRow && mixed.size == 1 && mixed.entries[0].calls == 2 && !mixed.entries[0].canHide &&
        !zzmi::SetDrawHidden(mixed.sequence,0,true),"Mixed sequential owners in one row were selectable");
    Check(zzmi::RequestCapture(count),"Cannot capture replacement owner"); present(); frame(false); present();
    const auto current = zzmi::ObserveCapture(); Check(zzmi::SetDrawHidden(current.sequence,0,true),"Fresh uniquely owned row refused");
    frame(true); zzmi::Configure({}); frame(false);
    Check(!zzmi::SetDrawHidden(current.sequence,0,true),"Disabled MI retained preview");
    std::puts("PASS placed preview: 7 exact recordings hidden, adjacent draw and changed VB stride visible; late alias refused, restore and recorded replay, same-address reuse and mixed owners refused");
}
#else
constexpr UINT gameVertexCount = 19333, packageMaxVertex = 42655;

void WriteBorrowedStreamPackage(const fs::path& path)
{
    const UINT indexData[]{0,1,2,packageMaxVertex-2,packageMaxVertex-1,packageMaxVertex};
    std::vector<Vertex> verts(packageMaxVertex+1);
    std::copy(std::begin(mod),std::end(mod),verts.begin()); std::copy(std::begin(mod),std::end(mod),verts.end()-3);
    std::ofstream(path / "part.ib",std::ios::binary).write(reinterpret_cast<const char*>(indexData),sizeof(indexData));
    std::ofstream(path / "part.buf",std::ios::binary).write(reinterpret_cast<const char*>(verts.data()),verts.size()*sizeof(Vertex));
    std::ofstream(path / "part.ini") << "[ResourceIndices]\ntype=Buffer\nformat=R32_UINT\nfilename=part.ib\n[ResourceVertices]\ntype=Buffer\nstride=16\nfilename=part.buf\n"
        "[TextureOverridePart]\nhash=0b3d486d\nmatch_first_index=0\nmatch_index_count=3\nhandling=skip\nib=ResourceIndices\nvb0=ResourceVertices\ndrawindexed=3,0,0\ndrawindexed=3,3,0\n";
}

struct PreviousPositionWriter
{
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    explicit PreviousPositionWriter(ID3D12Device* device)
    {
        D3D12_ROOT_PARAMETER output{}; output.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        D3D12_ROOT_SIGNATURE_DESC layout{1,&output,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> binary; Hr(D3D12SerializeRootSignature(&layout,D3D_ROOT_SIGNATURE_VERSION_1,&binary,nullptr));
        Hr(device->CreateRootSignature(0,binary->GetBufferPointer(),binary->GetBufferSize(),IID_PPV_ARGS(&root)));
        auto kernel = Compile("RWByteAddressBuffer previous:register(u0); [numthreads(1,1,1)]void main(){previous.Store(0,0u);}","cs_5_0");
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{}; desc.pRootSignature = root.Get(); desc.CS = {kernel->GetBufferPointer(),kernel->GetBufferSize()};
        Hr(device->CreateComputePipelineState(&desc,IID_PPV_ARGS(&pipeline)));
    }
};

bool BorrowedStreamFrame(Fixture& fixture, const PreviousPositionWriter& writer, UINT bytes, UINT stride)
{
    std::vector<std::uint8_t> initial(bytes + 64); const float sentinel = 4.0f; memcpy(initial.data(),&sentinel,sizeof(sentinel));
    auto upload = fixture.Buffer(D3D12_HEAP_TYPE_UPLOAD,initial.data(),initial.size());
    const CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_DEFAULT);
    const auto desc = CD3DX12_RESOURCE_DESC::Buffer(initial.size(),D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ComPtr<ID3D12Resource> originalStream;
    Hr(fixture.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&originalStream)));
    Hr(originalStream->SetName(L"Borrowed TEXCOORD4"));
    fixture.Render([&](auto list) {
        list->CopyBufferRegion(originalStream.Get(),0,upload.Get(),0,initial.size());
        D3D12_RESOURCE_BARRIER barrier = CD3DX12_RESOURCE_BARRIER::Transition(originalStream.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->ResourceBarrier(1,&barrier); list->SetPipelineState(writer.pipeline.Get()); list->SetComputeRootSignature(writer.root.Get());
        list->SetComputeRootUnorderedAccessView(0,originalStream->GetGPUVirtualAddress()); list->Dispatch(1,1,1);
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
        list->ResourceBarrier(1,&barrier); list->SetPipelineState(fixture.pso.Get());
        const D3D12_VERTEX_BUFFER_VIEW previous{originalStream->GetGPUVirtualAddress(),bytes,stride}; list->IASetVertexBuffers(3,1,&previous);
        D3D12_RECT left{0,0,2,1}, right{2,0,4,1}; list->RSSetScissorRects(1,&left); list->DrawIndexedInstanced(3,1,0,0,0);
        list->RSSetScissorRects(1,&right); list->DrawIndexedInstanced(3,1,3,0,0);
    }); fixture.Submit(fixture.queue.Get()); return fixture.Image()[1] == 255;
}

class PackageProbeLog
{
public:
    PackageProbeLog() : original_(GetStdHandle(STD_OUTPUT_HANDLE))
    {
        writer_ = CreateFileW(path_, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        Check(writer_ != INVALID_HANDLE_VALUE, "Could not open F6 package probe log");
        if (!SetStdHandle(STD_OUTPUT_HANDLE, writer_))
        {
            CloseHandle(writer_);
            throw std::runtime_error("Could not redirect the F6 console log");
        }
    }

    ~PackageProbeLog()
    {
        SetStdHandle(STD_OUTPUT_HANDLE, original_);
        CloseHandle(writer_);
    }

    PackageProbeLog(const PackageProbeLog&) = delete;
    PackageProbeLog& operator=(const PackageProbeLog&) = delete;

    std::string ReadResult() const
    {
        std::ifstream log(path_);
        std::string line;
        while (std::getline(log, line) && !log.eof())
            if (const auto start = line.find(marker_); start != line.npos)
                return line.substr(start + marker_.size());
        return {};
    }

private:
    static constexpr const wchar_t* path_ = L"ZZMI-package-probe.log";
    std::string marker_ = "ZZMI package load: pid=" + std::to_string(GetCurrentProcessId()) + " revision=";
    HANDLE original_;
    HANDLE writer_;
};

HMODULE LoadF6(std::string_view package, bool enabled, bool fgProxy, bool wrapFactory, bool logPackageStatus,
              std::string_view scanRoot)
{
    std::ofstream("OptiScaler.ini") << "[GIMI]\nEnabled=" << (enabled ? "true" : "false") << "\nIni=" << package <<
        "\n[MI Textures ZZZ]\nEnabled=false\nPacks=" << package << "/part.ini" <<
        "\n[Menu]\nDisableSplash=true\nF5LowHint=false\nShowFps=false" <<
        "\n[Plugins]\nLoadAsiPlugins=false\n[HoYoShade]\nEnabled=false\n[FrameGen]\nExternal=false\n" <<
        (fgProxy ? "Enabled=true\nFGInput=Upscaler\nFGOutput=DLSSG\n" : "Enabled=false\n") <<
        "[Spoofing]\nDxgiFactoryWrapping=" << (wrapFactory ? "true" : "false") <<
        "\n[DlssNr]\nEnabled=false\n[Hotfix]\nCheckForUpdate=false\n[Log]\nLogAsync=false\nLogToFile=true\nLogLevel=1\nLogFileName=./OptiScaler.log\n" <<
        "LogToConsole=" << (logPackageStatus ? "true\n" : "false\n");
    IsolateLocalData();
    if (!scanRoot.empty())
    {
        std::ofstream("OptiScaler.ini", std::ios::app) << "\n[F6MI]\nBundledCore=true\nSource=XXMI\nModsRoot=" << scanRoot << '\n';
        const auto sidecar = fs::path(privateData) / "HoYoShadeHub/F6/GIMI/ZZZ/selection-v1.ini";
        fs::create_directories(sidecar.parent_path());
        std::ofstream(sidecar) << "[MI]\nVersion=1\nCount=1\n[Selection0]\nEnabled=true\nIni=" << package <<
            "\nLaunchSource=XXMI\nLaunchScanRoot=" << scanRoot << "\nScanRoot=" << scanRoot << '\n';
    }
    const auto entry = GetProcAddress(GetModuleHandleW(L"dxgi.dll"), "CreateDXGIFactory1");
    Check(entry != nullptr, "Missing DXGI factory");
    std::array<unsigned char,16> before{}; memcpy(before.data(), reinterpret_cast<const void*>(entry), before.size());
    const auto dll = fs::absolute("OptiScaler.dll"); const auto module = LoadLibraryW(dll.c_str()); Check(module != nullptr, "Could not load F6 DLL");
    const auto deadline = GetTickCount64()+15000;
    while (memcmp(before.data(), reinterpret_cast<const void*>(entry), before.size()) == 0)
    { Check(GetTickCount64()<deadline, "F6 factory did not initialize"); Sleep(10); }

    wchar_t loaded[32768]{};
    Check(GetModuleFileNameW(module, loaded, 32768) && fs::equivalent(loaded, dll), "Incorrect DLL identity");
    return module;
}

void WaitForDllPackage(Fixture& fixture, IDXGISwapChain1* chain)
{
    const auto marker = "ZZMI package load: pid=" + std::to_string(GetCurrentProcessId()) + " revision=";
    const auto deadline = GetTickCount64() + 15000;
    do
    {
        Hr(chain->Present(0, 0));
        std::ifstream log("OptiScaler.log");
        std::string line;
        while (std::getline(log, line))
            if (line.find(marker) != line.npos)
            {
                Check(line.find(" ready=true detail=") != line.npos, line.c_str());
                fixture.Wait(fixture.queue.Get());
                return;
            }
        Sleep(10);
    } while (GetTickCount64() < deadline);
    Check(false, "Timed out waiting for the same-process native DX12 package");
}

int DllPackageLoad(const fs::path& ini, bool software)
{
    const auto encoded = fs::absolute(ini).u8string();
    const PackageProbeLog log;
    LoadF6({reinterpret_cast<const char*>(encoded.data()), encoded.size()}, true, false, false, true);
    Fixture fixture(software);
    OffscreenSwapChain swap;
    swap.Attach(fixture);
    const auto deadline = GetTickCount64() + 15000;
    do
    {
        Hr(swap.chain->Present(0, 0));
        const auto result = log.ReadResult();
        if (!result.empty())
        {
            const auto stateStart = result.find(' ');
            Check(stateStart != std::string::npos, "Invalid F6 package load log");
            const auto state = std::string_view(result).substr(stateStart);
            fixture.Wait(fixture.queue.Get());
            Hr(fixture.device->GetDeviceRemovedReason());
            if (state.starts_with(" ready=false detail="))
            {
                std::fprintf(stderr, "FAIL F6 DX12 package pid=%lu revision=%s\n", GetCurrentProcessId(), result.c_str());
                return 1;
            }
            Check(state.starts_with(" ready=true detail="), "Invalid F6 package load state");
            std::printf("PASS F6 DX12 package ready pid=%lu revision=%s\n", GetCurrentProcessId(), result.c_str());
            return 0;
        }
        Sleep(10);
    } while (GetTickCount64() < deadline);
    std::fprintf(stderr, "Timed out waiting for F6 DX12 package load status (pid=%lu)\n", GetCurrentProcessId());
    return 2;
}

void OffscreenSwapChain::Attach(const Fixture& fixture, bool preserve)
{
    WNDCLASSW wc{}; wc.hInstance=GetModuleHandleW(nullptr); wc.lpfnWndProc=DefWindowProcW; wc.lpszClassName=L"F6ZzmiMeshTest";
    Check(RegisterClassW(&wc)!=0,"Register fixture window");
    window=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,wc.lpszClassName,L"F6 ZZMI test",WS_POPUP|WS_VISIBLE,
        -32000,-32000,512,512,nullptr,nullptr,wc.hInstance,nullptr);
    Check(window != nullptr, "Offscreen window creation failed");
    ComPtr<IDXGIFactory4> factory; Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    DXGI_SWAP_CHAIN_DESC1 sd{}; sd.Width=sd.Height=512; sd.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferCount=2; sd.SampleDesc.Count=1; sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.SwapEffect=preserve ? DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL : DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Hr(factory->CreateSwapChainForHwnd(fixture.queue.Get(),window,&sd,nullptr,nullptr,&chain));
    Hr(chain->Present(0, DXGI_PRESENT_TEST));
}

int DllHost(std::wstring_view mode)
{
    if (mode == L"--scene-restore")
    {
        const auto path = fs::absolute("scene-restore");
        fs::create_directories(path);
        WriteSceneReplacement(path, "0b3d486d");
        const auto encoded = path.u8string();
        LoadF6(reinterpret_cast<const char*>(encoded.c_str()), true);
        Fixture fixture(false);
        OffscreenSwapChain swap;
        swap.Attach(fixture);
        const auto readyBy = GetTickCount64() + 5000;
        while (!SceneReplacementFrame(fixture))
        {
            Check(GetTickCount64() < readyBy, "Scene replacement never became active");
            Hr(swap.chain->Present(0, 0));
            Sleep(5);
        }
        std::printf("PASS scene replacement preserved adjacent original IB and VB pid=%lu\n", GetCurrentProcessId());
        return 0;
    }
    if (mode == L"--early-roots")
    {
        LoadF6({}, false);
        Fixture fixture(false);
        const BodyARoots roots(fixture.device.Get(), true);
        const auto tagged = [](ID3D12RootSignature* root, REFGUID key) {
            bool found = false;
            UINT bytes = sizeof(found);
            return SUCCEEDED(root->GetPrivateData(key, &bytes, &found)) && found;
        };
        Check(tagged(roots.compute.Get(), zzmi::SkinRootId), "Missing early skin producer root metadata");
        Check(tagged(roots.material.Get(), zzmi::ReadOnlyGraphicsRootId), "Missing early read-only graphics root metadata");
        ComPtr<IUnknown> layout;
        UINT bytes = sizeof(IUnknown*);
        Hr(roots.material->GetPrivateData(zzmi::VolatileLayoutId, &bytes, layout.GetAddressOf()));
        Check(layout != nullptr, "Missing early material layout");
        std::printf("PASS disabled MI recorded native DX12 roots pid=%lu\n", GetCurrentProcessId());
        return 0;
    }
    const bool textured = mode == L"--material";
    const bool proxy = mode == L"--fg-proxy" || mode == L"--fg-proxy-wrapped";
    const bool modern = mode == L"--modern-ib";
    const bool library = mode == L"--pipeline-library";
    const bool borrowed = mode == L"--borrowed-vb";
    const bool noMod = mode == L"--no-mod";
    const bool bundled = mode == L"--bundled-mi";
    Check(textured || proxy || modern || library || borrowed || noMod || bundled || mode == L"--mesh", "Unknown DLL host mode");
    const auto path = fs::absolute(bundled ? "External/Mods/mesh" : "mesh"); fs::create_directories(path);
    std::ofstream(path / "part.ib", std::ios::binary).write(reinterpret_cast<const char*>(indices), 6);
    std::ofstream(path / "part.buf", std::ios::binary).write(reinterpret_cast<const char*>(mod), sizeof(mod));
    std::ofstream(path / "part.ini") << "[ResourceIndices]\ntype=Buffer\nformat=R16_UINT\nfilename=part.ib\n"
        "[ResourceVertices]\ntype=Buffer\nstride=16\nfilename=part.buf\n[TextureOverridePart]\nhash=0b3d486d\n"
        "match_first_index=0\nmatch_index_count=3\nif $outfit == 1 && DRAW_TYPE == 4" <<
        (bundled ? " && $\\fixturesecond\\visible == 1" : "") << "\nhandling=skip\nrun=CommandListDraw\nendif\n"
        "[CommandListDraw]\nib=ResourceIndices\nvb0=ResourceVertices\ndrawindexed=3,0,0\n"
        "[Constants]\nglobal $outfit=" << (bundled ? "$\\fixturecore\\initial_outfit" : "1") <<
        "\n[KeyOutfit]\nkey=no_modifiers F6\ntype=cycle\n$outfit=0,1\n";
    if (textured) WriteMaterial(path,true);
    if (borrowed) WriteBorrowedStreamPackage(path);
    const auto encoded = path.u8string();
    if (bundled)
    {
        const auto core = fs::absolute("MiCore/ZZMI");
        fs::create_directories(core / "Core");
        std::ofstream(core / "d3dx.ini") << "[Loader]\ntarget=ZenlessZoneZero.exe\nmodule=d3d12.dll\n"
            "[Include]\ninclude=Core/Runtime.ini\ninclude_recursive=Mods\n";
        std::ofstream(core / "Core/Runtime.ini") << "namespace=fixturecore\n[Constants]\nglobal $initial_outfit=1\n";
        std::ofstream(path.parent_path().parent_path() / "d3dx.ini") << "invalid external core\n";
        const auto second = path.parent_path() / "visibility.ini";
        std::ofstream(second) << "namespace=fixturesecond\n[Constants]\nglobal $visible=1\n";
        const auto selected = encoded + u8"|" + second.u8string();
        const auto root = path.parent_path().u8string();
        LoadF6(reinterpret_cast<const char*>(selected.c_str()), true, false, false, false,
               reinterpret_cast<const char*>(root.c_str()));
    }
    else LoadF6(reinterpret_cast<const char*>(encoded.c_str()), !noMod, proxy, mode == L"--fg-proxy-wrapped");
    Fixture fixture(false,4,1,nullptr,textured,false,false,library,borrowed);
    if (modern) fixture.ib = fixture.ModernBuffer(indices,sizeof(indices));
    OffscreenSwapChain swap;
    swap.Attach(fixture);
    auto& chain = swap.chain;
    if (noMod)
    {
        for (unsigned frame = 0; frame < 4; ++frame)
        {
            Hr(chain->Present(0,0));
            fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(false);
        }
    }
    else if (borrowed)
    {
        constexpr UINT exact = packageMaxVertex * 40 + 12;
        const PreviousPositionWriter writer(fixture.device.Get());
        Check(!BorrowedStreamFrame(fixture,writer,exact,40), "Present TEST must not publish the borrowed stream package");
        const auto readyBy = GetTickCount64() + 5000;
        while (true)
        {
            Hr(chain->Present(0,0));
            if (BorrowedStreamFrame(fixture,writer,exact,40)) break;
            Check(GetTickCount64() < readyBy, "Background borrowed stream package never became ready");
            Sleep(5);
        }
        for (const UINT bytes : {gameVertexCount*40,exact,exact-1,12u})
        {
            Hr(chain->Present(0,0));
            Check(BorrowedStreamFrame(fixture,writer,bytes,bytes == 12 ? 0 : 40) == (bytes == exact || bytes == 12), "Borrowed stream boundary changed draw admission");
            fixture.Pixels(bytes == exact || bytes == 12);
        }
        Hr(chain->Present(0,0));
        Hr(fixture.queue->Signal(fixture.fence.Get(),++fixture.serial));
        Hr(fixture.fence->SetEventOnCompletion(fixture.serial,nullptr));
        std::puts("PASS borrowed TEXCOORD4: original 19333 entries cannot cover replacement 42655; whole transaction preserved, exact/one-byte-short and zero stride checked");
    }
    else
    {
        fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(false);
        const auto readyBy = GetTickCount64() + 5000;
        do
        {
            Hr(chain->Present(0,0)); fixture.Render(); fixture.Submit(fixture.queue.Get());
            if (fixture.Image()[1] == 255) break;
            Sleep(5);
        } while (GetTickCount64() < readyBy);
        fixture.Pixels(true);
    }
    if (library) std::puts("PASS native pipeline stream, graphics and stream library loads, original pixels restored");
    if (proxy) std::printf("PASS proxy source TEST kept red; source Present replaced green; original binding restored\n");
    if (textured) std::printf("PASS material two DDS slots, original graphics and compute pixels restored\n");
    std::printf("PASS actual F6 native DX12 source Present + %s pid=%lu\n",
        noMod ? "disabled MOD and texture packs preserved original pixels" : "early IB + match/restoration", GetCurrentProcessId());
    return 0;
}
#endif
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        const auto bundledHost = argc == 9 ? fs::path(argv[8]) : fs::path{};
        if ((argc == 8 || argc == 9) && std::wstring_view(argv[1]) == L"--remielle-replay")
        {
            const std::wstring_view adapter = argv[6];
            Check(adapter == L"warp" || adapter == L"hardware", "Unknown skinning test adapter");
            const auto selected = std::find_if(std::begin(RemielleParts), std::end(RemielleParts),
                [&](const auto& part) { return part.name == argv[7]; });
            Check(selected != std::end(RemielleParts), "Unknown Remielle part");
            return PhoenixBodyAHooks(argv[2], argv[3], argv[4], argv[5], adapter == L"warp", false, {}, selected, bundledHost);
        }
        if ((argc == 8 || argc == 9) && std::wstring_view(argv[1]) == L"--phoenix-replay")
        {
            const std::wstring_view adapter = argv[6];
            Check(adapter == L"warp" || adapter == L"hardware", "Unknown skinning test adapter");
            return PhoenixBodyAHooks(argv[2], argv[3], argv[4], argv[5], adapter == L"warp", false, argv[7], nullptr, bundledHost);
        }
        if (argc == 7)
        {
            const std::wstring_view mode = argv[1], adapter = argv[6];
            if (mode == L"--phoenix-hook-body-a" || mode == L"--phoenix-motion-body-a")
            {
                Check(adapter == L"warp" || adapter == L"hardware", "Unknown skinning test adapter");
                return PhoenixBodyAHooks(argv[2], argv[3], argv[4], argv[5], adapter == L"warp", mode == L"--phoenix-motion-body-a");
            }
        }
#if defined(ZZMI_DLL_HOST)
        if (argc == 4 && (std::wstring_view(argv[1]) == L"--package-load" || std::wstring_view(argv[1]) == L"--phoenix-bunny-load"))
        {
            const std::wstring_view adapter = argv[3];
            Check(adapter == L"warp" || adapter == L"hardware", "Unknown package test adapter");
            return DllPackageLoad(argv[2], adapter == L"warp");
        }
        return DllHost(argc == 2 ? std::wstring_view(argv[1]) : L"--mesh");
#else
        if (argc >= 9 && argc <= 11 && std::wstring_view(argv[1]) == L"--phoenix-body-a-package")
        {
            const std::wstring_view adapter = argc >= 10 ? argv[9] : L"warp";
            Check(adapter == L"warp" || adapter == L"hardware", "Unknown package test adapter");
            return PhoenixBodyAPackage(argv[2], argv + 3, adapter == L"warp", argc == 11 ? fs::path(argv[10]) : fs::path{});
        }
        if (argc == 14 && (std::wstring_view(argv[1]) == L"--phoenix-bunny-package" || std::wstring_view(argv[1]) == L"--phoenix-menu-package"))
        {
            const std::wstring_view adapter = argv[13];
            Check(adapter == L"warp" || adapter == L"hardware", "Unknown package test adapter");
            return PhoenixBunnyPackage(argv[2], argv + 3, adapter == L"warp", std::wstring_view(argv[1]) == L"--phoenix-menu-package");
        }
        if (argc == 3 && std::wstring_view(argv[1]) == L"--phoenix-wardrobe") return PhoenixWardrobe(argv[2]);
        if (argc == 3 && std::wstring_view(argv[1]) == L"--phoenix-collar") return PhoenixCollar(argv[2]);
        if (argc == 6 && std::wstring_view(argv[1]) == L"--phoenix-base-body")
        {
            const std::wstring_view adapter=argv[5];
            Check(adapter==L"warp" || adapter==L"hardware","Unknown skinning test adapter");
            return PhoenixBodyASkin(argv[2],argv[3],argv[4],adapter==L"warp");
        }
        if (argc == 3 && std::wstring_view(argv[1]) == L"--phoenix-body-d") return PhoenixBodyD(argv[2]);
        if (argc == 3 && std::wstring_view(argv[1]) == L"--phoenix-poses") return PhoenixPoses(argv[2]);
        if (argc == 3 && std::wstring_view(argv[1]) == L"--phoenix-materials") return PhoenixMaterials(argv[2]);
        if (argc == 3 && std::wstring_view(argv[1]) == L"--stripped-dxil")
        {
            const auto shader = Asset(argv[2]); CheckStrippedVertex({shader.data(),shader.size()},true); return 0;
        }
        auto probe = Compile("cbuffer Frame:register(b3){float4 offset;} float4 main(float3 p:POSITION,float3 prev:TEXCOORD4):SV_Position{return float4(p+offset.xyz,prev.x);}","vs_5_0");
        ComPtr<ID3DBlob> stripped; Hr(D3DStripShader(probe->GetBufferPointer(),probe->GetBufferSize(),D3DCOMPILER_STRIP_REFLECTION_DATA,&stripped));
        CheckStrippedVertex({stripped->GetBufferPointer(),stripped->GetBufferSize()},false);
        CheckVertexVariants();
        TestCpuTiming();
        const auto directory = fs::temp_directory_path() / ("F6-ZzmiMesh-" + std::to_string(GetCurrentProcessId()));
        Check(fs::create_directory(directory), "Cannot create isolated test directory");
        const auto path = directory / "Mods" / "Body";
        Check(fs::create_directories(path), "Cannot create isolated package");
        std::ofstream(path / "part.buf", std::ios::binary).write(reinterpret_cast<const char*>(mod), sizeof(mod));
        std::ofstream(path / "part.ib", std::ios::binary).write(reinterpret_cast<const char*>(indices), 6);
        Fixture fixture;
        {
            auto mesh = std::make_shared<zzmi::MeshPackage>();
            mesh->hasTextures = true;
            zzmi::Recording rec{std::make_shared<zzmi::Epoch>(), mesh, 0, {}};
            auto& state = *rec.bindings;
            state.BindComputeRoot(fixture.root.Get());
            state.computeSet = 3;
            rec.Invalidate();
            state.BindComputeRoot(fixture.root.Get());
            state.computeSet = 1;
            state.BindComputeRoot(fixture.root.Get());
            Check(!state.computeKnown && state.computeSet == 1, "Redundant root bind trusted incomplete compute tables");
            rec.Invalidate(true);
            state.BindComputeRoot(fixture.root.Get());
            Check(state.computeKnown && !state.computeSet, "ClearState did not establish empty compute tables");
        }
        TestDescriptorRanges(fixture.device.Get());
        TestRetirement(fixture);
        const auto hash = zzmi::IndexKey(fixture.ib->GetDesc(), D3D12_HEAP_TYPE_UPLOAD, 0, DXGI_FORMAT_R16_UINT);
        char hex[9]; std::snprintf(hex, sizeof(hex), "%08x", hash);
        const auto writeIni = [&](const char* draw) {
            std::ofstream(path / "part.ini") << "[ResourceIndices]\ntype=Buffer\nformat=R16_UINT\nfilename=part.ib\n"
                "[ResourceVertices]\ntype=Buffer\nstride=16\nfilename=part.buf\n[TextureOverridePart]\nhash=" << hex <<
                "\nmatch_first_index=0\nmatch_index_count=3\nhandling=skip\nib=ResourceIndices\nvb0=ResourceVertices\ndrawindexed=" << draw << '\n';
        };
        writeIni("3,0,0");
        gimi::runtime::Selection selected; selected.enabled = true; selected.ini = gimi::PathUtf8(path);
        zzmi::Configure(selected); zzmi::NoteBuffer(fixture.ib.Get(), D3D12_HEAP_TYPE_UPLOAD, false);
        PumpPackage(fixture);
        const auto active = zzmi::Observe(); Check(active.ready, active.message.c_str());
        fixture.Render(); Check(zzmi::Observe().recorded == 1, "Real recording did not match exactly one part");
        zzmi::Configure({}); Check(!zzmi::Observe().ready, "Disable did not revoke package");
        fixture.Submit(fixture.queue.Get()); fixture.Pixels(true);
        D3D12_COMMAND_QUEUE_DESC desc{}; ComPtr<ID3D12CommandQueue> other;
        Hr(fixture.device->CreateCommandQueue(&desc, IID_PPV_ARGS(&other)));
        fixture.GatedReplay(other.Get()); fixture.Pixels(true);
        zzmi::Present(fixture.device.Get(), fixture.queue.Get());
        Check(zzmi::Observe().submitted == 2 && !zzmi::Observe().completed, "Replay must retain executable recording");
        fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(false);
        zzmi::Present(fixture.device.Get(), fixture.queue.Get());
        const auto retired = zzmi::Observe();
        Check(retired.completed == 1 && retired.retirementSignals == 2 && !retired.retainedEpochs,
            "Allocator reset plus actual completion did not retire mesh");
        writeIni("4,0,0"); zzmi::Configure(selected); PumpPackage(fixture);
        const auto invalid = zzmi::Observe(); Check(!invalid.ready && invalid.message.find("exceeds IB") != std::string::npos, "Invalid mesh admitted");
        fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(false);
        writeIni("auto"); zzmi::Configure(selected); PumpPackage(fixture);
        Check(zzmi::Observe().ready, zzmi::Observe().message.c_str());
        fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(true);
        const unsigned short otherIndices[]{2,1,0,2,1,0};
        auto twin = fixture.Buffer(D3D12_HEAP_TYPE_UPLOAD, otherIndices, sizeof(otherIndices));
        zzmi::NoteBuffer(twin.Get(), D3D12_HEAP_TYPE_UPLOAD, false);
        fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(false);
        twin.Reset(); fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(true);
        const auto host = directory / "d3dx.ini";
        const auto writeHost = [&](const char* module) {
            std::ofstream(host) << "[Loader]\ntarget=ZenlessZoneZero.exe\nmodule=" << module <<
                "\n[Include]\ninclude_recursive=Mods\nexclude_recursive=DISABLED*\n[Constants]\n[Present]\n";
        };
        writeHost("d3d12.dll"); selected.hostRoot = gimi::PathUtf8(host);
        zzmi::Configure(selected); PumpPackage(fixture);
        Check(zzmi::Observe().ready, zzmi::Observe().message.c_str());
        fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(true);
        writeHost("d3d11.dll"); zzmi::Configure(selected); PumpPackage(fixture);
        Check(!zzmi::Observe().ready && zzmi::Observe().message.find("d3d12.dll") != std::string::npos, "DX11 host was not rejected");
        fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(false);
        std::printf("PASS: native DX12 indexed mesh, identity=%s, range miss, restore, replay, disable, bad package and reload\n", hex);

        const auto configRoot = fs::path(__FILE__).parent_path().parent_path().parent_path().parent_path().parent_path() /
            "configs/zenless-zone-zero";
        const auto visibility = path.parent_path() / "visibility.ini";
        auto bundled = selected;
        bundled.bundledHost = gimi::PathUtf8(configRoot / "MiCore/ZZMI/d3dx.ini");
        bundled.scanRoot = gimi::PathUtf8(path.parent_path());
        bundled.ini = gimi::PathUtf8(path / "part.ini") + "|" + gimi::PathUtf8(visibility);
        std::ofstream(path / "part.ini") << "[ResourceIndices]\ntype=Buffer\nformat=R16_UINT\nfilename=part.ib\n"
            "[ResourceVertices]\ntype=Buffer\nstride=16\nfilename=part.buf\n[TextureOverridePart]\nhash=" << hex <<
            "\nmatch_first_index=0\nmatch_index_count=3\nif $\\fixturevisibility\\visible\n"
            "handling=skip\nib=ResourceIndices\nvb0=ResourceVertices\ndrawindexed=3,0,0\nendif\n";
        for (const bool visible : {true, false})
        {
            std::ofstream(visibility) << "namespace=fixturevisibility\n[Constants]\nglobal $visible=" << visible << '\n';
            zzmi::Configure(bundled); PumpPackage(fixture);
            Check(zzmi::Observe().ready, zzmi::Observe().message.c_str());
            fixture.Render(); fixture.Submit(fixture.queue.Get()); fixture.Pixels(visible);
        }
        fs::remove(visibility);
        std::puts("PASS shipped native ZZMI host: two external MODs drove pixels with an incompatible legacy host present");

        selected.hostRoot.clear(); Variants(fixture, path, selected, hex);
        const auto scene = directory / "SceneRestore";
        fs::create_directory(scene);
        WriteSceneReplacement(scene, hex);
        gimi::runtime::Selection sceneSelection;
        sceneSelection.enabled = true;
        sceneSelection.ini = gimi::PathUtf8(scene);
        zzmi::Configure(sceneSelection);
        PumpPackage(fixture);
        Check(zzmi::Observe().ready, zzmi::Observe().message.c_str());
        Check(SceneReplacementFrame(fixture), "Scene replacement did not execute");
        zzmi::Configure({});
        zzmi::Present(fixture.device.Get(), fixture.queue.Get());
        Check(!SceneReplacementFrame(fixture), "Disabling the package did not restore the first draw");
        fs::remove(scene / "part.ini");
        fs::remove(scene / "scene.ib");
        fs::remove(scene / "scene.buf");
        fs::remove(scene);
        Materials(path);
        FilteredBufferCapture(fixture);
        CheckRecordingCopyTransitions(fixture);
        PreviewPlacedDraw(fixture);
        OriginalTriangleSwitches(configRoot / "PhoenixBodyD/BodyD.ini", path);
        for (const auto file : {"part.ini","part.ib","part.buf"}) fs::remove(path / file);
        fs::remove(path); fs::remove(path.parent_path()); fs::remove(host); fs::remove(directory); return 0;
#endif
    }
    catch (const std::exception& error) { std::fprintf(stderr, "%s\n", error.what()); return 1; }
}
