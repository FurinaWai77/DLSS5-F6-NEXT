#pragma once

struct MaterialPipelineOwner final : gimi::Dx11PipelineOwner {};

struct MaterialPacketOwner final : gimi::Dx11ApmiDrawSource, gimi::Dx11ResourceProvider, gimi::Dx11DrawOwner
{
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    std::shared_ptr<const gimi::Dx11StaticResources> statics;
    gimi::Dx11LeaseView index;
    std::array<gimi::Dx11RetainedBinding, 2> vertices;
    std::shared_ptr<const gimi::Dx11ExecutionLease> pending;
    ID3D11PixelShader *scene = nullptr, *native = nullptr;
    ID3D11Buffer* constants = nullptr;
    ComPtr<ID3D11Buffer> assembled;
    ComPtr<ID3D11ShaderResourceView> firstTexture;
    unsigned calls = 0, originalCalls = 0, reservations = 0;
    bool internal = false, exact = true, submitted = false, historyUnbound = false;

    std::uint64_t ApmiFrame() const noexcept override { return 1; }
    std::uint64_t ApmiPresentedFrame() const noexcept override { return 0; }
    std::uint64_t ApmiResourceGap() const noexcept override { return 0; }
    bool ApmiPalette(gimi::Id, gimi::ApmiBoneMask&) const noexcept override { return false; }
    std::shared_ptr<const gimi::Dx11ApmiCopyTarget> ApmiMorph(gimi::Binding) const noexcept override { return {}; }
    bool ApmiVertex(gimi::Id, gimi::Dx11RetainedBinding&) const noexcept override { return false; }
    bool AcquireApmiVertex(gimi::Id, UINT, gimi::Dx11RetainedBinding&) noexcept override { return false; }
    bool ResolveApmiVertex(gimi::Binding binding, gimi::Dx11RetainedBinding& out) const noexcept override
    {
        for (const auto& vertex : vertices) if (binding == vertex.value.binding) { out = vertex; return true; }
        return false;
    }
    bool StableForInvocation(const gimi::Dx11PipelineBinding&) const noexcept override { return true; }
    bool RetainVertexRead(ID3D11Resource*, ID3D11ShaderResourceView*, gimi::Dx11VertexReadLease&) const noexcept override { return false; }
    bool CurrentBinding(gimi::Target target, gimi::Binding& out) const noexcept override
    {
        out = {};
        if (target == gimi::Target{gimi::TargetKind::IndexBuffer, 0}) { out = index.binding; return true; }
        if (target.kind != gimi::TargetKind::VertexBuffer) return target.kind == gimi::TargetKind::PixelTexture;
        if (target.index == 0) out = vertices[0].value.binding;
        return true;
    }
    bool ResolveGame(gimi::Binding, gimi::Dx11RetainedBinding&) const noexcept override { return false; }
    bool Indices(const gimi::Dx11LeaseView& lease, DXGI_FORMAT format, UINT offset, UINT first, UINT count,
                 gimi::IndexWindow& out) const noexcept override
    { return statics->Indices(lease, format, offset, first, count, out); }
    bool Current(ID3D11Device* actual, ID3D11DeviceContext* immediate, const gimi::DrawEpochs&) const noexcept override
    { return actual == device && immediate == context; }
    bool Reserve(std::shared_ptr<const gimi::Dx11ExecutionLease> lease, std::uint64_t& ticket) noexcept override
    {
        if (pending || lease->UsesRasterBatch()) return false;
        pending = std::move(lease); ticket = ++reservations; submitted = false; return true;
    }
    bool Extend(std::uint64_t, std::uint64_t) noexcept override { return false; }
    bool Commit(std::uint64_t ticket) noexcept override { return pending && ticket == reservations; }
    bool Finish(std::uint64_t ticket, gimi::Dx11ExecutionOutcome outcome) noexcept override
    { return submitted = pending && ticket == reservations && outcome == gimi::Dx11ExecutionOutcome::Submitted; }
    bool EnterInternal(ID3D11DeviceContext*, std::uint64_t& token) noexcept override { return internal = (token = 1) != 0; }
    bool InternalActive(ID3D11DeviceContext*) const noexcept override { return internal; }
    void LeaveInternal(ID3D11DeviceContext*, std::uint64_t) noexcept override { internal = false; }
    gimi::Dx11RasterResult SubmitRaster(ID3D11DeviceContext* immediate, const gimi::Dx11RasterCommand& command) noexcept override
    {
        ComPtr<ID3D11PixelShader> pixel;
        ComPtr<ID3D11Buffer> vs, ps;
        immediate->PSGetShader(&pixel, nullptr, nullptr);
        immediate->VSGetConstantBuffers(2, 1, &vs);
        immediate->PSGetConstantBuffers(2, 1, &ps);
        exact &= pending && internal && vs == ps;
        if (historyUnbound)
        {
            ComPtr<ID3D11Buffer> history;
            UINT stride = 0, offset = 0;
            immediate->IAGetVertexBuffers(gimi::DispatchHistoryVertexSlot, 1, &history, &stride, &offset);
            exact &= !offset && (command.originalBoundary ? !history && !stride :
                history.Get() == vertices[1].value.buffer && stride == gimi::ApmiVertexStride);
        }
        if (command.originalBoundary)
        {
            ++originalCalls;
            exact &= pixel.Get() == native && vs.Get() == constants;
        }
        else
        {
            ComPtr<ID3D11ShaderResourceView> texture;
            immediate->PSGetShaderResources(0, 1, &texture);
            exact &= pixel.Get() == scene && vs && vs.Get() != constants && texture;
            if (!calls) { firstTexture = texture; assembled = vs; }
            if (calls == 1) exact &= texture != firstTexture;
            exact &= vs == assembled;
            ++calls;
        }
        command.InvokeOriginal(immediate);
        return {true, true, true};
    }
};

