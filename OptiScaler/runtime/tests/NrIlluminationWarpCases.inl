
// SPDX-License-Identifier: GPL-3.0-or-later
// A high-contrast source texture changes bilinear amplitude during a correct
// half-pixel pan. That is not a change of the broad NR lighting in another
// channel. Low-band admission must not depend on high-band source confidence.
void TestIlluminationAdmission(Fixture& gpu, Checks& checks)
{
    constexpr unsigned w=65,h=33,xp=32,yp=16;
    auto c=ReconstructionConstants();c.Reconstruction=2;c.ReconstructionStrength=1;
    c.ReconstructionSpatial=1;c.ReconstructionResponse=.83f;c.FeedbackStabilitySeconds=.25f;
    c.WorkWidth=c.MotionWidth=c.DepthWidth=w;c.WorkHeight=c.MotionHeight=c.DepthHeight=h;
    c.FeedbackHistoryValid=1;
    Inputs input;for(auto& im:input)im=Image({},w,h);
    Fill(input[4],{.5f,0,0,0});Fill(input[5],{.4f,0,0,0});
    Fill(input[2],{0,.08f,0,.001f});Fill(input[6],{0,.08f,0,64});
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
    {
        const float raw=.4f+.12f*std::sin(1.570796327f*x);
        const float prev=.4f+.12f*std::sin(1.570796327f*(x-.5f));
        input[0].At(x,y)={raw,.5f,.6f,1};input[1].At(x,y)={raw,.68f,.6f,.73f};
        input[3].At(x,y)={prev,.5f,.6f,.4f};
    }
    const auto pan=gpu.Run(input,c,true);
    std::cout<<"Illumination admission half-pixel: green="<<pan.primary.At(xp,yp).g
        <<" samples="<<pan.stability.At(xp,yp).a<<std::endl;
    checks.Expect(pan.primary.At(xp,yp).g<.59f,"source sampling contrast cannot discard independent broad lighting");
    checks.Expect(pan.stability.At(xp,yp).a>32,"correct subpixel pan retains mature lighting mass");
    checks.Expect(std::abs(pan.primary.At(xp,yp).r-input[0].At(xp,yp).r)<.001f,"raw texture remains current when high-band history rejects");
    checks.Expect(std::abs(pan.primary.At(xp,yp).a-.73f)<.001f,"independent admission retains current alpha");
    for(const float frequency : {.8f,.9f})
    {
        auto dense=input;
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
        {
            dense[0].At(x,y).r=.4f+.12f*std::sin(frequency*3.141592654f*(float(x)-xp));
            dense[1].At(x,y).r=dense[0].At(x,y).r;
            dense[3].At(x,y).r=.4f+.12f*std::sin(frequency*3.141592654f*(float(x)-xp-.5f));
        }
        const auto result=gpu.Run(dense,c,true);
        std::cout<<"Illumination dense frequency="<<frequency<<" green="<<result.primary.At(xp,yp).g
            <<" samples="<<result.stability.At(xp,yp).a<<std::endl;
        checks.Expect(result.primary.At(xp,yp).g<.59f,"dense source resampling cannot discard broad lighting");
        checks.Expect(result.stability.At(xp,yp).a>32,"dense correct subpixel pan retains mature lighting mass");
    }
    // At integer correspondence there is no filtering allowance: a coherent
    // contrast replacement must not inherit the previous material's lighting.
    {
        auto material=input;Fill(material[4],{0,0,0,0});
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
            material[3].At(x,y).r=.4f+.06f*std::sin(1.570796327f*x);
        checks.PixelEquals(gpu.Run(material,c).primary.At(xp,yp),material[1].At(xp,yp),"same-mean integer material contrast replacement releases low band");
    }
    // A coherent source lighting step must still release, including texture.
    auto changed=input;
    for(auto& v:changed[0].pixels)v.g+=.02f;
    for(auto& v:changed[1].pixels)v.g+=.02f;
    checks.PixelEquals(gpu.Run(changed,c).primary.At(xp,yp),changed[1].At(xp,yp),"coherent source brightness still releases low-band history");
    // A same-mean opposite texture is a material/structure replacement, rather
    // than a resampling amplitude change. A mean-only validator misses it.
    changed=input;
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
        changed[3].At(x,y).r=.4f-.12f*std::sin(1.570796327f*(x-.5f));
    checks.PixelEquals(gpu.Run(changed,c).primary.At(xp,yp),changed[1].At(xp,yp),"same-mean source structure replacement releases low-band history");
    changed=input;Fill(changed[5],{.8f,0,0,0});
    checks.PixelEquals(gpu.Run(changed,c).primary.At(xp,yp),changed[1].At(xp,yp),"independent lighting never crosses source depth");
    changed=input;changed[6].At(xp,yp).a=-1;
    checks.PixelEquals(gpu.Run(changed,c).primary.At(xp,yp),changed[1].At(xp,yp),"invalid lighting contributor cannot be rescued by matching source");
    changed=input;changed[4].At(xp,yp).r=8;
    checks.PixelEquals(gpu.Run(changed,c).primary.At(xp,yp),changed[1].At(xp,yp),"incoherent centre motion releases independent lighting");
    c.FeedbackHistoryValid=0;
    checks.PixelEquals(gpu.Run(input,c).primary.At(xp,yp),input[1].At(xp,yp),"host Reset remains authoritative for independent lighting");
}
void TestIlluminationPartialHistory(Fixture& gpu, Checks& checks)
{
    constexpr unsigned w=65,h=33,xp=32,yp=16;
    auto c=ReconstructionConstants();c.Reconstruction=2;c.ReconstructionStrength=1;
    c.ReconstructionSpatial=1;c.ReconstructionResponse=.83f;c.FeedbackStabilitySeconds=.25f;
    c.WorkWidth=c.MotionWidth=c.DepthWidth=w;c.WorkHeight=c.MotionHeight=c.DepthHeight=h;
    c.FeedbackHistoryValid=1;
    Inputs input;for(auto& im:input)im=Image({},w,h);
    Fill(input[4],{.5f,.5f,0,0});Fill(input[5],{.4f,0,0,0});
    Fill(input[2],{0,.08f,0,.001f});Fill(input[6],{0,.08f,0,64});
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
    {
        const float raw=.4f+.12f*std::sin(1.570796327f*x);
        const float prev=.4f+.12f*std::sin(1.570796327f*(x-.5f));
        input[0].At(x,y)={raw,.5f,.6f,1};input[1].At(x,y)={raw,.68f,.6f,.73f};
        input[3].At(x,y)={prev,.5f,.6f,.4f};
    }
    input[3].At(xp+1,yp+1).a=.8f;
    input[6].At(xp+1,yp+1).g=.8f;
    const auto output=gpu.Run(input,c,true);
    std::cout<<"Illumination partial history: green="<<output.primary.At(xp,yp).g<<std::endl;
    checks.Expect(output.primary.At(xp,yp).g<.66f,
        "three same-surface light taps survive one cross-depth tap");
    checks.Expect(std::abs(output.primary.At(xp,yp).r-input[0].At(xp,yp).r)<.001f,
        "partial illumination history leaves current texture intact");
}
void TestIlluminationTurning(Fixture& gpu, Checks& checks)
{
    constexpr unsigned w = 65, h = 33;
    auto c = ReconstructionConstants();
    c.Reconstruction = 2;
    c.ReconstructionStrength = c.ReconstructionSpatial = 1;
    c.ReconstructionResponse = .83f;
    c.FeedbackStabilitySeconds = .25f;
    c.ClipGamma = .295f;
    c.DepthTolerance = .36f;
    c.MotionReject = 11.82f;
    c.WorkWidth = c.MotionWidth = c.DepthWidth = w;
    c.WorkHeight = c.MotionHeight = c.DepthHeight = h;
    Inputs input;
    for (auto& image : input) image = Image({}, w, h);
    Fill(input[5], {.4f, 0, 0, 0});
    float offset = 0;
    double error = 0, least = 1, most = 0;
    for (unsigned frame = 0; frame < 96; ++frame)
    {
        const float velocity = frame < 48 ? .5f : -.5f;
        if (frame) offset += velocity;
        Fill(input[4], {velocity, 0, 0, 0});
        const float edit = .08f + .075f * std::sin(6.283185307f * frame / 5.0f);
        for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x)
        {
            const float raw = .4f + .12f * std::sin(1.570796327f * (float(x) + offset));
            input[0].At(x,y) = {raw, .5f, .6f, 1};
            input[1].At(x,y) = {raw, .5f + edit, .6f, .73f};
        }
        c.FeedbackHistoryValid = frame != 0;
        const auto output = gpu.Run(input, c, true);
        if (frame >= 32)
        {
            double mean = 0;
            for (unsigned x = 24; x < 40; ++x) mean += output.primary.At(x, 16).g;
            mean /= 16;
            error += (mean - .58) * (mean - .58) / 64;
            least = std::min(least, mean);
            most = std::max(most, mean);
        }
        ReconstructionAdvance(input, output);
    }
    const double rms = std::sqrt(error), peakToPeak = most - least;
    std::cout << "Illumination turning RMS=" << rms << " peak-to-peak=" << peakToPeak << std::endl;
    checks.Expect(rms < .01, "broad lighting accumulates through continuous subpixel turns");
    checks.Expect(peakToPeak < .025, "broad lighting pumping stays below 2.5 percent during subpixel turns");
}

