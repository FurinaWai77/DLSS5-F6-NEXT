double SdrLinear(double encoded)
{
    return encoded <= .04045 ? encoded / 12.92 : std::pow((encoded + .055) / 1.055, 2.4);
}

double MeanSdrLuma(const Format& format, const Packed& bytes)
{
    static const auto unorm = [] {
        std::array<double, 256> table{};
        for (size_t code = 0; code < table.size(); ++code) table[code] = SdrLinear(double(code) / 255.0);
        return table;
    }();
    static const auto halves = [] {
        std::array<double, 0x3c01> table{};
        for (size_t code = 0; code < table.size(); ++code)
            table[code] = SdrLinear(XMConvertHalfToFloat(static_cast<uint16_t>(code)));
        return table;
    }();
    std::array<double, 3> sum{};
    for (size_t offset = 0; offset < bytes.size(); offset += format.pixelBytes)
    {
        if (format.id == fp16.id)
        {
            std::array<uint16_t, 3> rgb;
            std::memcpy(rgb.data(), bytes.data() + offset, sizeof(rgb));
            for (size_t channel = 0; channel < rgb.size(); ++channel)
            {
                Check(rgb[channel] < halves.size(), "non-SDR FP16 colour in finished picture");
                sum[channel] += halves[rgb[channel]];
            }
        }
        else
        {
            for (size_t channel = 0; channel < sum.size(); ++channel)
                sum[channel] += unorm[bytes[offset + channel]];
        }
    }
    return (.2126 * sum[0] + .7152 * sum[1] + .0722 * sum[2]) / double(bytes.size() / format.pixelBytes);
}

Pixel DecodeHalfPixel(const Packed& bytes, size_t index)
{
    std::array<uint16_t, 4> encoded;
    std::memcpy(encoded.data(), bytes.data() + index * fp16.pixelBytes, sizeof(encoded));
    Pixel result;
    for (size_t channel = 0; channel < result.size(); ++channel) result[channel] = XMConvertHalfToFloat(encoded[channel]);
    return result;
}

