#define wmain CommonMiRasterEntry
#include "raster_host.cpp"
#undef wmain

namespace {
constexpr UINT Extent = 64, SourceExtent = 4, MaterialSlot = 4, ShadowSlot = 8, MaterialSampler = 3;
constexpr UINT RedPixel = 0xff0000ff, GreenPixel = 0xff00ff00, BluePixel = 0xffff0000;
using Texels = std::array<UINT, SourceExtent * SourceExtent>;
constexpr D3D11_TEXTURE2D_DESC MaterialDesc{SourceExtent, SourceExtent, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
    {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
constexpr std::array<std::uint16_t, 12> Indices{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
constexpr D3D11_BUFFER_DESC IndexDesc{sizeof(Indices), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0};

Texels Image(UINT value)
{
    Texels pixels;
    pixels.fill(value);
    return pixels;
}

void WritePackage(const std::filesystem::path& material, bool trackUpdates)
{
    const auto mod = std::filesystem::path(L"Mods/MaterialFixture");
    std::filesystem::create_directories(mod);
    const auto localMaterial = mod / "material.dds";
    std::filesystem::copy_file(material, localMaterial);
    std::ofstream host("fixture-host.ini");
    host << "[Include]\ninclude_recursive=Mods\n[Rendering]\ntexture_hash=0\ntrack_texture_updates="
         << unsigned(trackUpdates) << "\n[ShaderRegexMaterialFixture]\nshader_model=vs_5_0\n"
            "run=CommandListMaterialChecks\n[CommandListMaterialChecks]\nchecktextureoverride=ps-t4\n"
            "if draw_type == 2\nchecktextureoverride=ib\nendif\n";
    const auto initial = Image(RedPixel);
    const auto textureHash = gimi::ResourceCrc32c(gimi::ResourceCrc32c(0, initial.data(), initial.size()),
        &MaterialDesc, sizeof(MaterialDesc));
    const auto indexHash = gimi::ResourceCrc32c(gimi::ResourceCrc32c(0, Indices.data(), sizeof(Indices)),
        &IndexDesc, sizeof(IndexDesc));
    std::ofstream ini(mod / "material.ini");
    ini << "[TextureOverrideMaterial]\nhash=" << std::hex << textureHash << "\nthis=ResourceMaterial\n"
        << "[TextureOverrideMesh]\nhash=" << indexHash << "\nhandling=skip\n"
        << "[TextureOverrideMeshRange]\nhash=" << indexHash << "\nmatch_first_index=0\ndrawindexed=6,6,0\n"
        << "[ResourceMaterial]\nfilename=material.dds\n";
    Check(bool(host) && bool(ini), "write isolated material package");
}

ComPtr<ID3D11ShaderResourceView> ReferenceMaterial(ID3D11Device* device, const std::filesystem::path& asset)
{
    std::ifstream input(asset, std::ios::binary);
    std::array<UINT, 37> header{};
    input.read(reinterpret_cast<char*>(header.data()), sizeof(header));
    const UINT width = header[4], height = header[3];
    const auto format = static_cast<DXGI_FORMAT>(header[32]);
    Check(input.good() && header[0] == 0x20534444 && header[21] == 0x30315844 && header[7] == 1 &&
        header[33] == D3D11_RESOURCE_DIMENSION_TEXTURE2D && header[35] == 1 && width && height && width <= 8192 && height <= 8192 &&
        width % 4 == 0 && height % 4 == 0 && (format == DXGI_FORMAT_BC7_UNORM || format == DXGI_FORMAT_BC7_UNORM_SRGB),
        "shipped BC7 reference layout");
    const UINT pitch = width * 4;
    std::vector<char> bytes(pitch * (height / 4));
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    Check(input.good() && input.peek() == EOF, "shipped reference payload length");
    const D3D11_TEXTURE2D_DESC descriptor{width, height, 1, 1, format, {1, 0},
        D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA initial{bytes.data(), pitch, 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Hr(device->CreateTexture2D(&descriptor, &initial, &texture));
    Hr(device->CreateShaderResourceView(texture.Get(), nullptr, &view));
    return view;
}

struct MaterialSource
{
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
};

MaterialSource CreateMaterial(ID3D11Device* device, UINT pixel)
{
    const auto texels = Image(pixel);
    const D3D11_SUBRESOURCE_DATA initial{texels.data(), SourceExtent * sizeof(UINT), 0};
    MaterialSource result;
    Hr(device->CreateTexture2D(&MaterialDesc, &initial, &result.texture));
    Hr(device->CreateShaderResourceView(result.texture.Get(), nullptr, &result.view));
    return result;
}

struct DrawResult
{
    std::array<UINT, Extent * Extent> pixels{};
    std::uint64_t physical = 0, mod = 0;
};
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        Check(argc == 6 && std::wstring_view(argv[1]) == L"f6", "expected F6, asset root, driver, texture policy, and expectation");
        const std::wstring_view driver = argv[3], policy = argv[4], expectation = argv[5];
        Check(driver == L"hardware" || driver == L"warp", "fixture driver");
        Check(policy == L"0" || policy == L"1", "texture update policy");
        Check(expectation == L"observe" || expectation == L"legacy" || expectation == L"fixed", "fixture outcome expectation");
        const bool trackUpdates = policy == L"1";
        const auto asset = std::filesystem::path(argv[2]) / L"Robin\u2022SummerettoBodyCMaterialMap.dds";
        WritePackage(asset, trackUpdates);
        const auto hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"SRMI material mutation fixture",
            WS_VISIBLE | WS_POPUP, -32000, -32000, Extent, Extent, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Check(hwnd != nullptr, "offscreen fixture window");
        const auto deviceEntry = GetProcAddress(GetModuleHandleW(L"d3d11.dll"), "D3D11CreateDevice");
        const auto factoryEntry = GetProcAddress(GetModuleHandleW(L"dxgi.dll"), "CreateDXGIFactory1");
        Check(deviceEntry && factoryEntry, "resolve source factories");
        const auto beforeDevice = Entry(deviceEntry), beforeFactory = Entry(factoryEntry);
        IsolateLocalData();
        const auto module = LoadLibraryW(std::filesystem::absolute(L"OptiScaler.dll").c_str());
        Check(module != nullptr, "load actual F6 DLL");
        const auto ready = GetTickCount64() + 15000;
        while (Entry(deviceEntry) == beforeDevice || Entry(factoryEntry) == beforeFactory)
        {
            Check(GetTickCount64() < ready, "F6 factory readiness barrier");
            Sleep(10);
        }
        wchar_t loaded[32768]{};
        Check(GetModuleFileNameW(module, loaded, DWORD(std::size(loaded))) != 0, "actual loaded F6 path");
        std::printf("loaded=%ls driver=%ls track_texture_updates=%u\n", loaded, argv[3], unsigned(trackUpdates));
        const auto read = reinterpret_cast<gimi::runtime::ReadCaptureAtQuiescentPointV1>(
            GetProcAddress(module, "F6MiReadCaptureAtQuiescentPointV1"));
        const auto raster = reinterpret_cast<gimi::runtime::ReadRasterAtQuiescentPointV1>(
            GetProcAddress(module, "F6MiReadRasterAtQuiescentPointV1"));
        Check(read && raster, "read actual production capture and physical draw counters");
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        Hr(D3D11CreateDevice(nullptr, driver == L"warp" ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
            nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context));
        using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
        ComPtr<IDXGIFactory2> factory;
        Hr(reinterpret_cast<CreateFactory>(factoryEntry)(IID_PPV_ARGS(&factory)));
        DXGI_SWAP_CHAIN_DESC1 swap{};
        swap.Width = swap.Height = 512;
        swap.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        swap.BufferCount = swap.SampleDesc.Count = 1;
        swap.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        ComPtr<IDXGISwapChain1> chain;
        Hr(factory->CreateSwapChainForHwnd(device.Get(), hwnd, &swap, nullptr, nullptr, &chain));
        const auto admission = GetTickCount64() + 26000;
        for (;;)
        {
            Hr(chain->Present(0, 0));
            gimi::runtime::CaptureDiagnostics capture;
            if (read(device.Get(), nullptr, nullptr, &capture))
            {
                if (std::strstr(capture.message, "Loaded package")) break;
                if (trackUpdates && std::strstr(capture.message, "F6 host requires rendering.track_texture_updates=0"))
                    Check(false, capture.message);
            }
            Check(GetTickCount64() < admission, capture.message);
            Sleep(20);
        }
        const auto vsCode = Compile("float4 main(float2 position:POSITION):SV_Position{return float4(position,0,1);}", "vs_5_0");
        const auto psCode = Compile(R"(
            Texture2D<float4> material:register(t4);
            Texture2D<float> shadow:register(t8);
            SamplerState pointSample:register(s3);
            SamplerComparisonState compareSample:register(s8);
            float4 main():SV_Target {
                const float2 uv=float2(.18,.64);
                const float light=shadow.SampleCmpLevelZero(compareSample,uv,.5)*.25+.75;
                return float4(material.SampleLevel(pointSample,uv,0).rgb*light,1);
            }
        )", "ps_5_0");
        ComPtr<ID3D11VertexShader> vs;
        ComPtr<ID3D11PixelShader> ps;
        ComPtr<ID3D11InputLayout> layout;
        Hr(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs));
        Hr(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &ps));
        const D3D11_INPUT_ELEMENT_DESC element{"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
        Hr(device->CreateInputLayout(&element, 1, vsCode->GetBufferPointer(), vsCode->GetBufferSize(), &layout));
        const D3D11_BUFFER_DESC vbDesc{sizeof(Halves), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
        const auto createBuffer = [&](const D3D11_BUFFER_DESC& descriptor, const void* data) {
            ComPtr<ID3D11Buffer> buffer;
            const D3D11_SUBRESOURCE_DATA initial{data, 0, 0};
            Hr(device->CreateBuffer(&descriptor, &initial, &buffer));
            return buffer;
        };
        const auto vertices = createBuffer(vbDesc, Halves.data());
        const auto gameIndices = createBuffer(IndexDesc, Indices.data());
        auto rawDesc = IndexDesc;
        rawDesc.Usage = D3D11_USAGE_DEFAULT;
        const auto rawIndices = createBuffer(rawDesc, Indices.data());
        constexpr D3D11_TEXTURE2D_DESC targetDesc{Extent, Extent, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0},
            D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
        auto stagingDesc = targetDesc;
        stagingDesc.Usage = D3D11_USAGE_STAGING;
        stagingDesc.BindFlags = 0;
        stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> color, staging;
        ComPtr<ID3D11RenderTargetView> target;
        Hr(device->CreateTexture2D(&targetDesc, nullptr, &color));
        Hr(device->CreateTexture2D(&stagingDesc, nullptr, &staging));
        Hr(device->CreateRenderTargetView(color.Get(), nullptr, &target));
        const D3D11_TEXTURE2D_DESC shadowDesc{2, 2, 1, 1, DXGI_FORMAT_R32_FLOAT, {1, 0},
            D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        constexpr std::array<float, 4> whiteDepth{1.f, 1.f, 1.f, 1.f};
        const D3D11_SUBRESOURCE_DATA depthInitial{whiteDepth.data(), sizeof(float) * 2, 0};
        ComPtr<ID3D11Texture2D> shadow;
        ComPtr<ID3D11ShaderResourceView> shadowView;
        Hr(device->CreateTexture2D(&shadowDesc, &depthInitial, &shadow));
        Hr(device->CreateShaderResourceView(shadow.Get(), nullptr, &shadowView));
        D3D11_SAMPLER_DESC samplerDesc{};
        samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        samplerDesc.AddressU = samplerDesc.AddressV = samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
        ComPtr<ID3D11SamplerState> sampler, compare;
        Hr(device->CreateSamplerState(&samplerDesc, &sampler));
        samplerDesc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        samplerDesc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        Hr(device->CreateSamplerState(&samplerDesc, &compare));
        D3D11_RASTERIZER_DESC rasterDesc{};
        rasterDesc.FillMode = D3D11_FILL_SOLID;
        rasterDesc.CullMode = D3D11_CULL_NONE;
        rasterDesc.DepthClipEnable = TRUE;
        ComPtr<ID3D11RasterizerState> rasterState;
        Hr(device->CreateRasterizerState(&rasterDesc, &rasterState));
        const auto draw = [&](ID3D11ShaderResourceView* material, ID3D11Buffer* indexes, UINT first) {
            constexpr D3D11_VIEWPORT viewport{0, 0, Extent, Extent, 0, 1};
            constexpr UINT stride = sizeof(Vertex), offset = 0;
            auto* view = target.Get();
            auto* vertex = vertices.Get();
            auto* shadowResource = shadowView.Get();
            auto* sample = sampler.Get();
            auto* comparison = compare.Get();
            constexpr float clear[4]{};
            context->OMSetRenderTargets(1, &view, nullptr);
            context->ClearRenderTargetView(view, clear);
            context->RSSetState(rasterState.Get());
            context->RSSetViewports(1, &viewport);
            context->IASetInputLayout(layout.Get());
            context->IASetVertexBuffers(0, 1, &vertex, &stride, &offset);
            context->IASetIndexBuffer(indexes, DXGI_FORMAT_R16_UINT, 0);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(vs.Get(), nullptr, 0);
            context->PSSetShader(ps.Get(), nullptr, 0);
            context->PSSetShaderResources(MaterialSlot, 1, &material);
            context->PSSetShaderResources(ShadowSlot, 1, &shadowResource);
            context->PSSetSamplers(MaterialSampler, 1, &sample);
            context->PSSetSamplers(ShadowSlot, 1, &comparison);
            gimi::runtime::RasterDiagnostics before, after;
            Check(raster(&before), "read before physical draw");
            context->DrawIndexed(6, first, 0);
            Check(raster(&after), "read after physical draw");
            ComPtr<ID3D11ShaderResourceView> restored, restoredShadow;
            ComPtr<ID3D11SamplerState> restoredCompare;
            ComPtr<ID3D11Buffer> restoredIndices;
            DXGI_FORMAT fmt{};
            UINT restoredOffset = ~0u;
            context->PSGetShaderResources(MaterialSlot, 1, &restored);
            context->PSGetShaderResources(ShadowSlot, 1, &restoredShadow);
            context->PSGetSamplers(ShadowSlot, 1, &restoredCompare);
            context->IAGetIndexBuffer(&restoredIndices, &fmt, &restoredOffset);
            Check(restored.Get() == material && restoredShadow.Get() == shadowResource && restoredCompare.Get() == comparison &&
                restoredIndices.Get() == indexes && fmt == DXGI_FORMAT_R16_UINT && restoredOffset == 0, "game bindings restored");
            context->OMSetRenderTargets(0, nullptr, nullptr);
            context->CopyResource(staging.Get(), color.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            Hr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
            DrawResult result;
            for (UINT row = 0; row < Extent; ++row)
                std::memcpy(result.pixels.data() + row * Extent,
                    static_cast<const char*>(mapped.pData) + row * mapped.RowPitch, Extent * sizeof(UINT));
            context->Unmap(staging.Get(), 0);
            result.physical = after.scene - before.scene;
            result.mod = after.miScene - before.miScene;
            return result;
        };
        const auto reference = ReferenceMaterial(device.Get(), asset);
        const auto original = CreateMaterial(device.Get(), RedPixel);
        const auto green = CreateMaterial(device.Get(), GreenPixel);
        const auto blue = CreateMaterial(device.Get(), BluePixel);
        const auto expectedMaterial = draw(reference.Get(), rawIndices.Get(), 6);
        const auto expectedGreen = draw(green.view.Get(), rawIndices.Get(), 6);
        const auto expectedBlue = draw(blue.view.Get(), rawIndices.Get(), 6);
        const auto fallbackGreen = draw(green.view.Get(), rawIndices.Get(), 0);
        const auto equal = [](const DrawResult& result, const DrawResult& expected, bool mod) {
            return result.physical == 1 && result.mod == unsigned(mod) && result.pixels == expected.pixels;
        };
        Check(expectedMaterial.physical == 1 && !expectedMaterial.mod && expectedMaterial.pixels[Extent * 32 + 48] != 0 &&
            expectedMaterial.pixels != expectedGreen.pixels && expectedMaterial.pixels != expectedBlue.pixels &&
            expectedGreen.pixels[Extent * 32 + 48] == GreenPixel && fallbackGreen.pixels[Extent * 32 + 16] == GreenPixel,
            "direct references distinguish shipped DDS, freshly written pixels, and original index span");
        const auto warm = [&](const MaterialSource& material) {
            for (unsigned attempt = 0; attempt < 25; ++attempt)
            {
                if (equal(draw(material.view.Get(), gameIndices.Get(), 0), expectedMaterial, true)) return;
                Hr(chain->Present(0, 0));
                Sleep(10);
            }
            Check(false, "selected t4 must draw the shipped DDS with the original comparison shadow binding");
        };
        warm(original);
        std::puts("baseline: shipped DDS, expected index span, comparison sampler preserved");
        const auto sequential = CreateMaterial(device.Get(), RedPixel);
        warm(sequential);
        const auto greenData = Image(GreenPixel);
        context->UpdateSubresource(sequential.texture.Get(), 0, nullptr, greenData.data(), SourceExtent * sizeof(UINT), 0);
        const auto& expectedUpdated = trackUpdates ? expectedGreen : expectedMaterial;
        Check(equal(draw(sequential.view.Get(), gameIndices.Get(), 0), expectedUpdated, true), "serialized update keeps mesh metadata and follows host hash policy");
        context->CopyResource(sequential.texture.Get(), blue.texture.Get());
        Check(equal(draw(sequential.view.Get(), gameIndices.Get(), 0), trackUpdates ? expectedBlue : expectedMaterial, true),
            "serialized copy follows host hash policy and does not replay stale content");
        std::printf("observed-update-and-copy: %s\n", trackUpdates ? "current native texels" : "explicit legacy creation-ID selection");
        const auto failingMap = CreateMaterial(device.Get(), RedPixel);
        warm(failingMap);
        D3D11_MAPPED_SUBRESOURCE unsupported{};
        const HRESULT failedMap = context->Map(failingMap.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &unsupported);
        if (SUCCEEDED(failedMap)) context->Unmap(failingMap.texture.Get(), 0);
        Check(FAILED(failedMap), "DEFAULT t4 cannot be write-discard mapped");
        const auto failedMapDraw = draw(failingMap.view.Get(), gameIndices.Get(), 0);
        const auto expectedRed = draw(original.view.Get(), rawIndices.Get(), 6);
        const bool mapRetained = equal(failedMapDraw, expectedMaterial, true);
        Check(mapRetained || (trackUpdates && equal(failedMapDraw, expectedRed, true)), "failed map must not produce half an MI packet");
        std::printf("failed-map: HRESULT=%08lX %s\n", static_cast<unsigned long>(failedMap), mapRetained ? "creation witness retained" : "old witness revoked");
        const auto contended = CreateMaterial(device.Get(), RedPixel);
        warm(contended);
        DispatchResourceTagGate::Install(gameIndices.Get());
        gimi::runtime::CaptureDiagnostics capture;
        const auto contend = [&](const auto& nativeOperation) {
            DispatchResourceTagGate gate;
            HRESULT creation = E_FAIL;
            const D3D11_SUBRESOURCE_DATA competingData{Indices.data(), 0, 0};
            ComPtr<ID3D11Buffer> competing;
            std::jthread creator([&] {
                DispatchResourceTagGate::active = &gate;
                creation = device->CreateBuffer(&IndexDesc, &competingData, &competing);
            });
            const bool entered = gate.entered.try_acquire_for(std::chrono::seconds(8));
            bool busy = false;
            try
            {
                if (entered)
                {
                    busy = !read(device.Get(), ps.Get(), gameIndices.Get(), &capture);
                    nativeOperation();
                }
            }
            catch (...)
            {
                gate.proceed.release();
                throw;
            }
            gate.proceed.release();
            creator.join();
            Check(entered && busy, "actual resource-tag publication held the production owner mutex across the native API");
            Hr(creation);
            Check(read(device.Get(), ps.Get(), competing.Get(), &capture) && capture.shaderKnown && capture.bufferKnown &&
                !capture.coverageLost && !capture.opaque, "published competing resource has its exact live owner");
        };
        Hr(chain->Present(0, 0));
        warm(contended);
        contend([&] { context->UpdateSubresource(contended.texture.Get(), 0, nullptr, greenData.data(), SourceExtent * sizeof(UINT), 0); });
        std::puts("contention: production owner read failed while creation held its resource-tag publish and main submitted UpdateSubresource");
        const auto after = draw(contended.view.Get(), gameIndices.Get(), 0);
        const bool followsUpdate = equal(after, expectedUpdated, true);
        const bool originalFallback = equal(after, fallbackGreen, false);
        Check(followsUpdate || originalFallback, "contended t4 upload may not reuse stale bytes or include half a replacement");
        Check(read(device.Get(), ps.Get(), nullptr, &capture) && !capture.coverageLost && !capture.opaque,
            "t4 contention is resource-local, not session quarantine");
        std::printf("contended-update: %s physical=%llu mi=%llu execute=%u prepare=%u action=%u\n",
            followsUpdate ? "qualified-packet" : "original-fallback", after.physical, after.mod,
            capture.lastExecution, capture.lastPrepare, capture.lastAction);
        Check(equal(draw(contended.view.Get(), rawIndices.Get(), 0), fallbackGreen, false),
            "direct read of the unchanged game binding yields fresh, not cached, native pixels");
        const auto failedContended = CreateMaterial(device.Get(), RedPixel);
        warm(failedContended);
        HRESULT failedContendedMap = E_UNEXPECTED;
        contend([&] {
            D3D11_MAPPED_SUBRESOURCE unavailable{};
            failedContendedMap = context->Map(failedContended.texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &unavailable);
            if (SUCCEEDED(failedContendedMap)) context->Unmap(failedContended.texture.Get(), 0);
        });
        Check(failedContendedMap == failedMap, "same invalid native map fails under contention and performs no write");
        const auto afterMap = draw(failedContended.view.Get(), gameIndices.Get(), 0);
        const auto fallbackRed = draw(original.view.Get(), rawIndices.Get(), 0);
        const bool mapContentionRetained = equal(afterMap, expectedMaterial, true);
        Check(mapContentionRetained || equal(afterMap, fallbackRed, false), "failed contended map never submits a partial replacement");
        std::printf("contended-failed-map: HRESULT=%08lX %s\n", static_cast<unsigned long>(failedContendedMap),
            mapContentionRetained ? "creation witness retained" : "original-fallback");
        warm(original);
        Check(localDataRedirects.load() > 0, "isolated fixture LocalAppData");
        if (expectation == L"legacy") Check(originalFallback && !mapContentionRetained,
            "legacy metadata loss must return exact original draws");
        if (expectation == L"fixed") Check(followsUpdate && mapRetained && mapContentionRetained,
            "qualified t4 after contended upload and failed map");
        std::puts("SRMI material mutation completed");
        DestroyWindow(hwnd);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "SRMI material mutation: %s\n", error.what());
        return 1;
    }
}
