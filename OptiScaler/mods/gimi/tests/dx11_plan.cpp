#include <mods/gimi/GimiDx11Plan.h>
#include <mods/gimi/GimiDrawCache.h>
#include <mods/gimi/GimiPhysicalPackageTail.h>
#include <mods/gimi/GimiPhysicalTail.h>
#include <mods/gimi/GimiRasterObservers.h>
#include <mods/gimi/GimiSelection.h>

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
unsigned checks = 0;

void Check(bool condition, const char* message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void PhysicalPackageTailContract()
{
    constexpr UINT stride = 16;
    constexpr UINT nativeBytes = 4 * stride;
    constexpr UINT grownBytes = 8 * stride;
    constexpr UINT bind = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_STREAM_OUTPUT;
    const D3D11_BUFFER_DESC original{nativeBytes, D3D11_USAGE_DEFAULT, bind, 0, 0, 0};
    const D3D11_BUFFER_DESC grown{grownBytes, D3D11_USAGE_DEFAULT, bind, 0, 0, 0};
    const gimi::BufferResizeRule resize{0x12345678, grownBytes, grownBytes / stride, stride, 0};
    gimi::Dx11StreamOutputContract stream;
    stream.qualified = stream.vertexPassthrough = true;
    stream.entryCount = stream.strideCount = stream.slots = stream.maxVertices = stream.instances = 1;
    stream.strides[0] = stride;
    stream.elements[0].count = stride / 4;
    const auto plan = [&](const auto& actual, UINT nativeWritten, UINT packageWritten, const auto& contract) {
        return gimi::PlanPhysicalPackageTail(original, actual, resize, nativeWritten, packageWritten, contract);
    };

    const auto whole = plan(grown, nativeBytes, grownBytes, stream);
    Check(whole && whole.begin == nativeBytes && whole.end == grownBytes && whole.stride == stride,
          "Physical copy spans exactly the declared extension, never the native allocation");
    const auto shorter = plan(grown, nativeBytes - stride, grownBytes - stride, stream);
    Check(shorter && shorter.begin == nativeBytes && shorter.end == grownBytes - stride,
          "A shorter write cannot extend the copy into unused allocation bytes or back into the native prefix");
    Check(!plan(original, nativeBytes, grownBytes, stream), "Original-size buffer has no physical extension");
    Check(!plan(grown, nativeBytes, nativeBytes, stream), "An unwritten extension cannot be published");
    Check(!plan(grown, nativeBytes, grownBytes - 1, stream), "Partial records cannot be copied");
    Check(!plan(grown, nativeBytes + stride, grownBytes, stream), "The native write must not overlap the extension");
    auto writable = grown;
    writable.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
    Check(!plan(writable, nativeBytes, grownBytes, stream), "Extra writable bind route disqualifies the physical plan");
    auto incomplete = stream;
    --incomplete.elements[0].count;
    Check(!plan(grown, nativeBytes, grownBytes, incomplete), "A stride with unwritten bytes is not a packed stream");
    incomplete = stream;
    incomplete.elements[0].gap = true;
    Check(!plan(grown, nativeBytes, grownBytes, incomplete), "A declaration gap is not written data");

    const gimi::PhysicalPackageTail tail{2, 3, 5, 7, 11, 13, whole.begin, whole.end, whole.stride, 0};
    const gimi::PhysicalPackageTailUse use{
        tail.session, tail.revision, tail.object, tail.generation, tail.streamEpoch, tail.resourceEpoch,
        tail.begin, tail.end, tail.stride, 0, true, true, false, true};
    const auto allows = [&](const auto& candidate) { return gimi::AllowsPhysicalPackageTail(tail, candidate); };
    Check(allows(use), "An exact match may read the whole committed interval");
    auto read = use;
    read.begin += stride;
    read.end -= stride;
    Check(allows(read), "A nonempty subrange may read within the committed interval");
    read.end = read.begin;
    Check(!allows(read), "An empty read does not inherit the tail proof");
    read = use;
    --read.begin;
    Check(!allows(read), "A read crossing the native prefix cannot use the tail proof");
    read = use;
    ++read.end;
    Check(!allows(read), "A read partly past the written end cannot use the tail proof");
    Check(!gimi::AllowsPhysicalPackageTail({}, use), "No committed write means no physical tail read");

    const auto rejectChange = [&](auto field, const char* message) {
        auto changed = use;
        ++(changed.*field);
        Check(!allows(changed), message);
    };
    rejectChange(&gimi::PhysicalPackageTailUse::object, "A different native IA object cannot inherit the proof");
    rejectChange(&gimi::PhysicalPackageTailUse::revision, "A rewrite invalidates the previous content revision");
    rejectChange(&gimi::PhysicalPackageTailUse::session, "A new session cannot inherit the proof");
    rejectChange(&gimi::PhysicalPackageTailUse::generation, "A new device generation cannot inherit the proof");
    rejectChange(&gimi::PhysicalPackageTailUse::streamEpoch, "A gap in stream observation invalidates the proof");
    rejectChange(&gimi::PhysicalPackageTailUse::resourceEpoch, "A gap in resource observation invalidates the proof");
    rejectChange(&gimi::PhysicalPackageTailUse::stride, "A different IA stride cannot use this tail proof");
    rejectChange(&gimi::PhysicalPackageTailUse::offset, "A differently offset IA binding cannot use this tail proof");

    const auto rejectToggle = [&](auto field, const char* message) {
        auto changed = use;
        changed.*field = !(changed.*field);
        Check(!allows(changed), message);
    };
    rejectToggle(&gimi::PhysicalPackageTailUse::selectedCustomIndex, "Non-package indices cannot use the special tail path");
    rejectToggle(&gimi::PhysicalPackageTailUse::actualSavedIa0, "A different saved IA binding cannot use this tail proof");
    rejectToggle(&gimi::PhysicalPackageTailUse::explicitIa0, "An explicit package slot-zero binding cannot borrow the native proof");
    rejectToggle(&gimi::PhysicalPackageTailUse::coverageCurrent, "Lost write observation cannot be repaired with saved metadata");
}

void ShaderOverrideGroups(const std::filesystem::path& executable)
{
    const auto root = std::filesystem::absolute(executable).parent_path() /
        ("gimi-shader-groups-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    gimi::LoadRequest load;
    load.root = root;
    load.files = {"main.ini"};
    const auto compile = [&](std::string_view first, std::string_view last, std::string_view extra) {
        std::ofstream source(root / "main.ini", std::ios::binary | std::ios::trunc);
        source << "[Constants]\nglobal $seen=0\n[ShaderOverrideZ]\nhash=1234567890abcdef\n" << last << extra
               << "[ShaderOverrideA]\nhash=1234567890abcdef\nfilter_index=19\n$seen=1\n" << first;
        source.close();
        Check(bool(source), "Write shader group fixture");
        const auto config = gimi::LoadConfig(load);
        Check(bool(config), "Load shader group fixture");
        gimi::CompileRequest request;
        request.config = config.config;
        request.entries = {"shaderoverridea"};
        return gimi::CompilePlan(request);
    };
    constexpr std::uint64_t hash = 0x1234567890abcdefull;
    const auto verify = [&](const auto& result, bool observable) {
        Check(bool(result), "Authorized duplicate group compiles");
        const auto& plan = *result.plan;
        const auto link = gimi::LinkShaderEntry(plan, {gimi::Knowledge::Known, hash, 7, 13},
            gimi::ShaderModel::PS50, {gimi::TargetKind::PixelShader, 0});
        Check(link && link.link.count == 2 && plan.Programs()[link.link.programs[0].program].name == "shaderoverridea" &&
              plan.Programs()[link.link.programs[1].program].name == "shaderoverridez",
              "Both exact entries link in canonical source semantics, even under overrule");
        Check(link.link.filterIndex == 1.0f, "Canonical last section's omitted filter clears earlier filter");
        gimi::RasterObservers observers;
        gimi::Diagnostic failure;
        Check(observers.Compile(plan, failure), "Independent observer admission compiles");
        const auto roots = observers.For(hash, gimi::ShaderModel::PS50).exact;
        Check(observable ? roots && roots->size() == 2 && (*roots)[0].program == link.link.programs[0].program &&
            (*roots)[1].program == link.link.programs[1].program : roots == nullptr,
            "Independent observation admits both ordered siblings or none");
    };
    verify(compile("", "allow_duplicate_hash=overrule\n", "post $seen=2\n"), true);
    verify(compile("allow_duplicate_hash=true\n", "allow_duplicate_hash=true\n", "draw=3,0\n"), false);
    const auto unauthorized = compile("allow_duplicate_hash=true\n", "", "post $seen=2\n");
    Check(!unauthorized && !unauthorized.diagnostics.empty() && unauthorized.diagnostics.front().message.find("Duplicate") != std::string::npos,
          "One true without overrule cannot authorize the group");
}

void ProductionMatches(const std::filesystem::path& executable)
{
    const auto root = std::filesystem::absolute(executable).parent_path() /
        ("gimi-descriptors-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    {
        std::ofstream source(root / "main.ini", std::ios::binary);
        source << R"ini([CommandListEntry]
[TextureOverrideBuffer]
match_bind_flags = index_buffer
match_usage = immutable
[TextureOverrideTexture]
match_type = texture2d
match_bind_flags = shader_resource render_target
match_usage = default
match_format = r8_typeless
[TextureOverrideHash]
hash = 12345678
filter_index = 17
match_first_index = 0
match_index_count = 3
)ini";
        Check(static_cast<bool>(source), "Write real descriptor program fixture");
    }
    gimi::LoadRequest load;
    load.root = root;
    load.files = {"main.ini"};
    const auto config = gimi::LoadConfig(load);
    Check(static_cast<bool>(config), "Load real descriptor program source");
    gimi::CompileRequest compile;
    compile.config = config.config;
    compile.entries = {"commandlistentry"};
    const auto compiled = gimi::CompilePlan(compile);
    Check(static_cast<bool>(compiled), "Compile real descriptor and hash rules together");
    const auto& plan = *compiled.plan;
    Check(plan.BufferDescriptorCandidates().second == 1 && plan.TextureDescriptorCandidates().second == 1,
          "Hash override is excluded from production descriptor candidates");
    constexpr std::uint64_t generation = 23;
    gimi::ResourceIdentity resource;
    resource.knowledge = gimi::Knowledge::Known;
    resource.kind = gimi::IdentityKind::Buffer;
    resource.origin = gimi::ResourceOrigin::Game;
    resource.object = 41;
    resource.deviceGeneration = 7;
    resource.descriptorGeneration = 13;
    resource.buffer.Usage = D3D11_USAGE_IMMUTABLE;
    resource.buffer.BindFlags = D3D11_BIND_INDEX_BUFFER;
    const gimi::BufferDescriptorTable buffers(plan);
    const auto* buffer = buffers.Find(resource);
    Check(buffers.Active() && buffer && !buffer->overflow && buffer->count == 1 &&
          buffer->programs[0] == plan.BufferDescriptorCandidates().first[0].program,
          "Compiled buffer rule registers its actual production program ID");
    resource.buffer.Usage = D3D11_USAGE_DEFAULT;
    const auto* defaultBuffer = buffers.Find(resource);
    Check(defaultBuffer && !defaultBuffer->count, "Other buffer usages are known nonmatches");
    resource.buffer.Usage = D3D11_USAGE_IMMUTABLE;
    resource.buffer.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    const auto* extraBufferBits = buffers.Find(resource);
    Check(extraBufferBits && !extraBufferBits->count, "Production buffer candidate rejects extra native flags");
    resource.buffer.BindFlags = D3D11_BIND_INDEX_BUFFER;
    resource.descriptorGeneration = 0;
    Check(!buffers.Find(resource), "Buffer without descriptor provenance stays unknown");
    resource.descriptorGeneration = 13;
    resource.origin = gimi::ResourceOrigin::Custom;
    Check(!buffers.Find(resource), "Custom buffer does not acquire game descriptor authority");
    resource.origin = gimi::ResourceOrigin::Game;
    resource.kind = gimi::IdentityKind::Texture2D;
    resource.texture.Usage = D3D11_USAGE_DEFAULT;
    resource.texture.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    resource.texture.Format = DXGI_FORMAT_R8_TYPELESS;
    gimi::OutputViewMetadata view;
    view.view = 71;
    view.generation = 17;
    view.sliceCount = 1;
    view.format = DXGI_FORMAT_R8_UNORM;
    const auto texture = gimi::PrepareTextureDescriptorMatches(plan, generation, resource, view);
    Check(texture.ready && !texture.overflow && texture.count == 1 &&
          texture.programs[0] == plan.TextureDescriptorCandidates().first[0].program,
          "Compiled texture rule registers through production descriptor matching");
    Check(texture.planGeneration == generation && texture.object == resource.object &&
          texture.deviceGeneration == resource.deviceGeneration && texture.descriptorGeneration == resource.descriptorGeneration &&
          texture.output == view, "Texture match retains actual output view separately from resource format");
    resource.texture.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
    const auto extraTextureBits = gimi::PrepareTextureDescriptorMatches(plan, generation, resource, view);
    Check(extraTextureBits.ready && !extraTextureBits.count, "Production texture candidate rejects extra native flags");
    resource.texture.BindFlags &= ~D3D11_BIND_UNORDERED_ACCESS;
    resource.texture.Format = DXGI_FORMAT_R8_UNORM;
    const auto typedResource = gimi::PrepareTextureDescriptorMatches(plan, generation, resource, view);
    Check(typedResource.ready && !typedResource.count, "Typed output view cannot authorize the wrong resource format");
    resource.texture.Format = DXGI_FORMAT_R8_TYPELESS;
    resource.descriptorGeneration = 0;
    Check(!gimi::PrepareTextureDescriptorMatches(plan, generation, resource, view).ready,
          "Unidentified descriptor cannot publish a production texture match");

    constexpr std::uint64_t vertexShaderHash = 0x19b6e569c3b53ae0;
    gimi::LayoutRequest layout;
    layout.contract = 53;
    layout.vertexShaderHash = vertexShaderHash;
    layout.elements = {{"POSITION", 0, 0, 0, DXGI_FORMAT_R32G32B32_FLOAT}};
    layout.strides[0] = 12;
    auto historyLayout = layout;
    historyLayout.elements.push_back({"TEXCOORD", 3, 3, 24, DXGI_FORMAT_R32G32_FLOAT});
    Check(!gimi::CompileLayout(historyLayout), "Ordinary layout still requires a stride for each declared slot");
    historyLayout.replacementOnlySlots = 1u << 3;
    const auto unboundHistory = gimi::CompileLayout(historyLayout);
    Check(unboundHistory && unboundHistory.layout->Slots() == 9 && unboundHistory.layout->Strides()[3] == 0 &&
          unboundHistory.layout->Ends()[3] == 32, "Unbound history preserves the actual slot and minimum replacement stride");
    historyLayout.strides[3] = 40;
    Check(!gimi::CompileLayout(historyLayout), "A native stride cannot be registered as an unbound history slot");
    historyLayout.strides[3] = 0;
    historyLayout.elements.back().offset = D3D11_REQ_MULTI_ELEMENT_STRUCTURE_SIZE_IN_BYTES;
    Check(!gimi::CompileLayout(historyLayout), "Unbound history does not bypass the input element bound");
    historyLayout.elements.pop_back();
    Check(!gimi::CompileLayout(historyLayout), "Unbound history cannot invent a slot absent from the native layout");
    const auto layoutResult = gimi::CompileLayout(layout);
    Check(static_cast<bool>(layoutResult), "Compile the original APMI draw layout");
    gimi::DrawCache cache(compiled.plan, layoutResult.layout, buffers, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, generation);
    gimi::IndexedDrawSnapshot draw;
    draw.immediate = draw.drawIndexed = true;
    draw.draw.physicalCall = gimi::PhysicalDrawCall::DrawIndexed;
    draw.draw.indexCount = 3;
    draw.epochs = {generation, 5, 7, 7, 11};
    draw.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    draw.layout = {gimi::Knowledge::Known, 61, layout.contract, 7};
    draw.vertexShader = {gimi::Knowledge::Known, vertexShaderHash, 67, 7};
    draw.indexBinding = {41, 0, 7, 0, 0, DXGI_FORMAT_R16_UINT, 6};
    auto& index = draw.indexIdentity;
    index = resource;
    index.kind = gimi::IdentityKind::Buffer;
    index.descriptorGeneration = 13;
    index.contentGeneration = 17;
    index.hashKnown = index.contentKnown = true;
    index.upstreamHash = 0x12345678;
    index.buffer = {6, D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0};
    draw.indices = {true, 41, 17, 0, 0, 3, 0, 2, DXGI_FORMAT_R16_UINT};
    draw.vertices[0] = {71, 0, 7, 12, 0, 0, 36};
    auto& vertex = draw.vertexIdentities[0];
    vertex = index;
    vertex.object = 71;
    vertex.hashKnown = vertex.contentKnown = false;
    vertex.buffer = {36, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_UNORDERED_ACCESS, 0, 0, 0};
    gimi::MatchSubject subject{{gimi::TargetKind::IndexBuffer, 0}, draw.indexBinding, index};
    auto nativeHistory = draw;
    auto& position = nativeHistory.vertexIdentities[0];
    position.hashKnown = position.contentKnown = true;
    position.buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    nativeHistory.vertexIdentities[3] = position;
    nativeHistory.vertices[3] = {position.object, 0, 7, 0, 4, 0, 36};
    gimi::DrawCache historyCache(compiled.plan, unboundHistory.layout, buffers, draw.topology, generation);
    Check(historyCache.Lookup(true, nativeHistory, subject).status == gimi::MatchStatus::Unsupported,
        "Replacement-only history is not a readable native stream even with a known buffer");
    const auto check = [&](gimi::DrawCache::CheckMode mode) {
        std::array<gimi::Id, 4> matches{};
        std::uint32_t count = 0;
        const auto valid = cache.CopyTextureMatches(true, draw, subject, matches.data(),
            static_cast<std::uint32_t>(matches.size()), count, mode);
        const auto hash = plan.Candidates(0x12345678, false);
        return valid && count == 2 && hash.second == 1 && matches[0] == hash.first[0].program &&
            matches[1] == plan.BufferDescriptorCandidates().first[0].program;
    };
    using Mode = gimi::DrawCache::CheckMode;
    Check(!check(Mode::Package), "Ordinary package Check still requires the native vertex proof");
    Check(check(Mode::ApmiOriginalIndex), "APMI checks the exact original index rule with a GPU-only native vertex buffer");
    Check(cache.Lookup(true, draw, subject).status == gimi::MatchStatus::Unknown,
          "APMI Check does not publish ordinary raster eligibility");
    gimi::CachedIdentityQueries identities;
    identities.owner = &vertex;
    identities.resource = +[](void* owner, gimi::Binding, gimi::ResourceIdentity& identity) noexcept {
        identity = *static_cast<const gimi::ResourceIdentity*>(owner); return true;
    };
    const auto filterVertex = [&](bool apmi, float& value) {
        gimi::DrawQueryAdapter adapter(cache, plan, draw, identities, true, {nullptr, nullptr, nullptr, apmi});
        const auto queries = adapter.Commands();
        return queries.filterIndex(queries.context, plan, {{gimi::TargetKind::VertexBuffer, 0}, draw.vertices[0], &draw.draw}, value);
    };
    vertex.hashKnown = vertex.creationHashKnown = true;
    vertex.upstreamHash = 0xdeadbeef;
    vertex.creationHash = 0x12345678;
    float value = -1;
    Check(filterVertex(true, value) && value == 17, "APMI VB filter matches the recorded creation hash after UAV writes");
    vertex.creationHash = 0;
    Check(filterVertex(true, value) && value == 0, "Different creation identity cannot reuse the previous filter cache hit");
    vertex.creationHash = 0x12345678;
    vertex.creationHashKnown = false;
    Check(!filterVertex(true, value), "Unknown GPU vertex creation identity is not a proven no-match");
    vertex.creationHashKnown = true;
    ++vertex.deviceGeneration;
    Check(!filterVertex(true, value), "A creation hash from another device epoch is not eligible");
    --vertex.deviceGeneration;
    ++vertex.descriptorGeneration;
    vertex.buffer.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    Check(!filterVertex(true, value), "Creation metadata cannot authenticate a shared game vertex buffer");
    ++vertex.descriptorGeneration;
    vertex.buffer.MiscFlags = 0;
    ++draw.draw.firstIndex;
    Check(filterVertex(true, value) && value == 0, "APMI filter still requires the override's exact draw arguments");
    --draw.draw.firstIndex;
    Check(!filterVertex(false, value) || value != 17, "Ordinary raster filters do not inherit the APMI GPU creation lookup");
    gimi::MatchSubject vertexSubject{{gimi::TargetKind::VertexBuffer, 0}, draw.vertices[0], vertex};
    gimi::Id match{}; std::uint32_t matchCount = 0;
    Check(!cache.CopyTextureMatches(true, draw, vertexSubject, &match, 1, matchCount, Mode::Package) || !matchCount,
        "Creation-only VB filtering cannot trigger a TextureOverride callback");
    ++draw.indices.contentGeneration;
    Check(!check(Mode::ApmiOriginalIndex), "APMI cannot inherit a stale index window");
    --draw.indices.contentGeneration;
    ++subject.resource.contentGeneration;
    Check(!check(Mode::ApmiOriginalIndex), "APMI cannot match a different content revision on the same index binding");
    --subject.resource.contentGeneration;
    ++draw.draw.firstIndex;
    ++draw.indices.first;
    Check(!check(Mode::ApmiOriginalIndex), "APMI checks the host index bounds before returning overrides");
    --draw.draw.firstIndex;
    --draw.indices.first;
    ++subject.binding.offset;
    Check(!check(Mode::ApmiOriginalIndex), "A different binding cannot use the original APMI index window");
    --subject.binding.offset;
    draw.draw.physicalCall = gimi::PhysicalDrawCall::Unknown;
    Check(!check(Mode::ApmiOriginalIndex), "Unknown draw type cannot enter the APMI index lane");
}
}