void VerifyGenshinMeasuredGuide(ID3D12Device* device)
{
    constexpr UINT imageWidth = 96, imageHeight = 64;
    constexpr int halfWidth = int(imageWidth / 2), halfHeight = int(imageHeight / 2);
    constexpr size_t pixels = size_t(imageWidth) * imageHeight;
    using Vector = std::array<double, 2>;
    const auto sample = [](const Packed& plane, Vector position) {
        const double x = std::clamp((position[0] + .5) / 2.0 - .5, 0.0, double(halfWidth - 1));
        const double y = std::clamp((position[1] + .5) / 2.0 - .5, 0.0, double(halfHeight - 1));
        const int left = int(x), top = int(y), right = std::min(left + 1, halfWidth - 1), bottom = std::min(top + 1, halfHeight - 1);
        const auto topLeft = DecodeHalfPixel(plane, size_t(top * halfWidth + left));
        const auto topRight = DecodeHalfPixel(plane, size_t(top * halfWidth + right));
        const auto bottomLeft = DecodeHalfPixel(plane, size_t(bottom * halfWidth + left));
        const auto bottomRight = DecodeHalfPixel(plane, size_t(bottom * halfWidth + right));
        Vector result{};
        for (size_t channel = 0; channel < result.size(); ++channel)
            result[channel] = std::lerp(std::lerp(double(topLeft[channel]), double(topRight[channel]), x - left),
                                        std::lerp(double(bottomLeft[channel]), double(bottomRight[channel]), x - left), y - top);
        return result;
    };
    const auto inPicture = [](Vector v) {
        constexpr double edgeRounding = 1e-5;
        return v[0] >= -edgeRounding && v[1] >= -edgeRounding &&
            v[0] <= imageWidth - 1 + edgeRounding && v[1] <= imageHeight - 1 + edgeRounding;
    };
    std::mt19937 noise(13);
    std::vector<Pixel> unique(pixels), periodic(pixels), translated(pixels), localMotion(pixels), mixed(pixels);
    for (size_t pixel = 0; pixel < pixels; ++pixel)
    {
        const float random = .28f + .44f * float(noise() & 255u) / 255.f;
        const auto cell = (pixel % imageWidth % 8) + (pixel / imageWidth % 8) * 8;
        const auto phase = (cell * 17) % 64;
        const float pattern = .5f + (float(phase) - 31.5f) / 160.f;
        unique[pixel] = {random, random, random, 1.f};
        periodic[pixel] = {pattern, pattern, pattern, 1.f};
        mixed[pixel] = pixel % imageWidth < imageWidth / 2 ? unique[pixel] : periodic[pixel];
    }
    const auto shift = [&](const std::vector<Pixel>& input, size_t offset) {
        std::vector<Pixel> result(pixels);
        for (size_t pixel = 0; pixel < pixels; ++pixel)
            result[pixel] = input[(pixel / imageWidth) * imageWidth + (pixel % imageWidth + imageWidth - offset) % imageWidth];
        return result;
    };
    translated = shift(unique, 2);
    for (size_t y = 0; y < imageHeight; ++y)
        for (size_t x = 0; x < imageWidth; ++x)
        {
            const size_t pixel = y * imageWidth + x;
            localMotion[pixel] = y >= 19 && y < 42 && x >= 25 && x < 58
                ? unique[(y - 5) * imageWidth + x - 11] : translated[pixel];
        }

    NrRejection::Snapshot profile;
    profile.mode = 2;
    Fixture fixture(device, fp16, &profile, Fixture::Variant::Genshin, imageWidth, imageHeight, true);
    MeasuredGuide measured(device);
    const auto closureColour = ReasonPixel(Reason::Closure, 1.f);
    unsigned sampledClosures = 0;
    enum class Pair { Seed, Warmup, Static, Translate, Stop, LocalMotion };
    const auto frame = [&](const char* phase, const std::vector<Pixel>& raw, Pair pair) {
        auto fresh = raw;
        const float edit = pair == Pair::Seed ? .06f : .04f;
        for (auto& pixel : fresh)
            for (unsigned channel = 0; channel < 3; ++channel) pixel[channel] += edit;
        const auto freshBytes = fp16.Encode(fresh);
        const bool paired = pair != Pair::Seed;
        const auto corrected = fixture.Frame(fp16.Encode(raw), freshBytes, {}, paired, paired ? 1.f / 60.f : 0.f,
                                             1.f, false, {}, &measured);
        Check(measured.flow.FlowValid() == paired && measured.flow.ReverseFlowValid() == paired, "unexpected measured flow warm-up");
        Check(fixture.Presented() == corrected, "measured guide: corrected and written-back pixels differ");
        unsigned eligible = 0, closures = 0, halo = 0, distrust = 0, confidence = 0, translatedPixels = 0, changed = 0;
        unsigned oracleSamples = 0;
        double maxError = 0.0;
        for (size_t pixel = 0; pixel < pixels; ++pixel)
        {
            const auto guide = DecodeHalfPixel(measured.guide, pixel);
            const bool usable = guide[3] == 1.f;
            const bool wasChanged = !fp16.SamePixel(corrected, freshBytes, pixel);
            eligible += unsigned(usable);
            changed += unsigned(wasChanged);
            if (!usable)
                Check(!wasChanged, "rejected production guide changed fresh model output");
            if (!paired) continue;
            const auto matchesReason = [&](Reason reason) { return guide[2] == -float(unsigned(reason)); };
            const bool closure = matchesReason(Reason::Closure);
            closures += unsigned(closure);
            halo += unsigned(matchesReason(Reason::Halo));
            distrust += unsigned(matchesReason(Reason::Distrust));
            confidence += unsigned(matchesReason(Reason::Confidence));
            translatedPixels += unsigned(usable && std::abs(guide[0] + 2.f) < .5f && std::abs(guide[1]) < .5f);
            const Vector at{double(pixel % imageWidth), double(pixel / imageWidth)};
            const auto back = sample(measured.motion[0].pixels, at);
            const Vector previous{at[0] + back[0], at[1] + back[1]};
            if (!inPicture(previous))
            {
                Check(!closure, "out-of-bounds backward flow reported as closure");
                continue;
            }
            const auto forward = sample(measured.motion[1].pixels, previous);
            const Vector returned{previous[0] + forward[0], previous[1] + forward[1]};
            if (!inPicture(returned))
            { Check(!closure, "out-of-bounds reverse flow reported as closure"); continue; }
            const double error = std::hypot(back[0] + forward[0], back[1] + forward[1]);
            const double allowance = profile.values[0] + profile.values[1] * std::max(std::hypot(back[0], back[1]),
                                                                                   std::hypot(forward[0], forward[1]));
            maxError = std::max(maxError, error);
            const auto comfortablyInside = [](Vector v) {
                return v[0] > 1e-5 && v[1] > 1e-5 && v[0] < imageWidth - 1 - 1e-5 && v[1] < imageHeight - 1 - 1e-5;
            };
            if (std::abs(error - allowance) > 1e-4 && !matchesReason(Reason::Cut) &&
                ((comfortablyInside(previous) && comfortablyInside(returned)) || closure))
            {
                Check(closure == (error >= allowance), "closure reason disagrees with independently sampled backward/reverse flow");
                ++oracleSamples;
            }
            if (closure)
            {
                const auto explanation = DecodeHalfPixel(measured.reason, pixel);
                for (size_t channel = 0; channel < closureColour.size(); ++channel)
                    Check(std::abs(explanation[channel] - closureColour[channel]) < .0006f,
                          "closure guide did not propagate to Genshin reason view");
                if (closures == 1)
                    std::printf("measured %s closure witness (%u,%u): back=(%.5f,%.5f) forward=(%.5f,%.5f) "
                                "error=%.5f allowance=%.5f\n", phase, unsigned(at[0]), unsigned(at[1]), back[0], back[1],
                                forward[0], forward[1], error, allowance);
            }
        }
        std::printf("measured %s eligible=%u changed=%u translation-minus2=%u why4=%u why5=%u why6=%u why8=%u oracle=%u max-error-px=%.5f "
                    "raw=%.9f fresh=%.9f writeback=%.9f\n", phase, eligible, changed, translatedPixels, closures, halo,
                    distrust, confidence, oracleSamples, maxError, MeanSdrLuma(fp16, fp16.Encode(raw)),
                    MeanSdrLuma(fp16, freshBytes), MeanSdrLuma(fp16, corrected));
        if (paired) Check(oracleSamples > pixels / 2, "measured closure oracle skipped most pixels");
        if (!paired) Check(corrected == freshBytes, "measured guide seed changed fresh Look");
        if (pair == Pair::Warmup) Check(!closures && distrust > pixels / 2, "stationary trust warm-up was mistaken for closure");
        if (pair == Pair::Static) Check(eligible > pixels / 2 && closures == 0, "stationary measured pair lost closure");
        if (pair == Pair::Translate) Check(translatedPixels > pixels / 4, "known +2px translation yielded no coherent -2px backward region");
        if (pair == Pair::LocalMotion) sampledClosures += closures;
    };

    frame("unique-seed", unique, Pair::Seed);
    frame("unique-trust-warmup", unique, Pair::Warmup);
    frame("unique-stationary", unique, Pair::Static);
    frame("translate+2", translated, Pair::Translate);
    frame("stop-after-translation", translated, Pair::Stop);
    frame("held-after-translation", translated, Pair::Static);
    frame("local-motion", localMotion, Pair::LocalMotion);
    measured.flow.Reset();
    measured.trust.Reset();
    frame("periodic-seed", periodic, Pair::Seed);
    frame("periodic-trust-warmup", periodic, Pair::Warmup);
    frame("periodic-stationary", periodic, Pair::Static);
    measured.flow.Reset();
    measured.trust.Reset();
    frame("mixed-seed", mixed, Pair::Seed);
    frame("mixed-trust-warmup", mixed, Pair::Warmup);
    frame("mixed-translate+2", shift(mixed, 2), Pair::Translate);
    frame("mixed-translate+4", shift(mixed, 4), Pair::Translate);
    const auto held = shift(mixed, 6);
    frame("mixed-translate+6", held, Pair::Translate);
    frame("mixed-stop", held, Pair::Stop);
    frame("mixed-hold-1", held, Pair::Static);
    frame("mixed-hold-2", held, Pair::Static);
    Check(sampledClosures > 0, "local-motion negative control did not exercise actual closure rejection");
    std::puts("Genshin measured-guide PASS: actual bidirectional flow + distrust + tuned guide to production FB16/writeback; no FG");
}