// Compare old/new production reconstruction on identical moving scenes. The
// target retains the current texture and stable lighting, excluding NR flicker.
void TestIlluminationThinCoverage(Fixture& gpu, Checks& checks)
{
    auto c=ReconstructionConstants();c.Reconstruction=2;c.ReconstructionStrength=1;
    c.DepthTolerance=.36f;c.FeedbackHistoryValid=1;
    Inputs inputs=FlatInputs();inputs[6]=Image();
    constexpr Pixel foreground{.10f,.30f,.16f,1},background{.07f,.14f,.18f,1};
    constexpr unsigned xp=7,yp=4;
    for(unsigned y=0;y<kHeight;++y)for(unsigned x=0;x<kWidth;++x)
    {
        const bool thin=x%3==1;
        const auto source=thin?foreground:background;
        inputs[0].At(x,y)=source;
        inputs[1].At(x,y)=source;
        inputs[3].At(x,y)={source.r,source.g,source.b,thin?.64f:.32f};
        inputs[5].At(x,y).r=thin?.64f:.32f;
        inputs[6].At(x,y)={0,thin?.08f:0,0,40};
    }
    // The sample straight behind the centre is occluded in the prior frame.
    inputs[3].At(xp,yp)={.42f,.10f,.06f,.92f};
    inputs[6].At(xp,yp)={0,-.08f,0,40};
    const auto resolved=gpu.Run(inputs,c);
    checks.Expect(resolved.primary.At(xp,yp).g>foreground.g+.05f,"thin layer survives one unavailable centre correspondence");
    checks.PixelEquals(resolved.primary.At(xp-1,yp),background,"thin layer leaves adjacent background unchanged");
    auto changed=inputs;
    for(unsigned y=0;y<kHeight;++y)for(unsigned x=1;x<kWidth;x+=3)
    {
        changed[0].At(x,y).g+=.02f;
        changed[1].At(x,y).g+=.02f;
    }
    checks.PixelEquals(gpu.Run(changed,c).primary.At(xp,yp),changed[1].At(xp,yp),"thin layer releases coherent source brightness step");
    changed=inputs;
    for(unsigned y=0;y<kHeight;++y)for(unsigned x=1;x<kWidth;x+=3)changed[5].At(x,y).r=.88f;
    checks.PixelEquals(gpu.Run(changed,c).primary.At(xp,yp),changed[1].At(xp,yp),"thin layer rejects different depth even at the same colour");
    auto exposed=inputs;
    for(unsigned y=0;y<kHeight;++y)for(unsigned x=0;x<kWidth;++x)
    {
        const float depth=x%3==1?.32f:.64f;
        exposed[5].At(x,y).r=depth;
        exposed[3].At(x,y).a=depth;
    }
    exposed[3].At(xp,yp)={background.r,background.g,background.b,.64f};
    checks.PixelEquals(gpu.Run(exposed,c).primary.At(xp,yp),foreground,
        "newly exposed rear layer does not borrow sparse history through a closer occluder");

    // A coherent sheet of grass can cover the reprojected background even
    // when the current neighbourhood no longer contains a depth edge.
    auto covered = FlatInputs();
    covered[6] = Image();
    for (unsigned y = 0; y < kHeight; ++y)
    for (unsigned x = 0; x < kWidth; ++x)
    {
        covered[0].At(x,y) = covered[1].At(x,y) = foreground;
        covered[3].At(x,y) = {foreground.r, foreground.g, foreground.b, .64f};
        covered[5].At(x,y).r = .64f;
        covered[6].At(x,y) = {0, .08f, 0, 40};
    }
    covered[3].At(xp,yp) = {background.r, background.g, background.b, .32f};
    covered[6].At(xp,yp) = {0, -.08f, 0, 40};
    checks.Expect(gpu.Run(covered,c).primary.At(xp,yp).g > foreground.g + .05f,
        "coherent foreground recovers same-layer lighting when it covers a farther prior centre");
    const auto fartherCentre = covered[3].At(xp,yp);
    covered[3].At(xp,yp).a = .92f;
    checks.PixelEquals(gpu.Run(covered,c).primary.At(xp,yp),foreground,
        "coherent rear surface cannot borrow lighting through a nearer prior centre");
    auto onlyFarther = covered;
    Fill(onlyFarther[3], {foreground.r, foreground.g, foreground.b, .62f});
    Fill(onlyFarther[6], {0, .08f, 0, 40});
    auto strictDepth = c;
    strictDepth.DepthTolerance = .03f;
    checks.PixelEquals(gpu.Run(onlyFarther,strictDepth).primary.At(xp,yp),foreground,
        "coherent foreground rejects same-colour donors from the farther layer it covers");
    covered[3].At(xp,yp) = fartherCentre;
    for (unsigned y = 0; y < kHeight; ++y)
    for (unsigned x = 0; x < kWidth; ++x)
    {
        covered[0].At(x,y).g += .02f;
        covered[1].At(x,y).g += .02f;
    }
    checks.PixelEquals(gpu.Run(covered,c).primary.At(xp,yp),covered[1].At(xp,yp),
        "same-layer lighting donors reject a coherent source change even behind a depth mismatch");
    c.FeedbackHistoryValid=0;
    checks.PixelEquals(gpu.Run(inputs,c).primary.At(xp,yp),foreground,"thin layer Reset seeds fresh");
}

