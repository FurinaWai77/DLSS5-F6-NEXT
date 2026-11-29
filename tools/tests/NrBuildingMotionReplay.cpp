#define main ExistingNrPresentFb16FixtureMain
#include <runtime/tests/NrPresentFb16WarpTests.cpp>
#undef main

#include <fstream>
#include <iomanip>

namespace
{
constexpr unsigned frames = 16;
constexpr float cameraStep = 1.25f;
constexpr float actorStep = -0.75f;
constexpr float nominalEdit = .078f;
constexpr float weights[] = {.2126f, .7152f, .0722f};

enum class Case { Integer, FractionalSteep, FractionalRamp, Still, Lighting, NoEdit, Distrust, NoHistory,
                  NoPayload, ReversedEdge };
constexpr std::array cases{Case::Integer, Case::FractionalSteep, Case::FractionalRamp, Case::Still, Case::Lighting,
                           Case::NoEdit, Case::Distrust, Case::NoHistory, Case::NoPayload, Case::ReversedEdge};
constexpr std::array names{"integer", "fractional_steep", "fractional_ramp", "still", "lighting", "no_edit",
                           "distrust", "no_history", "no_payload", "reversed_edge"};

float Encode(float linear)
{
    return linear <= .0031308f ? 12.92f * linear : 1.055f * std::pow(linear, 1.f / 2.4f) - .055f;
}

float Decode(float srgb)
{
    return srgb <= .04045f ? srgb / 12.92f : std::pow((srgb + .055f) / 1.055f, 2.4f);
}

float Channel(const Packed& picture, size_t index, unsigned channel)
{
    uint16_t half{};
    std::memcpy(&half, picture.data() + index * 8 + channel * 2, sizeof(half));
    return Decode(XMConvertHalfToFloat(half));
}

float Y(const Packed& picture, size_t index)
{
    float result = 0.f;
    for (unsigned channel = 0; channel < 3; ++channel) result += weights[channel] * Channel(picture, index, channel);
    return result;
}

float Actor(float column, float row, unsigned frame)
{
    const float center = 22.f + actorStep * static_cast<float>(frame);
    const float torso = (column - center) / 3.8f;
    const float head = (column - center - .3f) / 2.0f;
    const float torsoRow = (row - 12.f) / 4.6f;
    const float headRow = (row - 6.5f) / 2.2f;
    const float distance = std::min(torso * torso + torsoRow * torsoRow, head * head + headRow * headRow);
    return std::clamp((1.15f - distance) * 3.f, 0.f, 1.f);
}

float Camera(Case test)
{
    return test == Case::Still ? 0.f : test == Case::FractionalSteep || test == Case::FractionalRamp ? cameraStep : 1.f;
}

bool MixedActor(float column, float row, unsigned frame)
{
    const float center = Actor(column, row, frame);
    return (center > 0.f && center < 1.f) || (Actor(column - 1, row, frame) >= .5f) != (center >= .5f) ||
           (Actor(column + 1, row, frame) >= .5f) != (center >= .5f) ||
           (Actor(column, row - 1, frame) >= .5f) != (center >= .5f) ||
           (Actor(column, row + 1, frame) >= .5f) != (center >= .5f);
}

struct Frame
{
    Picture raw{}, fresh{}, guides{};
    std::array<float, width * height> alpha{}, rawLinear{};
};

Frame Render(Case test, unsigned frame)
{
    Frame picture;
    const auto phase = static_cast<float>(frame);
    for (unsigned row = 0; row < height; ++row)
        for (unsigned column = 0; column < width; ++column)
        {
            const size_t index = row * width + column;
            const auto screen = static_cast<float>(column);
            const auto vertical = static_cast<float>(row);
            const float world = screen - Camera(test) * phase + 48.f;
            const float bar = std::fmod(world, 6.f);
            float panel = std::clamp(std::min(bar, 3.5f - bar) * 2.f + .5f, 0.f, 1.f);
            panel = std::min(panel, std::clamp((6.f - bar) * 2.f + .5f, 0.f, 1.f));
            if (test == Case::ReversedEdge && frame == 1) panel = 1.f - panel;
            const bool moving = test == Case::Integer || test == Case::FractionalSteep || test == Case::FractionalRamp;
            const float actor = moving ? Actor(screen, vertical, frame) : 0.f;
            const float ramp = std::fmod(world, 12.f);
            const float facade = test == Case::FractionalRamp ? .18f + .077f * std::min(ramp, 12.f - ramp) : .21f + .28f * panel;
            const float light = test == Case::Lighting && frame == 1 ? .13f : 0.f;
            const float edit = (test == Case::Lighting ? .045f : nominalEdit + (frame % 2 ? -.045f : .045f));
            const bool noEdit = (test == Case::NoEdit && frame == 1) || (test == Case::NoPayload && frame == 0);
            const float opacity = static_cast<float>((column + row + frame) % 5) / 4.f;
            picture.alpha[index] = actor;
            picture.raw[index][3] = picture.fresh[index][3] = opacity;
            for (unsigned channel = 0; channel < 3; ++channel)
            {
                constexpr float wallTint[]{-.016f, .008f, .014f};
                constexpr float coat[]{.64f, .095f, .052f};
                const float original = (facade + wallTint[channel]) * (1.f - actor) + coat[channel] * actor + light;
                picture.rawLinear[index] += weights[channel] * original;
                picture.raw[index][channel] = Encode(original);
                picture.fresh[index][channel] = noEdit ? picture.raw[index][channel] : Encode(original + edit);
            }
            const auto motion = actor >= .5f ? -actorStep : -Camera(test);
            picture.guides[index] = {motion, 0.f, test == Case::Distrust && frame == 1 ? 0.f : 1.f, 1.f};
        }
    return picture;
}

struct Stats
{
    size_t samples{}, changed{}, temporalSamples{};
    uint64_t fusedFingerprint = 14695981039346656037ull;
    double freshSquared{}, fusedSquared{}, maxDelta{}, maxChromaDelta{};
    double freshTemporalSquared{}, fusedTemporalSquared{};

