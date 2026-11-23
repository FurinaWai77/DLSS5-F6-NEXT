#include <mods/gimi/GimiDx11Plan.h>
#include <mods/gimi/GimiDrawCache.h>
#include <mods/gimi/GimiRasterObservers.h>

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
}
}

int main(int argumentCount, char** arguments)
{
    try
    {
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
        std::cout << "GimiDx11Plan: " << checks << " descriptor and shader group checks passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "GimiDx11Plan FAIL: " << error.what() << '\n';
        return 1;
    }
}
