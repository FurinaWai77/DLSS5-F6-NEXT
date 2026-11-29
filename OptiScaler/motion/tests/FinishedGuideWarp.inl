    void CheckBidirectional(std::istream& input, std::ostream& output,const float* tuning)
    {
        OpticalFlowDx12 paired, cold;
        Check(paired.InitForFinishedPicture(device.Get(), true), paired.Error().c_str());
        Check(cold.InitForFinishedPicture(device.Get()), cold.Error().c_str());
        paired.Tuning().sceneCutDetector = false;
        cold.Tuning().sceneCutDetector = false;
        flow.Tuning().sceneCutDetector = false;

        Texture veto = MakeTexture(MaskFormat, false);
        Mask hard(Pixels / 4), negative(Pixels);
        hard[7 * Width / 2 + 8] = 255;
        hard[7 * Width / 2 + 15] = 254;
        negative[9 * Width + 11] = 255;
        Upload(defaultMask, hard);
        Upload(veto, negative);

        Picture current(Pixels), previous(Pixels), result(Pixels), backward(Pixels / 4), expected(Pixels / 4), reverse(Pixels / 4);
        for (unsigned frame = 0; frame < Frames; ++frame)
        {
            input.read(reinterpret_cast<char*>(current.data()), current.size() * sizeof(Pixel));
            Check(input.good(), "read input frame");
            Upload(raw[0], current);
            Check(paired.Dispatch(list.Get(), raw[0].resource.Get(), Float4), "dispatch paired optical flow");
            Check(flow.Dispatch(list.Get(), raw[0].resource.Get(), Float4), "dispatch reference backward");
            Check(paired.FinishedPictureGuide() == nullptr, "previous guide escaped new frame");
            Check(paired.FlowValid() == (frame != 0) && paired.ReverseFlowValid() == (frame != 0), "paired validity");
            Check(!flow.ReverseFlowValid() && flow.ReverseFlow() == nullptr, "legacy unexpectedly dispatches reverse");
            Check(!paired.BuildFinishedPictureGuide(list.Get(), veto.resource.Get()), "wrong-shaped hard mask accepted");
            if (frame)
                Check(!paired.BuildFinishedPictureGuide(list.Get(), nullptr), "paired guide accepted without distrust");
            Check(paired.BuildFinishedPictureGuide(list.Get(), frame ? defaultMask.resource.Get() : nullptr,
                                                   veto.resource.Get(),DXGI_FORMAT_R8_UNORM,tuning,tuning!=nullptr), "record paired guide");
            Check(!paired.BuildFinishedPictureGuide(list.Get(), defaultMask.resource.Get()), "duplicate guide recording");
            auto guideDump = Dump(paired.FinishedPictureGuide(), ReadState);

            Texture backwardDump, referenceDump, reverseDump, coldDump;
            if (frame)
            {
                Upload(raw[1], previous);
                cold.Reset();
                Check(cold.Dispatch(list.Get(), raw[0].resource.Get(), Float4) && !cold.FlowValid(), "cold reverse seed");
                Check(cold.Dispatch(list.Get(), raw[1].resource.Get(), Float4) && cold.FlowValid(), "cold reverse match");
                backwardDump = Dump(paired.Flow(), ReadBoth);
                referenceDump = Dump(flow.Flow(), ReadBoth);
                reverseDump = Dump(paired.ReverseFlow(), ReadBoth);
                coldDump = Dump(cold.Flow(), ReadBoth);
            }
            Submit();
            Read(guideDump, result);
            if (frame)
            {
                Read(backwardDump, backward);
                Read(referenceDump, expected);
                Check(backward == expected, "paired dispatch altered chronological flow");
                Read(reverseDump, reverse);
                Read(coldDump, expected);
                Check(reverse == expected, "paired reverse differs from independently seeded reverse");
            }
            output.write(reinterpret_cast<const char*>(result.data()), result.size() * sizeof(Pixel));
            output.write(reinterpret_cast<const char*>(backward.data()), backward.size() * sizeof(Pixel));
            output.write(reinterpret_cast<const char*>(reverse.data()), reverse.size() * sizeof(Pixel));
            Hr(allocator->Reset(), "reset retired allocator");
            Hr(list->Reset(allocator.Get(), nullptr), "reset retired list");
            previous.swap(current);
        }

        paired.Reset();
        Check(!paired.FlowValid() && paired.ReverseFlow() == nullptr && paired.FinishedPictureGuide() == nullptr,
              "reset leaked an old frame pair");
        paired.Tuning().sceneCutDetector = true;
        paired.Tuning().sceneCutThreshold = .01f;
        auto dark = MakeTexture(DXGI_FORMAT_R8G8B8A8_UNORM, false);
        auto light = MakeTexture(DXGI_FORMAT_R8G8B8A8_UNORM, false);
        Upload(dark, std::vector<uint32_t>(Pixels, 0xff000000u));
        Upload(light, std::vector<uint32_t>(Pixels, 0xffffffffu));
        Check(paired.Dispatch(list.Get(), dark.resource.Get(), dark.resource->GetDesc().Format) && !paired.FlowValid(),
              "UNORM cut seed");
        Check(paired.Dispatch(list.Get(), light.resource.Get(), light.resource->GetDesc().Format) && paired.FlowValid() &&
                  paired.SceneCutFlag(), "UNORM cut pair");
        Check(paired.BuildFinishedPictureGuide(list.Get(), defaultMask.resource.Get()), "build cut guide");
        auto cutGuide = Dump(paired.FinishedPictureGuide(), ReadState);
        Submit();
        Read(cutGuide, result);
        for (const auto& value : result)
            Check(value == Pixel{}, "scene cut supplied temporal evidence");
    }

@@MAIN@@
int wmain(int argc, wchar_t** argv)
try
{
    Check(argc == 4 || argc == 7, "usage: FinishedGuideWarp bootstrap-dxil raw-rgba16f output [base slope confidence]");
    std::ifstream bootstrap(std::filesystem::path(argv[1]), std::ios::binary);
    const std::vector<uint8_t> dxil((std::istreambuf_iterator<char>(bootstrap)), {});
    Check(dxil.size() > 4 && std::memcmp(dxil.data(), "DXBC", 4) == 0, "invalid bootstrap DXIL");
    std::ifstream input(std::filesystem::path(argv[2]), std::ios::binary);
    std::ofstream output(std::filesystem::path(argv[3]), std::ios::binary | std::ios::trunc);
    Check(input.good() && output.good(), "open fixture streams");
    Fixture fixture(dxil, false, true);
    float tuning[3]{};
    if(argc==7) for(int index=0;index<3;++index) tuning[index]=std::stof(argv[index+4]);
    fixture.CheckBidirectional(input, output,argc==7 ? tuning : nullptr);
    Check(output.good(), "write retirable guide evidence");
    std::puts("PASS: chronological flow exact, cold reverse exact, reset and UNORM cut veto");
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "FAIL: %s\n", error.what());
    return 1;
}
