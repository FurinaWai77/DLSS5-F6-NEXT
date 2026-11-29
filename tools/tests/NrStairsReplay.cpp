#define main ExistingNrPresentFb16FixtureMain
#include <runtime/tests/NrPresentFb16WarpTests.cpp>
#undef main

#include <algorithm>
#include <fstream>

namespace
{
constexpr unsigned frameCount = 28;

enum class Cohort : unsigned char
{
    Seed, Outside, Border, InvalidGuide, ActorContour, ActorReveal, ActorCover, ActorInterior,
    StairEdge, TileSeam, LightUp, LightDown, RawDetailChange, AliasNeighbour, SurfaceDetail, Surface
};

enum class Schedule { Recorded, NoModel, NotScheduled };
enum class Texture { Stone, LowContrast, Alias, AnimatedRaw };

struct Case
{
    const char* name;
    bool stairs, moving, relight, actor, gaps;
    Texture texture = Texture::Stone;
};

constexpr std::array cases{
    Case{"floor_still", false, false, false, false, false},
    Case{"floor_slide", false, true, false, true, false},
    Case{"floor_relight", false, true, true, false, false},
    Case{"floor_low_texture", false, true, false, false, false, Texture::LowContrast},
    Case{"floor_alias", false, true, false, false, false, Texture::Alias},
    Case{"floor_raw_detail", false, true, false, false, false, Texture::AnimatedRaw},
    Case{"stairs_still", true, false, false, false, false},
    Case{"stairs_slide", true, true, false, true, false},
    Case{"stairs_relight", true, true, true, true, false},
    Case{"stairs_gaps", true, true, true, true, true},
};

struct Point
{
    float x, y;
    Point operator+(Point rhs) const { return {x + rhs.x, y + rhs.y}; }
    Point operator-(Point rhs) const { return {x - rhs.x, y - rhs.y}; }
};

Point Camera(const Case& test, unsigned frame)
{
    if (!test.moving) return {};
    const float outbound = static_cast<float>(std::min(frame, 11u));
    const float inbound = static_cast<float>(std::max(frame, 14u) - 14u);
    const float cut = test.gaps && frame >= 23 ? 18.75f : 0.f;
    return {1.25f * outbound - 1.75f * inbound + cut, -.375f * outbound + .625f * inbound};
}

Point ActorCenter(unsigned frame)
{
    const float time = static_cast<float>(frame);
    return {27.f - .625f * time, 11.75f + .5f * std::sin(time * .3f)};
}

bool ActorAt(Point pixel, const Case& test, unsigned frame)
{
    if (!test.actor || frame < 3 || frame > 22) return false;
    const auto local = pixel - ActorCenter(frame);
    const auto ellipse = [&](Point center, float wide, float tall) {
        const auto delta = local - center;
        return delta.x * delta.x / (wide * wide) + delta.y * delta.y / (tall * tall) < 1.f;
    };
    return ellipse({.25f, -3.3f}, 1.15f, 1.45f) || ellipse({0.f, -.6f}, 2.05f, 2.6f) ||
           ellipse({-1.1f, 2.4f}, .8f, 2.1f) || ellipse({1.12f, 2.45f}, .75f, 2.2f);
}

struct Surface
{
    int owner;
    float luma, detail, seam, light, rawDetail;
};

float Fract(float value) { return value - std::floor(value); }

Surface Stone(Point world, const Case& test, unsigned frame)
{
    const float stepY = world.y - .16f * (world.x - 17.f);
    const float rampCenter = 15.f + .45f * (9.f - stepY);
    const bool ramp = test.stairs && stepY < 10.25f && std::abs(world.x - rampCenter) < 3.0f + .09f * stepY;
    const int step = static_cast<int>(std::floor((10.25f - stepY) / 2.7f));
    const float phase = Fract((10.25f - stepY) / 2.7f);
    const bool stair = test.stairs && !ramp && step >= 0 && step < 4;
    const int owner = stair ? 10 + step * 2 + (phase < .28f ? 1 : 0) : ramp ? 2 : 1;
    const float projectionY = stair ? stepY * 1.48f : world.y * (.86f + .014f * world.y);
    const float projectionX = world.x + .22f * projectionY;
    const float row = std::floor(projectionY / 4.3f);
    const float tileV = Fract(projectionY / 4.3f + .042f * std::sin(projectionX * 1.08f));
    const float tileU = Fract((projectionX + row * 2.87f) / 6.4f + .042f * std::cos(projectionY * 1.58f));
    const float mortar = std::min({tileU, 1.f - tileU, tileV, 1.f - tileV});
    const float detail = std::sin(2.19f * projectionX - .91f * projectionY) *
                         std::cos(1.13f * projectionX + 2.06f * projectionY);
    const float marbling = .019f * std::sin(.67f * projectionX + .42f * projectionY) + .012f * detail;
    const float bevel = .051f * std::exp(-std::pow((mortar - .064f) * 27.f, 2.f)) -
                        .063f * std::exp(-std::pow(mortar * 32.f, 2.f));
    const float riser = stair ? (phase < .28f ? -.059f : .023f) : ramp ? .015f : 0.f;
    const float time = static_cast<float>(frame);
    const float movingHighlight = test.relight ? .137f * std::exp(-std::pow((world.x + .61f * world.y -
        (7.f + 1.1f * time)) / 4.2f, 2.f)) : 0.f;
    const float light = movingHighlight + (test.relight ? .026f * std::sin(time * .59f) : 0.f);
    const float rawDetail = test.texture == Texture::AnimatedRaw ? (.036f + .031f * std::sin(time * .85f)) * detail : 0.f;
    const float contrast = test.texture == Texture::Stone ? 1.f : .22f;
    const float cut = test.gaps && frame >= 23 ? .061f : 0.f;
    return {owner, .167f + contrast * (marbling + bevel) + riser + light + rawDetail + cut, detail, mortar, light, rawDetail};
}

float StoneEdit(Point world, const Surface& stone, Texture texture)
{
    const float alias = texture == Texture::Alias ? .054f * std::sin(2.31f * world.x + .63f * world.y) : 0.f;
    return .082f + .007f * stone.detail + .16f * stone.light + alias;
}

struct Sample
{
    int owner;
    bool mixed;
};

Sample Ownership(Point center, const Case& test, unsigned frame)
{
    const Point world = center - Camera(test, frame);
    const int owner = ActorAt(center, test, frame) ? 0 : Stone(world, test, frame).owner;
    bool mixed = false;
    for (const float dy : {-.375f, .375f})
        for (const float dx : {-.375f, .375f})
        {
            const Point tap = center + Point{dx, dy};
            const int atTap = ActorAt(tap, test, frame) ? 0 : Stone(tap - Camera(test, frame), test, frame).owner;
            mixed |= (atTap == 0) != (owner == 0);
        }
    return {owner, mixed};
}

float EncodeStairsSrgb(float linear)
{
    return linear <= .0031308f ? 12.92f * linear : 1.055f * std::pow(linear, 1.f / 2.4f) - .055f;
}

struct Frame
{
    Picture raw{}, fresh{}, target{}, guide{};
    std::array<Cohort, width * height> cohort{};
    std::array<unsigned char, width * height> temporal{};
};

void RenderPixel(Frame& image, size_t index, Point center, const Case& test, unsigned frame)
{
    std::array<float, 3> raw{}, target{}, fresh{};
    const auto camera = Camera(test, frame);
    const auto actor = ActorCenter(frame);
    for (const float dy : {-.375f, -.125f, .125f, .375f})
        for (const float dx : {-.375f, -.125f, .125f, .375f})
        {
            const Point tap = center + Point{dx, dy};
            const Point world = tap - camera;
            const Surface stone = Stone(world, test, frame);
            const bool foreground = ActorAt(tap, test, frame);
            const float time = static_cast<float>(frame);
            const float cloth = .022f * std::cos(2.4f * (tap.x - actor.x) + 1.6f * (tap.y - actor.y));
            const float noise = (frame % 2 ? -.027f : .027f) +
                                .019f * std::sin(1.73f * world.x + 2.39f * world.y + time * 1.41f);
            const float wanted = foreground ? -.031f : StoneEdit(world, stone, test.texture);
            const float freshNoise = noise * (foreground ? .18f : test.texture == Texture::Alias ? .42f : 1.f);
            constexpr std::array stoneTint{-.013f, .003f, .027f};
            constexpr std::array coat{.243f, .144f, .117f};
            for (size_t channel = 0; channel < raw.size(); ++channel)
            {
                const float original = foreground ? coat[channel] + cloth : stone.luma + stoneTint[channel];
                raw[channel] += original / 16.f;
                target[channel] += (original + wanted) / 16.f;
                fresh[channel] += (original + wanted + freshNoise) / 16.f;
            }
        }
    for (size_t channel = 0; channel < raw.size(); ++channel)
    {
        image.raw[index][channel] = EncodeStairsSrgb(raw[channel]);
        image.target[index][channel] = EncodeStairsSrgb(target[channel]);
        image.fresh[index][channel] = EncodeStairsSrgb(fresh[channel]);
    }
    image.raw[index][3] = image.target[index][3] = image.fresh[index][3] = static_cast<float>(index % 17) / 16.f;
}

Cohort Label(Point center, Point previous, Sample current, const Case& test, unsigned frame, bool goodGuide,
             unsigned char& temporal)
{
    if (previous.x < -.5f || previous.x > width - .5f || previous.y < -.5f || previous.y > height - .5f)
        return Cohort::Outside;
    if (!goodGuide) return Cohort::InvalidGuide;
    if (previous.x < 0 || previous.y < 0 || previous.x > width - 1 || previous.y > height - 1)
        return Cohort::Border;

    const Point base{std::floor(previous.x), std::floor(previous.y)};
    bool oldActor = false, oldStone = false, sameOwner = true;
    for (const float dy : {0.f, 1.f})
        for (const float dx : {0.f, 1.f})
        {
            if ((dx > 0 && previous.x == base.x) || (dy > 0 && previous.y == base.y)) continue;
            const auto tap = Ownership(base + Point{dx, dy}, test, frame - 1);
            oldActor |= tap.owner == 0 || tap.mixed;
            oldStone |= tap.owner != 0 || tap.mixed;
            sameOwner &= tap.owner == current.owner && !tap.mixed;
        }
    if (current.mixed) return Cohort::ActorContour;
    if (current.owner != 0 && oldActor) return Cohort::ActorReveal;
    if (current.owner == 0 && oldStone) return Cohort::ActorCover;
    temporal = static_cast<unsigned char>(sameOwner);
    if (current.owner == 0) return Cohort::ActorInterior;

    const auto world = center - Camera(test, frame);
    for (const Point offset : {Point{-1.f, 0.f}, Point{1.f, 0.f}, Point{0.f, -1.f}, Point{0.f, 1.f}})
        if (Stone(world + offset, test, frame).owner != current.owner) return Cohort::StairEdge;
    const auto now = Stone(world, test, frame);
    const auto before = Stone(world, test, frame - 1);
    const float lightingShift = now.light - before.light;
    if (lightingShift > .010f) return Cohort::LightUp;
    if (lightingShift < -.010f) return Cohort::LightDown;
    if (std::abs(now.rawDetail - before.rawDetail) > .010f) return Cohort::RawDetailChange;
    if (test.texture == Texture::Alias)
    {
        const auto neighbour = world + Point{1.f, 0.f};
        if (std::abs(StoneEdit(neighbour, Stone(neighbour, test, frame), test.texture) -
                     StoneEdit(world, now, test.texture)) > .025f) return Cohort::AliasNeighbour;
    }
    if (now.seam < .08f) return Cohort::TileSeam;
    if (std::abs(now.detail) > .53f) return Cohort::SurfaceDetail;
    return Cohort::Surface;
}

Frame Render(const Case& test, unsigned frame, bool history)
{
    Frame result;
    for (unsigned row = 0; row < height; ++row)
        for (unsigned column = 0; column < width; ++column)
        {
            const size_t index = row * width + column;
            const Point center{static_cast<float>(column), static_cast<float>(row)};
            RenderPixel(result, index, center, test, frame);
            if (!frame) { result.guide[index] = {0.f, 0.f, 1.f, 1.f}; continue; }
            const auto current = Ownership(center, test, frame);
            const Point back = current.owner == 0 ? ActorCenter(frame - 1) - ActorCenter(frame) :
                               Camera(test, frame - 1) - Camera(test, frame);
            const bool goodGuide = !(test.gaps && row >= 16 && column >= 4 && column <= 13);
            result.guide[index] = {back.x, back.y, 1.f, goodGuide ? 1.f : 0.f};
            if (history)
                result.cohort[index] = Label(center, center + back, current, test, frame, goodGuide, result.temporal[index]);
        }
    return result;
}

void Append(std::ofstream& file, const Packed& pixels)
{
    file.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
}
}

