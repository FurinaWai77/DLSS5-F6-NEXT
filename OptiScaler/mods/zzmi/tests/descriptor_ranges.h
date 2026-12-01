#pragma once

void TestDescriptorRanges(ID3D12Device* device)
{
    using Heap = zzmi::SkinDescriptorHeap;
    zzmi::SkinDescriptors registry;
    zzmi::DescriptorWork work{};
    constexpr UINT span = 135, split = Heap::PageSize - 70;
    const UINT increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto add = [&](UINT count, bool visible, ComPtr<ID3D12DescriptorHeap>& api) {
        const D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, count,
            visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        Hr(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&api)));
        auto heap = std::make_shared<Heap>();
        heap->cpu = api->GetCPUDescriptorHandleForHeapStart().ptr;
        heap->gpu = visible ? api->GetGPUDescriptorHandleForHeapStart().ptr : 0;
        heap->increment = increment;
        heap->count = count;
        registry.Add(device, heap);
        return heap;
    };
    ComPtr<ID3D12DescriptorHeap> cpuHeap, gpuHeap;
    const auto source = add(span, false, cpuHeap), dest = add(Heap::PageSize + span, true, gpuHeap);
    const auto handle = [&](const auto& heap, UINT slot) { return D3D12_CPU_DESCRIPTOR_HANDLE{heap->cpu + SIZE_T(slot) * increment}; };
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv.Texture2D.MipLevels = 1;
    const auto write = [&](D3D12_CPU_DESCRIPTOR_HANDLE target) { device->CreateShaderResourceView(nullptr, &srv, target); };
    for (UINT slot = 0; slot < span; ++slot) write(handle(source, slot));
    const zzmi::SkinBufferView tracked{{}, 7, 9, 64, false};
    for (const UINT slot : {63u, 64u, span - 1}) registry.Store(device, handle(source, slot), tracked, write);
    for (const UINT slot : {4u, split + 1})
        registry.Store(device, handle(dest, slot), tracked, [&](D3D12_CPU_DESCRIPTOR_HANDLE target) {
            Check(PrivateGraphics::Active() && PrivateGraphics::DescriptorMirror::Active(), "only synthetic descriptor write is private");
            write(target);
        }, &work);
    Check(!PrivateGraphics::Active(), "descriptor store restored public graphics");
    const D3D12_CPU_DESCRIPTOR_HANDLE destinations[]{handle(dest, 0), handle(dest, split), handle(dest, 0)};
    const D3D12_CPU_DESCRIPTOR_HANDLE sources[]{handle(source, 0), handle(source, 0)};
    const UINT destinationSizes[]{0, span - 1, 1}, sourceSizes[]{0, span};
    registry.Copy(device, 3, destinations, destinationSizes, 2, sources, sourceSizes, &work);
    Check(dest->views.size() == 4 && dest->views.contains(4) && dest->views.contains(split + 63) &&
        dest->views.contains(split + 64) && dest->views.at(0).first == 7, "Sparse copy leaked or lost descriptor metadata");
    Check(dest->pages.at(0).Contains(split, 70) && !dest->pages.at(0).Contains(split - 1, 71) &&
        dest->pages.at(1).Contains(0, 64) && !dest->pages.at(1).Contains(0, 65), "Wrong page or word validity after split copy");
    const auto tail = handle(dest, Heap::PageSize - 1), invalidSource = handle(dest, 4);
    const UINT pair = 2;
    registry.Copy(device, 1, &tail, &pair, 1, &invalidSource, &pair, &work);
    Check(dest->pages.at(0).Contains(split, 69) && !dest->pages.at(0).Contains(split, 70) &&
        !dest->pages.at(1).Contains(0, 1) && dest->pages.at(1).Contains(1, 63), "Rejected mirror source did not invalidate just its slots");
    const auto repair = handle(source, 63);
    registry.Copy(device, 1, &tail, nullptr, 1, &repair, nullptr, &work);
    Check(dest->pages.at(0).Contains(split, 70) && !dest->pages.at(1).Contains(0, 1) && dest->views.at(Heap::PageSize - 1).stride == 64,
        "Late one-slot copy did not repair exactly its mirror and metadata");
    Check(work.createCalls == 2 && work.copyCalls == 3 && work.mirrorWrites == 6 && work.mirrorDescriptors == span + 3,
        "Descriptor accounting did not distinguish native calls, descriptor count, and rejected mirror writes");
    const auto pages = registry.MirrorHeapTotals();
    Check(pages.attempts == 2 && pages.created == 2 && !pages.bypassed && work.mirrorPageTicks > 0 &&
        work.lockHoldTicks >= work.mirrorPageTicks, "First-touch page cost and process counts must exclude reuse and unhooked WARP bypasses");

    using Item = zzmi::PrivateValue<unsigned, zzmi::PrivateLookup::Source>;
    constexpr GUID metadata{0x68354c1c,0x9c96,0x4ed5,{0x92,0xa2,0x38,0x50,0x2a,0x6f,0x0a,0x21}};
    zzmi::CpuTiming timing;
    timing.Advance(device, true);
    {
        zzmi::CpuTiming::Scope scope(timing, zzmi::CpuStage::Descriptors);
        Check(!Item::Get(nullptr, metadata) && !Item::Get(gpuHeap.Get(), metadata), "absent lookup does not become a hit");
        Check(bool(Item::Put(gpuHeap.Get(), metadata, 37u)), "store test metadata");
        const auto item = Item::Get(gpuHeap.Get(), metadata);
        Check(item && item->value == 37, "tracked lookup still returns its real metadata");
    }
    const auto lookups = timing.Advance(device, true).Lookups(zzmi::PrivateLookup::Source);
    Check(lookups.calls == 2 && lookups.hits == 1, "only actual private-data API calls enter the counters");
}