    void Measure(const Packed& raw, const Packed& fresh, const Packed& fused, size_t index)
    {
        const float rawY = Y(raw, index), freshY = Y(fresh, index), fusedY = Y(fused, index);
        const float freshError = freshY - rawY - nominalEdit, fusedError = fusedY - rawY - nominalEdit;
        const float delta = fusedY - freshY;
        ++samples;
        changed += !fp16.SamePixel(fused, fresh, index);
        for (size_t byte = 0; byte < 8; ++byte)
            fusedFingerprint = (fusedFingerprint ^ fused[index * 8 + byte]) * 1099511628211ull;
        freshSquared += freshError * freshError;
        fusedSquared += fusedError * fusedError;
        maxDelta = std::max(maxDelta, static_cast<double>(std::abs(delta)));
        for (unsigned channel = 0; channel < 3; ++channel)
            maxChromaDelta = std::max(maxChromaDelta, static_cast<double>(
                std::abs(Channel(fused, index, channel) - Channel(fresh, index, channel) - delta)));
    }

    void Temporal(const Packed& raw, const Packed& fresh, const Packed& fused, size_t index,
                  const Packed& oldRaw, const Packed& oldFresh, const Packed& oldFused, size_t oldIndex, float phase)
    {
        const auto edit = [](const Packed& picture, const Packed& original, size_t location) {
            return Y(picture, location) - Y(original, location);
        };
        const auto transported = [&](const Packed& oldPicture) {
            return std::lerp(edit(oldPicture, oldRaw, oldIndex), edit(oldPicture, oldRaw, oldIndex + 1), phase);
        };
        const float freshDelta = edit(fresh, raw, index) - transported(oldFresh);
        const float fusedDelta = edit(fused, raw, index) - transported(oldFused);
        ++temporalSamples;
        freshTemporalSquared += freshDelta * freshDelta;
        fusedTemporalSquared += fusedDelta * fusedDelta;
    }

