#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_dx12.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using Microsoft::WRL::ComPtr;

static void Check(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "FAIL %s\n", message); std::exit(1); }
}

struct HeapProbe
{
    DescriptorHeapAllocator allocator;
    unsigned allocations{}, frees{}, exhausted{};
};

int main()
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12DescriptorHeap> heap, rtvs;
    ComPtr<ID3D12Resource> target, readback;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))), "factory");
    Check(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))), "WARP adapter");
    Check(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))), "WARP device");
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    Check(SUCCEEDED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue))), "queue");
    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    Check(SUCCEEDED(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap))), "two-entry SRV heap");
    heapDesc = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    Check(SUCCEEDED(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtvs))), "RTV heap");
    D3D12_HEAP_PROPERTIES properties{D3D12_HEAP_TYPE_DEFAULT, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = 128;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    Check(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&target))), "render target");
    const auto rtv = rtvs->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(target.Get(), nullptr, rtv);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 bytes{};
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &bytes);
    properties.Type = D3D12_HEAP_TYPE_READBACK;
    desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Check(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback))), "readback");
    Check(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))), "command allocator");
    Check(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))), "command list");
    Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))), "fence");

    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {128, 128};
    HeapProbe probe;
    probe.allocator.Create(device.Get(), heap.Get());
    ImGui_ImplDX12_InitInfo init;
    init.Device = device.Get();
    init.CommandQueue = queue.Get();
    init.NumFramesInFlight = 1;
    init.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    init.SrvDescriptorHeap = heap.Get();
    init.UserData = &probe;
    init.SrvDescriptorAllocFn = [](auto* info, auto* cpu, auto* gpu) {
        auto& state = *static_cast<HeapProbe*>(info->UserData);
        state.allocator.Alloc(cpu, gpu);
        if (cpu->ptr && gpu->ptr) ++state.allocations; else ++state.exhausted;
    };
    init.SrvDescriptorFreeFn = [](auto* info, auto cpu, auto gpu) {
        auto& state = *static_cast<HeapProbe*>(info->UserData);
        state.allocator.Free(cpu, gpu);
        ++state.frees;
    };
    Check(ImGui_ImplDX12_Init(&init), "production renderer init");
    ImTextureData resident, failed, invalid, recovered;
    const auto initTexture = [](auto& texture) {
        texture.Create(ImTextureFormat_RGBA32, 1, 1);
        std::memset(texture.GetPixels(), 255, 4);
        texture.RefCount = 1;
        texture.SetStatus(ImTextureStatus_WantCreate);
        ImGui::RegisterUserTexture(&texture);
    };
    initTexture(resident);
    initTexture(failed);
    ImGui_ImplDX12_NewFrame();
    ImGui::NewFrame();
    ImGui::GetBackgroundDrawList()->AddText({4, 4}, IM_COL32_WHITE, "WARP font proof");
    ImGui::GetBackgroundDrawList()->AddImage(failed.GetTexRef(), {1, 40}, {100, 90});
    ImGui::Render();
    auto* drawData = ImGui::GetDrawData();
    for (auto* texture : *drawData->Textures)
        ImGui_ImplDX12_UpdateTexture(texture);
    Check(resident.Status == ImTextureStatus_OK && failed.Status == ImTextureStatus_Destroyed &&
          failed.TexID == ImTextureID_Invalid && failed.BackendUserData == nullptr && probe.exhausted == 1,
          "actual heap exhaustion leaves clean Destroyed user texture");
    float background[] = {0, 0, 0, 0};
    list->ClearRenderTargetView(rtv, background, 0, nullptr);
    list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    ID3D12DescriptorHeap* heaps[] = {heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    bool written = false;
    Check(ImGui_ImplDX12_RenderDrawDataForSlot(drawData, list.Get(), 0, &written) && written, "failed preview and valid font: draw receipt");
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Transition = {target.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION source{target.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION destination{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    destination.PlacedFootprint = footprint;
    list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    Check(SUCCEEDED(list->Close()), "close submitted list");
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Check(event && SUCCEEDED(queue->Signal(fence.Get(), 1)) && SUCCEEDED(fence->SetEventOnCompletion(1, event)) &&
          WaitForSingleObject(event, 5000) == WAIT_OBJECT_0 && fence->GetCompletedValue() == 1, "actual WARP fence completion");
    CloseHandle(event);
    void* mapping{};
    Check(SUCCEEDED(readback->Map(0, nullptr, &mapping)), "map pixel readback");
    auto* pixels = static_cast<unsigned char*>(mapping) + footprint.Offset;
    unsigned textPixels{}, previewPixels{};
    for (unsigned row = 0; row < 128; ++row)
        for (unsigned column = 0; column < 128; ++column)
            if (pixels[row * footprint.Footprint.RowPitch + column * 4] != 0)
                (row < 32 ? textPixels : previewPixels)++;
    readback->Unmap(0, nullptr);
    Check(textPixels > 0 && !previewPixels, "actual font pixels survive; failed preview emits no pixels");
    std::printf("PASS SRV exhaustion: font_pixels=%u preview_pixels=%u\n", textPixels, previewPixels);

    Check(SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr)), "reset exact completed slot");
    ImGui_ImplDX12_NewFrame();
    ImGui::NewFrame();
    ImGui::GetBackgroundDrawList()->AddImage(failed.GetTexRef(), {4, 4}, {40, 40});
    ImGui::Render();
    Check(failed.Status == ImTextureStatus_Destroyed, "user texture not auto-requeued on NewFrame");
    written = true;
    Check(ImGui_ImplDX12_RenderDrawDataForSlot(ImGui::GetDrawData(), list.Get(), 0, &written) && !written,
          "only invalid texture accepts slot but records no draw");
    Check(SUCCEEDED(list->Close()), "close unsubmitted all-invalid list");
    const auto freeHandle = resident.TexID;
    resident.SetStatus(ImTextureStatus_WantDestroy);
    resident.UnusedFrames = 1;
    ImGui_ImplDX12_UpdateTexture(&resident);
    Check(resident.Status == ImTextureStatus_Destroyed && probe.frees == 1, "retire resident after fence");

    initTexture(invalid);
    invalid.Width = 0;
    ImGui_ImplDX12_UpdateTexture(&invalid);
    Check(invalid.Status == ImTextureStatus_Destroyed && invalid.TexID == ImTextureID_Invalid && !invalid.BackendUserData &&
          probe.allocations == 3 && probe.frees == 2, "WARP rejected zero-width texture, allocated descriptor rolled back");
    initTexture(recovered);
    ImGui_ImplDX12_UpdateTexture(&recovered);
    Check(recovered.Status == ImTextureStatus_OK && recovered.TexID == freeHandle && probe.allocations == 4,
          "rolled-back descriptor reusable by next valid upload");
    std::printf("PASS all-invalid draw receipt, create failure and descriptor reuse\n");
    ImGui::NewFrame();
    ImGui::EndFrame();
    ImGui_ImplDX12_Shutdown(false);
    Check(probe.frees == probe.allocations, "shutdown balances allocations");
    ImTextureData* textures[] = {&resident, &failed, &invalid, &recovered};
    for (auto* texture : textures) ImGui::UnregisterUserTexture(texture);
    ImGui::DestroyContext();
    return 0;
}