void TestReconstructionThresholds(Fixture& gpu, Checks& checks)
{
    auto constants = ReconstructionConstants();
    constants.Reconstruction = 2;
    constants.ReconstructionStrength = 1;
    constants.FeedbackHistoryValid = 1;
    constants.ClipGamma = .08f;
    constexpr unsigned column = 6, row = 4;
    const Pixel grass{.12f,.28f,.14f,1};
    auto inputs = FlatInputs();
    Fill(inputs[0],grass);
    Fill(inputs[1],{grass.r+.08f,grass.g+.08f,grass.b+.08f,.73f});
    Fill(inputs[3],{grass.r,grass.g,grass.b,.352f});
    inputs[6] = Image({0,0,0,32});
    inputs[2] = Image({0,0,0,.01f});
    const auto probe = [&] { return gpu.Run(inputs,constants).primary.At(column,row); };

    constants.DepthTolerance = .05f;
    const auto strictDepth = probe();
    constants.DepthTolerance = .20f;
    const auto relaxedDepth = probe();
    checks.Expect(relaxedDepth.g < strictDepth.g-.01f,"higher reconstruction depth threshold admits the displaced grass history");

    Fill(inputs[3],{grass.r,grass.g,grass.b,.4f});
    Fill(inputs[4],{9.f,0,0,0});
    inputs[4].At(column,row) = {0,0,0,0};
    constants.MotionReject = 8.f;
    const auto strictMotion = probe();
    constants.MotionReject = 32.f;
    const auto relaxedMotion = probe();
    checks.Expect(relaxedMotion.g < strictMotion.g-.01f,"higher reconstruction motion threshold admits a curved grass motion field");

    Fill(inputs[4],{0,0,0,0});
    Fill(inputs[3],{grass.r+.035f,grass.g+.035f,grass.b+.035f,.4f});
    constants.ClipGamma = .08f;
    const auto strictColour = probe();
    constants.ClipGamma = .50f;
    const auto relaxedColour = probe();
    checks.Expect(relaxedColour.g < strictColour.g-.005f,"higher reconstruction colour threshold admits changed grass source appearance");

    Fill(inputs[3],{grass.r,grass.g,grass.b,.75f});
    Fill(inputs[6],{.36f,.36f,.36f,32});
    checks.PixelEquals(probe(),inputs[1].At(column,row),"shared depth threshold still rejects a near occluder on the grass edge");
}