bool VerifyGenshinStaticFb16(ID3D12Device* device, Format format)
{
    using namespace DlssNr::ZzzFinishedResidual;
    using Encoding = DlssNrColourEncoding::Encoding;
    constexpr UINT replayWidth = 2560, replayHeight = 1600;
    constexpr uint64_t incidentConfiguration = 5960272442003669604ull;
    constexpr float historySeconds = .250f;
    constexpr unsigned realFrames = 2 * DlssNr::PresentFb16::Pass::RecordingCount + 1;
    DlssNrDetailReuseConstants settings{};
    settings.Mode = Mode;
    settings.ClipGamma = .161f;
    settings.ReconstructionSpatial = 1.0f;
    settings.ReconstructionResponse = 1.0f;
    settings.FeedbackStrength = 1.0f;
    settings.FeedbackStabilitySeconds = historySeconds;
    constexpr auto variant = NrRejection::SelectEndpoint(GameRouting::Identity::Genshin, true, true);
    static_assert(variant == Fixture::Variant::Genshin && unsigned(Encoding::Srgb) == 2 && Mode == 101 &&
                  unsigned(Status::Reprojected) == 3);
    Check(format.id == fp16.id || format.id == DXGI_FORMAT_R8G8B8A8_UNORM, "unsupported static FB16 fixture format");

    NrRejection::Snapshot profile;
    Fixture fixture(device, format, &profile, variant, replayWidth, replayHeight, true);
    struct Sample { Packed bytes; double luma; };
    const auto encode = [&](float value) {
        std::vector<Pixel> pixels(size_t(replayWidth) * replayHeight, {value, value, value, 1.0f});
        for (size_t index = 0; index < pixels.size(); ++index)
            pixels[index][3] = float(index % 4u) / 3.0f;
        auto bytes = format.Encode(pixels);
        const auto mean = MeanSdrLuma(format, bytes);
        return Sample{std::move(bytes), mean};
    };
    const auto makeGuide = [&](Pixel value) {
        return fp16.Encode(std::vector<Pixel>(size_t(replayWidth) * replayHeight, value));
    };
    const auto raw = encode(.50f), fixed = encode(.56f), darkEdit = encode(.54f), brightEdit = encode(.58f);
    const auto litRaw = encode(.62f), litFresh = encode(.68f);
    const auto stationary = makeGuide({0, 0, 1, 1}), invalidGuide = makeGuide({0, 0, 0, 0});
    Source published{};
    Source source{7, 9, 0, 1, incidentConfiguration, 1'000'000};
    double previousWriteback = 0.0, previousDelta = 0.0;
    unsigned dispatches = 0;
    bool passed = true;
    const auto expect = [&](bool condition, const char* message) {
        if (!condition)
        {
            std::fprintf(stderr, "%s source=%llu FAIL: %s\n", format.name,
                         static_cast<unsigned long long>(source.ordinal), message);
            passed = false;
        }
    };
    Check(AdmitsSource(Route::Dx11Bridge, Route::Dx11Bridge, true, true), "authenticated DX11 bridge route declined");
    std::printf("Genshin static FB16: synthetic DX11-bridge inputs, %ux%u, format=%s, sRGB=%u, configuration=%llu, "
                "fixed fresh=synthetic Look; output=linear-light whole-picture mean\n",
                replayWidth, replayHeight, format.name, unsigned(Encoding::Srgb),
                static_cast<unsigned long long>(incidentConfiguration));

    const auto render = [&](const char* phase, const Sample& original, const Sample& fresh, const Packed& guide,
                            bool expectHistory, bool expectFresh) {
        const float elapsed = source.SecondsSinceAdjacent(published);
        const bool history = elapsed > 0.f && elapsed < historySeconds;
        Check(history == expectHistory, "unexpected continuity at FB16 source boundary");
        const auto corrected = fixture.Frame(original.bytes, fresh.bytes, guide, history, elapsed, 1.0f, false, settings);
        const auto writeback = fixture.Presented();
        const double correctedY = MeanSdrLuma(format, corrected), finalY = MeanSdrLuma(format, writeback);
        const double delta = published.ordinal ? finalY - previousWriteback : 0.0;
        std::printf("%s real-source=%llu slot=%u previous-endpoint=%u status=%u raw=%.9f fresh=%.9f corrected=%.9f "
                    "writeback=%.9f signed-edit=%+.9f signed-FB16=%+.9f adjacent=%+.9f delta-difference=%+.9f\n",
                    phase, static_cast<unsigned long long>(source.ordinal),
                    dispatches % DlssNr::PresentFb16::Pass::RecordingCount, dispatches & 1u,
                    unsigned(history ? Status::Reprojected : Status::Seeded), original.luma, fresh.luma, correctedY, finalY,
                    finalY - original.luma, correctedY - fresh.luma, delta, delta - previousDelta);
        expect(writeback == (history ? corrected : fresh.bytes), "FB16 presentation writeback differs from intended stage");
        if (expectFresh) expect(corrected == fresh.bytes, phase);
        if (!expectFresh)
        {
            bool sameAlpha = true;
            for (size_t pixel = 0; pixel < size_t(replayWidth) * replayHeight; ++pixel)
                sameAlpha &= format.SameAlpha(corrected, fresh.bytes, pixel);
            expect(sameAlpha, "FB16 changed model output alpha");
        }
        published = source;
        previousWriteback = finalY;
        previousDelta = delta;
        ++dispatches;
        return finalY;
    };
    const auto advance = [&](uint64_t step = 1, uint64_t interval = 16'667) {
        source.ordinal += step;
        source.microseconds += interval;
    };

    constexpr double stableTolerance = 1e-7;
    double peakBias = 0.0, peakAdjacent = 0.0, peakDeltaDifference = 0.0, peakAlternation = 0.0;
    for (unsigned frame = 0; frame < realFrames; ++frame)
    {
        advance();
        const double before = previousWriteback, beforeDelta = previousDelta;
        const auto actual = render("fixed", raw, fixed, stationary, frame != 0, frame == 0);
        expect(actual - raw.luma > .04, "static FB16 control failed to preserve a visible model Look");
        peakBias = std::max(peakBias, std::abs(actual - fixed.luma));
        if (frame)
        {
            const double adjacent = actual - before;
            peakAdjacent = std::max(peakAdjacent, std::abs(adjacent));
            peakDeltaDifference = std::max(peakDeltaDifference, std::abs(adjacent - beforeDelta));
            if (adjacent * beforeDelta < 0.0)
                peakAlternation = std::max(peakAlternation, std::min(std::abs(adjacent), std::abs(beforeDelta)));
        }
        if (frame == 2 || frame == 5)
        {
            Check(source.SecondsSinceAdjacent(published) == 0.f, "duplicate source qualified as adjacent history");
            const auto last = fixture.Presented();
            const auto repeated = fixture.Presented(true);
            expect(repeated == last, "repeat Present changed the last source writeback");
            std::printf("fixed repeat-present source=%llu writeback=%.9f; generated-present excluded (no FG execution)\n",
                        static_cast<unsigned long long>(source.ordinal), MeanSdrLuma(format, repeated));
        }
    }
    expect(std::max({peakBias, peakAdjacent, peakDeltaDifference, peakAlternation}) <= stableTolerance,
           "fixed source developed FB16 bias or temporal whole-picture brightness changes");

    advance();
    const auto darkOutput = render("fresh-only-perturbation", raw, darkEdit, stationary, true, false);
    advance();
    const auto brightOutput = render("fresh-only-perturbation", raw, brightEdit, stationary, true, false);
    const auto inputSwing = brightEdit.luma - darkEdit.luma;
    expect(inputSwing > .03 && std::abs(brightOutput - darkOutput) < inputSwing &&
          darkOutput > darkEdit.luma && brightOutput < brightEdit.luma,
          "fresh-only perturbation did not exercise bounded temporal correction");

    advance(2);
    render("source-gap", raw, darkEdit, stationary, false, true);
    advance(1, 251'000);
    render("history-expired", raw, brightEdit, stationary, false, true);
    advance();
    render("invalid-guide", raw, darkEdit, invalidGuide, true, true);
    advance();
    render("invalid-stored-endpoint", raw, brightEdit, stationary, true, true);
    advance();
    const auto beforeLight = render("exposure-baseline", raw, brightEdit, stationary, true, true);
    advance();
    const auto afterLight = render("exposure-step", litRaw, litFresh, stationary, true, true);
    expect(afterLight - beforeLight > .09, "real exposure step was locked or damped");
    advance();
    render("exposure-hold", litRaw, litFresh, stationary, true, true);

    std::printf("%s static FB16 %s: fixed peak-bias=%.9f peak-adjacent=%.9f peak-delta-difference=%.9f peak-alternation=%.9f; "
                "fresh-only swing input=%.9f output=%.9f; real exposure step=%+.9f\n",
                format.name, passed ? "PASS" : "FAIL", peakBias, peakAdjacent, peakDeltaDifference, peakAlternation,
                inputSwing, brightOutput - darkOutput, afterLight - beforeLight);
    return passed;
}
