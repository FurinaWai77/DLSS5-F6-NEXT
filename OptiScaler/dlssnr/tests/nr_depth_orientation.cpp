// CPU contract checks only. These do not identify native texture orientation or validate GPU pixels.
#include "../../shaders/dlssnr/DlssNr_GuideCoordinates.h"
#include "../../shaders/dlssnr/DlssNr_MotionJitterCancellation.h"
#include "../../shaders/dlssnr/DlssNr_Spatial.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace
{
unsigned checks = 0;
void Require(bool condition, const char* message)
{
    ++checks;
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
}

int main()
{
    using DlssNr::GuideCoordinates::Resolve;
    // PID31592 declared settings: depth/motion/sign false, picture flow true,
    // scene depth not picture aligned. Reproduces the logged key, not its pixel correctness.
    const auto observed = Resolve(false, false, false, true, true, false);
    Require(observed.key == 8 && !observed.depthRowsFlip && !observed.motionRowsFlip &&
                !observed.vectorYNegated, "recorded ZZZ NR contract remains unflipped");

    for (unsigned settings = 0; settings < 8; ++settings)
    {
        const bool depth = (settings & 1) != 0, motion = (settings & 2) != 0, sign = (settings & 4) != 0;
        const auto native = Resolve(depth, motion, sign, true, false, false);
        Require(native.key == settings, "native rows and vector sign have independent bits");
        const auto picture = Resolve(depth, motion, sign, true, true, false);
        Require(!picture.motionRowsFlip && !picture.vectorYNegated,
                "native overrides cannot flip or negate finished-picture motion");
        Require(picture.depthRowsFlip == depth && picture.key == (8u | (settings & 1u)),
                "scene-depth correction remains independent from finished-picture motion");
        const auto missing = Resolve(depth, motion, sign, false, true, false);
        Require(!missing.depthRowsFlip && missing.key == picture.key,
                "missing depth cannot change the history coordinate contract");
        const auto aligned = Resolve(depth, motion, sign, true, true, true);
        Require(!aligned.depthRowsFlip && !aligned.motionRowsFlip && !aligned.vectorYNegated && aligned.key == 24,
                "already aligned depth and picture motion cannot be corrected twice");
    }

    // TAA prepares raster guides in the source colour grid. Suppress old native
    // row/sign overrides while retaining raster (not optical-flow) provenance.
    for(unsigned settings=0;settings<8;++settings) {
        const auto prepared=Resolve(bool(settings&1),bool(settings&2),bool(settings&4),true,false,true,true);
        Require(!prepared.depthRowsFlip&&!prepared.motionRowsFlip&&!prepared.vectorYNegated&&prepared.key==48,
                "prepared raster guides are not transformed a second time");
        const auto noDepth=Resolve(bool(settings&1),bool(settings&2),bool(settings&4),false,false,true,true);
        Require(noDepth.key==prepared.key,"prepared missing-depth continuation retains coordinate history identity");
    }
    // Distinct allocation sizes and nonzero offsets catch allocation-wide flips,
    // a depth rect accidentally applied to picture motion, and double MV scaling.
    const auto regions = DlssNr::ResolveGuideRegions({1300, 830}, {2600, 1640}, {1280, 800}, {2560, 1600},
                                                  false, 7, 11, 13, 17);
    Require(regions.depth.x == 7 && regions.depth.y == 11 && regions.depth.width == 1280 &&
                regions.depth.height == 800, "capture depth retains its render subrect");
    Require(regions.motion.x == 13 && regions.motion.y == 17 && regions.motion.width == 2560 &&
                regions.motion.height == 1600, "picture motion retains its independent output subrect");
    for (unsigned flips = 0; flips < 4; ++flips)
    {
        const auto c = DlssNr::Spatial::NormalizeGuides(regions, (flips & 1) != 0, (flips & 2) != 0);
        Require(c.mode == 104 && c.width == 2560 && c.height == 1600, "normalization covers both effective guides");
        Require(c.depthRect[0] == 7 && c.depthRect[1] == 11 && c.depthRect[2] == 1280 && c.depthRect[3] == 800,
                "depth flip uses the active rect rather than the allocation");
        Require(c.motionRect[0] == 13 && c.motionRect[1] == 17 && c.motionRect[2] == 2560 && c.motionRect[3] == 1600,
                "motion rect is not inferred from depth");
        Require(c.padding[0] == ((flips & 1) ? 1.0f : 0.0f) && c.padding[1] == ((flips & 2) ? 1.0f : 0.0f),
                "depth and motion row flags remain independent");
        Require(c.motionScale[0] == 0 && c.motionScale[1] == 0, "row normalization does not introduce MV scaling");
    }

    // NGX MVJittered frame-to-frame jitter cancellation
    {
        using DlssNr::MotionJitterCancellation::Compute;
        using DlssNr::MotionJitterCancellation::State;
        State s;
        const auto f0 = Compute(s, true, true, false, true, 0.25f, -0.375f, false, -1280.0f, -800.0f, 100, 1, 2, 1280, 800);
        Require(!f0.active && f0.rawOffsetX == 0.0f && f0.rawOffsetY == 0.0f, "first frame has no prior jitter");
        const auto f1 = Compute(s, true, true, false, true, -0.375f, 0.25f, false, -1280.0f, -800.0f, 101, 1, 2, 1280, 800);
        Require(f1.active, "second consecutive jittered-MV frame activates cancellation");
        const float residualX = f1.rawOffsetX * (-1280.0f) - ((-0.375f) - 0.25f);
        const float residualY = f1.rawOffsetY * (-800.0f) - (0.25f - (-0.375f));
        Require(std::abs(residualX) < 1e-6f && std::abs(residualY) < 1e-6f, "cancellation matches delta jitter / scale");

        const auto n = DlssNr::Spatial::NormalizeGuides(regions, false, false, f1.rawOffsetX, f1.rawOffsetY);
        Require(n.mode == 104 && n.motionScale[0] == f1.rawOffsetX && n.motionScale[1] == f1.rawOffsetY,
                "NormalizeGuides forwards motion offset into mode 104 constants");

        const auto gap = Compute(s, true, true, false, true, 0.125f, -0.125f, false, -1280.0f, -800.0f, 103, 1, 2, 1280, 800);
        Require(!gap.active, "non-consecutive source frame suppresses cancellation");
        const auto resetFrame = Compute(s, true, true, false, true, 0.25f, -0.25f, true, -1280.0f, -800.0f, 104, 1, 2, 1280, 800);
        Require(!resetFrame.active, "reset frame suppresses cancellation");
        const auto nonJittered = Compute(s, true, false, false, true, -0.25f, 0.25f, false, -1280.0f, -800.0f, 105, 1, 2, 1280, 800);
        Require(!nonJittered.active, "MVJittered=false suppresses cancellation");
        const auto picFlow = Compute(s, true, true, true, true, 0.1f, 0.1f, false, -1280.0f, -800.0f, 106, 1, 2, 1280, 800);
        Require(!picFlow.active, "picture-aligned motion suppresses cancellation");
        const auto ownerChange = Compute(s, true, true, false, true, 0.1f, 0.1f, false, -1280.0f, -800.0f, 107, 1, 9, 1280, 800);
        Require(!ownerChange.active, "owner change suppresses cancellation");
        const auto sizeChange = Compute(s, true, true, false, true, 0.2f, 0.2f, false, -1280.0f, -800.0f, 108, 1, 9, 1920, 1080);
        Require(!sizeChange.active, "motion size change suppresses cancellation");
        const auto zeroScale = Compute(s, true, true, false, true, 0.3f, 0.3f, false, 0.0f, -1080.0f, 109, 1, 9, 1920, 1080);
        Require(!zeroScale.active, "zero MV scale suppresses cancellation");
        const auto nanJitter = Compute(s, true, true, false, true, std::numeric_limits<float>::quiet_NaN(), 0.0f, false, -1920.0f, -1080.0f, 110, 1, 9, 1920, 1080);
        Require(!nanJitter.active && !s.prevValid, "NaN jitter resets prior jitter state");
    }
    std::printf("NR depth orientation CPU PASS checks=%u; native rows/GPU/pixels remain UNKNOWN\n", checks);
}
