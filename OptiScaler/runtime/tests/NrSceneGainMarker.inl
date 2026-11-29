void SceneGainMarker(bool mirroredScreen) {
    Fixture gpu;
    constexpr auto readable=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr auto writable=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    const auto marker=[](unsigned stage,unsigned column,unsigned row)->Pixel {
        const UINT sceneRow=stage==3 || stage==4 ? Height-1-row : row;
        const float raw=float(1+sceneRow)/16.f+float(column)/512.f;
        const bool edit=stage==1 || stage==4;
        const float factor=edit ? float(1+sceneRow)/4.f : 1.f;
        return {raw*factor,raw*.5f/factor,raw*(edit && column%2 ? .75f : 1.f),float(row+1)/8.f};
    };
    auto raw=gpu.Texture(0,writable,DXGI_FORMAT_R32G32B32A32_FLOAT,marker);
    auto edited=gpu.Texture(1,readable,DXGI_FORMAT_R32G32B32A32_FLOAT,marker);
    auto screen=gpu.Texture(mirroredScreen?3:2,readable,DXGI_FORMAT_R32G32B32A32_FLOAT,marker);
    auto mirroredRaw=gpu.Texture(3,readable,DXGI_FORMAT_R32G32B32A32_FLOAT,marker);
    auto mirroredEdit=gpu.Texture(4,readable,DXGI_FORMAT_R32G32B32A32_FLOAT,marker);
    auto gain=gpu.Texture(0,writable), mirroredGain=gpu.Texture(0,writable), result=gpu.Texture(0,writable);
    ComPtr<ID3D12Resource> scene;
    Check(DlssNr::EvaluateColour::Prepare(gpu.device.Get(),raw->GetDesc(),scene),"prepare marker scene copy");
    DlssNr::EvaluateColour::Record(gpu.list.Get(),raw.Get(),scene.Get(),writable);
    Transition(gpu.list.Get(),scene.Get(),D3D12_RESOURCE_STATE_COPY_DEST,readable);
    D3D12_DESCRIPTOR_RANGE ranges[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,9,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,5,0,0,9},{D3D12_DESCRIPTOR_RANGE_TYPE_CBV,1,0,0,14}};
    D3D12_ROOT_PARAMETER parameter{};
    parameter.ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameter.DescriptorTable={3,ranges};
    D3D12_ROOT_SIGNATURE_DESC signature{1,&parameter,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> serialized;
    Hr(D3D12SerializeRootSignature(&signature,D3D_ROOT_SIGNATURE_VERSION_1,&serialized,nullptr));
    ComPtr<ID3D12RootSignature> root;
    Hr(gpu.device->CreateRootSignature(0,serialized->GetBufferPointer(),serialized->GetBufferSize(),IID_PPV_ARGS(&root)));
    D3D12_COMPUTE_PIPELINE_STATE_DESC pso{}; pso.pRootSignature=root.Get();
    pso.CS={dlssnr_finished_color_cso,sizeof(dlssnr_finished_color_cso)};
    ComPtr<ID3D12PipelineState> pipeline;
    Hr(gpu.device->CreateComputePipelineState(&pso,IID_PPV_ARGS(&pipeline)));
    auto referencePipeline=pipeline;
    wchar_t referencePath[32768]{};
    const auto referenceLength=GetEnvironmentVariableW(L"F6_NR_REFERENCE_FINISHED_CSO",referencePath,DWORD(std::size(referencePath)));
    Check(referenceLength<std::size(referencePath),"reference DXIL path fits");
    if (referenceLength) {
        std::ifstream file(referencePath,std::ios::binary);
        const std::vector<char> previous((std::istreambuf_iterator<char>(file)),{});
        Check(!previous.empty(),"reference DXIL is readable");
        pso.CS={previous.data(),previous.size()}; referencePipeline.Reset();
        Hr(gpu.device->CreateComputePipelineState(&pso,IID_PPV_ARGS(&referencePipeline)));
    }
    constexpr unsigned tableSize=15, dispatches=2+3*5+3*2;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,tableSize*dispatches,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
    ComPtr<ID3D12DescriptorHeap> heap;
    Hr(gpu.device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));
    ID3D12DescriptorHeap* heaps[]={heap.Get()}; gpu.list->SetDescriptorHeaps(1,heaps);
    gpu.list->SetComputeRootSignature(root.Get()); gpu.list->SetPipelineState(pipeline.Get());
    unsigned count=0;
    const auto dispatch=[&](unsigned mode,ID3D12Resource* source,ID3D12Resource* reference,ID3D12Resource* carrier,ID3D12Resource* target,bool flip,bool baseline=false) {
        const unsigned offset=count++*tableSize;
        Check(count<=dispatches,"descriptor table not reused");
        const auto stride=gpu.device->GetDescriptorHandleIncrementSize(hd.Type);
        auto cpu=heap->GetCPUDescriptorHandleForHeapStart(); cpu.ptr+=size_t(offset)*stride;
        for (unsigned index=0;index<9;++index) {gpu.device->CreateShaderResourceView(index==1?reference:index==2?carrier:source,nullptr,cpu); cpu.ptr+=stride;}
        for (unsigned index=0;index<5;++index) {gpu.device->CreateUnorderedAccessView(target,nullptr,nullptr,cpu); cpu.ptr+=stride;}
        DlssNr::FinishedColourConstants constants{mode,1,Width,Height,1,flip?1u:0u,0,8};
        auto buffer=gpu.Buffer(256,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        void* data=nullptr; Hr(buffer->Map(0,nullptr,&data)); std::memcpy(data,&constants,sizeof(constants)); buffer->Unmap(0,nullptr);
        D3D12_CONSTANT_BUFFER_VIEW_DESC cbv{buffer->GetGPUVirtualAddress(),256}; gpu.device->CreateConstantBufferView(&cbv,cpu); gpu.uploads.push_back(buffer);
        auto handle=heap->GetGPUDescriptorHandleForHeapStart(); handle.ptr+=size_t(offset)*stride;
        gpu.list->SetPipelineState(baseline ? referencePipeline.Get() : pipeline.Get());
        gpu.list->SetComputeRootDescriptorTable(0,handle); gpu.list->Dispatch((Width+7)/8,(Height+7)/8,1);
    };
    dispatch(5,scene.Get(),edited.Get(),scene.Get(),gain.Get(),false);
    dispatch(5,mirroredRaw.Get(),mirroredEdit.Get(),mirroredRaw.Get(),mirroredGain.Get(),false,true);
    Transition(gpu.list.Get(),gain.Get(),writable,readable);
    Transition(gpu.list.Get(),mirroredGain.Get(),writable,readable);
    std::array<std::array<Capture,5>,3> captures;
    for (unsigned mode=2;mode<=4;++mode) {
        auto record=[&](unsigned index,ID3D12Resource* carrier,bool flip,bool baseline) {
            dispatch(mode,screen.Get(),screen.Get(),carrier,result.Get(),flip,baseline);
            captures[mode-2][index]=gpu.Snapshot(result.Get(),writable);
        };
        record(0,gain.Get(),false,true);
        record(1,mirroredGain.Get(),false,true);
        record(2,gain.Get(),false,false);
        record(3,gain.Get(),true,false);
        record(4,gain.Get(),false,false);
    }
    const auto sceneRead=gpu.Snapshot(scene.Get(),readable),screenRead=gpu.Snapshot(screen.Get(),readable);
    const auto gainRead=gpu.Snapshot(gain.Get(),readable);
    std::array<std::array<Capture,2>,3> nonCarrier;
    constexpr std::array<unsigned,3> nonCarrierModes{0,1,5};
    for (unsigned index=0;index<nonCarrier.size();++index) for (unsigned variant=0;variant<2;++variant) {
        dispatch(nonCarrierModes[index],screen.Get(),edited.Get(),gain.Get(),result.Get(),variant!=0,variant==0);
        nonCarrier[index][variant]=gpu.Snapshot(result.Get(),writable);
    }
    gpu.Submit(); gpu.Drain();
    const auto pixels=[](const Capture& capture) {
        void* data=nullptr; Hr(capture.readback->Map(0,nullptr,&data)); std::array<Pixel,Width*Height> values;
        for (UINT row=0;row<Height;++row)
            std::memcpy(values.data()+row*Width,static_cast<const char*>(data)+capture.footprint.Offset+row*capture.footprint.Footprint.RowPitch,Width*sizeof(Pixel));
        D3D12_RANGE unchanged{}; capture.readback->Unmap(0,&unchanged); return values;
    };
    const auto source=pixels(sceneRead),base=pixels(screenRead),carrier=pixels(gainRead);
    for (const auto& pair:nonCarrier) {
        const auto baseline=pixels(pair[0]),flagged=pixels(pair[1]);
        Check(std::memcmp(baseline.data(),flagged.data(),sizeof(baseline))==0,"PQ edges and gain production ignore carrier orientation");
    }
    for (unsigned mode=2;mode<=4;++mode) {
        const auto& frames=captures[mode-2];
        const auto aligned=pixels(frames[0]),mirrored=pixels(frames[1]),off=pixels(frames[2]),on=pixels(frames[3]),restored=pixels(frames[4]);
        Check(std::memcmp(off.data(),aligned.data(),sizeof(off))==0,"off is bit-identical to unmodified carrier");
        Check(std::memcmp(on.data(),mirrored.data(),sizeof(on))==0,"on is bit-identical to physically mirrored gain only");
        Check(std::memcmp(restored.data(),off.data(),sizeof(off))==0,"turning off restores every original bit");
        for (UINT row=0;row<Height;++row) for (UINT column=0;column<Width;++column) {
            const auto index=row*Width+column;
            Check(source[index]==marker(0,column,row) && base[index]==marker(mirroredScreen?3:2,column,row),"screen and scene markers unmoved");
            const float factor=float(1+row)/4.f;
            Check(std::abs(carrier[index][0]-(.5f+std::log2(factor)/8.f))<1e-5f,"gain is encoded in scene rows");
            Check((row==Height/2)==(on[index]==off[index]),"flip exchanges distinct gains except the center row");
            Check(on[index][3]==base[index][3] && off[index][3]==base[index][3],"screen alpha unchanged");
            if (mode==3) Check(std::abs(off[index][0]-base[index][0]*factor)<1e-5f &&
                std::abs(on[index][0]-base[index][0]*float(Height-row)/4.f)<1e-5f,"linear gain follows selected source row");
        }
        std::printf("sceneGain fixture=%s mode=%u pixels=%u off/on/off exact; reference=%s\n",mirroredScreen?"mirrored":"aligned",mode,Width*Height,referenceLength?"previous DXIL":"current DXIL");
    }
}
