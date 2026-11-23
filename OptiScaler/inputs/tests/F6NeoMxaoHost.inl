// Included inside NeoBeforeSrHost. Only the production bridge declares the
// source; this fixture scores the upscaled output after a real GPU readback.
std::array<unsigned, 2> CountMxaoPixels(const D3D11_MAPPED_SUBRESOURCE& output,
    CaptureExtent extent, unsigned sourceRed, bool vertical)
{
    std::array<unsigned, 2> dark {};
    for (UINT y = extent.height/8; y < 7*extent.height/8; ++y) {
        const auto* row = static_cast<const unsigned char*>(output.pData) + y*output.RowPitch;
        for (UINT x = extent.width/16; x < 15*extent.width/16; ++x) {
            if (row[x*4] + 5u < sourceRed) ++dark[vertical ? y >= extent.height/2 : x >= extent.width/2];
        }
    }
    return dark;
}

bool HasUnoccludedSceneColor(const D3D11_MAPPED_SUBRESOURCE& output, CaptureExtent extent,
    std::uint32_t original, bool vertical)
{
    // Probe on either side of the long axis of the step. The center may darken.
    for (unsigned edge : {1u, 15u}) {
        const UINT x = vertical ? edge*extent.width/16 : extent.width/2;
        const UINT y = vertical ? extent.height/2 : edge*extent.height/16;
        const auto* pixel = static_cast<const unsigned char*>(output.pData) + y*output.RowPitch + x*4;
        for (unsigned c = 0; c < 3; ++c)
            if (std::abs(int(pixel[c]) - int((original >> (8*c)) & 255u)) > 26) return false;
    }
    return true;
}

namespace ReloadFixture
{
    using namespace reshade;
    api::effect_runtime* runtime = nullptr;
    unsigned expirations = 0;

    void Init(api::effect_runtime* value)
    {
        if (value->get_device()->get_api() == api::device_api::d3d12) runtime = value;
    }
    void Destroy(api::effect_runtime* value) { if (runtime == value) runtime = nullptr; }
    bool TechniqueState(api::effect_runtime* value, api::effect_technique technique, bool enabled)
    {
        char name[64]{};
        size_t length = sizeof(name);
        if (!enabled && value == runtime) {
            value->get_technique_name(technique, name, &length);
            if (std::strcmp(name, "ReloadProbe") == 0) ++expirations;
        }
        return false;
    }
    HMODULE Subscribe()
    {
        const auto core = GetModuleHandleW(L"ReShade64.dll");
        Check(core != nullptr, "observe the managed core already loaded by F6");
        const auto reg = Entry<HoYoShade::CoreApi::RegisterAddon>(core, "ReShadeRegisterAddon");
        const auto event = Entry<HoYoShade::CoreApi::RegisterEvent>(core, "ReShadeRegisterEvent");
        Check(reg(GetModuleHandleW(nullptr), HoYoShade::CoreApi::Version), "subscribe fixture to the public core API");
        event(addon_event::init_effect_runtime, reinterpret_cast<void*>(Init));
        event(addon_event::destroy_effect_runtime, reinterpret_cast<void*>(Destroy));
        event(addon_event::reshade_set_technique_state, reinterpret_cast<void*>(TechniqueState));
        return core;
    }
    void LoadAll(HMODULE core)
    {
        Check(runtime != nullptr && expirations == 0, "the first load occurs during a live SR feature");
        std::error_code error;
        std::filesystem::rename("ReloadProbe.fx.disabled", "ReloadProbe.fx", error);
        Check(!error, "make the additional effect discoverable only at reload");
        const auto config = Entry<HoYoShade::CoreApi::SetConfigValue>(core, "ReShadeSetConfigValue");
        config(nullptr, runtime, "GENERAL", "SkipLoadingDisabledEffects", "0");
        runtime->reload_effect_next_frame(nullptr);
    }
}