void TestFinalStabilityBlend(Fixture& gpu, Checks& checks)
{
    constexpr unsigned column = 6, row = 4;
    auto constants = ReconstructionConstants();
    constants.Reconstruction = 2;
    constants.ReconstructionStrength = 1;
    constants.FeedbackHistoryValid = 1;
    constants.DepthTolerance = .05f;
    constants.MotionReject = 2.f;
    constants.ClipGamma = .08f;
    auto inputs = FlatInputs();
    const Pixel fresh{.46f,.58f,.64f,.73f};
    Fill(inputs[1],fresh);
    Fill(inputs[2],{0,0,0,-1});
    Fill(inputs[3],{.425f,.525f,.625f,.413f});
    Fill(inputs[4],{.5f,0,0,0});
    inputs[4].At(column + 1,row).r = .9f;
    inputs[6] = Image({0,0,0,32});
    const auto sample = [&] { return gpu.Run(inputs,constants).primary.At(column,row); };
    checks.PixelEquals(sample(),fresh,"zero final stability blend keeps existing reconstruction");
    constants.ReconstructionFinalStabilityMix = .5f;
    const auto middle = sample();
    constants.ReconstructionFinalStabilityMix = 1.f;
    const auto full = sample();
    checks.Expect(full.g < middle.g - .01f && middle.g < fresh.g - .01f,
        "final stability blend adds proportional light correction on an authenticated surface");
    checks.Expect(Near(full.g - full.r, fresh.g - fresh.r) && Near(full.b - full.g, fresh.b - fresh.g) && full.a == fresh.a,
        "final stability blend does not borrow chroma, detail or alpha");

    constants.DepthTolerance = .025f;
    checks.PixelEquals(sample(),fresh,"depth threshold rejects marginal final stability donor");
    constants.DepthTolerance = .05f;
    constants.MotionReject = .2f;
    checks.PixelEquals(sample(),fresh,"motion threshold rejects independent motion in final stability blend");
    constants.MotionReject = 2.f;
    constants.ClipGamma = .02f;
    checks.PixelEquals(sample(),fresh,"colour threshold rejects source replacement in final stability blend");
    constants.ClipGamma = .08f;

    inputs[3].At(column + 1,row).a = .25f;
    checks.Expect(sample().g < fresh.g - .01f,"final stability ignores a farther tap behind the current layer");
    inputs[3].At(column + 1,row).a = .65f;
    checks.PixelEquals(sample(),fresh,"near occluder prevents final stability on newly exposed background");
    inputs[3].At(column + 1,row).a = .413f;
    inputs[3].At(column + 1,row).r = .65f;
    checks.PixelEquals(sample(),fresh,"similar depth cannot hide a different colour at a silhouette tap");
    inputs[3].At(column + 1,row).r = .425f;
    inputs[6].At(column + 1,row).a = -1;
    checks.PixelEquals(sample(),fresh,"missing prior lighting rejects the final stability blend");
    inputs[6].At(column + 1,row).a = 32;
    constants.FeedbackHistoryValid = 0;
    checks.PixelEquals(sample(),fresh,"reset cannot borrow final stability lighting");
}

