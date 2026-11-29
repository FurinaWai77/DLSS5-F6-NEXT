    void MeasureFlow(const Picture& original, bool seed, Picture& result, Mask* mask,
                     OpticalFlowDx12::Encoding encoding)
    {
        if (seed) flow.Reset();
        Upload(raw[0], original);
        if (!flow.Dispatch(list.Get(), raw[0].resource.Get(), Float4, nullptr, DXGI_FORMAT_UNKNOWN, true,
                           encoding))
            throw std::runtime_error(flow.Error());
        Check(flow.FlowValid() == !seed, "unexpected reverse optical flow warm-up or gap");
        Texture flowReadback, maskReadback;
        if (flow.FlowValid())
        {
            Check(flow.SceneCutFlag() != nullptr, "production cut flag absent");
            const auto desc = flow.Flow()->GetDesc();
            Check(desc.Format == Float4 && desc.Width == Width / 2 && desc.Height == Height / 2,
                  "unexpected reverse optical flow format or extent");
            flowReadback = Dump(flow.Flow(), ReadBoth);
            if (mask != nullptr)
            {
                TrustMaskDx12::Inputs inputs{};
                inputs.flow = flow.Flow();
                inputs.flowWidth = flow.FlowWidth();
                inputs.flowHeight = flow.FlowHeight();
                inputs.fullPerFlow = 2.f;
                inputs.lumaNow = flow.LumaOfLastFrame();
                inputs.lumaBefore = flow.LumaOfFrameBefore();
                inputs.sceneCut = flow.SceneCutFlag();
                if (!trust.Dispatch(list.Get(), inputs)) throw std::runtime_error(trust.Error());
                const auto maskDesc = trust.Mask()->GetDesc();
                Check(maskDesc.Format == MaskFormat && maskDesc.Width == Width / 2 && maskDesc.Height == Height / 2,
                      "unexpected production distrust format or extent");
                maskReadback = Dump(trust.Mask(), ReadBoth);
            }
        }
        Submit();
        if (flow.FlowValid()) Read(flowReadback, result);
        if (flow.FlowValid() && mask != nullptr) Read(maskReadback, *mask);
        Hr(allocator->Reset(), "reset retired reverse allocator");
        Hr(list->Reset(allocator.Get(), nullptr), "reset retired reverse command list");
    }

@@MAIN@@
int wmain(int argc, wchar_t** argv)
try
{
    Check(argc == 4 || argc == 7, "usage: NrPresentReverseWarp shader raw forward [backward distrust encoding]");
    std::ifstream shader(std::filesystem::path(argv[1]), std::ios::binary);
    const std::vector<uint8_t> dxil((std::istreambuf_iterator<char>(shader)), {});
    Check(dxil.size() > 4 && std::memcmp(dxil.data(), "DXBC", 4) == 0, "invalid bootstrap shader");
    std::ifstream input(std::filesystem::path(argv[2]), std::ios::binary | std::ios::ate);
    std::ofstream output(std::filesystem::path(argv[3]), std::ios::binary | std::ios::trunc);
    Check(input.good() && output.good() && input.tellg() == Frames * Pixels * sizeof(Pixel), "wrong reverse input size");
    Fixture fixture(dxil, false, true);
    Picture raw(Pixels), half(Pixels / 4);
    const std::wstring_view colourEncoding = argc == 7 ? argv[6] : L"srgb";
    Check(colourEncoding == L"srgb" || colourEncoding == L"scrgb" || colourEncoding == L"pq", "unknown input encoding");
    const auto encoding = colourEncoding == L"srgb" ? OpticalFlowDx12::Encoding::Srgb :
                          colourEncoding == L"scrgb" ? OpticalFlowDx12::Encoding::ScRgb : OpticalFlowDx12::Encoding::Pq;
    if (argc == 7)
    {
        std::ofstream backward(std::filesystem::path(argv[4]), std::ios::binary | std::ios::trunc);
        std::ofstream distrust(std::filesystem::path(argv[5]), std::ios::binary | std::ios::trunc);
        Check(backward.good() && distrust.good(), "open chronological flow outputs");
        Mask mask(Pixels / 4, 255);
        input.seekg(0);
        for (unsigned frame = 0; frame < Frames; ++frame)
        {
            ReadFrame(input, raw);
            fixture.MeasureFlow(raw, frame == 0, half, &mask, encoding);
            WriteFrame(backward, half);
            WriteFrame(distrust, mask);
            std::printf("backward_source=%u valid=%d\n", frame, frame != 0);
        }
        std::fill(half.begin(), half.end(), Pixel{});
    }
    for (unsigned pair = 0; pair < Frames; ++pair)
    {
        const unsigned originalFrame = Frames - 1 - pair;
        if (pair != 0)
        {
            input.seekg((originalFrame + 1) * Pixels * sizeof(Pixel));
            ReadFrame(input, raw);
            fixture.MeasureFlow(raw, true, half, nullptr, encoding);
            input.seekg(originalFrame * Pixels * sizeof(Pixel));
            ReadFrame(input, raw);
            fixture.MeasureFlow(raw, false, half, nullptr, encoding);
        }
        output.seekp(originalFrame * Pixels * sizeof(Pixel) / 4);
        WriteFrame(output, half);
        std::printf("source=%u destination=%u valid=%d cold_pair=%d\n", originalFrame, originalFrame + 1, pair != 0, pair != 0);
    }
    std::printf("PASS: %u reverse frames; production half flow only\n", Frames);
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "FAIL: %s\n", error.what());
    return 1;
}