    void Write(std::ostream& output, std::string_view test, std::string_view cohort) const
    {
        Check(samples != 0, "empty scoring cohort");
        output << test << ',' << cohort << ',' << samples << ',' << changed << ','
               << std::sqrt(freshSquared / static_cast<double>(samples)) << ','
               << std::sqrt(fusedSquared / static_cast<double>(samples)) << ',' << maxDelta << ',' << maxChromaDelta << ','
               << std::hex << fusedFingerprint << std::dec << ',' << temporalSamples << ','
               << (temporalSamples ? std::sqrt(freshTemporalSquared / static_cast<double>(temporalSamples)) : 0.) << ','
               << (temporalSamples ? std::sqrt(fusedTemporalSquared / static_cast<double>(temporalSamples)) : 0.) << '\n';
    }
};

bool StrongEdge(const Frame& picture, size_t index)
{
    const float center = picture.rawLinear[index];
    for (const auto neighbor : {index - 1, index + 1, index - width, index + width})
        if (std::abs(picture.rawLinear[neighbor] - center) >= .065f) return true;
    return false;
}

void SavePixels(std::ofstream& stream, const Packed& pixels)
{
    stream.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
}

void RunCase(ID3D12Device* device, Fixture::Variant variant, Case test, std::string_view name, std::ostream& output,
             std::ofstream& rawFrames, std::ofstream& freshFrames, std::ofstream& fusedFrames,
             std::ofstream& guideFrames, std::ofstream& actorMasks)
{
    NrRejection::Snapshot profile;
    Fixture fixture(device, fp16, variant == Fixture::Variant::Genshin ? &profile : nullptr, variant);
    const bool moving = test == Case::Integer || test == Case::FractionalSteep || test == Case::FractionalRamp;
    Stats building, boundary, reveal, outside, flat, control;
    Packed oldRaw, oldFresh, oldFused;
    for (unsigned frame = 0; frame < (moving ? frames : 2u); ++frame)
    {
        const auto picture = Render(test, frame);
        Packed actorMask(width * height);
        auto raw = fp16.Encode(picture.raw), fresh = fp16.Encode(picture.fresh);
        auto fused = fixture.Frame(picture.raw, picture.fresh, picture.guides, frame != 0 && test != Case::NoHistory);
        Check(fused.size() == fresh.size(), "incomplete corrected picture");
        SavePixels(rawFrames, raw);
        SavePixels(freshFrames, fresh);
        SavePixels(fusedFrames, fused);
        SavePixels(guideFrames, fp16.Encode(picture.guides));
        if (frame == 0) Check(fused == fresh, "seed frame must stay bit-exact");
        for (unsigned row = 0; row < height; ++row)
            for (unsigned column = 0; column < width; ++column)
            {
                const size_t index = row * width + column;
                Check(fp16.SameAlpha(fused, fresh, index), "fresh alpha changed");
                if (frame == 0) continue;
                const auto screen = static_cast<float>(column);
                const auto vertical = static_cast<float>(row);
                const float endpoint = screen + picture.guides[index][0];
                if (std::round(endpoint) < 0.f || std::round(endpoint) >= width)
                    outside.Measure(raw, fresh, fused, index);
                else if (moving && row > 0 && row + 1 < height && column > 1 && column + 2 < width && endpoint >= 1.f)
                {
                    const bool onBoundary = MixedActor(screen, vertical, frame);
                    const bool onOldBoundary = MixedActor(endpoint, vertical, frame - 1);
                    const auto currentAlpha = picture.alpha[index];
                    const auto previousAlpha = Actor(endpoint, vertical, frame - 1);
                    if (currentAlpha == 0.f && previousAlpha >= .98f)
                    {
                        reveal.Measure(raw, fresh, fused, index);
                        actorMask[index] = 2;
                    }
                    else if (onBoundary && StrongEdge(picture, index))
                    {
                        boundary.Measure(raw, fresh, fused, index);
                        actorMask[index] = 1;
                    }
                    else if (currentAlpha == 0.f && previousAlpha == 0.f && !onBoundary && !onOldBoundary)
                    {
                        auto& cohort = StrongEdge(picture, index) ? building : flat;
                        cohort.Measure(raw, fresh, fused, index);
                        const float base = std::floor(endpoint);
                        if (Actor(base, vertical, frame - 1) == 0.f && Actor(base + 1.f, vertical, frame - 1) == 0.f)
                            cohort.Temporal(raw, fresh, fused, index, oldRaw, oldFresh, oldFused,
                                row * width + static_cast<size_t>(base), endpoint - base);
                    }
                }
                else if (!moving && row > 0 && row + 1 < height && column > 1 && column + 2 < width)
                {
                    if (test == Case::Still || test == Case::ReversedEdge)
                        (StrongEdge(picture, index) ? control : flat).Measure(raw, fresh, fused, index);
                    else
                        control.Measure(raw, fresh, fused, index);
                }
            }
        SavePixels(actorMasks, actorMask);
        oldRaw = std::move(raw);
        oldFresh = std::move(fresh);
        oldFused = std::move(fused);
    }
    if (moving)
    {
        building.Write(output, name, "building_edge");
        flat.Write(output, name, "building_flat");
        boundary.Write(output, name, "actor_contour");
        reveal.Write(output, name, "actor_reveal");
    }
    else
    {
        control.Write(output, name, "control");
        if (flat.samples) flat.Write(output, name, "flat");
    }
    if (outside.samples) outside.Write(output, name, "out_of_bounds");
}
}

int main(int argc, char** argv)
{
    try
    {
        Check(argc == 2, "expected legacy or genshin");
        const std::string_view name(argv[1]);
        Check(name == "legacy" || name == "genshin", "unknown endpoint variant");
        const auto variant = name == "genshin" ? Fixture::Variant::Genshin : Fixture::Variant::Legacy;
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D12Device> device;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "create DXGI factory");
        Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "enumerate WARP adapter");
        Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "create WARP device");
        std::ofstream metrics("metrics.csv"), raw("stage-raw.rgba16f", std::ios::binary),
            fresh("stage-fresh.rgba16f", std::ios::binary), fused("stage-fused.rgba16f", std::ios::binary),
            guide("stage-guide.rgba16f", std::ios::binary), actorMasks("stage-actor-mask.u8", std::ios::binary);
        metrics << std::setprecision(10) << "case,cohort,samples,changed,fresh_edit_rmse,fused_edit_rmse,max_luma_delta,"
            "max_chroma_delta,fused_fingerprint,temporal_samples,fresh_temporal_rms,fused_temporal_rms\n";
        for (size_t index = 0; index < cases.size(); ++index)
            RunCase(device.Get(), variant, cases[index], names[index], metrics, raw, fresh, fused, guide, actorMasks);
        metrics.flush();
        raw.flush();
        fresh.flush();
        fused.flush();
        guide.flush();
        actorMasks.flush();
        Check(metrics.good() && raw.good() && fresh.good() && fused.good() && guide.good() && actorMasks.good(),
              "failed to save paired replay");
        return 0;
    }
    catch (const std::exception& failure)
    {
        std::fprintf(stderr, "NR building motion WARP replay: %s\n", failure.what());
        return 1;
    }
}