void TestSignedTemporalLighting(Fixture& gpu, Checks& checks)
{
    for (float centre : {.125f, .8125f})
    {
        auto constants = ReconstructionConstants();
        constants.Reconstruction = 2;
        constants.ReconstructionStrength = 1;
        auto input = FlatInputs();
        input[6] = Image();
        Fill(input[0], {.375f,.375f,.375f,1});
        double sum = 0, squares = 0;
        for (unsigned frame = 0; frame < 96; ++frame)
        {
            const float fresh = centre + (frame < 16 ? 0.f : frame % 2 ? .0625f : -.0625f);
            Fill(input[1], {fresh,fresh,fresh,.75f});
            constants.FeedbackHistoryValid = frame != 0;
            const auto output = gpu.Run(input,constants,true);
            const auto pixel = output.primary.Probe();
            if (frame < 16) checks.PixelEquals(pixel,input[1].Probe(),"constant strong lighting survives every frame");
            if (frame >= 48) { sum += pixel.g; squares += double(pixel.g)*pixel.g; }
            ReconstructionAdvance(input,output);
        }
        const double mean = sum / 48;
        const double deviation = std::sqrt(std::max(0., squares / 48 - mean*mean));
        std::cout << "Temporal lighting: target=" << centre << " mean=" << mean << " RMS=" << deviation << std::endl;
        checks.Expect(std::abs(mean-centre)<.002,"alternating light retains its signed mean");
        checks.Expect(deviation<.025,"alternating light halves temporal RMS without clipping its mean");
        Fill(input[5], {.8f,0,0,0});
        Fill(input[1], {.4375f,.4375f,.4375f,.75f});
        const auto revealed = gpu.Run(input,constants,true);
        checks.PixelEquals(revealed.primary.Probe(),input[1].Probe(),"new surface receives only its own current lighting");
        checks.Expect(Near(revealed.stability.Probe().a,1),"occlusion restarts the lighting sample count");
    }
}