int main(int argumentCount, char** arguments)
{
    try
    {
        using namespace gimi::runtime;
        Selection selection;
        selection.enabled = true;
        selection.hostRoot = "d3dx.ini";
        Check(!IsLocalMeshSelection(Game::Genshin, selection), "Host without a selected package is not a local model");
        selection.ini = "model.ini|second.ini";
        Check(IsLocalMeshSelection(Game::Genshin, selection), "Explicit single or multiple local packages start at creation");
        Check(!IsLocalMeshSelection(Game::StarRail, selection) && !IsLocalMeshSelection(Game::ZenlessZoneZero, selection), "Other game policy is unchanged");
        selection.component = "explicit";
        Check(!IsLocalMeshSelection(Game::Genshin, selection), "An explicit component is not a whole model package");
        selection.component.clear();
        selection.entries.push_back({"explicit", "ib"});
        Check(!IsLocalMeshSelection(Game::Genshin, selection), "An explicit entry is not a whole model package");
        selection.entries.clear();
        selection.enabled = false;
        Check(!IsLocalMeshSelection(Game::Genshin, selection), "A disabled model selection stays disabled");
        gimi::OverrideSpec buffer;
        buffer.matchKind = gimi::OverrideMatchKind::BufferDescriptor;
        buffer.bindFlags = gimi::ResourceBind::IndexBuffer;
        buffer.usage = gimi::ResourceUsage::Immutable;
        D3D11_BUFFER_DESC actualBuffer{};
        actualBuffer.Usage = D3D11_USAGE_IMMUTABLE;
        actualBuffer.BindFlags = D3D11_BIND_INDEX_BUFFER;
        Check(gimi::MatchesDx11Descriptor(buffer, actualBuffer), "Exact index descriptor matches logical rule");
        actualBuffer.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
        Check(!gimi::MatchesDx11Descriptor(buffer, actualBuffer), "Extra supported native bind bit rejects");
        actualBuffer.BindFlags = D3D11_BIND_INDEX_BUFFER | D3D11_BIND_UNORDERED_ACCESS;
        Check(!gimi::MatchesDx11Descriptor(buffer, actualBuffer), "Extra native UAV bit rejects");
        actualBuffer.BindFlags = D3D11_BIND_INDEX_BUFFER;
        actualBuffer.Usage = D3D11_USAGE_DEFAULT;
        Check(!gimi::MatchesDx11Descriptor(buffer, actualBuffer), "Different usage rejects");
        const gimi::ResourceUsage usages[] = {gimi::ResourceUsage::Default, gimi::ResourceUsage::Immutable,
            gimi::ResourceUsage::Dynamic, gimi::ResourceUsage::Staging};
        const D3D11_USAGE nativeUsages[] = {D3D11_USAGE_DEFAULT, D3D11_USAGE_IMMUTABLE, D3D11_USAGE_DYNAMIC, D3D11_USAGE_STAGING};
        for (unsigned expected = 0; expected < 4; ++expected)
            for (unsigned actual = 0; actual < 4; ++actual)
                Check(gimi::MatchesDx11Usage(usages[expected], nativeUsages[actual]) == (expected == actual),
                      "Usage mapping remains exact for all admitted values");
        gimi::OverrideSpec texture;
        texture.matchKind = gimi::OverrideMatchKind::Texture2DDescriptor;
        texture.bindFlags = gimi::ResourceBind::ShaderResource | gimi::ResourceBind::RenderTarget;
        texture.resourceFormat = gimi::ResourceFormat::R8Typeless;
        D3D11_TEXTURE2D_DESC actualTexture{};
        actualTexture.Usage = D3D11_USAGE_DEFAULT;
        actualTexture.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        actualTexture.Format = DXGI_FORMAT_R8_TYPELESS;
        Check(gimi::MatchesDx11Descriptor(texture, actualTexture), "Whole typeless texture descriptor matches");
        actualTexture.Format = DXGI_FORMAT_R8_UNORM;
        Check(!gimi::MatchesDx11Descriptor(texture, actualTexture), "Typed resource cannot match typeless intent");
        actualTexture.Format = DXGI_FORMAT_R8_TYPELESS;
        actualTexture.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
        Check(!gimi::MatchesDx11Descriptor(texture, actualTexture), "Texture extra bits do not become contains semantics");
        actualTexture.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        Check(!gimi::MatchesDx11Descriptor(texture, actualTexture), "Missing render-target bit rejects");
        actualTexture.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        Check(gimi::MatchesDx11Descriptor(texture, actualTexture), "Restore exact descriptor before hash-only negative control");
        texture.matchKind = gimi::OverrideMatchKind::Hash;
        Check(!gimi::MatchesDx11Descriptor(texture, actualTexture), "Hash rule cannot acquire descriptor authority");
        Check(argumentCount >= 1, "Fixture has an executable path");
        ProductionMatches(arguments[0]);
        ShaderOverrideGroups(arguments[0]);
        PhysicalPackageTailContract();
        std::cout << "GimiDx11Plan: " << checks << " descriptor, shader group and physical tail checks passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "GimiDx11Plan FAIL: " << error.what() << '\n';
        return 1;
    }
}