[[noreturn]] void RunMxao(std::wstring_view mode, ID3D11Device& device, ID3D11DeviceContext& context,
    IDXGISwapChain1& presentation, producer_fixture::ProducerFixture& producer,
    const auto& publishRender)
{
    const bool reload = mode == L"before-sr-neo-mxao-reload-source-values";
    const bool transition = mode == L"before-sr-neo-mxao-transition-source-values";
    const auto reloadCore = reload ? ReloadFixture::Subscribe() : nullptr;
    const bool sourceValues = mode.ends_with(L"-source-values");
    const bool unqualifiedTransfer = sourceValues || mode == L"before-sr-neo-mxao-gamma-reject";
    const bool signatureOnly = mode == L"before-sr-neo-mxao-signature";
    const bool vertical = mode == L"before-sr-neo-mxao-flip-y" || mode == L"before-sr-neo-mxao-flip-y-reverse-z" ||
        mode == L"before-sr-neo-mxao-native-flip-y";
    const bool enabled = mode == L"before-sr-neo-mxao" || signatureOnly || vertical || sourceValues;
    ComPtr<ID3D11InputLayout> signatureLayout;
    if (signatureOnly) {
        const D3D11_INPUT_ELEMENT_DESC elements[] {
            {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,8,D3D11_INPUT_PER_VERTEX_DATA,0},
        };
        ComPtr<ID3DBlob> signature;
        Hr(D3DGetInputSignatureBlob(producer_fixture::k_vertex_bytecode, sizeof(producer_fixture::k_vertex_bytecode),
            &signature), "extract actual producer input signature");
        Hr(device.CreateInputLayout(elements, 2, signature->GetBufferPointer(), signature->GetBufferSize(),
            &signatureLayout), "create the current layout from signature only");
    }
    CaptureTextures textures;
    std::optional<std::uint32_t> original;
    unsigned scored = 0;
    for (unsigned side : {0u, 1u}) {
        // A different source extent forces Neo and the owned FX runtime to rebuild.
        const UINT size = transition && side == 1 ? 448 : 384;
        if (transition) original.reset();
        // A closer rectangular step in a flat plane; only its position changes.
        std::vector<CaptureGuidePixel> depth;
        depth.reserve(size*size/8);
        const UINT firstX = vertical ? size/4 : side*size/2 + size/8;
        const UINT firstY = vertical ? side*size/2 + size/8 : size/4;
        for (UINT y = firstY; y < firstY + (vertical ? size/4 : size/2); ++y)
            for (UINT x = firstX; x < firstX + (vertical ? size/2 : size/4); ++x)
                depth.push_back({x, y, (512u << 10) | 512u, 0.75f});

        CaptureFrame frame;
        frame.render = {size,size}; frame.display = {size*2,size*2};
        frame.color_source_view = DXGI_FORMAT_R8G8B8A8_UNORM;
        frame.expect_provider = true;
        frame.retained_textures = &textures;
        frame.guides = depth;
        frame.publish_render = [&] { publishRender(size); };
        frame.color_producer = [&](ID3D11DeviceContext& writer, ID3D11Texture2D& color) {
            producer_fixture::Controls controls;
            controls.gamma = unqualifiedTransfer ? 1.25f : 1.f;
            controls.linear_rgb = {0.4f, 0.4f, 0.4f};
            if (signatureLayout) controls.before_draw = [&](ID3D11DeviceContext& ctx) { ctx.IASetInputLayout(signatureLayout.Get()); };
            if (!producer.record(writer, color, controls)) return false;
            writer.OMSetRenderTargets(0, nullptr, nullptr);
            const auto actual = ReadCenterPixel(device, writer, color);
            Check(!original || *original == actual, "producer color stays fixed at the current extent");
            original = actual;
            frame.color_r10 = frame.color_g10 = frame.color_b10 = ((actual & 255u)*1023u+127u)/255u;
            return true;
        };
        std::array<unsigned, 2> dark {};
        bool backgroundPreserved = false;
        frame.validate_provider_color = [&](const D3D11_MAPPED_SUBRESOURCE& output) {
            Check(original.has_value(), "actual producer output was read before SR");
            dark = CountMxaoPixels(output, frame.display, *original & 255u, vertical);
            backgroundPreserved = HasUnoccludedSceneColor(output, frame.display, *original, vertical);
            // The output is cleared before every draw. Both the cleared color and the
            // native green fallback have red zero, unlike this fixture's DLSS output.
            const auto* mid = static_cast<const unsigned char*>(output.pData) +
                (frame.display.height/2)*output.RowPitch + (frame.display.width/2)*4;
            return mid[0] > 0 && std::abs(int(mid[0])-int(mid[1])) <= 5 &&
                std::abs(int(mid[0])-int(mid[2])) <= 5;
        };
        unsigned matching = 0;
        const auto deadline = GetTickCount64() + 16000;
        for (unsigned attempt = 0; matching < 3; ++attempt) {
            Check(GetTickCount64() < deadline, "MXAO darkens the current geometry on three consecutive DLSS outputs");
            Hr(presentation.Present(0,0), "present before actual MXAO source");
            Check(draw_capture(&device, &context, attempt % 2 ? CaptureEntry::draw : CaptureEntry::indexed, frame, stdout),
                "Neo wrote this evaluation's metadata and DLSS color");
            std::printf("neo mxao: axis=%s depth_side=%u attempt=%u raw=%u dark_first=%u dark_second=%u enabled=%u gamma_unqualified=%u source_values=%u signature_only=%u background_preserved=%u\n",
                vertical ? "y" : "x", side, attempt, *original & 255u, dark[0], dark[1], enabled, unqualifiedTransfer,
                sourceValues, signatureOnly, backgroundPreserved);
            if (!enabled) {
                CheckCurrentPixels(&device, &context, textures.textures[8].Get(), *original);
                ++matching;
            } else if ((!reload || side == 0 || ReloadFixture::expirations) &&
                       backgroundPreserved && dark[side] > 128 && dark[side] > 3*dark[1-side]) {
                ++matching;
            } else {
                matching = 0;
                Sleep(20);  // Allow asynchronous effect compilation.
            }
        }
        scored += matching;
        if (reload && side == 0) ReloadFixture::LoadAll(reloadCore);
    }
    Check(scored == 6 && beforeSrQueries == 0, "six scored DLSS outputs used production Neo declarations");
    if (reload) {
        Check(ReloadFixture::expirations == 1, "the newly loaded technique disabled itself during one SR request");
        std::printf("neo reload: expired=%u resumed_depth_scored=3\n", ReloadFixture::expirations);
    }
    std::printf("PASS actual F6 V1 ABI and Neo DLSS MXAO depth response: %u checks\n", checks);
    ExitProcess(0);
}
