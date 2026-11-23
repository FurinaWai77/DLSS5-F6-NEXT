// SPDX-License-Identifier: GPL-3.0-or-later
// Included in the existing production HLSL fixture, with real GPU dispatches.
Constants ReconstructionConstants()
{
    auto c = FeedbackConstants();
    c.Reconstruction = 1;
    c.ReconstructionStrength = .85f;
    c.ReconstructionSpatial = .45f;
    c.ReconstructionResponse = .75f;
    c.FeedbackStabilitySeconds = .1f;
    c.FeedbackDeltaSeconds = 1.0f / 60;
    c.FeedbackHistoryValid = 0;
    c.ClipGamma = .08f;
    c.MotionReject = 2;
    return c;
}
void TestInvalidSceneSample(Fixture& gpu, Checks& checks)
{
    auto c=ReconstructionConstants();c.Reconstruction=2;c.FeedbackHistoryValid=1;
    auto inputs=FlatInputs();
    for(auto& pixel:inputs[0].pixels)pixel.a=-1;
    for(auto& pixel:inputs[1].pixels)pixel.a=-1;
    const auto result=gpu.Run(inputs,c);
    checks.PixelEquals(result.primary.Probe(),{inputs[1].Probe().r,inputs[1].Probe().g,
        inputs[1].Probe().b,-1},"unsupported scene sample passes the current answer without carrying history");
    checks.PixelEquals(result.secondary.Probe(),{0,0,0,-1},
        "unsupported scene sample cannot seed a residual");
    checks.PixelEquals(result.birthContext.Probe(),{inputs[0].Probe().r,inputs[0].Probe().g,
        inputs[0].Probe().b,-1},"unsupported scene sample cannot authenticate source appearance");
}
void ReconstructionAdvance(Inputs& input, const DispatchResult& output)
{
    input[2] = output.secondary;
    input[3] = output.birthContext;
    input[6] = output.stability;
    input[7] = output.adjacentRaw;
}
void TestCompactSceneLight(Fixture& gpu, Checks& checks)
{
    auto constants = ReconstructionConstants();
    constants.Reconstruction = 3;
    constants.ReconstructionStrength = 1;
    constants.ScenePictureWidth = constants.DepthWidth = constants.MotionWidth = kWidth * 2;
    constants.ScenePictureHeight = constants.DepthHeight = constants.MotionHeight = kHeight * 2;
    constants.DepthTolerance = .20f;
    auto inputs = FlatInputs();
    for (unsigned slot : {0u,1u,4u,5u}) inputs[slot] = Image({}, constants.DepthWidth, constants.DepthHeight);
    Fill(inputs[0], {.2f,.4f,.1f,1}); Fill(inputs[5], {.4f,0,0,0});
    for (float target : {-.4f,.4f})
    {
        double squared[3]{}, bias[3]{};
        for (unsigned frame = 0; frame < 72; ++frame)
        {
            const unsigned stage = frame / 24;
            Motion(inputs, stage == 1 ? 1.f : 0.f, 0);
            const float edit = target + (frame % 2 ? .18f : -.18f);
            const float gain = std::exp2(edit);
            Fill(inputs[1], {.2f*gain,.4f*gain,.1f*gain,.65f});
            constants.FeedbackHistoryValid = frame != 0;
            const auto result = gpu.Run(inputs, constants, true);
            if (!frame) checks.Expect(result.primary.Probe().r==0 && result.primary.Probe().g==0, "seed cannot change the current light");
            if (frame % 24 >= 8)
            {
                const double error = edit + result.primary.Probe().r - target;
                squared[stage] += error * error; bias[stage] += error;
            }
            ReconstructionAdvance(inputs,result);
        }
        for (unsigned stage = 0; stage < 3; ++stage)
        {
            const double rms = std::sqrt(squared[stage]/16);
            std::cout << "compact light target=" << target << " stage=" << stage << " rmsStops=" << rms << " biasStops=" << bias[stage]/16 << std::endl;
            checks.Expect(rms < .06 && std::abs(bias[stage]/16) < .025, "stop-turn-stop suppresses model-only flicker without losing signed Look");
        }
    }
    Fill(inputs[0], {.65f,.85f,.55f,1});
    const auto day = gpu.Run(inputs, constants, true);
    checks.Expect(day.primary.Probe().r == 0 && day.primary.Probe().g == 0, "a real source illumination step is visible immediately");
    Fill(inputs[0], {.2f,.4f,.1f,1});
    const auto leaves = [&](bool reverse) {
        for (unsigned row=0; row<inputs[5].height; ++row) for (unsigned col=0; col<inputs[5].width; ++col)
            inputs[5].At(col,row).r = (bool(col & 1u) != reverse) ? .35f : .40f;
    };
    constants.FeedbackHistoryValid = 0; leaves(false);
    Fill(inputs[1], {.32f,.64f,.16f,1});
    ReconstructionAdvance(inputs, gpu.Run(inputs, constants, true));
    constants.FeedbackHistoryValid = 1; leaves(true);
    Fill(inputs[1], {.2f,.4f,.1f,1});
    const auto grass = gpu.Run(inputs, constants, true);
    checks.Expect(grass.primary.Probe().r > .25f && grass.secondary.Probe().a < 0, "coherent grass layers borrow only signed brightness across a 12.5 percent depth change");
    constants.DepthTolerance = .025f;
    checks.Expect(gpu.Run(inputs,constants).primary.Probe().r == 0, "the user depth threshold still limits grass borrowing");
    const auto separatedLeaves = [&](bool reverse) {
        for (unsigned row=0; row<inputs[5].height; ++row) for (unsigned col=0; col<inputs[5].width; ++col)
            inputs[5].At(col,row).r = (bool(col & 1u) != reverse) ? .35f : .55f;
    };
    constants.DepthTolerance = .40f;
    constants.FeedbackHistoryValid = 0; separatedLeaves(false);
    Fill(inputs[1], {.32f,.64f,.16f,1});
    ReconstructionAdvance(inputs, gpu.Run(inputs, constants, true));
    constants.FeedbackHistoryValid = 1; separatedLeaves(true);
    Fill(inputs[1], {.2f,.4f,.1f,1});
    checks.Expect(gpu.Run(inputs,constants,true).primary.Probe().r > .25f,
        "the expanded depth range accepts sampled grass layers 36 percent apart");
    auto oldDepthLimit=constants; oldDepthLimit.DepthTolerance=.20f;
    checks.Expect(gpu.Run(inputs,oldDepthLimit,true).primary.Probe().r==0,
        "the same grass surfaces remain rejected at the old depth limit");
    constants.FeedbackHistoryValid = 0; Fill(inputs[5], {.40f,0,0,0});
    Fill(inputs[1], {.32f,.64f,.16f,1});
    ReconstructionAdvance(inputs, gpu.Run(inputs,constants,true));
    constants.FeedbackHistoryValid = 1; Fill(inputs[5], {.35f,0,0,0});
    Fill(inputs[1], {.2f,.4f,.1f,1});
    const auto ground = gpu.Run(inputs,constants,true);
    checks.Expect(ground.primary.Probe().r == 0 && ground.primary.Probe().g == 0,
        "same-colour ground uncovered by a coherent character receives exactly zero old light even at maximum depth tolerance");
    constants.Mode = DlssNrDetailReuse_FeedbackInspect; constants.DebugView = 1;
    checks.PixelEquals(gpu.Run(inputs,constants).primary.Probe(),{1,.35f,0,1},"inspector reports the actual compact disocclusion rejection");
}
void TestCompactCameraChanges(Fixture& gpu, Checks& checks)
{
    auto constants = ReconstructionConstants();
    constants.Reconstruction = 3;
    constants.ReconstructionStrength = 1;
    constants.DepthTolerance = .40f;
    constants.WorkWidth = kWidth * 2;
    constants.WorkHeight = kHeight * 2;
    constants.ScenePictureWidth = constants.DepthWidth = constants.MotionWidth = constants.WorkWidth * 2;
    constants.ScenePictureHeight = constants.DepthHeight = constants.MotionHeight = constants.WorkHeight * 2;
    auto inputs = FlatInputs();
    for (unsigned slot : {0u,1u,4u,5u}) inputs[slot] = Image({},constants.ScenePictureWidth,constants.ScenePictureHeight);
    Fill(inputs[0], {.2f,.4f,.1f,1});
    Fill(inputs[1], {.32f,.64f,.16f,1});
    Fill(inputs[5], {.4f,0,0,0});
    const auto seeded=gpu.Run(inputs,constants,true);
    ReconstructionAdvance(inputs,seeded);
    constants.MotionReject=64;
    constants.FeedbackHistoryValid=1;
    for (const auto& movement : {Pixel{16,0,0,0}, Pixel{0,-6,0,0}})
    {
        ReconstructionAdvance(inputs,seeded);
        for (unsigned step=0; step<3; ++step)
        {
            Motion(inputs,step<2 ? movement.r : 0.f,step<2 ? movement.g : 0.f);
            Fill(inputs[5],{step<2 ? .4075f : .4f,0,0,0});
            Fill(inputs[1],step == 0 ? Pixel{.2f,.4f,.1f,1} : Pixel{.24f,.48f,.12f,1});
            const auto result=gpu.Run(inputs,constants,true);
            const auto evidence=result.stability.At(10,8);
            const auto correction=result.primary.At(10,8);
            checks.Expect(correction.g>.25f && evidence.a!=5.f,
                "interior history survives start, steady motion and stop with a small perspective-depth change");
            if (step!=1) checks.Expect(evidence.b==1 && Near(evidence.r,step==0?movement.r:-movement.r) &&
                Near(evidence.g,step==0?movement.g:-movement.g),"local acceleration matches the shared camera change");
            ReconstructionAdvance(inputs,result);
        }
    }
    ReconstructionAdvance(inputs,seeded);
    Fill(inputs[5],{.4f,0,0,0});
    Fill(inputs[1],{.2f,.4f,.1f,1});
    Motion(inputs,16,0);
    constexpr unsigned probeX=10, probeY=8;
    auto& old=inputs[2].At(probeX+8,probeY);
    old.g=.75f;
    auto tight=constants; tight.MotionReject=.25f;
    checks.Expect(gpu.Run(inputs,tight,true).stability.At(probeX,probeY).a==5.f,
        "a tight threshold rejects a measurable local motion error after compensation");
    checks.Expect(gpu.Run(inputs,constants,true).primary.At(probeX,probeY).r>.25f,
        "a larger threshold accepts that local error when the camera change is supported");
    old.g=-24;
    checks.Expect(gpu.Run(inputs,constants,true).stability.At(probeX,probeY).a==5.f,
        "a sprinting foreground vector cannot pass as the camera even at 64 pixels");
    old.g=0;
    inputs[3].At(probeX+8,probeY).a=.52f;
    checks.Expect(gpu.Run(inputs,constants,true).primary.At(probeX,probeY).g==0,
        "same-colour foreground rejects independently of common motion at maximum depth");
    inputs[4].At(probeX*2+1,probeY*2+1).r=std::nanf("");
    checks.Expect(gpu.Run(inputs,constants,true).stability.At(probeX,probeY).a==15.f,
        "nonfinite current guides get their own reject reason");
}
float ReconstructionNoise(unsigned frame, unsigned x, unsigned y)
{
    uint32_t n = (frame + 1) * 747796405u + (x + 13 * y + 1) * 2891336453u;
    n = ((n >> ((n >> 28) + 4)) ^ n) * 277803737u;
    n = (n >> 22) ^ n;
    return (float(n & 65535) / 32767.5f - 1.0f) * .1f;
}
void TestReconstructionPan(Fixture& gpu, Checks& checks, unsigned mode=1)
{
    // Compare continuously translated analytic detail against the current truth,
    // not a bilinear copy of an already blurred output.
    for (const bool videoSettings : {false, true})
    for (const float rawAmplitude : {.04f, .005f, 0.0f})
    for (const float speed : {.25f, .5f, .75f, -.35f})
    {
        auto c = ReconstructionConstants(); c.Reconstruction=mode;
        if (videoSettings)
        {
            c.ReconstructionStrength = c.ReconstructionSpatial = 1;
            c.FeedbackStabilitySeconds = .25f;
            c.FeedbackDeltaSeconds = .05f; // approximately the video's 20 Hz source rate
            c.ReconstructionResponse = 0;
        }
        auto input = FlatInputs();
        // For sin(x + frame*speed), the corresponding previous-frame
        // coordinate is x + speed: motion is current-to-previous.
        const float vertical = speed < 0 ? .18f : 0;
        Motion(input, speed, vertical);
        double error = 0, signal = 0, minGain = 10, maxGain = -10, sumGain = 0;
        unsigned frames = 0;
        for (unsigned frame = 0; frame < 96; ++frame)
        {
            const float phase = frame * speed;
            for (unsigned y = 0; y < kHeight; ++y) for (unsigned x = 0; x < kWidth; ++x)
            {
                const float wave = std::sin(1.57079632679f * (x + phase) +
                    (vertical != 0 ? 1.0471975512f * (y + frame*vertical) : 0));
                const float raw = .4f + rawAmplitude * wave;
                input[0].At(x,y) = {raw,.5f,.6f,1};
                input[1].At(x,y) = {raw + .12f * wave,.5f,.6f,.73f};
            }
            c.FeedbackHistoryValid = frame != 0;
            const auto result = gpu.Run(input,c,true);
            if (frame >= 32)
            {
                double projection = 0, energy = 0;
                for (unsigned x = 4; x < 12; ++x)
                {
                    const float target = input[1].At(x,kProbeY).r-input[0].At(x,kProbeY).r;
                    const float actual = result.primary.At(x,kProbeY).r-input[0].At(x,kProbeY).r;
                    error += (actual-target)*(actual-target); signal += target*target;
                    projection += actual*target; energy += target*target;
                }
                const double gain = projection/energy;
                minGain = std::min(minGain,gain); maxGain = std::max(maxGain,gain); sumGain += gain; ++frames;
            }
            ReconstructionAdvance(input,result);
        }
        std::cout << "NR reconstruction pan video=" << videoSettings << " raw=" << rawAmplitude
                  << " speed=" << speed << " gain=" << sumGain/frames
                  << " gainSwing=" << maxGain-minGain << " relativeMSE=" << error/signal << std::endl;
        checks.Expect(sumGain/frames>.85, "moving coherent NR texture retains 85 percent contrast");
        checks.Expect(maxGain-minGain<.04, "subpixel camera pan has less than four percent contrast pumping");
        checks.Expect(error/signal<.04, "moving coherent NR texture stays within four percent relative MSE");
    }
}
void TestReconstructionStructuredNoise(Fixture& gpu, Checks& checks, unsigned mode=1)
{
    // Contrast preservation and temporal stability must hold on the same
    // surface. A clean translating sine alone cannot exercise this failure.
    for (const bool independentNoise : {false,true})
    for (const float speed : {0.0f, .5f})
    for (const float response : {0.0f, .75f, .95f})
    {
        auto c = ReconstructionConstants(); c.Reconstruction=mode;
        c.ReconstructionStrength = 1;
        c.ReconstructionSpatial = .78f;
        c.ReconstructionResponse = response;
        c.FeedbackStabilitySeconds = .25f;
        c.FeedbackDeltaSeconds = 1.0f / 17;
        auto input = FlatInputs();
        Motion(input, speed, 0);
        double inputError = 0, outputError = 0, colourInputError = 0, colourOutputError = 0;
        for (unsigned frame = 0; frame != 96; ++frame)
        {
            const float flicker = frame % 2 ? .04f : -.04f;
            for (unsigned y = 0; y != kHeight; ++y)
            for (unsigned x = 0; x != kWidth; ++x)
            {
                const float wave = std::sin(1.57079632679f * (x + frame * speed));
                const float raw = .4f + .06f * wave;
                const float noise = independentNoise ? ReconstructionNoise(frame,x,y) * .4f : flicker;
                input[0].At(x,y) = {raw,.5f,.6f,1};
                input[1].At(x,y) = {raw + .12f * wave + noise,
                                    .5f - .5f * noise,.6f + .25f * noise,.73f};
            }
            c.FeedbackHistoryValid = frame != 0;
            const auto result = gpu.Run(input,c,true);
            if (frame >= 32)
            {
                for (unsigned y = 2; y != 6; ++y)
                for (unsigned x = 4; x != 12; ++x)
                {
                    const float wave = std::sin(1.57079632679f * (x + frame * speed));
                    const float target = input[0].At(x,y).r + .12f * wave;
                    const float before = input[1].At(x,y).r - target;
                    const float after = result.primary.At(x,y).r - target;
                    inputError += before * before;
                    outputError += after * after;
                    const auto rgb = result.primary.At(x,y);
                    const auto fresh = input[1].At(x,y);
                    colourInputError += before * before + (fresh.g-.5f)*(fresh.g-.5f) + (fresh.b-.6f)*(fresh.b-.6f);
                    colourOutputError += after * after + (rgb.g-.5f)*(rgb.g-.5f) + (rgb.b-.6f)*(rgb.b-.6f);
                }
            }
            ReconstructionAdvance(input,result);
        }
        const auto summary = "NR reconstruction structured noise independent=" + std::to_string(independentNoise) +
            " speed=" + std::to_string(speed) +
            " response=" + std::to_string(response) +
            " errorRatio=" + std::to_string(outputError / inputError) + "\n";
        std::cout.write(summary.data(),std::streamsize(summary.size()));
        checks.Expect(inputError * .35 > outputError,
            "structured surface reconstruction reduces temporal NR error by at least 65 percent");
        checks.Expect(colourInputError * .35 > colourOutputError,
            "source structure cannot suppress independent colour-channel denoising");
    }
}

