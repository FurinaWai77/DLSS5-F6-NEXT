// Read caller graphics and compute root constants with no rebind after the filter.
// The compute dispatch consumes both the draw's 1x1 RT and the actual SR input.
struct Downstream
{
    ComPtr<ID3D12RootSignature> gfx, compute;
    ComPtr<ID3D12PipelineState> gfxPso, computePso;
    ComPtr<ID3D12Resource> rt, values, result;
    ComPtr<ID3D12DescriptorHeap> rtHeap, heap;
    D3D12_VIEWPORT viewport{0, 0, 1, 1, 0, 1};
    D3D12_RECT scissor{0, 0, 1, 1};
    ComPtr<ID3DBlob> Shader(const char *text, const char *profile)
    {
        ComPtr<ID3DBlob> blob, error;
        const auto hr =
            D3DCompile(text, std::strlen(text), nullptr, nullptr, nullptr, "main", profile, 0, 0, &blob, &error);
        if (FAILED(hr) && error)
            std::fprintf(stderr, "%s\n", static_cast<char *>(error->GetBufferPointer()));
        Hr(hr);
        return blob;
    }
    static void Transition(ID3D12GraphicsCommandList *list, ID3D12Resource *r, D3D12_RESOURCE_STATES before,
                           D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {r, 0, before, after};
        list->ResourceBarrier(1, &b);
    }
    explicit Downstream(Host &h)
    {
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0, 0, 2};
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {1, &range};
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        const auto signature = [&](UINT n, ID3D12RootSignature **output) {
            D3D12_ROOT_SIGNATURE_DESC desc{n, params};
            ComPtr<ID3DBlob> data;
            Hr(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &data, nullptr));
            Hr(h.device->CreateRootSignature(0, data->GetBufferPointer(), data->GetBufferSize(), IID_PPV_ARGS(output)));
        };
        signature(1, gfx.GetAddressOf());
        signature(3, compute.GetAddressOf());
        const auto vs = Shader("float4 main(uint v:SV_VertexID):SV_Position {return "
                               "float4(float2((v<<1)&2,v&2)*float2(2,-2)+float2(-1,1),0,1);}",
                               "vs_5_0");
        const auto ps = Shader("cbuffer A{uint a;uint b;} uint main():SV_Target{return a+b;}", "ps_5_0");
        const auto cs = Shader("cbuffer A{uint a;uint b;} Texture2D<uint> g:register(t0);Texture2D<float4> "
                               "c:register(t1);RWByteAddressBuffer o:register(u0);[numthreads(1,1,1)] void "
                               "main(){o.Store(0,g[uint2(0,0)]+a+b);o.Store(4,(uint)round(c[uint2(0,0)].r*255));}",
                               "cs_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC gp{};
        gp.pRootSignature = gfx.Get();
        gp.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        gp.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        gp.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        gp.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        gp.RasterizerState.DepthClipEnable = TRUE;
        gp.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        gp.SampleMask = UINT_MAX;
        gp.SampleDesc.Count = 1;
        gp.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        gp.NumRenderTargets = 1;
        gp.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
        Hr(h.device->CreateGraphicsPipelineState(&gp, IID_PPV_ARGS(&gfxPso)));
        D3D12_COMPUTE_PIPELINE_STATE_DESC cp{};
        cp.pRootSignature = compute.Get();
        cp.CS = {cs->GetBufferPointer(), cs->GetBufferSize()};
        Hr(h.device->CreateComputePipelineState(&cp, IID_PPV_ARGS(&computePso)));
        D3D12_HEAP_PROPERTIES props{};
        props.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC tex{};
        tex.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        tex.Width = tex.Height = tex.DepthOrArraySize = tex.MipLevels = tex.SampleDesc.Count = 1;
        tex.Format = DXGI_FORMAT_R32_UINT;
        tex.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        Hr(h.device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &tex, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                             nullptr, IID_PPV_ARGS(&rt)));
        tex = {};
        tex.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        tex.Width = 8;
        tex.Height = tex.DepthOrArraySize = tex.MipLevels = tex.SampleDesc.Count = 1;
        tex.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        tex.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Hr(h.device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &tex, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                             nullptr, IID_PPV_ARGS(&values)));
        tex.Flags = D3D12_RESOURCE_FLAG_NONE;
        props.Type = D3D12_HEAP_TYPE_READBACK;
        Hr(h.device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &tex, D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, IID_PPV_ARGS(&result)));
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        Hr(h.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtHeap)));
        h.device->CreateRenderTargetView(rt.Get(), nullptr, rtHeap->GetCPUDescriptorHandleForHeapStart());
        hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        Hr(h.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)));
        auto addr = heap->GetCPUDescriptorHandleForHeapStart();
        h.device->CreateShaderResourceView(rt.Get(), nullptr, addr);
        addr.ptr += h.device->GetDescriptorHandleIncrementSize(hd.Type);
        D3D12_SHADER_RESOURCE_VIEW_DESC colorView{};
        colorView.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        colorView.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        colorView.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        colorView.Texture2D.MipLevels = 1;
        h.device->CreateShaderResourceView(h.color.Get(), &colorView, addr);
    }
    void Bind(Host &h, UINT frame)
    {
        auto *l = h.list.Get();
        auto *raw = heap.Get();
        l->SetDescriptorHeaps(1, &raw);
        l->SetComputeRootSignature(compute.Get());
        l->SetComputeRootDescriptorTable(1, heap->GetGPUDescriptorHandleForHeapStart());
        l->SetComputeRootUnorderedAccessView(2, values->GetGPUVirtualAddress());
        l->SetComputeRoot32BitConstant(0, 111, 0);
        l->SetComputeRoot32BitConstant(0, frame, 1);
        l->SetGraphicsRootSignature(gfx.Get());
        l->SetGraphicsRoot32BitConstant(0, 17, 0);
        l->SetGraphicsRoot32BitConstant(0, 42, 1);
        l->SetPipelineState(gfxPso.Get());
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        l->RSSetViewports(1, &viewport);
        l->RSSetScissorRects(1, &scissor);
        const auto rtv = rtHeap->GetCPUDescriptorHandleForHeapStart();
        l->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    }
    void Consume(Host &h)
    {
        auto *l = h.list.Get();
        l->DrawInstanced(3, 1, 0, 0);
        Transition(l, rt.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        l->SetPipelineState(computePso.Get());
        l->Dispatch(1, 1, 1);
        Transition(l, rt.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        Transition(l, values.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        l->CopyBufferRegion(result.Get(), 0, values.Get(), 0, 8);
        Transition(l, values.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
    void Verify(Host &h, UINT frame)
    {
        UINT *data;
        Hr(result->Map(0, nullptr, reinterpret_cast<void **>(&data)));
        unsigned char *pixel;
        Hr(h.readback->Map(0, nullptr, reinterpret_cast<void **>(&pixel)));
        Check(data[0] == 170 + frame && data[1] == pixel[0],
              "restored graphics draw and compute dispatch read same-list pixel");
        result->Unmap(0, nullptr);
        h.readback->Unmap(0, nullptr);
    }
};
