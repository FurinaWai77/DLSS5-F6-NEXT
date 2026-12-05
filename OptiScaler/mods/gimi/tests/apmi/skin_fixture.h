#pragma once

struct ApmiPipelineOwner final : gimi::Dx11PipelineOwner {};

struct ApmiSkinFixture final : gimi::Dx11ApmiDrawSource, gimi::Dx11ResourceProvider, gimi::Dx11DrawOwner
{
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    std::shared_ptr<const gimi::Dx11StaticResources> statics;
    gimi::Dx11LeaseView nativeIndex, replacementIndex, nativeVertex;
    gimi::DrawCache* vertexFilters = nullptr;
    std::array<gimi::Dx11RetainedBinding, 4> pool;
    std::vector<gimi::Dx11RetainedBinding> aliases;
    std::shared_ptr<const gimi::Dx11ApmiCopyTarget> morph;
    gimi::Binding morphBinding;
    gimi::ApmiPaletteWrite palette;
    gimi::Id rule = gimi::InvalidId;
    std::uint64_t frame = 0, presented = 0, producer = 0, resourceGap = 0;
    std::array<gimi::Dx11RasterOwners, 2> owners;
    std::shared_ptr<const gimi::Dx11ExecutionLease> pending;
    std::array<ComPtr<ID3D11Buffer>, 2> drawn;
    unsigned flight = 0, calls = 0, reservations = 0;
    bool internal = false, restoredCompute = false, usedReplacementIndex = false;
    bool historyUnbound = false, historyPlaceholder = false;
    ID3D11ComputeShader* originalCs = nullptr;
    ID3D11ShaderResourceView* originalSrv = nullptr;
    ID3D11UnorderedAccessView* originalUav = nullptr;
    ComPtr<ID3D11Buffer> constant, otherConstant;

    std::uint64_t ApmiFrame() const noexcept override { return frame; }
    std::uint64_t ApmiPresentedFrame() const noexcept override { return presented; }
    std::uint64_t ApmiResourceGap() const noexcept override { return resourceGap; }
    bool ApmiPalette(gimi::Id id, gimi::ApmiBoneMask& out) const noexcept override
    {
        if (frame != producer || id != palette.resource) return false;
        out = palette.bones;
        return true;
    }
    std::shared_ptr<const gimi::Dx11ApmiCopyTarget> ApmiMorph(gimi::Binding binding) const noexcept override
    { return frame == producer && binding == morphBinding ? morph : nullptr; }
    bool ApmiVertex(gimi::Id id, gimi::Dx11RetainedBinding& out) const noexcept override
    { out = aliases[id]; return true; }
    bool ResolveApmiVertex(gimi::Binding binding, gimi::Dx11RetainedBinding& out) const noexcept override
    {
        for (const auto& alias : aliases) if (alias.apmiVertex.owner && alias.value.binding == binding)
        { out = alias; return true; }
        return false;
    }
    bool AcquireApmiVertex(gimi::Id id, UINT bytes, gimi::Dx11RetainedBinding& out) noexcept override
    {
        for (const auto& slot : pool) if (slot.apmiVertex.resource == id && slot.value.binding.byteSize == bytes &&
            slot.apmiVertex.owner.use_count() == 1) { out = slot; return true; }
        return false;
    }
    bool StableForInvocation(const gimi::Dx11PipelineBinding&) const noexcept override { return true; }
    bool RetainVertexRead(ID3D11Resource*, ID3D11ShaderResourceView*, gimi::Dx11VertexReadLease&) const noexcept override { return false; }
    bool CurrentBinding(gimi::Target target, gimi::Binding& out) const noexcept override
    {
        if (target == gimi::Target{gimi::TargetKind::IndexBuffer, 0}) { out = nativeIndex.binding; return true; }
        if (target == gimi::Target{gimi::TargetKind::VertexBuffer, 0}) { out = nativeVertex.binding; return !vertexFilters; }
        if (target == gimi::Target{gimi::TargetKind::VertexBuffer, gimi::DispatchHistoryVertexSlot})
        { out = historyUnbound ? gimi::Binding{} : nativeVertex.binding; return !historyPlaceholder; }
        return false;
    }
    bool CurrentMetadataBinding(gimi::Target target, gimi::Binding& out) const noexcept override
    {
        if (!vertexFilters || target != gimi::Target{gimi::TargetKind::VertexBuffer, 0}) return CurrentBinding(target, out);
        ComPtr<ID3D11Buffer> buffer;
        UINT stride = 0, offset = 0;
        context->IAGetVertexBuffers(0, 1, &buffer, &stride, &offset);
        out = nativeVertex.binding;
        return buffer.Get() == nativeVertex.buffer && out.stride == stride && out.offset == offset;
    }
    static bool VertexFilter(void* raw, const gimi::Plan&, const gimi::MatchQuery& query, float& value) noexcept
    {
        auto& fixture = *static_cast<ApmiSkinFixture*>(raw);
        if (!fixture.vertexFilters || !query.draw || query.target != gimi::Target{gimi::TargetKind::VertexBuffer, 0} ||
            query.binding != fixture.nativeVertex.binding) return false;
        gimi::IndexedDrawSnapshot snapshot;
        snapshot.immediate = true; snapshot.draw = *query.draw; snapshot.drawIndexed = query.draw->drawIndexed;
        snapshot.epochs = {1,1,1,1,1};
        return fixture.vertexFilters->Filter(true, snapshot, {query.target, query.binding, fixture.nativeVertex.identity}, value, true);
    }
    bool CurrentConstantIdentity(gimi::Target target, std::uint64_t& object) const noexcept override
    {
        ComPtr<ID3D11Buffer> buffer;
        if (!gimi::ReadDx11RasterConstant(context, target, buffer)) return false;
        if (!buffer) { object = 0; return true; }
        constexpr std::uint64_t first = 1ull << 52;
        if (buffer.Get() == constant.Get()) { object = first; return true; }
        if (buffer.Get() == otherConstant.Get()) { object = first + 1; return true; }
        return false;
    }
    bool ResolveGame(gimi::Binding, gimi::Dx11RetainedBinding&) const noexcept override { return false; }
    bool Indices(const gimi::Dx11LeaseView& index, DXGI_FORMAT format, UINT offset, UINT first, UINT count,
                 gimi::IndexWindow& out) const noexcept override
    { return statics->Indices(index, format, offset, first, count, out); }
    bool Current(ID3D11Device* actual, ID3D11DeviceContext* immediate, const gimi::DrawEpochs&) const noexcept override
    { return actual == device && immediate == context; }
    bool Reserve(std::shared_ptr<const gimi::Dx11ExecutionLease> lease, std::uint64_t& ticket) noexcept override
    {
        ++reservations;
        if (pending || !lease->UsesRasterBatch() || owners[flight].Count() || !lease->KeepRasterOwners(owners[flight])) return false;
        pending = std::move(lease); ticket = flight + 1;
        return true;
    }
    bool Extend(std::uint64_t, std::uint64_t) noexcept override { return false; }
    bool Commit(std::uint64_t ticket) noexcept override
    {
        if (!pending || ticket != flight + 1) return false;
        for (UINT index = 0; index < pending->AliasCount(); ++index)
        {
            const auto& change = pending->Aliases()[index];
            if (aliases[change.resource].value.binding != change.previous.value.binding) return false;
            aliases[change.resource] = change.next;
        }
        return true;
    }
    bool Finish(std::uint64_t ticket, gimi::Dx11ExecutionOutcome outcome) noexcept override
    {
        pending.reset();
        if (outcome == gimi::Dx11ExecutionOutcome::NoGpuWork) owners[flight].Trim();
        return outcome == gimi::Dx11ExecutionOutcome::Submitted && ticket == flight + 1;
    }
    bool EnterInternal(ID3D11DeviceContext*, std::uint64_t& token) noexcept override { return internal = (token = 1) != 0; }
    bool InternalActive(ID3D11DeviceContext*) const noexcept override { return internal; }
    void LeaveInternal(ID3D11DeviceContext*, std::uint64_t) noexcept override { internal = false; }
    bool CheckCs() const noexcept
    {
        ComPtr<ID3D11ComputeShader> shader;
        ComPtr<ID3D11UnorderedAccessView> output;
        std::array<ID3D11ShaderResourceView*, gimi::ApmiSkinInputs> inputs{};
        context->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
        context->CSGetUnorderedAccessViews(1, 1, output.GetAddressOf());
        context->CSGetShaderResources(8, static_cast<UINT>(inputs.size()), inputs.data());
        bool exact = shader.Get() == originalCs && output.Get() == originalUav;
        for (auto* view : inputs) { exact &= view == originalSrv; if (view) view->Release(); }
        return exact;
    }
    gimi::Dx11RasterResult SubmitRaster(ID3D11DeviceContext* immediate, const gimi::Dx11RasterCommand& command) noexcept override
    {
        ++calls;
        restoredCompute = CheckCs();
        ComPtr<ID3D11Buffer> actualIndex;
        DXGI_FORMAT format{};
        UINT offset = UINT_MAX;
        immediate->IAGetIndexBuffer(actualIndex.GetAddressOf(), &format, &offset);
        usedReplacementIndex = actualIndex.Get() == replacementIndex.buffer && format == DXGI_FORMAT_R32_UINT && !offset;
        immediate->IAGetVertexBuffers(0, 1, drawn[0].ReleaseAndGetAddressOf(), nullptr, nullptr);
        immediate->IAGetVertexBuffers(3, 1, drawn[1].ReleaseAndGetAddressOf(), nullptr, nullptr);
        command.InvokeOriginal(immediate);
        return {true, true, true};
    }
    static bool Match(void* state, const gimi::Plan&, const gimi::MatchQuery& query,
                      gimi::Id* ids, UINT capacity, UINT& count) noexcept
    {
        const auto& self = *static_cast<ApmiSkinFixture*>(state);
        if (query.target != gimi::Target{gimi::TargetKind::IndexBuffer, 0}) return false;
        if (query.binding == self.replacementIndex.binding) { count = 0; return true; }
        if (query.binding != self.nativeIndex.binding || !capacity) return false;
        ids[0] = self.rule; count = 1;
        return true;
    }
};