void TestReconstruction(Fixture& gpu, Checks& checks)
{
    auto c = ReconstructionConstants();
    auto input = FlatInputs();
    input[6] = Image({0,0,0,0});
    double inputError = 0, outputError = 0, bias = 0;
    unsigned samples = 0;
    for (unsigned frame = 0; frame < 72; ++frame)
    {
        for (unsigned y = 0; y < kHeight; ++y)
            for (unsigned x = 0; x < kWidth; ++x)
            {
                const float n = ReconstructionNoise(frame,x,y);
                const auto raw = input[0].At(x,y);
                input[1].At(x,y) = {raw.r+.04f+n,raw.g-.02f+n,raw.b+.03f-n,.73f};
            }
        c.FeedbackHistoryValid = frame != 0;
        const auto result = gpu.Run(input,c,true);
        if (frame >= 12)
            for (unsigned y = 1; y + 1 < kHeight; ++y)
                for (unsigned x = 1; x + 1 < kWidth; ++x)
                {
                    const float before = input[1].At(x,y).r-input[0].At(x,y).r-.04f;
                    const float after = result.primary.At(x,y).r-input[0].At(x,y).r-.04f;
                    inputError += before*before; outputError += after*after; bias += after; ++samples;
                    checks.Expect(std::abs(result.primary.At(x,y).a-.73f)<.0005f,"reconstruction preserves fresh alpha");
                }
        ReconstructionAdvance(input,result);
    }
    std::cout << "NR reconstruction independent noise: error ratio=" << outputError/inputError
              << " bias=" << bias/samples << std::endl;
    checks.Expect(outputError < inputError*.35,"reconstruction reduces independent NR noise error by at least 65 percent");
    checks.Expect(std::abs(bias/samples)<.008,"reconstruction preserves signed edit mean");

    // Stable new detail with no corresponding source-colour edge must recover,
    // rather than being permanently erased by the spatial stage.
    input=FlatInputs(); input[6]=Image({0,0,0,0});
    for (unsigned frame=0;frame<40;++frame)
    {
        input[1]=input[0];
        for(unsigned y=0;y<kHeight;++y)
            input[1].At(kProbeX,y).r += .12f;
        c.FeedbackHistoryValid=frame!=0;
        const auto result=gpu.Run(input,c,true);
        if(frame==39)
        {
            const float contrast=result.primary.Probe().r-result.primary.At(kProbeX-1,kProbeY).r;
            std::cout<<"NR reconstruction stable one-pixel detail contrast="<<contrast<<std::endl;
            checks.Expect(contrast>.105f,"stable NR-only one-pixel detail retains at least 87.5 percent contrast");
        }
        ReconstructionAdvance(input,result);
    }

    // A coherent model edit changes while the underlying scene remains static.
    // This must recover within two source frames, independent of the time window.
    input=FlatInputs();input[6]=Image({0,0,0,0});
    for(unsigned frame=0;frame<34;++frame)
    {
        const float target=frame<30?.08f:-.08f;
        for(unsigned y=0;y<kHeight;++y)for(unsigned x=0;x<kWidth;++x)
        {const auto raw=input[0].At(x,y);input[1].At(x,y)={raw.r+target,raw.g+target,raw.b+target,.73f};}
        c.FeedbackHistoryValid=frame!=0;
        const auto result=gpu.Run(input,c,true);
        if(frame==31)
        {
            const float error=std::abs(result.primary.Probe().r-.32f);
            std::cout<<"NR reconstruction coherent step, second source error="<<error<<std::endl;
            checks.Expect(error<.02f,"coherent NR change settles within two source frames");
        }
        ReconstructionAdvance(input,result);
    }

    // Spatial and temporal leakage on same-colour/different-depth surfaces.
    c=ReconstructionConstants();
    input=FlatInputs();input[6]=Image({0,0,0,0});input[1]=input[0];
    for(unsigned y=0;y<kHeight;++y)for(unsigned x=0;x<kWidth;++x)
        if(x<kProbeX){input[1].At(x,y).r+=.2f;input[5].At(x,y).r=.8f;}
    const auto edge=gpu.Run(input,c,true);
    checks.Expect(std::abs(edge.primary.Probe().r-input[0].Probe().r)<.0005,
        "spatial reconstruction never crosses same-colour depth edge");
    ReconstructionAdvance(input,edge);c.FeedbackHistoryValid=1;
    input[4]=Image({-.5f,0,0,0});
    checks.Expect(std::abs(gpu.Run(input,c,true).primary.Probe().r-input[0].Probe().r)<.0005,
        "fractional temporal footprint cannot carry another surface's edit");
    c.Mode = DlssNrDetailReuse_FeedbackInspect; c.DebugView = 1;
    const auto rejected = gpu.Run(input,c,true).primary.Probe();
    checks.Expect(std::abs(rejected.r-1.0f)<.0005f && std::abs(rejected.g-.35f)<.0005f &&
                  std::abs(rejected.b)<.0005f,
        "reconstruction inspector preserves the rejected depth reason");
    input[4]=Image({-float(kWidth),0,0,0});
    checks.PixelEquals(gpu.Run(input,c).primary.Probe(),{1,.05f,.05f,1},
        "reconstruction inspector identifies out-of-frame reprojection");
    c.FeedbackDeltaSeconds=c.FeedbackStabilitySeconds;
    checks.PixelEquals(gpu.Run(input,c).primary.Probe(),{1,.9f,0,1},
        "reconstruction inspector identifies expired history before reprojection");
    // Turning reconstruction strength to zero gives the actual fresh answer.
    c.Mode = DlssNrDetailReuse_FeedbackResolve; c.DebugView = 0;
    input=FlatInputs();input[6]=Image({1,1,1,.05f});c.ReconstructionStrength=0;
    checks.ImageEquals(gpu.Run(input,c).primary,input[1],"zero reconstruction strength is exact fresh NR");
    c=ReconstructionConstants();input[1]=input[0];
    input[2]=input[3]=input[6]=input[7]=Image({},0,0);
    checks.ImageEquals(gpu.Run(input,c).primary,input[1],"first reconstruction frame never reads unbound history");
    input=FlatInputs();input[1]=input[0];input[6]=Image({0,0,0,0});
    checks.ImageEquals(gpu.Run(input,c).primary,input[0],"zero NR edit preserves source RGB and alpha");
    input[4]=Image({},0,0);
    checks.ImageEquals(gpu.Run(input,c).primary,input[1],"missing reconstruction motion keeps fresh NR");
    input=FlatInputs();input[5]=Image({},0,0);
    checks.ImageEquals(gpu.Run(input,c).primary,input[1],"missing reconstruction depth keeps fresh NR");
    TestReconstructionPan(gpu,checks);
    TestReconstructionStructuredNoise(gpu,checks);
}
