constexpr UINT ColdIndexFirst = 31443, ColdIndexCount = 65046;
constexpr D3D11_BUFFER_DESC ColdIndexDesc{265458, D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0};
constexpr D3D11_BUFFER_DESC WritableIndexDesc{265458, D3D11_USAGE_DEFAULT, D3D11_BIND_INDEX_BUFFER, 0, 0, 0};
constexpr std::uint32_t ColdIndexDataHash = 0xb1e187c8, ColdIndexHash = 0xd48f4c46, WritableIndexHash = 0xe3ccbbfb;
constexpr std::array<Vertex, 4> ColdIndexVertices{{{-1, -1}, {0, 1}, {1, -1}, {-1, -1}}};

std::vector<std::uint16_t> ColdIndexData()
{
    std::vector<std::uint16_t> indices(ColdIndexDesc.ByteWidth / sizeof(std::uint16_t), UINT16_MAX);
    auto first = indices.begin() + ColdIndexFirst;
    const auto end = first + ColdIndexCount;
    std::fill(first, end, std::uint16_t{2});
    *first = 1;
    end[-3] = 1;
    end[-1] = 3;
    return indices;
}

void WriteColdIndexWindowFixture()
{
    constexpr auto path = "Mods/ColdIndex";
    std::filesystem::create_directories(path);
    Dds("Mods/ColdIndex/green.dds", 0xff00ff00);
    File("Mods/ColdIndex/vertices.buf", ColdIndexVertices.data(), 3 * sizeof(Vertex));
    std::ofstream host("fixture-host.ini");
    host << "[Include]\ninclude_recursive=Mods\n"
            "[ShaderRegexColdIndex]\nshader_model=vs_5_0\nchecktextureoverride=ib\n";
    std::ofstream ini("Mods/ColdIndex/mi.ini");
    for (const auto& [name, hash] : {std::pair{"Immutable", ColdIndexHash}, std::pair{"Default", WritableIndexHash}})
        ini << "[TextureOverride" << name << "Window]\nhash=" << std::hex << hash << std::dec
            << "\nmatch_first_index=" << ColdIndexFirst << "\nmatch_index_count=" << ColdIndexCount
            << "\nvb0=ResourceVertices\nps-t0=ResourceGreen\n";
    ini << "[ResourceVertices]\nfilename=vertices.buf\nstride=8\n"
           "[ResourceGreen]\nfilename=green.dds\n";
    Check(bool(host) && bool(ini), "write synthetic cold index-window package");
}