void TestTurningBrightnessLimit(Fixture& gpu, Checks& checks)
{
    constexpr unsigned width = 65, height = 33, centreX = 32, centreY = 16;
    auto constants = ReconstructionConstants();
    constants.Reconstruction = 2;
    constants.ReconstructionStrength = 1;
    constants.ReconstructionSpatial = 0;
    constants.FeedbackStabilitySeconds = .25f;
    constants.FeedbackDeltaSeconds = 1.f / 30.f;
    constants.FeedbackHistoryValid = 1;
    constants.WorkWidth = constants.MotionWidth = constants.DepthWidth = width;
    constants.WorkHeight = constants.MotionHeight = constants.DepthHeight = height;
    constants.DepthTolerance = .20f;
    constants.ClipGamma = .50f;
    constants.MotionReject = 32.f;
    Inputs input;
    for (auto& image : input) image = Image({}, width, height);
    Fill(input[0], {.25f,.25f,.25f,1});
    Fill(input[1], {.625f,.625f,.625f,.75f});
    Fill(input[2], {.12f,.12f,.12f,0});
    Fill(input[3], {.25f,.25f,.25f,.4f});
    Fill(input[5], {.4f,0,0,0});
    Fill(input[6], {.12f,.12f,.12f,8});
    const auto still = gpu.Run(input, constants, true);
    Fill(input[4], {2.f,0,0,0});
    const auto turning = gpu.Run(input, constants, true);
    const auto pixel = turning.primary.At(centreX, centreY);
    std::cout << "Turning brightness: stationary=" << still.primary.At(centreX, centreY).g
              << " turning=" << pixel.g << std::endl;
    checks.Expect(pixel.g < .386f && pixel.g >= .37f, "turning caps a sudden positive light innovation");
    checks.PixelEquals(turning.stability.At(centreX, centreY), still.stability.At(centreX, centreY),
        "display cap does not write a dimmer lighting history");
    checks.Expect(Near(pixel.a, .75f), "turning cap preserves current alpha");
    checks.PixelEquals(turning.primary.At(width - 1, centreY), input[1].Probe(),
        "turning cap cannot borrow from outside the previous view");

    auto control = input;
    Fill(control[1], {.37f,.37f,.37f,.75f});
    checks.PixelEquals(gpu.Run(control, constants).primary.At(centreX, centreY), control[1].Probe(),
        "steady positive Look survives a turn without attenuation");
    Fill(control[1], {.28f,.28f,.28f,.75f});
    const auto falling = gpu.Run(control, constants).primary.At(centreX, centreY);
    Fill(control[4], {0,0,0,0});
    checks.PixelEquals(falling, gpu.Run(control, constants).primary.At(centreX, centreY),
        "falling lighting keeps the existing filter");
    control = input;
    Fill(control[0], {.29f,.29f,.29f,1});
    const auto changedSource = gpu.Run(control, constants).primary.At(centreX, centreY);
    Fill(control[4], {0,0,0,0});
    checks.PixelEquals(changedSource, gpu.Run(control, constants).primary.At(centreX, centreY),
        "a genuine source lighting step is not capped even at maximum colour tolerance");
    control = input;
    Fill(control[5], {.8f,0,0,0});
    checks.PixelEquals(gpu.Run(control, constants).primary.At(centreX, centreY), input[1].Probe(),
        "newly exposed surface retains its own Look");
    constants.FeedbackHistoryValid = 0;
    checks.PixelEquals(gpu.Run(input, constants).primary.At(centreX, centreY), input[1].Probe(),
        "turning cap cannot run without an admitted history frame");
}

