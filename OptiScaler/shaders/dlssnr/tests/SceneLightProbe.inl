namespace SceneLightProbe
{
struct Plane
{
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows{};
    UINT64 stride{}, size{};
};
enum Stage : unsigned { Original, NoFinalLook, Fresh, Delivered, StageCount };
struct FrameContext
{
    uint64_t source{}, revision{};
    unsigned calls{}, completed{}, planned{};
    bool reused{}, reset{}, sceneDomain{}, reconstruction{}, originalIsGameColour{}, historyRecorded{};
    unsigned encoding{}, exposureFlags{};
    float preExposure{}, whitePoint{}, baseScale{}, exposurePreMul{};
};
std::array<Plane, StageCount> planes;
Microsoft::WRL::ComPtr<ID3D12Resource> neutral;
FrameContext context;
DlssNrGpuLifetime::Use record;
bool armed = false, failed = false;
unsigned next = 0;
unsigned long long ordinal = 0;

void Copy(unsigned index, ID3D12GraphicsCommandList* list, ID3D12Device* device,
          ID3D12Resource* source, D3D12_RESOURCE_STATES state, const DlssNrGpuLifetime::Use& token)
{
    if (!armed || failed) return;
    if (!source || !token || index >= planes.size() || index != next ||
        (index && (token != record || ordinal != g_frames))) { failed=true; return; }
    const auto desc = source->GetDesc();
    if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT) { failed=true; return; }
    auto& plane = planes[index];
    if (!plane.resource)
    {
        device->GetCopyableFootprints(&desc,0,1,0,&plane.footprint,&plane.rows,&plane.stride,&plane.size);
        D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer{}; buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width=plane.size; buffer.Height=buffer.DepthOrArraySize=buffer.MipLevels=buffer.SampleDesc.Count=1;
        buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,IID_PPV_ARGS(&plane.resource)))) { failed=true; return; }
    }
    if (plane.rows != desc.Height || plane.stride != desc.Width*8 ||
        !DlssNrGpuLifetime::Retain(token,{source,plane.resource.Get()})) { failed=true; return; }
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource=source; from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.pResource=plane.resource.Get(); to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint=plane.footprint;
    Barrier(list,source,state,D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    Barrier(list,source,D3D12_RESOURCE_STATE_COPY_SOURCE,state);
    record=token; ordinal=g_frames; ++next;
}

void BeforeResolve(DlssNr_Dx12& pass, ID3D12GraphicsCommandList* list, ID3D12Device* device,
                   const DlssNrConstants& resolve, ID3D12Resource* proxy, ID3D12Resource* answer,
                   ID3D12Resource* original, ID3D12Resource* motion, ID3D12Resource* exposure,
                   const DlssNrGpuLifetime::Use& token, const FrameContext& frame)
{
    if (!armed || failed) return;
    context=frame;
    Copy(Original,list,device,original,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,token);
    if (failed) return;
    if (!neutral) neutral.Attach(CreateScratch(device,DXGI_FORMAT_R16G16B16A16_FLOAT,resolve.Width,resolve.Height));
    if (!neutral || neutral->GetDesc().Width != resolve.Width || neutral->GetDesc().Height != resolve.Height)
    { failed=true; return; }
    auto withoutLook=resolve;
    withoutLook.LookMode=0;
    if (!pass.DispatchPass(list,withoutLook,proxy,answer,original,motion,exposure,neutral.Get(),nullptr))
    { failed=true; return; }
    Copy(NoFinalLook,list,device,neutral.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,token);
}

int Read(unsigned start, unsigned frame)
{
    if (start) { if (armed || failed || next) return -1; armed=true; return 1; }
    if (failed || !armed || next!=planes.size() || !record || record->discarded || record->quarantined || record->DeviceLost()) return -1;
    if (!record->GpuComplete()) return 0;
    const std::array names{"stage-original.rgba16f","stage-no-final-look.rgba16f","stage-fresh.rgba16f","stage-final.rgba16f"};
    for (unsigned index=0; index<planes.size(); ++index)
    {
        auto& plane=planes[index];
        void* data=nullptr; D3D12_RANGE range{0,SIZE_T(plane.size)};
        if (FAILED(plane.resource->Map(0,&range,&data))) return -1;
        std::ofstream out(names[index],std::ios::binary | (frame ? std::ios::app : std::ios::trunc));
        auto* row=static_cast<const char*>(data)+plane.footprint.Offset;
        for (UINT line=0; line<plane.rows; ++line,row+=plane.footprint.Footprint.RowPitch) out.write(row,plane.stride);
        D3D12_RANGE written{0,0}; plane.resource->Unmap(0,&written); out.close();
        if (!out) return -1;
    }
    std::ofstream evidence("stage-frames.csv", frame ? std::ios::app : std::ios::trunc);
    evidence << frame << ',' << ordinal << ',' << record->generation << '\n'; evidence.close();
    std::ofstream tags("stage-context.csv", frame ? std::ios::app : std::ios::trunc);
    if (!frame) tags << "frame,ordinal,recording,source,revision,model_calls,model_completed,model_planned,reused,reset,scene_domain,reconstruction,original_is_game_colour,history_recorded,input_encoding,exposure_flags,pre_exposure,white_point,base_scale,exposure_pre_mul\n";
    tags.precision(9);
    tags << frame << ',' << ordinal << ',' << record->generation << ',' << context.source << ',' << context.revision
         << ',' << context.calls << ',' << context.completed << ',' << context.planned << ',' << context.reused
         << ',' << context.reset << ',' << context.sceneDomain << ',' << context.reconstruction << ',' << context.originalIsGameColour
         << ',' << context.historyRecorded << ',' << context.encoding << ',' << context.exposureFlags << ',' << context.preExposure
         << ',' << context.whitePoint << ',' << context.baseScale << ',' << context.exposurePreMul << '\n'; tags.close();
    armed=false; next=0; record.reset(); return evidence && tags ? 1 : -1;
}
}
