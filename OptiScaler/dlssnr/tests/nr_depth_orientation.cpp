// CPU contract checks only. These do not identify native texture orientation or validate GPU pixels.
#include "../../shaders/dlssnr/DlssNr_GuideCoordinates.h"
#include "../../shaders/dlssnr/DlssNr_MotionJitterCancellation.h"
#include "../../shaders/dlssnr/DlssNr_NativeGuidePhase.h"
#include "../../shaders/dlssnr/DlssNr_Spatial.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string_view>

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
        using DlssNr::MotionJitterCancellation::Identity;
        using DlssNr::MotionJitterCancellation::State;
        const Identity lowResId { 100, { 1, 2, 3 }, 1280, 800, 2560, 1600, 1280, 800, true };
        auto nextId = [](Identity id, uint64_t serial) { id.serial = serial; return id; };

        State s;
        const auto f0 = Compute(s, true, true, false, true, 0.25f, -0.375f, false, -1280.0f, -800.0f, nextId(lowResId, 100));
        Require(!f0.active && f0.rawOffsetX == 0.0f && f0.rawOffsetY == 0.0f, "first frame has no prior jitter");
        const auto f1 = Compute(s, true, true, false, true, -0.375f, 0.25f, false, -1280.0f, -800.0f, nextId(lowResId, 101));
        Require(f1.active, "second consecutive jittered-MV frame activates cancellation");
        const float residualX = f1.rawOffsetX * (-1280.0f) - ((-0.375f) - 0.25f);
        const float residualY = f1.rawOffsetY * (-800.0f) - (0.25f - (-0.375f));
        Require(std::abs(residualX) < 1e-6f && std::abs(residualY) < 1e-6f, "low-res MV cancellation matches delta jitter / scale");

        // MotionTextureFlipY + MotionYInverted regression guard:
        // NormalizeGuides adds rawOffset to raw MV BEFORE guideMvScaleY reflects vector Y,
        // so cancellation MUST divide by NGX's unnegated frame.MvScaleY (-800), NOT guideMvScaleY (+800).
        State sInv;
        const float rawScaleY = -800.0f;
        const float guideScaleY = 800.0f; // MotionYInverted reflected scale applied after NormalizeGuides
        const float prevJY = -0.375f, currJY = 0.25f;
        // Simulated static-pixel raw MV from Unity DX11 when DLSS SR receives MVScaleY=-800:
        const float staticRawMvY = (prevJY - currJY) / rawScaleY;
        const auto inv0 = Compute(sInv, true, true, false, true, 0.25f, prevJY, false, -1280.0f, rawScaleY, nextId(lowResId, 100));
        const auto inv1 = Compute(sInv, true, true, false, true, -0.375f, currJY, false, -1280.0f, rawScaleY, nextId(lowResId, 101));
        Require(!inv0.active && inv1.active &&
                std::abs((staticRawMvY + inv1.rawOffsetY) * guideScaleY) < 1e-5f,
                "raw-scale cancellation eliminates static-pixel vertical jitter after MotionYInverted reflection");
        // Verify that mistakenly passing reflected guideScaleY would double jitter (~2*(currJ-prevJ)) instead of zeroing it.
        State sWrong;
        (void)Compute(sWrong, true, true, false, true, 0.25f, prevJY, false, -1280.0f, guideScaleY, nextId(lowResId, 100));
        const auto wrong1 = Compute(sWrong, true, true, false, true, -0.375f, currJY, false, -1280.0f, guideScaleY, nextId(lowResId, 101));
        Require(wrong1.active && std::abs((staticRawMvY + wrong1.rawOffsetY) * guideScaleY - 2.0f * (currJY - prevJY)) < 1e-5f,
                "regression guard: using reflected guideScaleY would double vertical jitter instead of cancelling");

        // Full-res MV (MVLowRes=false) must scale render-pixel jitter delta by output/render (e.g. 2x for 1280->2560)
        const Identity fullResId { 200, { 1, 2, 3 }, 1280, 800, 2560, 1600, 2560, 1600, false };
        State sFull;
        const auto fr0 = Compute(sFull, true, true, false, true, 0.25f, -0.375f, false, -2560.0f, -1600.0f, nextId(fullResId, 200));
        const auto fr1 = Compute(sFull, true, true, false, true, -0.375f, 0.25f, false, -2560.0f, -1600.0f, nextId(fullResId, 201));
        Require(!fr0.active && fr1.active, "full-res consecutive jittered-MV frame activates cancellation");
        const float frOutX = fr1.rawOffsetX * (-2560.0f);
        const float frOutY = fr1.rawOffsetY * (-1600.0f);
        Require(std::abs(frOutX - 2.0f * (-0.375f - 0.25f)) < 1e-6f &&
                std::abs(frOutY - 2.0f * (0.25f - (-0.375f))) < 1e-6f,
                "full-res output-pixel MV scales render jitter delta by output/render");

        const auto n = DlssNr::Spatial::NormalizeGuides(regions, false, false, f1.rawOffsetX, f1.rawOffsetY);
        Require(n.mode == 104 && n.motionScale[0] == f1.rawOffsetX && n.motionScale[1] == f1.rawOffsetY,
                "NormalizeGuides forwards motion offset into mode 104 constants");

        // Serial==0 and all-zero owner must be rejected and never chain
        State sZero;
        const auto sz0 = Compute(sZero, true, true, false, true, 0.1f, 0.2f, false, -1280.0f, -800.0f, nextId(lowResId, 0));
        const auto sz1 = Compute(sZero, true, true, false, true, 0.2f, 0.3f, false, -1280.0f, -800.0f, nextId(lowResId, 0));
        const auto sz2 = Compute(sZero, true, true, false, true, 0.3f, 0.4f, false, -1280.0f, -800.0f, nextId(lowResId, 1));
        Require(!sz0.active && !sz1.active && !sz2.active, "serial 0 never activates or seeds cancellation");

        Identity zeroOwner = lowResId;
        zeroOwner.owner = { 0, 0, 0 };
        State sNoOwn;
        const auto no0 = Compute(sNoOwn, true, true, false, true, 0.1f, 0.2f, false, -1280.0f, -800.0f, nextId(zeroOwner, 10));
        const auto no1 = Compute(sNoOwn, true, true, false, true, 0.2f, 0.3f, false, -1280.0f, -800.0f, nextId(zeroOwner, 11));
        Require(!no0.active && !no1.active, "zero owner suppresses cancellation");

        const auto gap = Compute(s, true, true, false, true, 0.125f, -0.125f, false, -1280.0f, -800.0f, nextId(lowResId, 103));
        Require(!gap.active, "non-consecutive source frame suppresses cancellation");
        const auto resetFrame = Compute(s, true, true, false, true, 0.25f, -0.25f, true, -1280.0f, -800.0f, nextId(lowResId, 104));
        Require(!resetFrame.active, "reset frame suppresses cancellation");
        const auto nonJittered = Compute(s, true, false, false, true, -0.25f, 0.25f, false, -1280.0f, -800.0f, nextId(lowResId, 105));
        Require(!nonJittered.active, "MVJittered=false suppresses cancellation");
        const auto picFlow = Compute(s, true, true, true, true, 0.1f, 0.1f, false, -1280.0f, -800.0f, nextId(lowResId, 106));
        Require(!picFlow.active, "picture-aligned motion suppresses cancellation");

        Identity ownerGen2 = lowResId;
        ownerGen2.owner[2] = 99;
        const auto seedBeforeGen = Compute(s, true, true, false, true, 0.1f, 0.1f, false, -1280.0f, -800.0f, nextId(lowResId, 107));
        const auto genChange = Compute(s, true, true, false, true, 0.2f, 0.2f, false, -1280.0f, -800.0f, nextId(ownerGen2, 108));
        Require(!seedBeforeGen.active && !genChange.active, "owner[2] generation change suppresses cancellation");

        Identity preSrOwner = lowResId;
        preSrOwner.owner = { 0, 0xAAAA, 1 };
        const auto preSrChange = Compute(s, true, true, false, true, 0.3f, 0.3f, false, -1280.0f, -800.0f, nextId(preSrOwner, 109));
        Require(!preSrChange.active, "pre-SR owner change suppresses cancellation");

        // Pre-SR with MVLowRes=false: NGX output is 2560x1600 while NR target (=render) is 1280x800;
        // outputW/outputH must reflect actual NGX output (2560x1600) so ratio=2.0x, not 1.0x.
        const Identity preSrFullMv { 300, { 10, 20, 30 }, 1280, 800, 2560, 1600, 2560, 1600, false };
        State sPreFull;
        const auto pf0 = Compute(sPreFull, true, true, false, true, 0.25f, -0.375f, false, -2560.0f, -1600.0f, nextId(preSrFullMv, 300));
        const auto pf1 = Compute(sPreFull, true, true, false, true, -0.375f, 0.25f, false, -2560.0f, -1600.0f, nextId(preSrFullMv, 301));
        Require(!pf0.active && pf1.active, "pre-SR full-res MV consecutive frames activate cancellation");
        Require(std::abs(pf1.rawOffsetX * (-2560.0f) - 2.0f * (-0.375f - 0.25f)) < 1e-6f &&
                std::abs(pf1.rawOffsetY * (-1600.0f) - 2.0f * (0.25f - (-0.375f))) < 1e-6f,
                "pre-SR full-res MV uses actual NGX output dimensions for 2x scaling");

        // Skipped source attempt: monotonic attempt serial jumps (e.g. 10 -> 12) must suppress cancellation.
        const auto pfSkipped = Compute(sPreFull, true, true, false, true, 0.1f, -0.1f, false, -2560.0f, -1600.0f, nextId(preSrFullMv, 303));
        Require(!pfSkipped.active, "skipped source attempt serial gap suppresses cancellation");

        Identity resized = preSrOwner;
        resized.motionW = 1920; resized.motionH = 1080;
        const auto sizeChange = Compute(s, true, true, false, true, 0.2f, 0.2f, false, -1280.0f, -800.0f, nextId(resized, 110));
        Require(!sizeChange.active, "motion size change suppresses cancellation");
        const auto zeroScale = Compute(s, true, true, false, true, 0.3f, 0.3f, false, 0.0f, -1080.0f, nextId(resized, 111));
        Require(!zeroScale.active, "zero MV scale suppresses cancellation");
        const auto nanJitter = Compute(s, true, true, false, true, std::numeric_limits<float>::quiet_NaN(), 0.0f, false, -1920.0f, -1080.0f, nextId(resized, 112));
        Require(!nanJitter.active && !s.prevValid, "NaN jitter resets prior jitter state");
    }

    // NativeGuidePhase with cancelled MVJittered
    {
        DlssNr::NativeGuidePhase::Inputs phase;
        phase.nativeRoute = phase.baseIdentity = phase.currentDepth = phase.routeConvention = true;
        phase.metadataKnown = phase.flagsKnown = phase.jitterKnown = phase.motionJitterKnown = true;
        phase.motionJittered = true;
        phase.motionLowResolution = true;
        phase.depthRowsFlip = phase.motionRowsFlip = phase.vectorYNegated = true;
        phase.normalizedTexturesReady = true;
        phase.renderWidth = phase.depthWidth = phase.motionWidth = 1280;
        phase.renderHeight = phase.depthHeight = phase.motionHeight = 800;
        phase.scaleX = phase.decodedScaleX = -1280.0f;
        phase.scaleY = -800.0f;
        phase.decodedScaleY = 800.0f;
        phase.jitterX = 0.125f;
        phase.jitterY = 0.2777778f;

        phase.motionJitterCancelled = false;
        const auto uncancelled = DlssNr::NativeGuidePhase::Resolve(phase);
        Require(!uncancelled.verified && std::string_view(uncancelled.reason) == "jittered-motion-unsupported",
                "uncancelled MVJittered still rejects NativeGuidePhase");

        phase.motionJitterCancelled = true;
        phase.normalizedTexturesReady = false;
        const auto unrecorded = DlssNr::NativeGuidePhase::Resolve(phase);
        Require(!unrecorded.verified && std::string_view(unrecorded.reason) == "jittered-motion-unsupported",
                "cancelled MVJittered without NormalizeGuides recording still rejects");

        phase.normalizedTexturesReady = true;
        const auto verified = DlssNr::NativeGuidePhase::Resolve(phase);
        Require(verified.verified &&
                std::string_view(verified.reason) == "canonical-ngx-after-jitter-cancellation" &&
                std::abs(verified.depthX - 0.125f / 1280.0f) < 1e-7f &&
                std::abs(verified.depthY - 0.2777778f / 800.0f) < 1e-7f &&
                verified.motionX == verified.depthX && verified.motionY == verified.depthY,
                "cancelled MVJittered with normalizedTexturesReady yields canonical guide phase");
    }
    std::printf("NR depth orientation CPU PASS checks=%u; native rows/GPU/pixels remain UNKNOWN\n", checks);
}