void CheckInstalledApmiSkin(ID3D11Device* device, ID3D11DeviceContext* context, const std::filesystem::path& shaders,
                           const std::filesystem::path& sceneShaders, unsigned blocks, bool morph, bool historyUnbound = false,
                           const std::filesystem::path& bodyMeshes = {}, bool historyPlaceholder = false)
{
    using namespace gimi;
    const UINT vertices = blocks == 1 ? 65u : 113511u;
    const bool rawPoseWindow = blocks == 3 && morph;
    const auto directory = std::filesystem::current_path() / ((morph ? "morph-" : "scene-") + std::to_string(blocks));
    std::filesystem::create_directories(directory);
    std::filesystem::copy_file(shaders / "Attach.hlsl", directory / "Attach.hlsl");
    const auto kernel = morph ? shaders / (blocks == 1 ? "SkinMorph.hlsl" : "SkinMorph_12.hlsl") :
        sceneShaders / (blocks == 1 ? "Skin.hlsl" : "Skin_12.hlsl");
    std::filesystem::copy_file(kernel, directory / "Skin.hlsl");
    const auto write = [&](const char* name, const auto& image) {
        std::ofstream file(directory / name, std::ios::binary);
        file.write(reinterpret_cast<const char*>(image.data()), sizeof(*image.data()) * image.size());
        Check(bool(file), "Write skin fixture input");
    };
    const std::array<float, 10> restVertex{1, 2, 3, 0, 1, 0, 1, 0, 0, -1};
    std::vector<std::array<float, 10>> rest(vertices, restVertex);
    std::vector<std::uint32_t> weights(std::size_t(vertices) * blocks * 8), sourceIds(vertices);
    for (UINT index = 0; index < vertices; ++index)
    {
        constexpr std::array<UINT, 3> ids{0, 1, 3};
        sourceIds[index] = ids[index % ids.size()];
        for (unsigned block = 0; block < blocks; ++block)
        {
            const auto word = (std::size_t(index) * blocks + block) * 8;
            weights[word] = std::bit_cast<UINT>(blocks == 1 ? 1.0f : block == 2 ? 0.5f : 0.25f);
            weights[word + 4] = block;
        }
    }
    std::vector<std::array<float, 10>> captured(1, restVertex);
    std::array<UINT, 3> replacementIndices{0, 1, 2};
    if (!bodyMeshes.empty())
    {
        const auto read = [&](const char* name, auto& values) {
            std::ifstream file(bodyMeshes / name, std::ios::binary);
            Check(file.read(reinterpret_cast<char*>(values.data()), sizeof(values.front()) * values.size()) &&
                file.peek() == std::char_traits<char>::eof(), "Read exact original body morph asset");
        };
        captured.resize(2008);
        read("9c811314_0_10638_SourceId.buf", sourceIds);
        read("9c811314_0_10638_Captured.buf", captured);
        const auto highId = [&](UINT id) { return id > captured.size(); };
        Check(std::count_if(sourceIds.begin(), sourceIds.end(), highId) == 28 &&
            *std::max_element(sourceIds.begin(), sourceIds.end()) == 10813, "Exercise the original body's 28 sparse high-ID vertices");
        std::ifstream indices(bodyMeshes / "9c811314_0_10638_Index.buf", std::ios::binary);
        indices.seekg(24747 * sizeof(UINT));
        Check(indices.read(reinterpret_cast<char*>(replacementIndices.data()), sizeof(replacementIndices)) &&
            replacementIndices == std::array<UINT, 3>{4519, 4520, 4521} && sourceIds[4519] == 9395 && sourceIds[4521] == 9395,
            "Use the actual first Body subdraw triangle referencing a guarded high source ID");
    }
    write("rest.buf", rest); write("weights.buf", weights); write("source.buf", sourceIds);
    write("captured.buf", captured); write("draw-index.buf", replacementIndices);
    const bool rigidMap = !morph;
    if (rigidMap)
    {
        std::filesystem::copy_file(shaders / "AttachRigid.hlsl", directory / "AttachRigid.hlsl");
        write("map.buf", std::array<UINT, 12>{0, 0, 1, 1, 2, 2, UINT_MAX, 0, 3, 3, 3, UINT_MAX});
    }
    else write("map.buf", std::array<UINT, 4>{0, 1, 2, 3});
    write("index.buf", std::array<std::uint16_t, 3>{0, 1, 2});
    write("native.buf", std::array{restVertex, restVertex, restVertex});
    ComPtr<ID3D11Buffer> gpuPosition;
    IdentityRecord positionRecord;
    if (!bodyMeshes.empty())
    {
        const D3D11_BUFFER_DESC desc{120, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_UNORDERED_ACCESS, 0, 0, 0};
        Hr(device->CreateBuffer(&desc, nullptr, &gpuPosition));
        Check(positionRecord.CreateBuffer(1ull << 50, 1, desc, {}), "Authenticate the native VB creation identity");
        D3D11_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_UINT; view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; view.Buffer.NumElements = desc.ByteWidth / 4;
        ComPtr<ID3D11UnorderedAccessView> outputView;
        Hr(device->CreateUnorderedAccessView(gpuPosition.Get(), &view, &outputView));
        constexpr UINT words[]{11, 22, 33, 44};
        context->ClearUnorderedAccessViewUint(outputView.Get(), words);
        positionRecord.OpaqueWrite();
        Check(positionRecord.Snapshot().creationHashKnown && !positionRecord.Snapshot().contentKnown,
            "GPU-written native position has a creation identity, not a content lease");
    }
    {
        std::ofstream ini(directory / "main.ini");
        ini << "[Constants]\nglobal $ready=0\nglobal $skinned=0\nglobal $pass=0\nglobal persist $count=5\nglobal persist $live=0\nglobal persist $reuse=0\n"
               "global $same=0\nglobal $sameAsPresent=0\n"
               "[ResourceCurrentCB]\n[ResourcePreviousCB]\n"
               "[Present]\npost ResourcePreviousCB=ref ResourceCurrentCB\npost ResourceCurrentCB=null\npost $ready=$skinned\npost $skinned=0\n";
        for (const auto name : {"Pose", "Morph"})
            ini << "[Resource" << name << "]\ntype=ByteAddressBuffer\nstride=4\n"
                   "bind_flags=shader_resource\nmisc_flags=buffer_allow_raw_views\n";
        for (const auto name : {"Position", "Previous"})
            ini << "[Resource" << name << "]\ntype=Buffer\nstride=40\nbind_flags=vertex_buffer\n";
        ini << "[ResourceOutput]\ntype=RWBuffer\nformat=R32_FLOAT\narray=" << vertices * 10 << '\n';
        const auto data = [&](const char* name, const char* format, const char* file) {
            ini << "[Resource" << name << "]\ntype=Buffer\nformat=" << format << "\nfilename=" << file << ".buf\n";
        };
        data("Rest", "R32_FLOAT", "rest"); data("Weights", "R32_UINT", "weights"); data("Ids", "R32_UINT", "source");
        data("Captured", "R32_FLOAT", "captured"); data("Map", rigidMap ? "R32G32_UINT" : "R32_UINT", "map"); data("Index", "R16_UINT", "index");
        data("DrawIndex", "R32_UINT", "draw-index");
        ini << "[ResourceNative]\ntype=Buffer\nstride=40\nfilename=native.buf\n";
        ini << "[ResourcePalette]\ntype=RWBuffer\nformat=R32G32B32A32_FLOAT\narray=16\nbind_flags=shader_resource unordered_access\n"
               "[CustomShaderAttach]\ncs=" << (rigidMap ? "AttachRigid.hlsl" : "Attach.hlsl") << "\nResourcePose=copy cs-t2\ncs-t10=ResourcePose\ncs-t14=ResourceMap\n"
               "cs-u2=ResourcePalette\ndispatch=1,1,1\ncs-u2=null\ncs-t14=null\ncs-t10=null\n"
               "[ShaderOverrideCaller]\nhash=10749e66a6e6de89\nif cs-t2 == 8830182\n"
               "run=CustomShaderAttach\nResourceMorph=copy cs-t0\nendif\n"
               "[CustomShaderSkin]\ncs=Skin.hlsl\ncs-t8=ResourceRest\ncs-t9=ResourceWeights\ncs-t10=ResourcePalette\n";
        if (morph) ini << "if $live\ncs-t11=ResourceMorph\nelse\ncs-t11=null\nendif\ncs-t12=ResourceCaptured\ncs-t13=ResourceIds\n";
        ini << "cs-u1=ResourceOutput\ndispatch=" << (vertices + 63) / 64 << ",1,1\ncs-u1=null\n";
        for (unsigned slot = 8; slot < 8 + ApmiSkinInputCount(morph); ++slot) ini << "cs-t" << slot << "=null\n";
        ini << "if $ready\nResourcePrevious=copy ResourcePosition\nendif\nResourcePosition=copy ResourceOutput\n"
               "if !$ready\nResourcePrevious=copy ResourcePosition\nendif\n$ready=1\n$skinned=1\n"
               "[ShaderOverrideRaster]\nhash=1234567890abcdef\npre $pass=1\nchecktextureoverride=ib\npre $pass=0\n"
               "[TextureOverridePart]\nhash=01020304\nif $pass == 1";
        if (gpuPosition) ini << " && INSTANCE_COUNT <= 1 && (vb0 == 12927375)";
        ini << "\nResourceCurrentCB=ref vs-cb0\n$same=@vs-cb0!=0 && @vs-cb0==@ps-cb2\n"
               "$sameAsPresent=@ResourceCurrentCB!=0 && @ResourceCurrentCB==@ResourcePreviousCB\n"
               "if !$reuse\nrun=CustomShaderSkin\nendif\nhandling=skip\n"
               "if $count < 0\nvb0=ResourceNative\nib=ResourceIndex\nendif\n"
               "ResourceSavedHistory=ref vb3\nvb0=ResourcePosition\nvb3=ResourcePrevious\nib=ResourceDrawIndex\n"
               "drawindexed=$count,0,0\nvb3=ref ResourceSavedHistory\nendif\n[ResourceSavedHistory]\n";
        if (gpuPosition) ini << "[TextureOverridePosition]\nhash=" << std::hex << std::setw(8) << std::setfill('0')
            << positionRecord.Snapshot().creationHash << "\nfilter_index=12927375\n";
        Check(bool(ini), "Write production skin tape");
    }
    LoadRequest input;
    input.root = directory; input.files = {"main.ini"};
    const auto config = LoadConfig(input);
    Check(bool(config), "Load skin tape");
    CompileRequest compile;
    compile.config = config.config; compile.package = true; compile.apmiConstantIdentity = true;
    const auto plan = CompilePlan(compile);
    if (!plan) throw std::runtime_error(plan.diagnostics.front().message);
    const auto& programSet = plan.plan->Programs();
    const auto programId = [&](std::string_view name) {
        const auto found = std::find_if(programSet.begin(), programSet.end(), [&](const auto& p) { return p.name == name; });
        Check(found != programSet.end(), "Locate exact fixture program");
        return static_cast<Id>(found - programSet.begin());
    };
    const Id caller = programId("shaderoverridecaller"), raster = programId("shaderoverrideraster"), rule = programId("textureoverridepart");
    const ProgramInvocation present{programId("present"), {}};
    std::vector<bool> dispatch, rasterChecks;
    Diagnostic failure;
    Check(QualifyApmiDispatch(*plan.plan, dispatch, failure) && dispatch[caller] && !dispatch[raster], "Qualify only the Attach ingress");
    Check(QualifyApmiRaster(*plan.plan, rasterChecks, failure) && rasterChecks[raster] && !rasterChecks[caller], "Qualify only the raster check ingress");
    const auto files = PreloadResources(plan.plan);
    if (!files) throw std::runtime_error(files.diagnostics.front().message);
    const auto resources = CreateDx11Resources(files.files, device, 1, 1);
    if (!resources) throw std::runtime_error(resources.diagnostics.front().message);
    std::vector<Diagnostic> diagnostics;
    const auto library = CreateBufferComputeLibrary(plan.plan, device, diagnostics, files.files);
    if (!library) throw std::runtime_error(diagnostics.front().message);
    const auto& computes = plan.plan->Computes();
    const auto& skin = *std::find_if(computes.begin(), computes.end(), [](const auto& spec) { return spec.mode == ComputeMode::ApmiSkin; });
    Check(skin.apmiMorph == morph, "Select the exact Skin input contract");
    Dx11LeaseView output;
    Check(resources.resources->Get(skin.output, output), "Locate fitted scalar output");
    ApmiSkinFixture fixture;
    fixture.device = device; fixture.context = context; fixture.statics = resources.resources; fixture.rule = rule;
    fixture.historyUnbound = historyUnbound;
    fixture.historyPlaceholder = historyPlaceholder;
    fixture.aliases.resize(plan.plan->Resources().size());
    for (Id id = 0; id < fixture.aliases.size(); ++id)
    {
        const auto& spec = plan.plan->Resources()[id];
        const auto name = LowerAscii(spec.name);
        if (name == "resourceindex") Check(fixture.statics->Get(id, fixture.nativeIndex), "Locate native index");
        if (name == "resourcedrawindex") Check(fixture.statics->Get(id, fixture.replacementIndex), "Locate replacement index");
        if (name == "resourcenative") Check(fixture.statics->Get(id, fixture.nativeVertex), "Locate native vertices");
    }
    Check(fixture.nativeIndex.buffer && fixture.nativeVertex.buffer && fixture.replacementIndex.buffer, "Own fixture IA state");
    if (gpuPosition)
    {
        auto& native = fixture.nativeVertex;
        native = {}; native.buffer = gpuPosition.Get(); native.resource = gpuPosition.Get(); native.identity = positionRecord.Snapshot();
        native.binding = {native.identity.object, 0, 1, ApmiVertexStride, 0, 0, native.identity.buffer.ByteWidth};
    }
    const auto source = Dx11ApmiCopySource::Vertex(device, output.buffer, output.uav, output.binding.byteSize);
    for (unsigned index = 0; index < fixture.pool.size(); ++index)
    {
        auto owner = std::make_shared<Dx11ApmiCopyTarget>();
        Check(source.Allocate(device, *owner), "Off-draw private vertex storage");
        auto& slot = fixture.pool[index];
        slot.value.resource = slot.value.buffer = owner->buffer.Get();
        slot.value.binding = {1000ull + index, 0, 1, ApmiVertexStride, 0, 0, source.Bytes()};
        auto& identity = slot.value.identity;
        identity.knowledge = Knowledge::Known; identity.kind = IdentityKind::Buffer; identity.origin = ResourceOrigin::Custom;
        identity.object = slot.value.binding.object; identity.deviceGeneration = identity.descriptorGeneration = 1;
        owner->buffer->GetDesc(&identity.buffer);
        slot.apmiVertex.owner = std::move(owner);
        slot.apmiVertex.resource = index < 2 ? skin.apmiPosition : skin.apmiPrevious;
    }
    CommandState state(plan.plan);
    Check(fixture.statics->Initialize(state), "Initialize full skin command state");
    const auto variable = [&](std::string_view name) {
        const auto& variables = plan.plan->Variables();
        const auto found = std::find_if(variables.begin(), variables.end(), [&](const auto& var) { return var.name == name; });
        Check(found != variables.end(), "Locate fixture variable");
        return static_cast<Id>(found - variables.begin());
    };
    const Id count = variable("$count"), live = variable("$live"), pass = variable("$pass");
    const auto same = variable("$same"), sameAsPresent = variable("$sameaspresent");
    const auto passIsClear = [&] {
        float current = -1.0f;
        return state.ReadVariable(pass, current) && current == 0.0f;
    };

    const auto bytes = [](std::string_view text, const char* model) {
        ComPtr<ID3DBlob> code, errors;
        Hr(D3DCompile(text.data(), text.size(), nullptr, nullptr, nullptr, "main", model, 0, 0, &code, &errors));
        return code;
    };
    const auto vertexCode = bytes("float4 main(float x:POSITION,float px:TEXCOORD0):SV_POSITION{return float4(x-px,0,0,1);}", "vs_5_0");
    const auto computeCode = bytes("[numthreads(1,1,1)] void main(){}", "cs_5_0");
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11ComputeShader> cs;
    Hr(device->CreateVertexShader(vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), nullptr, &vs));
    Hr(device->CreateComputeShader(computeCode->GetBufferPointer(), computeCode->GetBufferSize(), nullptr, &cs));
    const D3D11_INPUT_ELEMENT_DESC elements[]{
        {"POSITION", 0, DXGI_FORMAT_R32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT, 3, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    ComPtr<ID3D11InputLayout> layout;
    Hr(device->CreateInputLayout(elements, 2, vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), &layout));
    constexpr std::uint64_t vertexHash = 0x1234567890abcdef;
    LayoutRequest layoutRequest;
    layoutRequest.contract = 2; layoutRequest.vertexShaderHash = vertexHash;
    layoutRequest.elements = {{"POSITION", 0, 0, 0, DXGI_FORMAT_R32_FLOAT}, {"TEXCOORD", 0, 3, 0, DXGI_FORMAT_R32_FLOAT}};
    context->ClearState();
    context->VSSetShader(vs.Get(), nullptr, 0); context->CSSetShader(cs.Get(), nullptr, 0);
    const D3D11_BUFFER_DESC constantDesc{16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    Hr(device->CreateBuffer(&constantDesc, nullptr, &fixture.constant));
    Hr(device->CreateBuffer(&constantDesc, nullptr, &fixture.otherConstant));
    context->VSSetConstantBuffers(0, 1, fixture.constant.GetAddressOf());
    context->PSSetConstantBuffers(2, 1, fixture.otherConstant.GetAddressOf());
    context->IASetInputLayout(layout.Get()); context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetIndexBuffer(fixture.nativeIndex.buffer, DXGI_FORMAT_R16_UINT, 0);
    context->IASetVertexBuffers(0, 1, &fixture.nativeVertex.buffer, &fixture.nativeVertex.binding.stride, &fixture.nativeVertex.binding.offset);
    ComPtr<ID3D11Buffer> placeholder;
    if (historyPlaceholder)
    {
        const D3D11_BUFFER_DESC desc{64, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
        Hr(device->CreateBuffer(&desc, nullptr, &placeholder));
        constexpr UINT stride = 0, offset = 16;
        context->IASetVertexBuffers(DispatchHistoryVertexSlot, 1, placeholder.GetAddressOf(), &stride, &offset);
    }
    else if (!historyUnbound) context->IASetVertexBuffers(DispatchHistoryVertexSlot, 1, &fixture.nativeVertex.buffer,
        &fixture.nativeVertex.binding.stride, &fixture.nativeVertex.binding.offset);
    UINT originalHistoryStride = UINT_MAX, originalHistoryOffset = UINT_MAX;
    ComPtr<ID3D11Buffer> originalHistory;
    context->IAGetVertexBuffers(DispatchHistoryVertexSlot, 1, &originalHistory, &originalHistoryStride, &originalHistoryOffset);
    Check(bool(originalHistory) != historyUnbound, "Initialize requested native history binding");
    constexpr unsigned usedSlots = 1u | (1u << DispatchHistoryVertexSlot);
    const auto layoutSlots = ReadDx11ApmiLayout(*context, usedSlots);
    Check(layoutSlots.bound == (historyUnbound ? 1u : usedSlots), "Use real IA bindings even without a content lease");
    Check(layoutSlots.strides[0] == ApmiVertexStride && layoutSlots.strides[DispatchHistoryVertexSlot] == originalHistoryStride,
        "Qualify actual IA strides without treating a bound zero-stride buffer as null");
    layoutRequest.strides = layoutSlots.strides;
    layoutRequest.replacementOnlySlots = usedSlots & layoutSlots.ReplacementOnlyHistory();
    const auto contract = CompileLayout(std::move(layoutRequest));
    Check(bool(contract), "Qualify exact native IA layout and selected shader");
    const BufferDescriptorTable descriptors(*plan.plan);
    DrawCache filters(plan.plan, contract.layout, descriptors, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, 1);
    if (gpuPosition) fixture.vertexFilters = &filters;
    fixture.originalCs = cs.Get();
    Dx11LeaseView restView;
    for (Id id = 0; id < plan.plan->Resources().size(); ++id) if (LowerAscii(plan.plan->Resources()[id].name) == "resourcerest")
        Check(fixture.statics->Get(id, restView), "Locate sentinel SRV");
    fixture.originalSrv = restView.srv;
    for (UINT slot = 8; slot <= 13; ++slot) context->CSSetShaderResources(slot, 1, &fixture.originalSrv);
    constexpr UINT keep = UINT_MAX;
    const D3D11_BUFFER_DESC scratchDesc{4, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0, 0};
    ComPtr<ID3D11Buffer> scratch;
    ComPtr<ID3D11UnorderedAccessView> scratchUav;
    Hr(device->CreateBuffer(&scratchDesc, nullptr, &scratch));
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
    uav.Format = DXGI_FORMAT_R32_FLOAT; uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; uav.Buffer.NumElements = 1;
    Hr(device->CreateUnorderedAccessView(scratch.Get(), &uav, &scratchUav));
    fixture.originalUav = scratchUav.Get();
    context->CSSetUnorderedAccessViews(1, 1, &fixture.originalUav, &keep);

    const auto inputView = [&](const auto& initial, bool raw) {
        const UINT floatCount = static_cast<UINT>(sizeof(initial.front()) * initial.size() / sizeof(float));
        const D3D11_BUFFER_DESC description{floatCount * 4, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0,
            raw ? UINT(D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS) : 0u, 0};
        const D3D11_SUBRESOURCE_DATA data{initial.data(), 0, 0};
        ComPtr<ID3D11Buffer> buffer;
        Hr(device->CreateBuffer(&description, &data, &buffer));
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        if (raw)
        {
            view.Format = DXGI_FORMAT_R32_TYPELESS; view.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
            view.BufferEx = {16, 32, D3D11_BUFFEREX_SRV_FLAG_RAW};
        }
        else
        {
            view.Format = DXGI_FORMAT_R32_FLOAT; view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER; view.Buffer.NumElements = floatCount;
        }
        ComPtr<ID3D11ShaderResourceView> result;
        Hr(device->CreateShaderResourceView(buffer.Get(), &view, &result));
        return result;
    };
    std::array<Dx11ApmiDispatch, 3> attachFlights;
    const auto attach = [&](float offset, unsigned ordinal, bool longLive = false) {
        std::array<std::array<float, 16>, 3> pose{};
        for (auto& bone : pose) bone = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, offset, 0, 0, 1};
        std::array<std::array<float, 16>, 4> rawPose{};
        rawPose.front().fill(-987.0f);
        std::copy(pose.begin(), pose.end(), rawPose.begin() + 1);
        const auto liveRecords = longLive ? *std::max_element(sourceIds.begin(), sourceIds.end()) : captured.size() + 1;
        std::vector<float> liveWords(liveRecords * 10 + 1);
        std::memcpy(liveWords.data(), captured.data(), captured.size() * sizeof(captured.front()));
        if (bodyMeshes.empty()) liveWords[0] += 4.0f;
        for (auto index = captured.size(); index < liveRecords; ++index) liveWords[index * 10] = 9.0f;
        liveWords.back() = -987.0f;
        const auto poseView = rawPoseWindow ? inputView(rawPose, true) : inputView(pose, false);
        const auto morphView = inputView(liveWords, false);
        auto* view = poseView.Get(); context->CSSetShaderResources(2, 1, &view);
        view = morphView.Get(); context->CSSetShaderResources(0, 1, &view);
        auto& packet = attachFlights[ordinal];
        const Binding poseBinding{600, 700, 1, 0, 0, static_cast<UINT>(rawPoseWindow ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_R32_FLOAT),
            static_cast<UINT>(rawPoseWindow ? sizeof(rawPose) : sizeof(pose))};
        ApmiTapeQueries queries{device, poseView.Get(), poseBinding, packet, 8830182.0f,
            morphView.Get(), {601, 701, 1, 0, 0, DXGI_FORMAT_R32_FLOAT,
                static_cast<UINT>(liveWords.size() * sizeof(float))}, 501ull + 2 * ordinal};
        CommandQueries commands;
        commands.context = &queries; commands.readBinding = ApmiTapeQueries::Read; commands.readMetadataBinding = ApmiTapeQueries::Read;
        commands.filterIndex = ApmiTapeQueries::Filter; commands.prepareBufferCopy = ApmiTapeQueries::Copy;
        const ProgramInvocation entry{caller, {}};
        DrawContext draw; draw.drawIndexed = false; draw.physicalCall = PhysicalDrawCall::Dispatch; draw.groups = {1, 1, 1};
        const auto prepared = state.PrepareDraw(&entry, 1, draw, commands);
        if (!prepared)
        {
            const auto* at = ExecutionSource(*plan.plan, prepared);
            throw std::runtime_error("Skin Attach VM error " + std::to_string(unsigned(prepared.error)) + " at line " +
                std::to_string(at ? at->line : 0) + ", copies=" + std::to_string(packet.Copies().size()));
        }
        Check(bool(prepared) && packet.Copies().size() == 2, "Preflight real Attach and live morph producers");
        for (unsigned index = 0; index < packet.Copies().size(); ++index)
        {
            auto copy = std::make_shared<Dx11ApmiCopyTarget>();
            Check(packet.Copies()[index].source.Allocate(device, *copy) && packet.SetCopyTarget(index, copy), "Allocate private pose/morph snapshots");
        }
        const auto* refused = packet.Prepare(context, prepared.batch, *library, *fixture.statics, draw.groups);
        Check(!refused, refused ? refused : "Attach proves map and palette coverage");
        packet.Submit(+[](ID3D11DeviceContext* immediate, UINT groups, UINT height, UINT depth) { immediate->Dispatch(groups, height, depth); });
        Check(packet.PaletteWrites().size() == 1 && packet.PaletteWrites().front().bones == ApmiBoneMask{7},
            "Only three bones have valid source and destination rows");
        fixture.producer = fixture.frame;
        fixture.palette = packet.PaletteWrites().front();
        fixture.morphBinding = packet.Copies().back().binding; fixture.morph = packet.Copies().back().target;
        state.Accept();
    };

    const ProgramInvocation entry{raster, {TargetKind::VertexShader, 0}};
    std::vector<std::uint8_t> admissions(programSet.size(), SelectDependency);
    admissions[raster] = SelectPackageRasterCheck; admissions[rule] = SelectPackageCheck;
    Dx11VertexInputs vsInputs; vsInputs.qualified = true;
    Dx11ExecutionRequest request;
    request.enabled = true; request.device = device; request.context = context; request.commands = &state;
    request.programs = &entry; request.programCount = 1; request.draw.indexCount = 3;
    request.draw.physicalCall = PhysicalDrawCall::DrawIndexed;
    request.pipeline.owner = std::make_shared<ApmiPipelineOwner>(); request.pipeline.layout = contract.layout;
    request.pipeline.inputLayout = layout.Get(); request.pipeline.vertexShader = vs.Get();
    request.pipeline.vertexIdentity = {Knowledge::Known, vertexHash, 8, 1}; request.pipeline.pixelIdentity.knowledge = Knowledge::Null;
    request.pipeline.qualified = contract.layout->Qualify(9, 1, elements, 2, request.pipeline.vertexIdentity);
    request.pipeline.epochs = {1, 1, 1, 1, 1}; request.pipeline.vertexInputs = &vsInputs;
    request.pipeline.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    request.statics = fixture.statics; request.owner = &fixture; request.resources = &fixture;
    request.selectionPrograms = admissions.data(); request.requirePackageCheck = true; request.useRasterBatch = true;
    request.apmi = &fixture; request.apmiShaders = library;
    request.queries.context = &fixture; request.queries.textureMatches = ApmiSkinFixture::Match;
    if (gpuPosition) request.queries.filterIndex = ApmiSkinFixture::VertexFilter;
    request.queries.readBinding = +[](void* raw, Target target, Binding& out) noexcept {
        return static_cast<const ApmiSkinFixture*>(raw)->CurrentBinding(target, out);
    };
    request.original = +[](ID3D11DeviceContext* ctx, UINT length, UINT first, INT base) { ctx->DrawIndexed(length, first, base); };
    Dx11Executor executor(plan.plan->Limits().actions, 2, device, fixture.statics, nullptr);
    const auto execute = [&] { return executor.Execute(request); };

    const D3D11_BUFFER_DESC stagingDesc{output.binding.byteSize, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    ComPtr<ID3D11Buffer> staging;
    Hr(device->CreateBuffer(&stagingDesc, nullptr, &staging));
    const auto readback = [&](ID3D11Buffer* buffer, float offset, bool liveDelta, bool sentinel = false, bool longLive = false) {
        context->CopyResource(staging.Get(), buffer);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Hr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        const auto* result = static_cast<const float*>(mapped.pData);
        bool exact = true;
        for (UINT index = 0; index < vertices; ++index)
        {
            auto expected = restVertex;
            const auto id = sourceIds[index];
            expected[0] += offset;
            if (liveDelta && bodyMeshes.empty() && id == 1) expected[0] += 4.0f;
            if (liveDelta && id > captured.size() && (longLive || id == captured.size() + 1)) expected[0] += 9.0f;
            for (unsigned field = 0; field < expected.size(); ++field)
                exact &= result[std::size_t(index) * expected.size() + field] == (sentinel ? -123.0f : expected[field]);
        }
        context->Unmap(staging.Get(), 0);
        Check(exact, "GPU output must match every current/previous vertex field");
    };
    fixture.frame = 10001;
    const auto noPalette = execute();
    Check(!noPalette && !noPalette.consumed && !fixture.reservations, "Skin requires this frame's actual palette writes");
    attach(2.0f, 0);
    fixture.palette.bones.reset(blocks - 1);
    const auto partialPalette = execute();
    Check(!partialPalette && !partialPalette.consumed && !fixture.reservations, "Live palette must cover every weighted bone");
    fixture.palette.bones.set(blocks - 1);
    const FLOAT sentinel[]{-123, -123, -123, -123};
    context->ClearUnorderedAccessViewFloat(output.uav, sentinel);
    const auto rejectedSuffix = execute();
    if (rejectedSuffix.error != Dx11ExecutionError::IndexBounds)
        throw std::runtime_error("Skin suffix: " + std::to_string(unsigned(rejectedSuffix.error)) + "/" +
            std::to_string(unsigned(rejectedSuffix.prepared.error)) + ": " + (rejectedSuffix.failureReason ? rejectedSuffix.failureReason : "unexpected refusal"));
    Check(rejectedSuffix.error == Dx11ExecutionError::IndexBounds && !rejectedSuffix.consumed && !fixture.reservations && !fixture.calls,
        "Invalid raster suffix must not submit the prepared Skin prefix");
    Check(passIsClear(), "Rejected draw leaves the scoped pass unset");
    Binding empty;
    Check(state.ReadResource(skin.apmiPosition, empty) && !empty.object, "Reject vertex journal with suffix");
    readback(output.buffer, 0, false, true);
    Check(state.InitializeVariable(count, 3.0f), "Correct synthetic draw range");
    const auto verifyRestoredIA = [&] {
        for (const UINT slot : {0u, DispatchHistoryVertexSlot})
        {
            ComPtr<ID3D11Buffer> buffer;
            UINT stride = UINT_MAX, offset = UINT_MAX;
            context->IAGetVertexBuffers(slot, 1, &buffer, &stride, &offset);
            if (slot == DispatchHistoryVertexSlot)
            {
                if (buffer != originalHistory || stride != originalHistoryStride || offset != originalHistoryOffset)
                    throw std::runtime_error("Native history restore: bound=" + std::to_string(bool(buffer)) +
                        ", stride=" + std::to_string(stride) + ", offset=" + std::to_string(offset) +
                        ", original=" + std::to_string(originalHistoryStride) + "/" + std::to_string(originalHistoryOffset));
            }
            else Check(buffer.Get() == fixture.nativeVertex.buffer && stride == ApmiVertexStride && !offset, "Restore authentic IA slots");
        }
    };
    const auto verifyDraw = [&] {
        const auto result = execute();
        if (!result) throw std::runtime_error(std::to_string(unsigned(result.error)) + "/" + std::to_string(unsigned(result.prepared.error)) +
            ": " + (result.failureReason ? result.failureReason : result.bindingReadFailure ? result.bindingReadFailure : "Skin draw failed"));
        Check(result.consumed && result.originalSkipped && !result.originalCalled && result.rasterCalls == 1 && fixture.restoredCompute && fixture.CheckCs(),
            "Submit exactly one replacement raster and restore all CS slots before it");
        Check(fixture.usedReplacementIndex, "Physical draw binds the replacement R32_UINT triangle, not the native index buffer");
        Check(passIsClear(), "Successful draw resets the PRE pass outside its index callback");
        verifyRestoredIA();
        Check(fixture.drawn[0] && fixture.drawn[1] && fixture.drawn[0] != fixture.drawn[1], "Physical draw reads independent current and history VBs");
    };
    verifyDraw();
    float sameValue = -1.0f, previousValue = -1.0f;
    Check(state.ReadVariable(same, sameValue) && state.ReadVariable(sameAsPresent, previousValue) && !sameValue && !previousValue,
        "First draw distinguishes two real CBs and has no Present alias");
    const NativePresentValues presentValues;
    Check(state.BeginVariablePresent(&present, 1, presentValues, true) && state.CompleteVariablePresent(true, presentValues),
        "Rotate exact identity once at the simulated successful Present return");
    context->PSSetConstantBuffers(2, 1, fixture.constant.GetAddressOf());
    const auto oldId = fixture.aliases[skin.apmiPosition].value.binding.object;
    readback(fixture.drawn[0].Get(), 2.0f, false); readback(fixture.drawn[1].Get(), 2.0f, false);

    ComPtr<ID3D11Device5> device5; ComPtr<ID3D11DeviceContext4> context4; ComPtr<ID3D11Fence> fence;
    Hr(device->QueryInterface(IID_PPV_ARGS(&device5))); Hr(context->QueryInterface(IID_PPV_ARGS(&context4)));
    Hr(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    const auto retire = [&](unsigned flight) {
        const auto done = fence->GetCompletedValue();
        if (done == UINT64_MAX || done < flight + 1) return false;
        fixture.owners[flight].Trim();
        return true;
    };
    const auto seal = [&](unsigned flight, std::uint64_t serial) {
        Hr(context4->Signal(fence.Get(), serial)); context->Flush();
        const auto deadline = GetTickCount64() + 10000;
        while (fence->GetCompletedValue() < serial && GetTickCount64() < deadline) SwitchToThread();
        Check(fence->GetCompletedValue() == serial, "GPU fence retires exact reader batch");
        fixture.owners[flight].Trim();
    };
    Check(!retire(0) && !fixture.pending && fixture.owners[0].Count(), "CPU return does not retire raster batch owners");
    seal(0, 1);
    fixture.flight = 1; fixture.frame = 20005;
    Check(state.InitializeVariable(live, 1.0f), "Enable optional morph branch");
    attach(10.0f, 1);
    const auto rejectedHistory = execute();
    Check(!rejectedHistory && !rejectedHistory.consumed && fixture.calls == 1, "Failed Present cannot authorize previous Position");
    fixture.presented = 15000;
    const auto staleHistory = execute();
    Check(!staleHistory && !staleHistory.consumed && fixture.calls == 1, "Stale Present identity does not authorize previous Position");
    fixture.presented = 10001;
    auto previousMorphOwner = std::move(fixture.morph);
    if (morph)
    {
        const auto rejectedMorph = execute();
        Check(!rejectedMorph && !rejectedMorph.consumed && fixture.calls == 1, "Reject an unowned live morph snapshot");
        fixture.morph = std::move(previousMorphOwner);
    }
    verifyDraw();
    Check(state.ReadVariable(same, sameValue) && state.ReadVariable(sameAsPresent, previousValue) && sameValue == 1.0f && previousValue == 1.0f,
        "Second draw authenticates the same actual VS/PS object across Present");
    ComPtr<ID3D11Buffer> actualVertex, actualPixel;
    Check(ReadDx11RasterConstant(context, {TargetKind::VertexConstant, 0}, actualVertex) &&
        ReadDx11RasterConstant(context, {TargetKind::PixelConstant, 2}, actualPixel) &&
        actualVertex.Get() == fixture.constant.Get() && actualPixel.Get() == fixture.constant.Get(), "Identity-only CB queries never change the original GPU bindings");
    readback(fixture.drawn[0].Get(), 10.0f, morph); readback(fixture.drawn[1].Get(), 2.0f, false);
    Dx11RetainedBinding available;
    Check(!retire(1) && !fixture.AcquireApmiVertex(skin.apmiPosition, source.Bytes(), available),
        "New reader batch pins the old Position: an alias rollover cannot recycle it");
    seal(1, 2);
    Check(fixture.AcquireApmiVertex(skin.apmiPosition, source.Bytes(), available) && available.value.binding.object == oldId,
        "Physical buffer is reusable only after its last reader fence completed");
    const auto completePresent = [&] {
        Check(state.BeginVariablePresent(&present, 1, presentValues, true) && state.CompleteVariablePresent(true, presentValues),
            "Apply authored ready reset at Present");
    };
    completePresent();
    fixture.frame = 30009; fixture.flight = 0;
    Check(state.InitializeVariable(variable("$reuse"), 1.0f), "Select authored presented-pose fallback without a new producer");
    const auto staleFallback = execute();
    Check(!staleFallback && !staleFallback.consumed && fixture.calls == 2, "Never fall back to an older or unpresented frame");
    fixture.presented = 20005;
    fixture.resourceGap = 1;
    const auto unsafeFallback = execute();
    Check(!unsafeFallback && !unsafeFallback.consumed && fixture.calls == 2, "Never reuse pose across a resource gap");
    fixture.resourceGap = 0;
    const auto reused = execute();
    Check(reused && reused.consumed && reused.originalSkipped && fixture.calls == 3 && !fixture.pending && fixture.owners[0].Count(),
        "An authored fallback can bind the exact preceding presented pair without a new dispatch");
    verifyRestoredIA();
    readback(fixture.drawn[0].Get(), 10.0f, morph); readback(fixture.drawn[1].Get(), 2.0f, false);
    seal(0, 3);
    available = {};
    fixture.frame = 40013; fixture.presented = 30009; fixture.resourceGap = 2;
    completePresent();
    float ready = -1.0f;
    Check(state.ReadVariable(variable("$ready"), ready) && !ready && state.InitializeVariable(variable("$reuse"), 0.0f),
        "The authored no-history branch seeds both streams from a fresh dispatch");
    attach(14.0f, 2, morph);
    verifyDraw();
    readback(fixture.drawn[0].Get(), 14.0f, morph, false, morph); readback(fixture.drawn[1].Get(), 14.0f, morph, false, morph);
    seal(0, 4);
    context->ClearState();
    if (gpuPosition) std::cout << "PASS original body morph tables: 113511 vertices, 28 high IDs, short and long live windows, indexed high-ID vertex; GPU-only vb0 filter 12927375 consumed\n";
    std::cout << "PASS APMI installed " << (morph ? "Skin" : "Scene2 Skin") << " kernel blocks=" << blocks << " vertices=" << vertices
              << " production executor, CB identity, presented fallback, fresh history seed and GPU retirement"
              << (rawPoseWindow ? ", consumed the RAW pose tail bone" : "")
              << (historyUnbound ? ", restored native null vb3\n" : historyPlaceholder ? ", restored bound zero-stride vb3 and offset\n" : "\n");
}