void TestIllumination(Fixture& gpu, Checks& checks)
{
    TestTurningBrightnessLimit(gpu,checks);
    TestReconstructionThresholds(gpu,checks);
    TestFinalStabilityBlend(gpu,checks);
    TestSignedTemporalLighting(gpu,checks);
    TestIlluminationAdmission(gpu,checks);
    TestIlluminationPartialHistory(gpu,checks);
    TestIlluminationTurning(gpu,checks);
    TestIlluminationThinCoverage(gpu,checks);
    TestReconstructionPan(gpu,checks,2);
    TestReconstructionStructuredNoise(gpu,checks,2);
    // Keep the measured patch beyond 112 frames of camera travel from a new border.
    constexpr unsigned w=192,h=33;
    for (const float speed : {0.0f,.5f})
    for (const float dt : {1.0f/60.0f,.05f})
    {
        double error[2] {}, gain[2] {}, pumping[2] {};
        for (unsigned variant=0;variant<2;++variant)
        {
            auto c=ReconstructionConstants();c.Reconstruction=variant+1;
            c.WorkWidth=c.MotionWidth=c.DepthWidth=w;c.WorkHeight=c.MotionHeight=c.DepthHeight=h;
            c.ReconstructionStrength=1;c.ReconstructionSpatial=1;c.ReconstructionResponse=.83f;
            c.FeedbackStabilitySeconds=.25f;c.FeedbackDeltaSeconds=dt;
            Inputs input;for(auto& image:input)image=Image({},w,h);
            Fill(input[4],{speed,0,0,0});Fill(input[5],{.4f,0,0,0});
            unsigned samples=0;double minimum=10,maximum=-10;
            for(unsigned frame=0;frame<112;++frame)
            {
                const float noise=.1f*std::sin(6.283185307f*(dt>.04f?7.0f:17.0f)*dt*frame);
                for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
                {
                    const float texture=std::sin(1.570796327f*(x+frame*speed));
                    const float broad=1.0f+.2f*std::cos(float(x)/w*3.141592654f);
                    input[0].At(x,y)={.4f+.025f*texture,.5f,.6f,1};
                    input[1].At(x,y)={.48f+.105f*texture+noise*broad,.5f,.6f,.73f};
                }
                c.FeedbackHistoryValid=frame!=0;
                const auto output=gpu.Run(input,c,true);
                if(frame>=48)
                {
                    double projection=0,energy=0,mean=0;
                    for(unsigned x=80;x<112;++x)
                    {
                        const float texture=std::sin(1.570796327f*(x+frame*speed));
                        const float truth=.48f+.105f*texture;
                        const float observed=output.primary.At(x,16).r;
                        error[variant]+=(observed-truth)*(observed-truth);
                        projection+=(observed-.48f)*texture;energy+=.105f*texture*texture;
                        mean+=observed-truth;++samples;
                        checks.Expect(std::abs(output.primary.At(x,16).a-.73f)<.0005f,"illumination retains fresh alpha");
                    }
                    gain[variant]+=projection/energy;
                    minimum=std::min(minimum,mean/32);maximum=std::max(maximum,mean/32);
                }
                ReconstructionAdvance(input,output);
            }
            gain[variant]/=64;error[variant]/=samples;pumping[variant]=maximum-minimum;
        }
        std::cout<<"Illumination speed="<<speed<<" dt="<<dt<<" MSE old="<<error[0]<<" new="<<error[1]
            <<" ratio="<<error[1]/error[0]<<" gain="<<gain[1]<<" pumping="<<pumping[1]<<std::endl;
        checks.Expect(error[1]<error[0]*.25,"broad NR lighting error falls at least 75 percent against old reconstruction");
        checks.Expect(gain[1]>.85&&gain[1]<1.05,"moving texture retains 85 percent contrast with lighting suppression");
        checks.Expect(pumping[1]<.05,"broad lighting pumping stays below five percent");
    }
    // Mature lighting must not bleed across a static material boundary.
    {
        auto c=ReconstructionConstants(); c.Reconstruction=2;c.ReconstructionStrength=1;
        Inputs input=FlatInputs();
        for(unsigned frame=0;frame<64;++frame)
        {
            for(unsigned y=0;y<kHeight;++y)for(unsigned x=0;x<kWidth;++x)
            {
                const float raw=x<8?.25f:.75f;
                input[0].At(x,y)={raw,raw,raw,1};
                input[1].At(x,y)={raw+(frame>48&&x>=8?.2f:0),raw,raw,.73f};
            }
            c.FeedbackHistoryValid=frame!=0;
            const auto output=gpu.Run(input,c,true);
            if(frame>48)checks.Expect(std::abs(output.primary.At(7,4).r-.25f)<.001f,"same-depth material edge has no opposite lighting halo");
            ReconstructionAdvance(input,output);
        }
        // A coherent raw brightness change over texture has the same meaning
        // as a flat-patch change; contrast cannot expand the release threshold.
        input=FlatInputs();
        for(unsigned frame=0;frame<64;++frame)
        {
            for(unsigned y=0;y<kHeight;++y)for(unsigned x=0;x<kWidth;++x)
            {
                const float texture=.06f*std::sin(1.570796327f*x);
                const float raw=.4f+texture+(frame>=60?.02f:0);
                input[0].At(x,y)={raw,.5f,.6f,1};
                input[1].At(x,y)={raw+(frame<60?.12f:0),.5f,.6f,.73f};
            }
            c.FeedbackHistoryValid=frame!=0;
            const auto output=gpu.Run(input,c,true);
            if(frame==60)checks.Expect(std::abs(output.primary.At(8,4).r-input[1].At(8,4).r)<.002f,"textured coherent source brightness change releases mature lighting immediately");
            ReconstructionAdvance(input,output);
        }
        // Effective samples must fall when confidence almost discards a mature
        // history, otherwise the new single-frame extreme persists too long.
        input=FlatInputs();c.FeedbackHistoryValid=1;
        Fill(input[0],{.4f,.5f,.6f,1});Fill(input[1],{.5f,.5f,.6f,.73f});
        Fill(input[2],{0,0,0,0});Fill(input[3],{.4118f,.5f,.6f,.4f});Fill(input[6],{0,0,0,512});
        const auto soft=gpu.Run(input,c);
        checks.Expect(soft.stability.Probe().a<1.1f,"near-total source rejection resets effective illumination sample mass");
        ReconstructionAdvance(input,soft);Fill(input[1],{.3f,.5f,.6f,.73f});
        checks.Expect(std::abs(gpu.Run(input,c).stability.Probe().r)<.02f,"soft rejection cannot create a long-lived new illumination extreme");
    }
    auto c=ReconstructionConstants();c.Reconstruction=2;c.ReconstructionStrength=1;
    c.WorkWidth=c.MotionWidth=c.DepthWidth=w;c.WorkHeight=c.MotionHeight=c.DepthHeight=h;
    c.FeedbackStabilitySeconds=.25f;
    Inputs input;for(auto& image:input)image=Image({},w,h);
    Fill(input[0],{.4f,.5f,.6f,1});Fill(input[1],{.6f,.5f,.6f,.73f});Fill(input[5],{.4f,0,0,0});
    const auto first=gpu.Run(input,c);
    checks.ImageEquals(first.primary,input[1],"first illumination frame seeds exact current result including partial edge groups");
    ReconstructionAdvance(input,first);c.FeedbackHistoryValid=1;
    auto changed=input;
    Fill(changed[0],{.42f,.52f,.62f,1});Fill(changed[1],{.43f,.53f,.63f,.73f});
    const auto step=gpu.Run(changed,c);
    checks.ImageEquals(step.primary,changed[1],"real source illumination step releases broad NR history immediately");
    changed=input;Fill(changed[5],{.8f,0,0,0});Fill(changed[1],{.41f,.51f,.61f,.73f});
    checks.ImageEquals(gpu.Run(changed,c).primary,changed[1],"new depth surface has no old illumination trail");
    changed=input;c.FeedbackHistoryValid=0;Fill(changed[1],{.41f,.51f,.61f,.73f});
    checks.ImageEquals(gpu.Run(changed,c).primary,changed[1],"Reset or gap does not inspect stale illumination");
    c.FeedbackHistoryValid=1;changed=input;Fill(changed[1],{.41f,.51f,.61f,.73f});
    changed[6].At(32,16).a=-1;
    checks.PixelEquals(gpu.Run(changed,c).primary.At(32,16),changed[1].At(32,16),"invalid paired illumination cannot reuse a full residual as a different band");
    // Foreground and background coexist within the broad support footprint.
    c.FeedbackHistoryValid=0;changed=input;
    for(unsigned y=0;y<h;++y)for(unsigned x=32;x<w;++x)
    {changed[5].At(x,y).r=.8f;changed[1].At(x,y).r=.2f;}
    const auto edge=gpu.Run(changed,c);
    checks.Expect(Near(edge.stability.At(31,16).r,.2f)&&Near(edge.stability.At(32,16).r,-.2f),"illumination support excludes a different-depth neighbour");
}
