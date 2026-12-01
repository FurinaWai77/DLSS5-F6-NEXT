#pragma once

struct ApmiCallerDispatch
{
    inline static ApmiCallerDispatch* active = nullptr;
    ID3D11ComputeShader* shader = nullptr;
    ID3D11ShaderResourceView* input = nullptr;
    ID3D11UnorderedAccessView* output = nullptr;
    ID3D11Buffer* palette = nullptr;
    ID3D11Buffer* staging = nullptr;
    unsigned calls = 0;
    bool restored = false;
    static void STDMETHODCALLTYPE Call(ID3D11DeviceContext* context, UINT x, UINT y, UINT z) noexcept
    {
        auto& caller = *active;
        ++caller.calls;
        ComPtr<ID3D11ComputeShader> shader;
        ComPtr<ID3D11ShaderResourceView> input, map;
        ComPtr<ID3D11UnorderedAccessView> output;
        context->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
        context->CSGetShaderResources(10, 1, input.GetAddressOf());
        context->CSGetShaderResources(14, 1, map.GetAddressOf());
        context->CSGetUnorderedAccessViews(2, 1, output.GetAddressOf());
        caller.restored = shader.Get() == caller.shader && input.Get() == caller.input && !map &&
            output.Get() == caller.output && x == 3 && y == 2 && z == 1;
        context->Dispatch(x, y, z);
        context->CopyResource(caller.staging, caller.palette);
    }
};

struct ApmiTapeQueries
{
    ID3D11Device* device = nullptr;
    ID3D11ShaderResourceView* input = nullptr;
    gimi::Binding original;
    gimi::Dx11ApmiDispatch& packet;
    float filter = 0;
    ID3D11ShaderResourceView* morphInput = nullptr;
    gimi::Binding morph;
    std::uint64_t firstObject = 501;
    static bool Read(void* owner, gimi::Target slot, gimi::Binding& binding) noexcept
    {
        const auto& self = *static_cast<ApmiTapeQueries*>(owner);
        if (slot.kind != gimi::TargetKind::ComputeTexture || (slot.index != 2 && slot.index != 0)) return false;
        binding = slot.index == 0 && self.morphInput ? self.morph : self.original;
        return true;
    }
    static bool Filter(void* owner, const gimi::Plan&, const gimi::MatchQuery& query, float& value) noexcept
    {
        const auto& self = *static_cast<ApmiTapeQueries*>(owner);
        if (query.target != gimi::Target{gimi::TargetKind::ComputeTexture, 2} || query.binding != self.original) return false;
        value = self.filter;
        return true;
    }
    static bool Copy(void* owner, gimi::Target slot, gimi::Binding original, gimi::Id resource, gimi::Binding& next) noexcept
    {
        auto& self = *static_cast<ApmiTapeQueries*>(owner);
        const bool morph = slot.index == 0 && self.morphInput;
        if (original != (morph ? self.morph : self.original)) return false;
        const auto id = self.firstObject + self.packet.Copies().size();
        return self.packet.AddCopy(self.device, slot, resource, original, morph ? self.morphInput : self.input, id, next);
    }
};