void RunColdIndexWindowFixture(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* chain,
                               ID3D11InputLayout* layout, ID3D11VertexShader* vs, ID3D11PixelShader* ps,
                               ID3D11ShaderResourceView* red, ID3D11RenderTargetView* rtv,
                               ID3D11Texture2D* target, ID3D11Texture2D* staging, ID3D11RasterizerState* rs,
                               gimi::runtime::ReadCaptureAtQuiescentPointV1 read,
                               gimi::runtime::ReadRasterAtQuiescentPointV1 raster)
{
    auto indices = ColdIndexData();
    const auto make = [&](const D3D11_BUFFER_DESC& desc, const void* bytes) {
        const D3D11_SUBRESOURCE_DATA initial{bytes, 0, 0};
        ComPtr<ID3D11Buffer> buffer;
        Hr(device->CreateBuffer(&desc, &initial, &buffer));
        return buffer;
    };
    constexpr auto redPixel = 0xff0000ffu, greenPixel = 0xff00ff00u;
    constexpr UINT stride = sizeof(Vertex), offset = 0;
    const D3D11_BUFFER_DESC vbDesc{sizeof(ColdIndexVertices), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
    const auto vertex = make(vbDesc, ColdIndexVertices.data());
    const auto draw = [&](const char* label, ID3D11Buffer* index, ID3D11Buffer* vertices, INT base) {
        context->OMSetRenderTargets(1, &rtv, nullptr);
        constexpr float black[4]{};
        context->ClearRenderTargetView(rtv, black);
        D3D11_TEXTURE2D_DESC desc{};
        target->GetDesc(&desc);
        const D3D11_VIEWPORT viewport{0, 0, float(desc.Width), float(desc.Height), 0, 1};
        context->RSSetViewports(1, &viewport);
        context->RSSetState(rs);
        context->IASetInputLayout(layout);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);
        context->IASetIndexBuffer(index, DXGI_FORMAT_R16_UINT, offset);
        context->VSSetShader(vs, nullptr, 0);
        context->PSSetShader(ps, nullptr, 0);
        context->PSSetShaderResources(0, 1, &red);
        gimi::runtime::RasterDiagnostics before, after;
        Check(raster(&before) != FALSE, "read counters before original-window draw");
        context->DrawIndexed(ColdIndexCount, ColdIndexFirst, base);
        Check(raster(&after) != FALSE, "read counters after original-window draw");
        context->CopyResource(staging, target);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Hr(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped));
        std::uint32_t pixel = 0;
        std::memcpy(&pixel, static_cast<const std::uint8_t*>(mapped.pData) + (desc.Height / 2) * mapped.RowPitch +
            (desc.Width / 2) * sizeof(pixel), sizeof(pixel));
        context->Unmap(staging, 0);
        const auto modDraws = after.miScene - before.miScene;
        std::printf("original-window %s pixel=%08X scene=%llu mi=%llu\n", label, pixel, after.scene - before.scene, modDraws);
        Check(after.scene - before.scene == 1, "exactly one original physical draw must rasterize");
        if (modDraws)
            Check(after.lastCount == ColdIndexCount && after.lastFirst == ColdIndexFirst && after.lastBase == base,
                "the executed draw keeps the authentic count, first index and base vertex");
        return std::pair{pixel, modDraws};
    };

    const auto sacrificial = make(ColdIndexDesc, indices.data());
    const auto replaced = std::pair{greenPixel, std::uint64_t{1}};
    const auto original = std::pair{redPixel, std::uint64_t{0}};
    const auto inspect = [&](ID3D11Buffer* index, std::uint32_t descriptorHash) {
        gimi::runtime::CaptureDiagnostics state;
        Check(read(device, nullptr, index, &state) != FALSE, "read index-buffer capture identity");
        std::printf("original-window identity object=%llu data=%08X hash=%08X status=%s\n",
            state.bufferObject, state.bufferDataHash, state.bufferHash, state.message);
        Check(state.bufferKnown && state.bufferObject && !state.coverageLost && state.bufferContentKnown &&
              state.bufferHash == descriptorHash && state.bufferDataHash == ColdIndexDataHash,
            "index capture certifies the expected full payload and descriptor CRCs");
        return state;
    };
    const auto warmIdentity = inspect(sacrificial.Get(), ColdIndexHash);
    bool ready = false;
    for (unsigned frame = 0; frame < 24 && !ready; ++frame)
    {
        ready = draw("warm-different-object", sacrificial.Get(), vertex.Get(), -1) == replaced;
        Hr(chain->Present(0, 0));
    }
    Check(ready, "synthetic package and equivalent pipeline become ready on a different IB");
    const auto targetIndex = make(ColdIndexDesc, indices.data());
    const auto targetIdentity = inspect(targetIndex.Get(), ColdIndexHash);
    Check(targetIdentity.bufferObject != warmIdentity.bufferObject &&
          targetIdentity.bufferDeviceGeneration == warmIdentity.bufferDeviceGeneration,
          "the first draw uses a new object with equivalent known index contents on the same device");
    const bool coldAccepted = draw("first-draw-new-object", targetIndex.Get(), vertex.Get(), -1) == replaced;
    Check(draw("max-index-needs-four-vertices", sacrificial.Get(), vertex.Get(), 0) == original,
        "the last R16 index requires one more replacement vertex at base zero");
    indices.back() = 4;
    const auto wrongCrc = make(ColdIndexDesc, indices.data());
    gimi::runtime::CaptureDiagnostics wrongIdentity;
    Check(read(device, nullptr, wrongCrc.Get(), &wrongIdentity) != FALSE && wrongIdentity.bufferContentKnown &&
          wrongIdentity.bufferDataHash != ColdIndexDataHash && wrongIdentity.bufferHash != ColdIndexHash &&
          draw("different-full-crc", wrongCrc.Get(), vertex.Get(), -1) == original,
          "changing only bytes outside the window cannot reuse the original package identity");
    indices.back() = UINT16_MAX;
    const auto writable = make(WritableIndexDesc, indices.data());
    const auto writableIdentity = inspect(writable.Get(), WritableIndexHash);
    Check(draw("default-first-draw", writable.Get(), vertex.Get(), -1) == original,
        "the cold shortcut must not admit an equivalent mutable IB");
    Hr(chain->Present(0, 0));
    Check(draw("default-after-present", writable.Get(), vertex.Get(), -1) == replaced,
        "the mutable index window still works via deferred preparation");
    context->UpdateSubresource(writable.Get(), 0, nullptr, indices.data(), 0, 0);
    gimi::runtime::CaptureDiagnostics overwritten;
    Check(read(device, nullptr, writable.Get(), &overwritten) != FALSE &&
          overwritten.bufferObject == writableIdentity.bufferObject && !overwritten.bufferContentKnown &&
          draw("opaque-same-value-write", writable.Get(), vertex.Get(), -1) == original,
        "a same-byte write cannot reuse the cached creation proof");
    auto streamDesc = vbDesc;
    streamDesc.Usage = D3D11_USAGE_DEFAULT;
    streamDesc.BindFlags |= D3D11_BIND_STREAM_OUTPUT;
    const auto unwrittenStream = make(streamDesc, ColdIndexVertices.data());
    Check(draw("unproven-stream-writer", sacrificial.Get(), unwrittenStream.Get(), -1) == original,
        "valid index contents cannot admit a stream without a captured writer");
    ComPtr<ID3D11DeviceContext> deferred;
    ComPtr<ID3D11CommandList> commands;
    Hr(device->CreateDeferredContext(0, &deferred));
    Hr(deferred->FinishCommandList(FALSE, &commands));
    context->ExecuteCommandList(commands.Get(), TRUE);
    gimi::runtime::CaptureDiagnostics afterGap;
    Check(draw("opaque-command-list", sacrificial.Get(), vertex.Get(), -1) == original &&
          read(device, nullptr, nullptr, &afterGap) != FALSE && afterGap.coverageLost,
        "an already validated index window cannot bypass lost capture coverage");
    Check(coldAccepted, "the first draw validates the requested original R16 window without an intervening Present");
}