void CheckOriginalBodyPacket(ID3D11Device* device, ID3D11DeviceContext* context, gimi::CommandState& state,
    const std::shared_ptr<const gimi::Dx11StaticResources>& statics, const std::shared_ptr<const gimi::BufferComputeLibrary>& library,
    bool historyUnbound)
{
    using namespace gimi;
    const auto& plan = *library->plan;
    const auto id = [](const auto& entries, std::string_view name) {
        const auto found = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) { return LowerAscii(entry.name) == name; });
        if (found == entries.end()) throw std::runtime_error("original body declaration missing: " + std::string(name));
        return static_cast<Id>(found - entries.begin());
    };
    const Id body = id(plan.Programs(), "customshader\\apmi_77ef0c30c6fe\\apmibodysurfacefixcameraaux");
    const Id position = id(plan.Resources(), "resource\\apmi_77ef0c30c6fe\\_9c811314_0_10638_position");
    const auto found = std::find_if(plan.Computes().begin(), plan.Computes().end(), [&](const auto& spec) { return spec.apmiPosition == position; });
    Require(found != plan.Computes().end(), "original body Skin producer missing");
    Dx11LeaseView output;
    Require(statics->Get(found->output, output), "original body scalar output missing");
    MaterialPacketOwner owner;
    owner.device = device; owner.context = context; owner.statics = statics; owner.historyUnbound = historyUnbound;
    Require(statics->Get(id(plan.Resources(), "resource\\apmi_77ef0c30c6fe\\_9c811314_0_10638_index"), owner.index), "original Body index missing");
    const auto source = Dx11ApmiCopySource::Vertex(device, output.buffer, output.uav, output.binding.byteSize);
    for (unsigned index = 0; index < owner.vertices.size(); ++index)
    {
        auto copy = std::make_shared<Dx11ApmiCopyTarget>();
        Require(source && source.Allocate(device, *copy), "allocate synthetic pose for the original Body mesh");
        auto& vertex = owner.vertices[index];
        vertex.value.buffer = copy->buffer.Get(); vertex.value.resource = vertex.value.buffer;
        auto& identity = vertex.value.identity;
        identity.knowledge = Knowledge::Known; identity.origin = ResourceOrigin::Custom; identity.kind = IdentityKind::Buffer;
        identity.object = (1ull << 48) + index; identity.deviceGeneration = identity.descriptorGeneration = identity.contentGeneration = 1;
        identity.gpuOrdered = true;
        copy->buffer->GetDesc(&identity.buffer);
        vertex.value.binding = {identity.object, 0, 1, ApmiVertexStride, 0, 0, source.Bytes()};
        vertex.apmiVertex = {copy, index ? found->apmiPrevious : position, found->output, 1, index != 0};
        Require(state.InitializeResource(vertex.apmiVertex.resource, vertex.value.binding), "seed synthetic pose bindings");
    }
    constexpr char vsSource[] = R"(