void CheckInstalledApmiAttachShape(ID3D11Device* device, ID3D11DeviceContext* context, bool rawPose)
{
    wchar_t path[32768]{};
    const auto length = GetEnvironmentVariableW(L"F6_TEST_APMI_ATTACH_HLSL", path, static_cast<DWORD>(std::size(path)));
    if (!length) return;
    Check(length < std::size(path), "APMI test shader path length");
    const auto directory = std::filesystem::current_path() / "apmi-attach";
    std::filesystem::create_directories(directory);
    std::filesystem::copy_file(path, directory / "Attach.hlsl", std::filesystem::copy_options::overwrite_existing);
    {
        constexpr std::array<UINT, 4> map{2, 0, UINT_MAX, 1};
        std::ofstream data(directory / "map.buf", std::ios::binary);
        data.write(reinterpret_cast<const char*>(map.data()), sizeof(map));
        Check(bool(data), "Write the exact synthetic APMI mapping file");
    }
    {
        std::ofstream ini(directory / "main.ini");
        ini << R"([ResourcePose]
type = ByteAddressBuffer
misc_flags = buffer_allow_raw_views
bind_flags = shader_resource
stride = 4
[ResourceMorph]
type = ByteAddressBuffer
misc_flags = buffer_allow_raw_views
bind_flags = shader_resource
stride = 4
[ResourceMap]
type = Buffer
format = R32_UINT
filename = map.buf
[ResourcePalette]
type = RWBuffer
format = R32G32B32A32_FLOAT
array = 2476
bind_flags = shader_resource unordered_access
[CustomShaderAttach]
cs = Attach.hlsl
ResourcePose = copy cs-t2
cs-t10 = ResourcePose
cs-t14 = ResourceMap
cs-u2 = ResourcePalette
dispatch = 1, 1, 1
cs-u2 = null
cs-t10 = null
cs-t14 = null
[ShaderOverrideCaller]
hash = 10749e66a6e6de89
if cs-t2 == 8830182
  run = CustomShaderAttach
  ResourceMorph = copy cs-t0
endif
)";
        Check(bool(ini), "Write independent APMI dispatch fixture");
    }
    gimi::LoadRequest load;
    load.root = directory; load.files = {"main.ini"};
    const auto config = gimi::LoadConfig(load);
    Check(bool(config), "Load APMI dispatch tape INI");
    gimi::CompileRequest compile;
    compile.config = config.config; compile.entries = {"shaderoverridecaller"};
    const auto compiled = gimi::CompilePlan(compile);
    if (!compiled && !compiled.diagnostics.empty())
        throw std::runtime_error(std::to_string(compiled.diagnostics.front().source.line) + ": " + compiled.diagnostics.front().message);
    Check(bool(compiled), "Compile APMI Attach and morph commands");
    Check(compiled.plan->Touches().apmiAttach && !compiled.plan->Touches().iniParameters &&
        compiled.plan->Computes().size() == 1 && compiled.plan->Computes()[0].mode == gimi::ComputeMode::ApmiAttach,
        "Separate APMI Attach from legacy inherited compute and parameter flights");
    std::vector<bool> roots;
    gimi::Diagnostic failure;
    Check(gimi::QualifyApmiDispatch(*compiled.plan, roots, failure) && roots[compiled.plan->Entries().front()],
        "Admit only the selected shader-hash PRE Dispatch closure");
    const auto files = gimi::PreloadResources(compiled.plan);
    if (!files && !files.diagnostics.empty()) throw std::runtime_error(files.diagnostics.front().message);
    Check(bool(files), "Preload exact APMI Attach resources");
    const auto statics = gimi::CreateDx11Resources(files.files, device, 1, 1);
    Check(bool(statics), "Own APMI Attach map and palette on the test device");
    std::vector<gimi::Diagnostic> diagnostics;
    const auto library = gimi::CreateBufferComputeLibrary(compiled.plan, device, diagnostics);
    if (!library && !diagnostics.empty()) throw std::runtime_error(diagnostics.front().message);
    Check(library && library->shaders[0].attach && !library->shaders[0].shader, "Reflect installed Attach through the production shader library");
    gimi::Dx11LeaseView palette;
    for (gimi::Id id = 0; id < compiled.plan->Resources().size(); ++id)
        if (compiled.plan->Resources()[id].kind == gimi::ResourceKind::WritableTypedBuffer)
            Check(statics.resources->Get(id, palette), "Find the private APMI palette");
    Check(palette.srv && palette.uav && palette.buffer, "APMI palette has both exact typed views");

    constexpr UINT prefix = 4, boneFloats = 16, copiedFloats = 3 * boneFloats + 4;
    std::array<float, prefix + copiedFloats + boneFloats> pose{};
    for (UINT index = 0; index < pose.size(); ++index) pose[index] = static_cast<float>(index) + 0.25f;
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = sizeof(pose);
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (rawPose) desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    D3D11_SUBRESOURCE_DATA data{pose.data(), 0, 0};
    ComPtr<ID3D11Buffer> original, callerBuffer, staging;
    Hr(device->CreateBuffer(&desc, &data, &original));
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_R32_FLOAT;
    view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    view.Buffer.FirstElement = prefix;
    view.Buffer.NumElements = copiedFloats;
    if (rawPose)
    {
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        view.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
    }
    ComPtr<ID3D11ShaderResourceView> originalView;
    Hr(device->CreateShaderResourceView(original.Get(), &view, &originalView));
    palette.buffer->GetDesc(&desc);
    Hr(device->CreateBuffer(&desc, nullptr, &callerBuffer));
    ComPtr<ID3D11UnorderedAccessView> callerUav;
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
    palette.uav->GetDesc(&uav);
    Hr(device->CreateUnorderedAccessView(callerBuffer.Get(), &uav, &callerUav));
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr(device->CreateBuffer(&desc, nullptr, &staging));

    const float sentinel[]{-8, -8, -8, -8};
    context->ClearUnorderedAccessViewFloat(palette.uav, sentinel);
    const char sentinelSource[] = "[numthreads(1,1,1)] void main(){}";
    ComPtr<ID3DBlob> sentinelCode, error;
    Hr(D3DCompile(sentinelSource, sizeof(sentinelSource) - 1, nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, &sentinelCode, &error));
    ComPtr<ID3D11ComputeShader> sentinelShader;
    Hr(device->CreateComputeShader(sentinelCode->GetBufferPointer(), sentinelCode->GetBufferSize(), nullptr, &sentinelShader));
    context->CSSetShader(sentinelShader.Get(), nullptr, 0);
    context->CSSetShaderResources(10, 1, originalView.GetAddressOf());
    context->CSSetShaderResources(2, 1, originalView.GetAddressOf());
    context->CSSetShaderResources(0, 1, originalView.GetAddressOf());
    context->CSSetUnorderedAccessViews(2, 1, callerUav.GetAddressOf(), nullptr);
    Check(!gimi::Dx11ApmiAttachShader::Create(device, *sentinelCode.Get()), "Reject unrelated CS bytecode even when it compiles");

    gimi::CommandState commands(compiled.plan);
    Check(statics.resources->Initialize(commands), "Initialize exact APMI resources in the command VM");
    const gimi::ProgramInvocation entry{compiled.plan->Entries().front(), {}};
    std::vector<std::uint8_t> admitted(compiled.plan->Programs().size(), gimi::SelectDependency);
    admitted[entry.program] = gimi::SelectPackageDispatch;
    gimi::Dx11ApmiDispatch packet;
    ApmiTapeQueries live{device, originalView.Get(), {100, 101, 1, 0, 0, UINT(view.Format), sizeof(pose)}, packet};
    if (rawPose)
    {
        auto incomplete = live.original;
        incomplete.byteSize -= sizeof(float);
        gimi::Binding destination;
        Check(!packet.AddCopy(device, {gimi::TargetKind::ComputeTexture, 2}, 0, incomplete, originalView.Get(), 501, destination) &&
            packet.Copies().empty(), "Refuse a RAW pose whose captured backing length differs from the live source");
    }
    gimi::CommandQueries queries;
    queries.context = &live; queries.readBinding = ApmiTapeQueries::Read; queries.readMetadataBinding = ApmiTapeQueries::Read;
    queries.filterIndex = ApmiTapeQueries::Filter; queries.prepareBufferCopy = ApmiTapeQueries::Copy;
    gimi::DrawContext draw;
    auto prepare = [&] { return commands.PrepareDraw(&entry, 1, draw, queries, gimi::InvalidId, nullptr, 0, nullptr, admitted.data()); };
    draw.physicalCall = gimi::PhysicalDrawCall::DrawIndexed;
    Check(prepare().error == gimi::ExecutionError::UnselectedOverride, "Compute-only shader callback cannot enter a raster tape");
    draw.drawIndexed = false; draw.physicalCall = gimi::PhysicalDrawCall::Dispatch; draw.groups = {3, 2, 1};
    const auto miss = prepare();
    Check(miss && miss.batch.count == 1 && packet.Copies().empty(), "Unmatched CS resource emits only the original boundary");
    commands.Discard();
    live.filter = 8830182;
    const auto hit = prepare();
    Check(hit && packet.Copies().size() == 2 && packet.Copies()[0].slot.index == 2 && packet.Copies()[1].slot.index == 0,
        "Exact CS filter selects the PRE pose and optional live morph copies");
    for (unsigned index = 0; index < packet.Copies().size(); ++index)
    {
        auto target = std::make_shared<gimi::Dx11ApmiCopyTarget>();
        const auto& source = packet.Copies()[index].source;
        Check(source.Allocate(device, *target), "Allocate private copy target");
        if (!rawPose || packet.Copies()[index].slot.index != 2)
            Check(source.Bytes() == copiedFloats * sizeof(float), "Non-pose RAW copies and typed inputs retain the native window");
        Check(packet.SetCopyTarget(index, std::move(target)), "Stage the owned copy in the dispatch packet");
    }
    ApmiCallerDispatch caller{sentinelShader.Get(), originalView.Get(), callerUav.Get(), palette.buffer, staging.Get()};
    ApmiCallerDispatch::active = &caller;
    const auto preflight = [&](gimi::BatchView batch) { return packet.Prepare(context, batch, *library, *statics.resources, draw.groups); };
    std::vector<gimi::Action> invalid(hit.batch.actions, hit.batch.actions + hit.batch.count);
    invalid.back().skipOriginal = true;
    auto badTape = hit.batch;
    badTape.actions = invalid.data();
    Check(preflight(badTape) != nullptr && !packet.HasGpuWork(), "Reject an invalid suffix before any submission");
    packet.Submit(ApmiCallerDispatch::Call);
    Check(caller.calls == 0, "An unsealed/rejected tape cannot submit custom work or consume the original");
    ID3D11ShaderResourceView* noInput = nullptr;
    context->CSSetShaderResources(2, 1, &noInput);
    Check(preflight(hit.batch) != nullptr && !packet.HasGpuWork(), "Reject a copy when the actual caller SRV no longer matches");
    context->CSSetShaderResources(2, 1, originalView.GetAddressOf());
    context->PSSetShaderResources(17, 1, &palette.srv);
    Check(preflight(hit.batch) != nullptr && !packet.HasGpuWork(), "Reject a palette already read by another stage");
    ComPtr<ID3D11ShaderResourceView> stillBound;
    context->PSGetShaderResources(17, 1, stillBound.GetAddressOf());
    Check(stillBound.Get() == palette.srv, "A refused dispatch leaves the caller's SRV intact");
    context->PSSetShaderResources(17, 1, &noInput);
    Check(!preflight(hit.batch) && packet.HasGpuWork(), "Prepare the complete native Attach dispatch");
    packet.Submit(ApmiCallerDispatch::Call);
    packet.Submit(ApmiCallerDispatch::Call);
    Check(caller.calls == 1 && caller.restored, "The original runs once with exact caller arguments and restored CS state");
    ApmiCallerDispatch::active = nullptr;
    commands.Accept();
    for (const auto& copy : packet.Copies())
    {
        gimi::Binding published;
        Check(commands.ReadResource(copy.resource, published) && published == copy.binding, "Commit only submitted raw versions");
    }
    ID3D11UnorderedAccessView* noOutput = nullptr;
    context->CSSetUnorderedAccessViews(2, 1, &noOutput, nullptr);
    context->CSSetShaderResources(0, 1, &noInput);
    context->CSSetShaderResources(2, 1, &noInput);
    context->CSSetShaderResources(10, 1, &noInput);
    context->CSSetShader(nullptr, nullptr, 0);

    ComPtr<ID3D11Device5> device5;
    ComPtr<ID3D11DeviceContext4> context4;
    ComPtr<ID3D11Fence> fence;
    Hr(device->QueryInterface(IID_PPV_ARGS(&device5)));
    Hr(context->QueryInterface(IID_PPV_ARGS(&context4)));
    Hr(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    Hr(context4->Signal(fence.Get(), 1));
    context->Flush();
    D3D11_MAPPED_SUBRESOURCE read{};
    Hr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &read));
    const auto* values = static_cast<const float*>(read.pData);
    bool exact = true;
    for (UINT index = 0; index < desc.ByteWidth / sizeof(float); ++index)
    {
        const UINT slot = index / boneFloats, lane = index % boneFloats;
        const float expected = slot == 2 ? pose[prefix + lane] : slot == 0 ? pose[prefix + boneFloats + lane] :
            rawPose && slot == 1 ? pose[prefix + 3 * boneFloats + lane] : sentinel[0];
        exact &= values[index] == expected;
    }
    context->Unmap(staging.Get(), 0);
    Check(exact, rawPose ? "PRE RAW pose must expose the complete tail bone at cs-t10, starting after the prefix" :
        "At the original boundary the installed Attach has mapped complete bones only and preserved other rows");
    const auto deadline = GetTickCount64() + 10000;
    while (fence->GetCompletedValue() < 1 && GetTickCount64() < deadline) SwitchToThread();
    Check(fence->GetCompletedValue() == 1, "Keep all PRE dispatch owners through actual queue completion");
}

void CheckInstalledApmiAttach(ID3D11Device* device, ID3D11DeviceContext* context)
{
    if (!GetEnvironmentVariableW(L"F6_TEST_APMI_ATTACH_HLSL", nullptr, 0)) return;
    CheckInstalledApmiAttachShape(device, context, false);
    CheckInstalledApmiAttachShape(device, context, true);
    std::cout << "PASS APMI installed Attach.hlsl PRE dispatch: filtered copies, rejected suffix/hazard, exact palette and one restored caller\n";
}
