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
    {
        auto canopy=oldDepthLimit;canopy.ReconstructionSpatial=1;
        for(unsigned row=0;row<inputs[5].height;++row)for(unsigned col=0;col<inputs[5].width;++col)
            inputs[5].At(col,row).r=(row+col)%2 ? .12f : .40f;
        for(auto& old:inputs[3].pixels)old.a=.68f;
        const auto interleaved=gpu.Run(inputs,canopy,true).primary.Probe();
        checks.Expect(std::abs(interleaved.a)>1024 && interleaved.g==0 && interleaved.r==0,
            "interleaved foliage 70 percent apart offers a current-only spatial edit, never old light");
        auto low=canopy;low.ReconstructionSpatial=.5f;
        checks.Expect(std::abs(gpu.Run(inputs,low,true).primary.Probe().a)<=1024,"low spatial settings preserve the old footprint");
        inputs[4].At(kProbeX*2,kProbeY*2).r=4;
        checks.Expect(std::abs(gpu.Run(inputs,canopy,true).primary.Probe().a)<=1024,"independent motion disqualifies the foliage footprint");
        Motion(inputs,0,0);
        for(unsigned row=0;row<inputs[5].height;++row)for(unsigned col=0;col<inputs[5].width;++col)
            inputs[5].At(col,row).r=col<=kProbeX*2 ? .12f : .40f;
        checks.Expect(std::abs(gpu.Run(inputs,canopy,true).primary.Probe().a)<=1024,"a same-colour silhouette step is not interleaved foliage");
    }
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
    // Project a frontoparallel plane from Z=10 to Z=9.1 at fixed focal length.
    // The motion zero and the two sides of a workgroup boundary all belong to it.
    ReconstructionAdvance(inputs,seeded);
    Fill(inputs[1],{.2f,.4f,.1f,1});
    Fill(inputs[5],{.4f / .91f,0,0,0});
    for (unsigned y=0; y<inputs[4].height; ++y) for (unsigned x=0; x<inputs[4].width; ++x)
        inputs[4].At(x,y)={-.09f*(x+.5f-.5f*inputs[4].width),-.09f*(y+.5f-.5f*inputs[4].height),0,0};
    const auto forward=gpu.Run(inputs,constants,true);
    for (unsigned x : {7u,8u,constants.WorkWidth/2})
        checks.Expect(forward.primary.At(x,8).g>.25f,"forward camera preserves plane history across workgroups");
    for (auto& pixel:inputs[3].pixels) pixel.a=.52f;
    checks.Expect(gpu.Run(inputs,constants,true).primary.At(8,8).g==0,
        "forward camera still rejects a reprojected same-colour occluder");
    ReconstructionAdvance(inputs,seeded);
    const float focalLength = inputs[4].width * .5f;
    const float cosine = std::cos(.07f), sine = std::sin(.07f);
    for (unsigned row=0; row<inputs[4].height; ++row) for (unsigned col=0; col<inputs[4].width; ++col)
    {
        const float horizontal = (col+.5f-focalLength)/focalLength;
        const float vertical = row+.5f-inputs[4].height*.5f;
        const float denominator = cosine-horizontal*sine;
        inputs[5].At(col,row).r = .4f*denominator;
        inputs[4].At(col,row) = {focalLength*((horizontal*cosine+sine)/denominator-horizontal),
                                 vertical*(1.f/denominator-1.f),0,0};
    }
    const auto turning = gpu.Run(inputs,constants,true);
    const unsigned right = 3*constants.WorkWidth/4;
    checks.Expect(turning.primary.At(right,8).g>.25f,"yaw preserves on-screen flat wall history with perspective depth change");
    for (auto& pixel:inputs[3].pixels) pixel.a=.53f;
    checks.Expect(gpu.Run(inputs,constants,true).primary.At(right,8).g==0,"yaw rejects a same-colour revealed foreground");
    ReconstructionAdvance(inputs,seeded);
    const float cy=std::cos(.14f), sy=std::sin(.14f), cp=std::cos(.085f), sp=std::sin(.085f);
    for (unsigned y=0;y<inputs[4].height;++y) for (unsigned x=0;x<inputs[4].width;++x)
    {
        const float a=(x+.5f-.5f*inputs[4].width)/focalLength, b=(y+.5f-.5f*inputs[4].height)/focalLength;
        const float z=cy-sy*a, previousZ=sp*b+cp*z;
        inputs[4].At(x,y)={focalLength*((cy*a+sy)/previousZ-a),focalLength*((cp*b-sp*z)/previousZ-b),0,0};
        inputs[5].At(x,y).r=.4f*previousZ;
    }
    const auto cameraScale = [](float packed) { return packed < 0 ? -packed : packed > 2 ? packed-2 : 1.f; };
    const auto mixedTurn=gpu.Run(inputs,constants,true);
    const auto here=inputs[5].At(right*2+1,17).r;
    checks.Expect(std::abs(cameraScale(mixedTurn.stability.At(right,8).b)-.4f/here)<.008f &&
        mixedTurn.primary.At(right,8).g>.25f,"simultaneous yaw and pitch predict prior depth and retain visible wall history");
    for (auto& pixel:inputs[3].pixels) pixel.a=.55f;
    checks.Expect(gpu.Run(inputs,constants,true).primary.At(right,8).g==0,"mixed turn rejects independently occluding depth");
    ReconstructionAdvance(inputs,seeded);
    // Tilted ground under translation with a vertical component: its epipole is off centre.
    const float slope=.003f, travelY=6.f, travelZ=.25f;
    for (unsigned y=0;y<inputs[4].height;++y) for (unsigned x=0;x<inputs[4].width;++x)
    {
        const float rx=x+.5f-.5f*inputs[4].width, ry=y+.5f-.5f*inputs[4].height;
        const float d=.4f+slope*ry, scale=1.f/(1.f+travelZ*d);
        inputs[4].At(x,y)={rx*(scale-1), (ry+travelY*d)*scale-ry,0,0};
        inputs[5].At(x,y).r=d;
    }
    for (unsigned y=0;y<inputs[3].height;++y) for(unsigned x=0;x<inputs[3].width;++x)
        inputs[3].At(x,y).a=(.4f+slope*((y+.5f)*2-.5f*inputs[4].height))/(1.f+travelZ*.4f+slope*travelY);
    const auto forwardSlope=gpu.Run(inputs,constants,true);
    checks.Expect(std::abs(cameraScale(forwardSlope.stability.At(right,8).b)-1.f/(1.f+travelZ*inputs[5].At(right*2+1,17).r))<.008f &&
        forwardSlope.primary.At(right,8).g>.25f,"off-axis forward translation predicts depth on sloping ground");
    for (auto& pixel:inputs[3].pixels) pixel.a=.6f;
    checks.Expect(gpu.Run(inputs,constants,true).primary.At(right,8).g==0,"off-axis forward translation rejects old foreground");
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
    auto medium=constants; medium.MotionReject=32.f;
    checks.Expect(gpu.Run(inputs,medium,true).stability.At(probeX,probeY).a==5.f,
        "a 40 px local motion mismatch rejects when motion threshold is 32 px");
    checks.Expect(gpu.Run(inputs,constants,true).primary.At(probeX,probeY).r>.25f,
        "raising motion threshold to 64 px genuinely admits a 40 px local motion mismatch");
    old.g=-260;
    auto maxMotion=constants; maxMotion.MotionReject=256.f;
    checks.Expect(gpu.Run(inputs,maxMotion,true).stability.At(probeX,probeY).a==5.f,
        "a vector exceeding the 256 px ceiling still rejects with reason 5");
    old.g=0;
    inputs[3].At(probeX+8,probeY).a=.52f;
    checks.Expect(gpu.Run(inputs,constants,true).primary.At(probeX,probeY).g==0,
        "same-colour foreground rejects independently of common motion at maximum depth");
    inputs[4].At(probeX*2+1,probeY*2+1).r=std::nanf("");
    checks.Expect(gpu.Run(inputs,constants,true).stability.At(probeX,probeY).a==15.f,
        "nonfinite current guides get their own reject reason");
}
void TestMixedCameraFit(Fixture& gpu, Checks& checks)
{
    Fixture fitGpu({},false,true);
    auto cfg=ReconstructionConstants();cfg.Reconstruction=3;cfg.WorkWidth=64;cfg.WorkHeight=40;
    cfg.MotionWidth=cfg.DepthWidth=512;cfg.MotionHeight=cfg.DepthHeight=320;
    cfg.MvScaleX=512;cfg.MvScaleY=320;cfg.ScenePictureWidth=2560;cfg.ScenePictureHeight=1600;
    cfg.DepthInverted=1;cfg.DepthTolerance=.3f;cfg.MotionReject=256;
    auto inputs=FlatInputs();inputs[0]=Image({.2f,.4f,.1f,1},64,40);inputs[1]=Image({.32f,.64f,.16f,1},64,40);
    inputs[4]=Image({},512,320);inputs[5]=Image({.08f,0,0,0},512,320);
    ReconstructionAdvance(inputs,gpu.Run(inputs,cfg,true));cfg.FeedbackHistoryValid=1;Fill(inputs[1],{.2f,.4f,.1f,1});
    constexpr float focal=.75f;const float cosine=std::cos(.11f),sine=std::sin(.11f);
    const auto quantize=[](float value){using namespace DirectX::PackedVector;return XMConvertHalfToFloat(XMConvertFloatToHalf(value));};
    for(unsigned row=0;row<320;++row)for(unsigned col=0;col<512;++col)
    {
        const float horizontal=(col+.5f-256)/512,vertical=(row+.5f-160)/512;
        const float depth=.02f+.024f*((row/48+col/64)%5);inputs[5].At(col,row).r=depth;
        const float divisor=cosine-sine*horizontal/focal+depth*1.5f;
        inputs[4].At(col,row)={quantize((horizontal*cosine+focal*sine+depth*.17f)/divisor-horizontal),
            quantize(((vertical+depth*.11f)/divisor-vertical)*512/320),0,0};
    }
    auto fitCfg=cfg;fitCfg.WorkWidth=4;fitCfg.WorkHeight=1;
    inputs[6]=fitGpu.Run(inputs,fitCfg).primary;
    checks.Expect(inputs[6].At(3,0).r>0,"non-coplanar quantized rotation plus translation yields a physical camera fit");
    auto distant=inputs;
    for(auto& sample:distant[5].pixels) sample.r*=.04f;
    distant[6]=fitGpu.Run(distant,fitCfg).primary;
    checks.Expect(distant[6].At(3,0).r>0,"rescaling inverse-depth units preserves the same non-coplanar camera fit");
    auto distantCfg=cfg;distantCfg.SceneColourContract|=512u;
    const float ground=distant[5].At(300,172).r;
    const float previousGround=ground/(cosine-sine*((300.5f-256)/512)/focal+ground*1.5f/.04f);
    for(auto& old:distant[3].pixels) old.a=previousGround;
    checks.Expect(gpu.Run(distant,distantCfg,true).primary.At(37,21).g>.25f,"distant visible surface keeps history with its physical turn scale");
    for(auto& old:distant[3].pixels) old.a=previousGround*1.5f;
    checks.Expect(gpu.Run(distant,distantCfg,true).primary.At(37,21).g==0,"distant same-colour nearer occluder still vetoes reuse");
    constexpr unsigned probeX=37,probeY=21;
    float depth=inputs[5].At(probeX*8+4,probeY*8+4).r;
    float expected=depth/(cosine-sine*((probeX*8+4.5f-256)/512)/focal+depth*1.5f);
    for(auto& old:inputs[3].pixels) old.a=expected;
    cfg.SceneColourContract|=512u;
    auto retained=gpu.Run(inputs,cfg,true);
    checks.Expect(retained.primary.At(probeX,probeY).g>.25f,"compact pass retains the same reprojected surface under a mixed camera transform");
    for(auto& old:inputs[3].pixels) old.a=expected*1.5f;
    checks.Expect(gpu.Run(inputs,cfg,true).primary.At(probeX,probeY).g==0,"a fitted camera cannot admit a same-colour near occluder");
    for(auto& old:inputs[3].pixels) old.a=expected;
    for(unsigned row=probeY*8;row<(probeY+1)*8;++row)for(unsigned col=probeX*8;col<(probeX+1)*8;++col)inputs[4].At(col,row).r=-.20f;
    checks.Expect(gpu.Run(inputs,cfg,true).primary.At(probeX,probeY).g==0,"independent foreground flow cannot borrow the global camera depth");
    Fill(inputs[5],{.08f,0,0,0});
    checks.Expect(fitGpu.Run(inputs,fitCfg).primary.At(3,0).r==0,"a single depth plane cannot authenticate a mixed camera transform");
    for(float shear : {0.f,.02f}) for(float pitch : {-.011f,.011f})
    {
        const float turn=std::sin(pitch), upright=std::cos(pitch);
        for(unsigned row=0;row<320;++row)for(unsigned col=0;col<512;++col)
        {
            const float horizontal=(col+.5f-256)/512,vertical=(row+.5f-160)/512;
            const float layer=.02f+.024f*((row/48+col/64)%5);inputs[5].At(col,row).r=layer;
            const float divisor=upright+turn*vertical/focal+layer*1.1f;
            inputs[4].At(col,row)={quantize((horizontal+shear*vertical)/divisor-horizontal),
                quantize(((upright*vertical-focal*turn+layer*.12f)/divisor-vertical)*512/320),0,0};
        }
        inputs[6]=fitGpu.Run(inputs,fitCfg).primary;
        if(shear!=0){checks.Expect(inputs[6].At(3,0).r==0,"coherent non-rigid shear cannot impersonate slow pitch");continue;}
        checks.Expect(inputs[6].At(3,0).r>0,"forward travel and shallow pitch in either direction authenticate without a minimum turn angle");
        const float layer=inputs[5].At(probeX*8+4,probeY*8+4).r;
        const float previousDepth=layer/(upright+turn*((probeY*8+4.5f-160)/512)/focal+layer*1.1f);
        for(auto& old:inputs[3].pixels) old.a=previousDepth;
        checks.Expect(gpu.Run(inputs,cfg,true).primary.At(probeX,probeY).g>.25f,"shallow pitch preserves visible ground history");
        for(auto& old:inputs[3].pixels) old.a=previousDepth*1.5f;
        checks.Expect(gpu.Run(inputs,cfg,true).primary.At(probeX,probeY).g==0,"shallow pitch cannot reuse a same-colour near occluder");
    }
}
void TestQuantizedCameraTurn(Fixture& gpu, Checks& checks)
{
    auto c = ReconstructionConstants();
    c.Reconstruction=3; c.ReconstructionStrength=1; c.MotionReject=256; c.DepthTolerance=.30f;
    c.DepthWidth=c.MotionWidth=1536; c.DepthHeight=c.MotionHeight=960;
    c.ScenePictureWidth=2560; c.ScenePictureHeight=1600; c.WorkWidth=192; c.WorkHeight=120;
    c.MvScaleX=float(c.MotionWidth); c.MvScaleY=float(c.MotionHeight);
    auto inputs=FlatInputs();
    inputs[0]=Image({.2f,.4f,.1f,1},c.WorkWidth,c.WorkHeight);
    inputs[1]=Image({.32f,.64f,.16f,1},c.WorkWidth,c.WorkHeight);
    inputs[4]=Image({},c.MotionWidth,c.MotionHeight);
    inputs[5]=Image({.4f,0,0,0},c.MotionWidth,c.MotionHeight);
    ReconstructionAdvance(inputs,gpu.Run(inputs,c,true));
    c.FeedbackHistoryValid=1; Fill(inputs[1],{.2f,.4f,.1f,1});
    const float f=.5f*c.MotionWidth, cy=std::cos(.10f), sy=std::sin(.10f), cp=std::cos(.05f), sp=std::sin(.05f);
    const auto half=[](float value) { using namespace DirectX::PackedVector; return XMConvertHalfToFloat(XMConvertFloatToHalf(value)); };
    for(unsigned y=0;y<c.MotionHeight;++y) for(unsigned x=0;x<c.MotionWidth;++x)
    {
        const float a=(x+.5f-.5f*c.MotionWidth)/f, b=(y+.5f-.5f*c.MotionHeight)/f;
        const float z=cy-sy*a, previousZ=sp*b+cp*z;
        inputs[5].At(x,y).r=.4f*previousZ;
        inputs[4].At(x,y)={half(f*((cy*a+sy)/previousZ-a)/c.MotionWidth),half(f*((cp*b-sp*z)/previousZ-b)/c.MotionHeight),0,0};
    }
    const auto turn=gpu.Run(inputs,c,true);
    for (unsigned x : {52u,158u})
    {
        constexpr unsigned y=34;
        const float packed=turn.stability.At(x,y).b;
        const float scale=packed<0?-packed:packed>2?packed-2:1.f;
        const float expected=.4f/inputs[5].At(x*8+4,y*8+4).r;
        checks.Expect(std::abs(scale-expected)<.015f && turn.primary.At(x,y).g>.25f,
            "both sides of a mixed camera turn retain history with normalized FP16 1536x960 motion");
    }
    // Neo decodes a signed square from a 10-bit UNORM scene velocity
    // channel before storing RG16F. A half-float-only fixture misses the
    // plateaus and steps which survive that decode.
    const auto neoMotion = [&](float uv) {
        const float center = .498039f;
        const float packed = std::round(1023.f * (center - std::copysign(.5f * std::sqrt(std::abs(uv)), uv))) / 1023.f;
        const float d = packed - center;
        return half(-std::copysign(4.f*d*d, d));
    };
    for (auto& mv : inputs[4].pixels) { mv.r=neoMotion(mv.r); mv.g=neoMotion(mv.g); }
    const auto packedTurn = gpu.Run(inputs,c,true);
    for (unsigned x : {52u,158u})
        checks.Expect(packedTurn.primary.At(x,34).g>.25f,
            "visible wall survives mixed rotation with signed-square 10-bit scene vectors");
    for (auto& pixel : inputs[3].pixels) pixel.a=.55f;
    checks.Expect(gpu.Run(inputs,c,true).primary.At(158,34).g==0,
        "quantized rotation still rejects a same-colour foreground");
    const float slope=.00065f, travelY=24.f, travelZ=.24f;
    for (unsigned y=0;y<c.MotionHeight;++y) for (unsigned x=0;x<c.MotionWidth;++x)
    {
        const float rx=x+.5f-.5f*c.MotionWidth, ry=y+.5f-.5f*c.MotionHeight;
        const float depth=.4f+slope*ry, s=1.f/(1.f+travelZ*depth);
        inputs[4].At(x,y)={neoMotion(rx*(s-1)/c.MotionWidth),neoMotion(((ry+travelY*depth)*s-ry)/c.MotionHeight),0,0};
        inputs[5].At(x,y).r=depth;
    }
    for (unsigned y=0;y<c.WorkHeight;++y) for(unsigned x=0;x<c.WorkWidth;++x)
        inputs[3].At(x,y).a=(.4f+slope*((y+.5f)*8-.5f*c.MotionHeight))/(1.f+travelZ*.4f+slope*travelY);
    const auto ground=gpu.Run(inputs,c,true);
    for(unsigned x : {40u,146u}) checks.Expect(ground.primary.At(x,92).g>.25f,
        "near ground survives forward camera movement with signed-square 10-bit scene vectors");
    for (auto& pixel : inputs[3].pixels) pixel.a=.72f;
    checks.Expect(gpu.Run(inputs,c,true).primary.At(40,92).g==0,
        "quantized ground motion keeps a same-colour occluder rejected");
    // Sloping near ground and distant scenery in the producer's inverted raster.
    // Both the depth range and the off-centre epipole match the walking capture.
    const float groundSlope=-.000126f, centreZ=.0225f, forward=.82f, vertical=85.f;
    for(unsigned row=0;row<c.MotionHeight;++row) for(unsigned col=0;col<c.MotionWidth;++col)
    {
        const float rx=col+.5f-.5f*c.MotionWidth, ry=row+.5f-.5f*c.MotionHeight;
        const float d=row<c.MotionHeight/2 ? centreZ+groundSlope*ry : .004f;
        const float scale=1.f/(1.f+forward*d);
        inputs[5].At(col,row).r=d;
        inputs[4].At(col,row)={neoMotion(rx*(scale-1.f)/c.MotionWidth),
            neoMotion(((ry+vertical*d)*scale-ry)/c.MotionHeight),0,0};
    }
    for(unsigned row=0;row<c.WorkHeight;++row) for(unsigned col=0;col<c.WorkWidth;++col)
    {
        const float ry=(row+.5f)*8-.5f*c.MotionHeight;
        inputs[3].At(col,row).a=row<c.WorkHeight/2 ?
            (centreZ+groundSlope*ry)/(1.f+forward*centreZ+groundSlope*vertical) : .004f/(1.f+forward*.004f);
    }
    const auto walking=gpu.Run(inputs,c,true);
    unsigned accepted=0, samples=0;
    for(unsigned row=8;row<42;row+=3) for(unsigned col=25;col<165;col+=7){
        ++samples;
        if(walking.primary.At(col,row).g>.25f) ++accepted;
    }
    checks.Expect(accepted>=samples*.95f,"walking ground beside distant scenery preserves visible history");
    for(unsigned row=0;row<c.MotionHeight;++row) for(unsigned col=0;col<c.MotionWidth;++col)
    {
        const float rx=col+.5f-.5f*c.MotionWidth, ry=row+.5f-.5f*c.MotionHeight;
        const float depth=inputs[5].At(col,row).r, scale=1.f/(1.f+forward*depth);
        inputs[4].At(col,row)={half(rx*(scale-1.f)/c.MotionWidth),
            half(((ry+vertical*depth)*scale-ry)/c.MotionHeight),0,0};
    }
    const auto nativeWalking=gpu.Run(inputs,c,true);
    unsigned nativeAccepted=0;
    for(unsigned row=8;row<42;row+=3) for(unsigned col=25;col<165;col+=7)
        if(nativeWalking.primary.At(col,row).g>.25f) ++nativeAccepted;
    checks.Expect(nativeAccepted>=samples*.95f,"forward camera transport is independent of the native motion encoding lattice");
    for(unsigned row=0;row<c.MotionHeight/2;++row) for(unsigned col=764;col<=780;++col)
    {
        inputs[4].At(col,row)={.03f,-.02f,0,0}; inputs[5].At(col,row).r=.46f;
    }
    const auto silhouette=gpu.Run(inputs,c,true);
    checks.Expect(silhouette.primary.At(84,20).g>.25f && silhouette.primary.At(108,20).g>.25f,
        "a foreground strip does not duplicate its rejection one probe stride on either side");
    checks.Expect(silhouette.primary.At(96,20).g==0,"foreground strip still rejects background history");
    for(auto& old:inputs[3].pixels) old.a=.12f;
    const auto occluded=gpu.Run(inputs,c,true);
    checks.Expect(occluded.primary.At(100,20).g==0,"walking ground cannot inherit same-colour foreground history");
    {
        auto captured=c;captured.WorkWidth=16;captured.WorkHeight=96;captured.DepthInverted=1;
        captured.MvScaleX=1536;captured.MvScaleY=960;captured.MotionReject=89.52f;
        auto guides=FlatInputs();guides[0]=Image({.2f,.4f,.1f,1},16,96);guides[1]=Image({.32f,.64f,.16f,1},16,96);
        guides[4]=Image({11.640625f/2560,30.371096f/1600,0,0},1536,960);guides[5]=Image({.03759160f,0,0,0},1536,960);
        const auto probe=[&](unsigned col,unsigned row,float depth,float horizontal,float vertical){
            guides[4].At(col,row)={horizontal/2560,vertical/1600,0,0};guides[5].At(col,row).r=depth;
        };
        probe(528,325,.03759167f,19.365234f,30.371096f);probe(720,325,.03759154f,3.718262f,30.371096f);
        probe(528,385,.03174773f,16.035156f,21.643068f);probe(624,385,.03174767f,9.702148f,21.643068f);
        probe(720,385,.04287837f,1.527100f,-4.968262f);
        captured.FeedbackHistoryValid=0;ReconstructionAdvance(guides,gpu.Run(guides,captured,true));
        captured.FeedbackHistoryValid=1;Fill(guides[1],{.2f,.4f,.1f,1});
        for(auto& old:guides[3].pixels)old.a=.03575f;
        const auto replay=gpu.Run(guides,captured,true);
        checks.Expect(replay.primary.At(6,32).g>.25f && replay.stability.At(6,32).b<-.93f && replay.stability.At(6,32).b>-.98f,
            "45148 frame 5811: crossed diagonal probe must not stamp the character on visible ground at 1040,541");
    }
    c.ReconstructionSpatial=0;
    for (bool horizontal : {false,true})
    {
        const int probe = horizontal ? 100 : 20;
        const float shift = 1.55f;
        const auto depthAt = [](float offset) { return std::clamp(.2f + .04f * offset,.02f,.8f); };
        Fill(inputs[4],{horizontal ? shift/c.WorkWidth : 0.f,horizontal ? 0.f : shift/c.WorkHeight,0,0});
        for(unsigned row=0;row<c.MotionHeight;++row) for(unsigned col=0;col<c.MotionWidth;++col)
            inputs[5].At(col,row).r=depthAt((float(horizontal?col:row)-4.f)/8.f-probe);
        for(unsigned row=0;row<c.WorkHeight;++row) for(unsigned col=0;col<c.WorkWidth;++col)
            inputs[3].At(col,row).a=depthAt(float(horizontal?col:row)-probe-shift);
        checks.Expect(gpu.Run(inputs,c,true).primary.At(100,20).g>.25f,"subpixel motion on a continuous sloped surface retains history");
        for(unsigned row=0;row<c.WorkHeight;++row) for(unsigned col=0;col<c.WorkWidth;++col)
            inputs[3].At(col,row).a=depthAt((int(horizontal?col:row)<=probe+1?1.f:2.f)-shift);
        checks.Expect(gpu.Run(inputs,c,true).primary.At(100,20).g==0,"a same-colour depth step is not an interpolable surface");
    }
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
