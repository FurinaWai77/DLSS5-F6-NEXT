#pragma once

void CheckApmiRawCopyViews(ID3D11Device* device, ID3D11DeviceContext* context)
{
    std::array<UINT, 16> image{};
    for (UINT index = 0; index < image.size(); ++index) image[index] = 100 + index;
    constexpr UINT expectedBytes = 8 * sizeof(UINT);
    struct Shape { DXGI_FORMAT format; D3D11_RESOURCE_MISC_FLAG misc; UINT stride, first, count; };
    const Shape shapes[]{
        {DXGI_FORMAT_R32_UINT, {}, 0, 4, 8},
        {DXGI_FORMAT_UNKNOWN, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16, 1, 2},
        {DXGI_FORMAT_R32_TYPELESS, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0, 4, 8},
    };
    for (const auto& shape : shapes)
    {
        const D3D11_BUFFER_DESC desc{sizeof(image), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, UINT(shape.misc), shape.stride};
        D3D11_SUBRESOURCE_DATA data{image.data(), 0, 0};
        ComPtr<ID3D11Buffer> original;
        Hr(device->CreateBuffer(&desc, &data, original.GetAddressOf()));
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = shape.format;
        if (shape.misc == D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS)
        {
            view.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
            view.BufferEx = {shape.first, shape.count, D3D11_BUFFEREX_SRV_FLAG_RAW};
        }
        else
        {
            view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
            view.Buffer.FirstElement = shape.first;
            view.Buffer.NumElements = shape.count;
        }
        ComPtr<ID3D11ShaderResourceView> originalView;
        Hr(device->CreateShaderResourceView(original.Get(), &view, originalView.GetAddressOf()));
        const auto source = gimi::Dx11ApmiCopySource::Raw(device, originalView.Get());
        gimi::Dx11ApmiCopyTarget target;
        Check(source.Bytes() == expectedBytes && source.Allocate(device, target), "Use exact raw, typed or structured SRV window");
        source.Submit(context, target);
        const D3D11_BUFFER_DESC stagingDesc{expectedBytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
        ComPtr<ID3D11Buffer> staging;
        Hr(device->CreateBuffer(&stagingDesc, nullptr, staging.GetAddressOf()));
        context->CopyResource(staging.Get(), target.buffer.Get());
        D3D11_MAPPED_SUBRESOURCE copied{};
        Hr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &copied));
        const auto* actual = static_cast<const UINT*>(copied.pData);
        const bool exact = std::equal(actual, actual + 8, image.begin() + 4);
        context->Unmap(staging.Get(), 0);
        Check(exact, "Copy only the native view bytes, never its prefix or tail");
        if (shape.format == DXGI_FORMAT_R32_UINT)
        {
            view.Format = DXGI_FORMAT_R16_UINT;
            view.Buffer.FirstElement = 1;
            view.Buffer.NumElements = 4;
            ComPtr<ID3D11ShaderResourceView> misaligned;
            Hr(device->CreateShaderResourceView(original.Get(), &view, misaligned.GetAddressOf()));
            Check(!gimi::Dx11ApmiCopySource::Raw(device, misaligned.Get()), "Refuse an unaligned raw byte window");
        }
    }
    std::cout << "PASS APMI exact typed, structured and raw SRV windows\n";
}

struct ApmiVertexFixture
{
    struct Version
    {
        gimi::Binding binding;
        gimi::Dx11ApmiCopySource source;
        gimi::Dx11ApmiCopyTarget target;
    };
    ID3D11Device* device = nullptr;
    gimi::Dx11LeaseView output;
    std::array<Version, 4> copies{};
    std::size_t count = 0;
    const Version* Resolve(gimi::Binding binding) const noexcept
    {
        for (std::size_t index = 0; index < count; ++index)
            if (copies[index].binding == binding) return &copies[index];
        return nullptr;
    }
    static bool Prepare(void* context, gimi::Target, gimi::Binding source, gimi::Id, gimi::Binding& result) noexcept
    {
        auto& fixture = *static_cast<ApmiVertexFixture*>(context);
        if (fixture.count == fixture.copies.size()) return false;
        const Version* old = fixture.Resolve(source);
        const bool typed = source == fixture.output.binding;
        if (!old && !typed) return false;
        const auto input = gimi::Dx11ApmiCopySource::Vertex(fixture.device,
            typed ? fixture.output.buffer : old->target.buffer.Get(), typed ? fixture.output.uav : nullptr, source.byteSize);
        auto& next = fixture.copies[fixture.count];
        if (!input || !input.Allocate(fixture.device, next.target)) return false;
        next.source = input;
        next.binding = {100 + fixture.count++, 0, source.generation, gimi::ApmiVertexStride, 0, 0, input.Bytes()};
        result = next.binding;
        return true;
    }
};

