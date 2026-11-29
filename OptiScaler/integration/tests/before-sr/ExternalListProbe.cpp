#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <reshade_api.hpp>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
namespace api = reshade::api;

static void Check(bool success, const char* operation)
{
    if (!success) throw std::runtime_error(operation);
}

struct Copy
{
    ID3D12Resource* source;
    ID3D12Resource* target;
    unsigned calls = 0;
};

static bool Record(api::command_list* list, void* opaque)
{
    auto& copy = *static_cast<Copy*>(opaque);
    list->copy_buffer_region({reinterpret_cast<uint64_t>(copy.source)}, 0,
                             {reinterpret_cast<uint64_t>(copy.target)}, 0, sizeof(unsigned));
    ++copy.calls;
    return true;
}

static ComPtr<ID3D12Resource> Buffer(ID3D12Device* device, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state, UINT64 size = 16)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> buffer;
    Check(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                                    IID_PPV_ARGS(&buffer))), "buffer");
    return buffer;
}

struct Effect
{
    api::effect_runtime* runtime;
    api::effect_technique technique;
    api::resource_view target;
};

static bool Render(api::command_list* list, void* opaque)
{
    const auto& effect = *static_cast<Effect*>(opaque);
    effect.runtime->render_technique(effect.technique, list, effect.target);
    return true;
}