int main(int argc, char** argv)
{
    try
    {
        Check(argc == 2 && (std::string_view(argv[1]) == "A" || std::string_view(argv[1]) == "B"), "expected mode A or B");
        auto format = fp16;
        if (std::string_view(argv[1]) == "B") format.colourContract |= 8u;
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D12Device> device;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "create DXGI factory");
        Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "enumerate WARP adapter");
        Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "create WARP device");
        std::ofstream manifest("frames.csv"), raw("raw.rgba16f", std::ios::binary), fresh("fresh.rgba16f", std::ios::binary),
            target("target.rgba16f", std::ios::binary), fused("fused.rgba16f", std::ios::binary),
            guide("guide.rgba16f", std::ios::binary), truth("truth.u8", std::ios::binary);
        manifest << "case,frame,schedule,history,reset,moving,raw_index,fresh_index,fused_index\n";
        int rawIndex = 0, freshIndex = 0, fusedIndex = 0;
        for (const auto& test : cases)
        {
            NrRejection::Snapshot profile;
            Fixture fixture(device.Get(), format, &profile, Fixture::Variant::Genshin);
            Schedule prior = Schedule::Recorded;
            for (unsigned frame = 0; frame < frameCount; ++frame)
            {
                const Schedule schedule = test.gaps && frame == 8 ? Schedule::NoModel :
                    test.gaps && frame == 17 ? Schedule::NotScheduled : Schedule::Recorded;
                const bool hasFresh = schedule != Schedule::NoModel;
                const bool recorded = schedule == Schedule::Recorded;
                const bool cut = test.gaps && frame == 23;
                const bool history = recorded && frame && prior == Schedule::Recorded && !cut;
                const char* reset = !recorded ? "" : !frame ? "first_frame" : cut ? "hard_cut" :
                    prior == Schedule::NoModel ? "no_model_gap" : prior == Schedule::NotScheduled ? "no_dispatch_gap" : "";
                const auto image = Render(test, frame, history);
                const Point motion = frame ? Camera(test, frame) - Camera(test, frame - 1) : Point{};
                manifest << test.name << ',' << frame << ',' << (recorded ? "recorded" : hasFresh ? "not_scheduled" : "no_model")
                         << ',' << history << ',' << reset << ',' << (motion.x != 0.f || motion.y != 0.f) << ',' << rawIndex++ << ',';
                if (hasFresh) manifest << freshIndex++;
                manifest << ',';
                if (recorded) manifest << fusedIndex++;
                manifest << '\n';
                Append(raw, fp16.Encode(image.raw));
                if (hasFresh)
                {
                    Append(fresh, fp16.Encode(image.fresh));
                    Append(target, fp16.Encode(image.target));
                }
                if (recorded)
                {
                    const auto output = fixture.Frame(image.raw, image.fresh, image.guide, history);
                    Check(output.size() == width * height * fp16.pixelBytes, "incomplete corrected picture");
                    Append(fused, output);
                    Append(guide, fp16.Encode(image.guide));
                    static_assert(sizeof(Cohort) == 1);
                    truth.write(reinterpret_cast<const char*>(image.cohort.data()), width * height);
                    truth.write(reinterpret_cast<const char*>(image.temporal.data()), width * height);
                }
                prior = schedule;
            }
        }
        for (auto* stream : {&manifest, &raw, &fresh, &target, &fused, &guide, &truth})
        {
            stream->flush();
            Check(stream->good(), "could not save replay stream");
        }
        return 0;
    }
    catch (const std::exception& failure)
    {
        std::fprintf(stderr, "NR stairs replay: %s\n", failure.what());
        return 1;
    }
}