void CheckApmiVertexCopies(ID3D11Device* device, ID3D11DeviceContext* context, const std::filesystem::path& directory)
{
    gimi::LoadRequest request;
    request.root = directory;
    request.files = {"copy-vertices.ini"};
    const auto loaded = gimi::LoadConfig(request);
    Check(bool(loaded), "Load APMI ordered copy declarations");
    gimi::CompileRequest compile;
    compile.config = loaded.config;
    compile.entries = {"commandlistpublish"};
    const auto plan = gimi::CompilePlan(compile);
    Check(bool(plan), "Compile APMI copy order");
    const auto files = gimi::PreloadResources(plan.plan);
    Check(bool(files), "Preload APMI copy destinations without fictitious buffers");
    const auto prepared = gimi::CreateDx11Resources(files.files, device, 1, 1);
    Check(bool(prepared), "Prepare F6 static output; copy destinations initially null");
    gimi::CommandState state(plan.plan);
    Check(prepared.resources->Initialize(state), "Initialize APMI command state");

    ApmiVertexFixture fixture;
    fixture.device = device;
    for (gimi::Id id = 0; id < plan.plan->Resources().size(); ++id)
    {
        const auto& spec = plan.plan->Resources()[id];
        gimi::Dx11LeaseView view;
        Check(prepared.resources->Get(id, view), "Get declared resource");
        if (spec.kind == gimi::ResourceKind::WritableTypedBuffer) fixture.output = view;
        else Check(!view.buffer && !view.binding.object, "No copy history exists before the first producer");
    }
    Check(fixture.output.uav && !gimi::Dx11ApmiCopySource::Vertex(device, fixture.output.buffer, fixture.output.uav, 39),
          "Reject incomplete 40-byte vertex record");
    Check(!gimi::Dx11ApmiCopySource::Vertex(device, fixture.output.buffer, fixture.output.uav, 40),
          "Reject producer range inconsistent with its view");
    gimi::CommandQueries queries;
    queries.context = &fixture;
    queries.prepareBufferCopy = ApmiVertexFixture::Prepare;
    gimi::DrawContext draw;
    draw.physicalCall = gimi::PhysicalDrawCall::DrawIndexed;
    const gimi::ProgramInvocation entry{plan.plan->Entries().front(), {}};
    const auto refused = state.PrepareDraw(&entry, 1, draw, {});
    Check(!refused && !fixture.count, "No semantic commit or fake history without native copy capability");

    gimi::Binding current, previous;
    for (const float value : {3.0f, -2.0f})
    {
        const float color[]{value, 0, 0, 0};
        context->ClearUnorderedAccessViewFloat(fixture.output.uav, color);
        const auto tape = state.PrepareDraw(&entry, 1, draw, queries);
        Check(bool(tape), "Prepare ordered copy batch");
        for (unsigned index = 0; index < tape.batch.count; ++index)
        {
            const auto& action = tape.batch.actions[index];
            if (action.op == gimi::ActionOp::CopyBuffer)
            {
                const auto* copy = fixture.Resolve(action.binding);
                Check(copy && copy->target.buffer && !copy->target.srv, "Retain exact vertex copy owner");
                copy->source.Submit(context, copy->target);
            }
            else if (action.op == gimi::ActionOp::Bind && action.destination.kind == gimi::TargetKind::VertexBuffer)
            {
                const auto* copy = fixture.Resolve(action.binding);
                Check(copy && (action.destination.index == 0 || action.destination.index == 3), "Exact APMI IA slot and copy lease");
                auto* buffer = copy->target.buffer.Get();
                context->IASetVertexBuffers(action.destination.index, 1, &buffer, &action.binding.stride, &action.binding.offset);
                (action.destination.index == 0 ? current : previous) = action.binding;
            }
        }
        Check(current.object && previous.object && current.object != previous.object, "Distinct IA bindings on every frame");
        for (const auto& expectedSlot : {std::pair{0u, current}, std::pair{3u, previous}})
        {
            ComPtr<ID3D11Buffer> bound;
            UINT stride = 0, offset = 0;
            context->IAGetVertexBuffers(expectedSlot.first, 1, bound.GetAddressOf(), &stride, &offset);
            const auto* copy = fixture.Resolve(expectedSlot.second);
            Check(copy && bound.Get() == copy->target.buffer.Get() && stride == 40 && !offset, "DX11 has the exact current/previous IA binding");
            ID3D11Buffer* none = nullptr;
            context->IASetVertexBuffers(expectedSlot.first, 1, &none, &stride, &offset);
        }
        state.Accept();
    }
    Check(fixture.count == 4, "No extra, skipped or in-place copy");
    ComPtr<ID3D11Device5> device5;
    ComPtr<ID3D11DeviceContext4> context4;
    Hr(device->QueryInterface(IID_PPV_ARGS(&device5)));
    Hr(context->QueryInterface(IID_PPV_ARGS(&context4)));
    ComPtr<ID3D11Fence> fence;
    Hr(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    const std::array<float, 4> expected{3.0f, 3.0f, 3.0f, -2.0f};
    const D3D11_BUFFER_DESC readback{80, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    std::array<ComPtr<ID3D11Buffer>, 4> staging;
    for (std::size_t index = 0; index < staging.size(); ++index)
    {
        Hr(device->CreateBuffer(&readback, nullptr, staging[index].GetAddressOf()));
        context->CopyResource(staging[index].Get(), fixture.copies[index].target.buffer.Get());
    }
    Hr(context4->Signal(fence.Get(), 1));
    context->Flush();
    for (std::size_t index = 0; index < staging.size(); ++index)
    {
        D3D11_MAPPED_SUBRESOURCE pixels{};
        Hr(context->Map(staging[index].Get(), 0, D3D11_MAP_READ, 0, &pixels));
        const auto* values = static_cast<const float*>(pixels.pData);
        const bool exact = std::all_of(values, values + 20, [&](float value) { return value == expected[index]; });
        context->Unmap(staging[index].Get(), 0);
        Check(exact, "Read the original first-frame seed and second-frame current/previous independently");
    }
    const auto deadline = GetTickCount64() + 10000;
    while (fence->GetCompletedValue() < 1 && GetTickCount64() < deadline) SwitchToThread();
    Check(fence->GetCompletedValue() == 1, "Copy owners survive the final readback fence");
    std::cout << "PASS APMI 40-byte vertex copies: first-frame seed and second-frame retained previous\n";
}