static D3D12_TEXTURE_COPY_LOCATION Footprint(ID3D12Resource* buffer, DXGI_FORMAT format, UINT width, UINT height, UINT64 offset)
{
    D3D12_TEXTURE_COPY_LOCATION location{};
    location.pResource = buffer;
    location.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    location.PlacedFootprint = {offset, {format, width, height, 1, width * 4}};
    return location;
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Check(argc == 3, "expected candidate DLL and ExternalColorDepth.fx");
        namespace fs = std::filesystem;
        const auto shader = fs::absolute(argv[2]);
        Check(fs::is_regular_file(shader), "missing test shader");
        const auto effectDir = fs::absolute("external-effects");
        fs::create_directories(effectDir);
        fs::copy_file(shader, effectDir / "ExternalColorDepth.fx", fs::copy_options::overwrite_existing);
        std::ofstream("external-preset.ini") << "Techniques=ExternalColorDepth@ExternalColorDepth.fx\n";
        std::ofstream("external-probe.ini") << "[GENERAL]\nEffectSearchPaths=" << effectDir.string()
            << "\nPresetPath=" << fs::absolute("external-preset.ini").string() << "\n[OVERLAY]\nTutorialProgress=4\n";
        SetEnvironmentVariableW(L"RESHADE_DISABLE_GRAPHICS_HOOK", L"1");
        SetEnvironmentVariableW(L"RESHADE_DISABLE_LOADING_CHECK", L"1");
        HMODULE core = LoadLibraryW(argv[1]);
        Check(core != nullptr, "load candidate");
        using Create = bool (*)(api::device_api, void*, void*, void*, const char*, api::effect_runtime**);
        using Wrap = bool (*)(api::effect_runtime*, ID3D12GraphicsCommandList*, decltype(&Record), void*);
        auto create = reinterpret_cast<Create>(GetProcAddress(core, "ReShadeCreateEffectRuntime"));
        auto wrap = reinterpret_cast<Wrap>(GetProcAddress(core, "ReShadeRecordExternalD3D12ListV1"));
        auto destroy = reinterpret_cast<void (*)(api::effect_runtime*)>(GetProcAddress(core, "ReShadeDestroyEffectRuntime"));
        auto update = reinterpret_cast<void (*)(api::effect_runtime*)>(GetProcAddress(core, "ReShadeUpdateAndPresentEffectRuntime"));
        Check(create && wrap && destroy && update, "external-list ABI");
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D12Device> device;
        Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))) &&
              SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))), "WARP device");
        D3D12_COMMAND_QUEUE_DESC queueDesc{};
        ComPtr<ID3D12CommandQueue> queue;
        Check(SUCCEEDED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue))), "direct queue");
        DXGI_SWAP_CHAIN_DESC1 chainDesc{};
        chainDesc.Width = 192;
        chainDesc.Height = 128;
        chainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        chainDesc.SampleDesc.Count = 1;
        chainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        chainDesc.BufferCount = 2;
        chainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<IDXGISwapChain1> chain;
        Check(SUCCEEDED(factory->CreateSwapChainForComposition(queue.Get(), &chainDesc, nullptr, &chain)), "private swap chain");
        api::effect_runtime* runtime = nullptr;
        Check(create(api::device_api::d3d12, device.Get(), queue.Get(), chain.Get(), "external-probe.ini", &runtime) && runtime, "runtime");
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        Check(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) &&
              SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))), "caller list");
        auto upload = Buffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        auto result = Buffer(device.Get(), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        void* bytes = nullptr;
        Check(SUCCEEDED(upload->Map(0, nullptr, &bytes)), "map upload");
        *static_cast<unsigned*>(bytes) = 0x0F6A1234;
        upload->Unmap(0, nullptr);
        Copy copy{upload.Get(), result.Get()};
        Check(!wrap(nullptr, list.Get(), Record, &copy) && !wrap(runtime, nullptr, Record, &copy) && !copy.calls, "invalid inputs");
        Check(wrap(runtime, list.Get(), Record, &copy) && copy.calls == 1, "record without closing caller list");

        auto* sdk = runtime->get_device();
        const UINT width = chainDesc.Width, height = chainDesc.Height;
        const UINT bytesPerTexture = width*height*4;
        const auto usage = api::resource_usage::render_target | api::resource_usage::shader_resource | api::resource_usage::copy_source | api::resource_usage::copy_dest;
        api::resource color{}, depth{};
        Check(sdk->create_resource(api::resource_desc(width,height,1,1,api::format::r8g8b8a8_unorm,1,api::memory_heap::gpu_only,usage),
            nullptr,api::resource_usage::render_target,&color), "filter color");
        Check(sdk->create_resource(api::resource_desc(width,height,1,1,api::format::r32_float,1,api::memory_heap::gpu_only,
            api::resource_usage::copy_dest | api::resource_usage::shader_resource),nullptr,api::resource_usage::shader_resource,&depth), "filter depth");
        api::resource_view colorView{}, depthView{};
        Check(sdk->create_resource_view(color,api::resource_usage::render_target,api::resource_view_desc(api::format::r8g8b8a8_unorm),&colorView) &&
              sdk->create_resource_view(depth,api::resource_usage::shader_resource,api::resource_view_desc(api::format::r32_float),&depthView), "filter views");
        auto* nativeColor = reinterpret_cast<ID3D12Resource*>(color.handle);
        auto* nativeDepth = reinterpret_cast<ID3D12Resource*>(depth.handle);
        Effect effect{runtime,{},colorView};
        auto* sdkQueue = runtime->get_command_queue();
        for (unsigned frame=0; frame<120; ++frame)
        {
            update(runtime);
            effect.technique = runtime->find_technique("ExternalColorDepth.fx", "ExternalColorDepth");
            if (effect.technique.handle) Render(sdkQueue->get_immediate_command_list(), &effect);
            sdkQueue->flush_immediate_command_list();
            sdkQueue->wait_idle();
            if (frame>=20 && effect.technique.handle && runtime->get_technique_state(effect.technique)) break;
            Sleep(10);
        }
        Check(effect.technique.handle && runtime->get_technique_state(effect.technique), "effect compilation");
        runtime->update_texture_bindings("DEPTH", depthView, depthView);
        auto pixels = Buffer(device.Get(),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ,2*bytesPerTexture);
        auto filtered = Buffer(device.Get(),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST,bytesPerTexture);
        Check(SUCCEEDED(pixels->Map(0,nullptr,&bytes)), "map pixels");
        for (UINT row=0; row<height; ++row) for (UINT col=0; col<width; ++col)
        {
            const auto index = row*width+col;
            static_cast<unsigned*>(bytes)[index] = 0xff603000u | (col<width/2 ? 35u : 139u);
            static_cast<float*>(bytes)[width*height+index] = row<height/2 ? .25f : .75f;
        }
        pixels->Unmap(0,nullptr);
        const auto transition = [&](ID3D12Resource* resource,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Transition = {resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};
            list->ResourceBarrier(1,&barrier);
        };
        const D3D12_TEXTURE_COPY_LOCATION colorLocation{nativeColor,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        const D3D12_TEXTURE_COPY_LOCATION depthLocation{nativeDepth,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        const auto inputColor = Footprint(pixels.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,width,height,0);
        const auto inputDepth = Footprint(pixels.Get(),DXGI_FORMAT_R32_FLOAT,width,height,bytesPerTexture);
        const auto outputColor = Footprint(filtered.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,width,height,0);
        transition(nativeColor,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST);
        transition(nativeDepth,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyTextureRegion(&colorLocation,0,0,0,&inputColor,nullptr);
        list->CopyTextureRegion(&depthLocation,0,0,0,&inputDepth,nullptr);
        transition(nativeColor,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);
        transition(nativeDepth,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        Check(wrap(runtime,list.Get(),Render,&effect), "record real effect");
        transition(nativeColor,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyTextureRegion(&outputColor,0,0,0,&colorLocation,nullptr);
        Check(SUCCEEDED(list->Close()),"close after downstream read");
        ID3D12CommandList* batch[]{list.Get()};
        queue->ExecuteCommandLists(1, batch);
        ComPtr<ID3D12Fence> fence;
        HANDLE completed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Check(completed && SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) &&
              SUCCEEDED(queue->Signal(fence.Get(), 1)) && SUCCEEDED(fence->SetEventOnCompletion(1, completed)) &&
              WaitForSingleObject(completed, 10000) == WAIT_OBJECT_0, "caller submission");
        CloseHandle(completed);
        Check(SUCCEEDED(result->Map(0, nullptr, &bytes)) && *static_cast<unsigned*>(bytes) == 0x0F6A1234, "readback mismatch");
        result->Unmap(0, nullptr);
        Check(SUCCEEDED(filtered->Map(0,nullptr,&bytes)),"map filter output");
        for (UINT row=0; row<height; ++row) for (UINT col=0; col<width; ++col)
        {
            const auto value = static_cast<const unsigned*>(bytes)[row*width+col];
            const unsigned expected = 0xff000000u | (row<height/2 ? 64u : 191u)<<8 | (col<width/2 ? 35u : 139u);
            if (value!=expected) std::fprintf(stderr,"at %u,%u expected %08x got %08x\n",col,row,expected,value);
            Check(value==expected,"downstream color/depth pixel mismatch");
        }
        filtered->Unmap(0,nullptr);
        runtime->update_texture_bindings("DEPTH",{0},{0});
        sdkQueue->wait_idle();
        sdk->destroy_resource_view(depthView); sdk->destroy_resource_view(colorView);
        sdk->destroy_resource(depth); sdk->destroy_resource(color);
        destroy(runtime);
        std::puts("PASS caller uploads color and depth, records a real ReShade pass and reads all 24576 filtered pixels on the same list");
        return 0;
    }
    catch (const std::exception& error) { std::fprintf(stderr, "FAIL %s\n", error.what()); return 1; }
}