struct V { float4 p:SV_Position; float4 a:TEXCOORD0; float4 b:TEXCOORD1; float4 c:TEXCOORD2;
float4 d:TEXCOORD3; float4 e:TEXCOORD4; float4 f:TEXCOORD5; float4 g:TEXCOORD7; float4 h:TEXCOORD10; float4 i:TEXCOORD8; };
#ifdef APMI_TEST_HISTORY
V main(float position:POSITION,float previous:PREVIOUS) { float value = position + previous;
#else
V main(float position:POSITION) { float value = position;
#endif
V v; v.p=float4(2,2,2,1); v.a=v.b=v.c=v.d=v.e=v.f=v.g=v.h=v.i=value; return v; }
)";
    const auto historySource = std::string("#define APMI_TEST_HISTORY\n") + vsSource;
    const auto vsCode = ShaderCode(historyUnbound ? historySource.c_str() : vsSource, "main", "vs_5_0");
    const auto psCode = ShaderCode("float4 main():SV_Target0{return 0;}", "main", "ps_5_0");
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    constexpr D3D11_INPUT_ELEMENT_DESC elements[]{
        {"POSITION", 0, DXGI_FORMAT_R32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"PREVIOUS", 0, DXGI_FORMAT_R32_FLOAT, DispatchHistoryVertexSlot, 36, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    const UINT elementCount = historyUnbound ? 2 : 1;
    Require(SUCCEEDED(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs)) &&
        SUCCEEDED(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &ps)) &&
        SUCCEEDED(device->CreateInputLayout(elements, elementCount, vsCode->GetBufferPointer(), vsCode->GetBufferSize(), &layout)), "create synthetic native pipeline");
    constexpr std::uint64_t vsHash = 0x4943, psHash = 0x3412d778adf96887;
    const auto material = std::find_if(library->materials.begin(), library->materials.end(), [](const auto& entry) { return entry.Matches(psHash, 2); });
    Require(material != library->materials.end(), "find original CameraAux material");
    owner.scene = material->pixel.Get(); owner.native = ps.Get();
    Material host{};
    auto constants = Buffer(device, sizeof(host), D3D11_BIND_CONSTANT_BUFFER, host.data());
    owner.constants = constants.Get();
    context->ClearState();
    context->VSSetShader(vs.Get(), nullptr, 0); context->PSSetShader(ps.Get(), nullptr, 0);
    context->VSSetConstantBuffers(2, 1, &owner.constants); context->PSSetConstantBuffers(2, 1, &owner.constants);
    context->IASetInputLayout(layout.Get()); context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto& nativeVertex = owner.vertices[0].value;
    context->IASetVertexBuffers(0, 1, &nativeVertex.buffer, &nativeVertex.binding.stride, &nativeVertex.binding.offset);
    context->IASetIndexBuffer(owner.index.buffer, static_cast<DXGI_FORMAT>(owner.index.binding.format), 0);
    std::array<ComPtr<ID3D11RenderTargetView>, 5> targets;
    ID3D11RenderTargetView* views[5]{};
    for (unsigned index = 0; index < targets.size(); ++index)
    {
        const D3D11_TEXTURE2D_DESC description{1, 1, 1, 1, index == 4 ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT,
            {1,0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
        ComPtr<ID3D11Texture2D> texture;
        Require(SUCCEEDED(device->CreateTexture2D(&description, nullptr, &texture)) &&
            SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, &targets[index])), "create five scene MRTs");
        views[index] = targets[index].Get();
    }
    context->OMSetRenderTargets(5, views, nullptr);
    LayoutRequest layoutRequest;
    layoutRequest.contract = 1; layoutRequest.vertexShaderHash = vsHash; layoutRequest.strides[0] = ApmiVertexStride;
    layoutRequest.elements = {{"POSITION", 0, 0, 0, DXGI_FORMAT_R32_FLOAT}};
    if (historyUnbound)
    {
        layoutRequest.replacementOnlySlots = 1u << DispatchHistoryVertexSlot;
        layoutRequest.elements.push_back({"PREVIOUS", 0, DispatchHistoryVertexSlot, 36, DXGI_FORMAT_R32_FLOAT});
    }
    const auto contract = CompileLayout(std::move(layoutRequest));
    Require(bool(contract), "qualify synthetic Body input layout");
    const ProgramInvocation invocation{body, {}};
    Dx11VertexInputs vsInputs; vsInputs.qualified = true;
    dxbc::PixelBindings psInputs; psInputs.qualified = true;
    Dx11ExecutionRequest request;
    request.enabled = true; request.device = device; request.context = context; request.commands = &state;
    request.programs = &invocation; request.programCount = 1; request.requiredProgram = body;
    request.draw.indexCount = historyUnbound ? 0 : 3; request.draw.physicalCall = PhysicalDrawCall::DrawIndexed;
    request.pipeline.owner = std::make_shared<MaterialPipelineOwner>(); request.pipeline.layout = contract.layout;
    request.pipeline.inputLayout = layout.Get(); request.pipeline.vertexShader = vs.Get(); request.pipeline.pixelShader = ps.Get();
    request.pipeline.vertexIdentity = {Knowledge::Known, vsHash, 8, 1}; request.pipeline.pixelIdentity = {Knowledge::Known, psHash, 9, 1};
    request.pipeline.qualified = contract.layout->Qualify(10, 1, elements, elementCount, request.pipeline.vertexIdentity);
    request.pipeline.epochs = {1,1,1,1,1}; request.pipeline.vertexInputs = &vsInputs; request.pipeline.pixelInputs = &psInputs;
    request.pipeline.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST; request.pipeline.iniParameterSlotUnused = true;
    request.statics = statics; request.resources = &owner; request.owner = &owner; request.apmiShaders = library; request.apmi = &owner;
    request.useRasterBatch = true;
    request.queries.context = &owner;
    request.queries.readBinding = +[](void* raw, Target target, Binding& binding) noexcept {
        return static_cast<MaterialPacketOwner*>(raw)->CurrentBinding(target, binding);
    };
    request.original = +[](ID3D11DeviceContext* immediate, UINT count, UINT first, INT base) { immediate->DrawIndexed(count, first, base); };
    const auto capacity = plan.Limits().actions;
    auto parameters = statics->Files()->Parameters().required ? std::make_shared<Dx11ParameterFlights>(device, statics, capacity, 1) : nullptr;
    Dx11Executor executor(capacity, 1, device, statics, std::move(parameters));
    const auto execute = [&] { return executor.Execute(request); };
    const auto rejects = [&](const Dx11ExecutionResult& result, Dx11ExecutionError expected) {
        if (result.error != expected) throw std::runtime_error("Body preflight: " + std::to_string(unsigned(result.error)) + "/" +
            std::to_string(unsigned(result.prepared.error)) + ": " + (result.failureReason ? result.failureReason : "unexpected reason"));
        Require(!result.consumed && !owner.pending && !owner.calls && !owner.reservations, "rejected Body preflight issued no GPU work");
    };
    --request.pipeline.pixelIdentity.hash;
    rejects(execute(), Dx11ExecutionError::PixelMaterial);
    request.pipeline.pixelIdentity.hash = psHash;
    context->OMSetRenderTargets(4, views, nullptr);
    rejects(execute(), Dx11ExecutionError::PixelMaterial);
    context->OMSetRenderTargets(5, views, nullptr);
    auto shortConstants = Buffer(device, 16, D3D11_BIND_CONSTANT_BUFFER, nullptr);
    auto* shortWindow = shortConstants.Get();
    context->VSSetConstantBuffers(2, 1, &shortWindow);
    rejects(execute(), Dx11ExecutionError::PixelMaterial);
    context->VSSetConstantBuffers(2, 1, &owner.constants);
    const auto result = execute();
    if (!result) throw std::runtime_error("Body draw: " + std::to_string(unsigned(result.error)) + "/" + std::to_string(unsigned(result.prepared.error)) +
        ": " + (result.failureReason ? result.failureReason : result.bindingReadFailure ? result.bindingReadFailure : "unexpected reason"));
    Require(result.consumed && result.originalCalled && owner.exact && owner.calls == 8 && owner.originalCalls == 1 && owner.submitted && owner.pending,
        "run eight original Body subdraws with scoped PS/CB/textures, then the native draw with restored state");
    ComPtr<ID3D11ShaderResourceView> restored;
    context->PSGetShaderResources(0, 1, &restored);
    Require(!restored, "restore native PS texture after Body scope");
    if (historyUnbound)
    {
        ComPtr<ID3D11Buffer> history;
        UINT stride = 0, offset = 0;
        context->IAGetVertexBuffers(DispatchHistoryVertexSlot, 1, &history, &stride, &offset);
        Require(!history && !stride && !offset, "restore initially unbound vb3 after original Body tape");
    }
    const auto busy = execute();
    Require(busy.error == Dx11ExecutionError::Busy && !busy.consumed, "do not reuse a submitted Body material flight");
    ComPtr<ID3D11Device5> device5;
    ComPtr<ID3D11DeviceContext4> queue;
    ComPtr<ID3D11Fence> fence;
    Require(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&device5))) && SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&queue))) &&
        SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) && SUCCEEDED(queue->Signal(fence.Get(), 1)), "seal actual Body queue");
    const auto staging = Buffer(device, sizeof(host), 0, nullptr);
    context->CopyResource(staging.Get(), owner.assembled.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read actual Body packet material");
    const auto defaults = ReadBody(plan.ApmiMaterials()[material - library->materials.begin()].defaults);
    const auto expected = Assemble(host, &defaults);
    const bool exact = std::memcmp(mapped.pData, expected.data(), sizeof(host)) == 0;
    context->Unmap(staging.Get(), 0);
    Require(exact && fence->GetCompletedValue() == 1, "Body material matches defaults after actual queue retirement");
    owner.pending.reset();
    context->ClearState();
    std::cout << (historyUnbound ? "PASS original Body tape: 8 real subdraws bind previous pose at vb3 and restore the native null slot (synthetic native pipeline)\n" :
        "PASS original Body tape: 8 indexed subdraws, PS/CB/DDS scope, native restore, hash/MRT rejection and queue retirement (synthetic native pipeline)\n");
}
