// SPDX-License-Identifier: GPL-3.0-or-later
// Unified Spatiotemporal NR Residual Reconstructor (v2)
// Runs at NR model working resolution using NR's own depth and motion vectors.
// Combines NRD RELAX/REBLUR dual-history antilag, SVGF variance-guided A-Trous
// spatial residual filtering, closest-depth velocity dilation, slope-aware
// depth-plane validation, 5-tap Catmull-Rom sharp reprojection, and raw-color
// consistency (disocclusion + FinishedPicture HUD protection).

cbuffer ReconstructParams : register(b0)
{
    uint  workWidth;
    uint  workHeight;
    uint  depthBaseX;
    uint  depthBaseY;

    uint  depthWidth;
    uint  depthHeight;
    uint  motionBaseX;
    uint  motionBaseY;

    uint  motionWidth;
    uint  motionHeight;
    uint  flags;           // bit0: historyValid, bit1: hasDepth, bit2: depthInverted, bit3: isFinishedPicture, bit4: isFinalPass
    uint  stepSize;        // 1 or 2 for spatial A-Trous

    float mvToUvX;
    float mvToUvY;
    float depthPhaseUvX;
    float depthPhaseUvY;

    float motionPhaseUvX;
    float motionPhaseUvY;
    float rasterOffsetUvX;
    float rasterOffsetUvY;

    float deltaSeconds;
    float historySeconds;
    float strength;
    float spatialStrength;

    float response;
    float depthTolerance;
    float colorTolerance;
    float motionTolerance;

    float noiseFloor;
    float depthSlopeScale;
    float contrastScale;
    float hudThreshold;

    uint  reasonMode;      // 0 = off, 1 = overlay, 2 = colours only
    uint  reasonFocus;     // 0 = all reasons, 1..10 = single V2 reason ID
    float reasonOpacity;
    float motionJumpScale;

    float catmullTrust;
    float antiLagGain;
    float depthEdgeFloor;
    float fireflyClamp;
};

// Shared root signature layout (9 SRVs, 6 UAVs, 1 CBV, 1 static linear clamp sampler):
// Pass 1 (Temporal):
//   t0: rawProxy, t1: freshAnswer, t2: depthTex, t3: motionTex,
//   t4: prevSlowHist, t5: prevFastHist, t6: prevRawHist, t7: prevDepthHist
//   u0: currSlowHist, u1: currFastHist, u2: currRawHist, u3: currDepthHist, u4: tempResidual, u5: reasonMap
// Pass 2/3 (Spatial A-Trous + Final Compose):
//   t0: rawProxy, t1: freshAnswer, t2: currSlowHist, t3: currRawHist,
//   t4: inResidual, t5..t6: unused, t7: currDepthHist, t8: reasonMap
//   u0: outTex (tempB or final reconstructed proxy answer)
Texture2D<float4> gTex0 : register(t0);
Texture2D<float4> gTex1 : register(t1);
Texture2D<float4> gTex2 : register(t2);
Texture2D<float4> gTex3 : register(t3);
Texture2D<float4> gTex4 : register(t4);
Texture2D<float4> gTex5 : register(t5);
Texture2D<float4> gTex6 : register(t6);
Texture2D<float>  gDepthHistIn : register(t7);
Texture2D<uint>   gReasonIn : register(t8);

RWTexture2D<float4> gOut0 : register(u0);
RWTexture2D<float4> gOut1 : register(u1);
RWTexture2D<float4> gOut2 : register(u2);
RWTexture2D<float>  gOutDepth : register(u3);
RWTexture2D<float4> gOut4 : register(u4);
RWTexture2D<uint>   gOutReason : register(u5);

SamplerState gLinearClamp : register(s0);

#define NR_V2_REASON(id, name, r, g, b, cn, en) static const uint Why##name = id;
#include "../../../dlssnr/NrReconstructV2Reasons.inc"
#undef NR_V2_REASON

float3 V2ReasonColour(uint reason)
{
    switch (reason)
    {
#define NR_V2_REASON(id, name, r, g, b, cn, en) case id: return float3(r, g, b) / 255.0;
#include "../../../dlssnr/NrReconstructV2Reasons.inc"
#undef NR_V2_REASON
    default: return 0.0;
    }
}

static const uint kFlagHistoryValid    = 1u << 0;
static const uint kFlagHasDepth        = 1u << 1;
static const uint kFlagDepthInverted   = 1u << 2;
static const uint kFlagFinishedPicture = 1u << 3;
static const uint kFlagFinalPass       = 1u << 4;

static const uint kTileSize   = 16u;
static const uint kSharedSize = kTileSize + 2u;

groupshared float3 gsRawYcc[kSharedSize * kSharedSize];
groupshared float3 gsResYcc[kSharedSize * kSharedSize];
groupshared float  gsDepth[kSharedSize * kSharedSize];

// Exponent-bit finiteness checks survive aggressive -O3 compiler folding.
bool IsFinite1(float v)  { return (asuint(v) & 0x7f800000u) != 0x7f800000u; }
bool IsFinite2(float2 v) { return all((asuint(v) & 0x7f800000u) != 0x7f800000u); }
bool IsFinite3(float3 v) { return all((asuint(v) & 0x7f800000u) != 0x7f800000u); }
bool IsFinite4(float4 v) { return all((asuint(v) & 0x7f800000u) != 0x7f800000u); }

float3 RgbToYCoCg(float3 rgb)
{
    return float3(
         0.25 * rgb.r + 0.5 * rgb.g + 0.25 * rgb.b,
         0.5  * rgb.r               - 0.5  * rgb.b,
        -0.25 * rgb.r + 0.5 * rgb.g - 0.25 * rgb.b);
}

float3 YCoCgToRgb(float3 ycc)
{
    const float tmp = ycc.x - ycc.z;
    return float3(tmp + ycc.y, ycc.x + ycc.z, tmp - ycc.y);
}

uint SharedIdx(uint2 localPlusOne)
{
    return localPlusOne.y * kSharedSize + localPlusOne.x;
}

float LoadCanonicalDepth(float2 uv)
{
    if ((flags & kFlagHasDepth) == 0u || depthWidth == 0u || depthHeight == 0u)
        return 0.5;
    const float2 dUv = uv + float2(depthPhaseUvX, depthPhaseUvY);
    if (!IsFinite2(dUv) || any(dUv < 0.0) || any(dUv >= 1.0))
        return -1.0;
    const uint2 local = min(uint2(dUv * float2(depthWidth, depthHeight)), uint2(depthWidth, depthHeight) - 1u);
    const float raw = gTex2.Load(int3(int2(depthBaseX, depthBaseY) + int2(local), 0)).r;
    if (!IsFinite1(raw) || raw < 0.0 || raw > 1.0)
        return -1.0;
    return (flags & kFlagDepthInverted) != 0u ? raw : (1.0 - raw);
}

bool LoadMotionUv(float2 uv, out float2 mvUv)
{
    mvUv = 0.0;
    if (motionWidth == 0u || motionHeight == 0u)
        return false;
    const float2 mUv = uv + float2(motionPhaseUvX, motionPhaseUvY);
    if (!IsFinite2(mUv) || any(mUv < 0.0) || any(mUv >= 1.0))
        return false;
    const uint2 local = min(uint2(mUv * float2(motionWidth, motionHeight)), uint2(motionWidth, motionHeight) - 1u);
    const float2 raw = gTex3.Load(int3(int2(motionBaseX, motionBaseY) + int2(local), 0)).rg;
    if (!IsFinite2(raw))
        return false;
    mvUv = raw * float2(mvToUvX, mvToUvY);
    return IsFinite2(mvUv);
}

float RelDepthDiff(float a, float b)
{
    return abs(a - b) / max(max(a, b), 1e-5);
}

// 5-tap Filmic/FSR2 cross Catmull-Rom using hardware bilinear filtering.
// Eliminates bilinear generational blur on moving surfaces at minimal tap cost.
float3 SampleSlowCatmullRom5(float2 uv, float2 workSize, float2 invWorkSize)
{
    const float2 samplePos = uv * workSize;
    const float2 texPos1   = floor(samplePos - 0.5) + 0.5;
    const float2 f         = samplePos - texPos1;

    const float2 w0  = f * (-0.5 + f * (1.0 - 0.5 * f));
    const float2 w1  = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2  = f * (0.5 + f * (2.0 - 1.5 * f));
    const float2 w3  = f * f * (-0.5 + 0.5 * f);
    const float2 w12 = w1 + w2;
    const float2 offset12 = w2 / max(w12, 1e-6);

    const float2 uv0  = (texPos1 - 1.0) * invWorkSize;
    const float2 uv3  = (texPos1 + 2.0) * invWorkSize;
    const float2 uv12 = (texPos1 + offset12) * invWorkSize;

    float3 sum  = 0.0;
    float  wSum = 0.0;
    float  w;

    w = w12.x * w0.y;  sum += gTex4.SampleLevel(gLinearClamp, float2(uv12.x, uv0.y),  0).rgb * w; wSum += w;
    w = w0.x  * w12.y; sum += gTex4.SampleLevel(gLinearClamp, float2(uv0.x,  uv12.y), 0).rgb * w; wSum += w;
    w = w12.x * w12.y; sum += gTex4.SampleLevel(gLinearClamp, float2(uv12.x, uv12.y), 0).rgb * w; wSum += w;
    w = w3.x  * w12.y; sum += gTex4.SampleLevel(gLinearClamp, float2(uv3.x,  uv12.y), 0).rgb * w; wSum += w;
    w = w12.x * w3.y;  sum += gTex4.SampleLevel(gLinearClamp, float2(uv12.x, uv3.y),  0).rgb * w; wSum += w;

    return sum / max(wSum, 1e-6);
}

void LoadTileTexel(int2 coord, int2 extent, float2 invWorkSize, uint sharedSlot)
{
    const int2 clamped = clamp(coord, int2(0, 0), extent - 1);
    const float3 rawRgb   = gTex0.Load(int3(clamped, 0)).rgb;
    const float3 freshRgb = gTex1.Load(int3(clamped, 0)).rgb;
    const float3 safeRaw  = IsFinite3(rawRgb) ? rawRgb : 0.0;
    const float3 safeRes  = (IsFinite3(rawRgb) && IsFinite3(freshRgb)) ? (freshRgb - rawRgb) : 0.0;

    gsRawYcc[sharedSlot] = RgbToYCoCg(safeRaw);
    gsResYcc[sharedSlot] = RgbToYCoCg(safeRes);
    gsDepth[sharedSlot]  = LoadCanonicalDepth((float2(clamped) + 0.5) * invWorkSize);
}

[numthreads(16, 16, 1)]
void CSReconstructTemporal(uint3 id : SV_DispatchThreadID, uint3 groupId : SV_GroupID,
                           uint3 localId : SV_GroupThreadID, uint flatIdx : SV_GroupIndex)
{
    const int2 extent = int2(workWidth, workHeight);
    const float2 workSize = float2(workWidth, workHeight);
    const float2 invWorkSize = 1.0 / max(workSize, 1.0);
    const int2 tileOrigin = int2(groupId.xy * kTileSize) - 1;

    // Collaboratively load 18x18 shared tile (324 texels across 256 threads).
    for (uint s = flatIdx; s < kSharedSize * kSharedSize; s += kTileSize * kTileSize)
    {
        const int2 localPos = int2(s % kSharedSize, s / kSharedSize);
        LoadTileTexel(tileOrigin + localPos, extent, invWorkSize, s);
    }
    GroupMemoryBarrierWithGroupSync();

    const uint2 p = id.xy;
    if (p.x >= workWidth || p.y >= workHeight)
        return;

    const uint2 centerLoc = localId.xy + 1u;
    const uint centerIdx  = SharedIdx(centerLoc);
    const float3 rawYcc   = gsRawYcc[centerIdx];
    const float3 resYcc   = gsResYcc[centerIdx];
    const float  centerZ  = gsDepth[centerIdx];
    const bool   hasDepth = (flags & kFlagHasDepth) != 0u && centerZ >= 0.0;

    const float rawLuma = max(abs(rawYcc.x), 0.05);
    const float depthTol = clamp(depthTolerance, 0.005, 0.25);
    const float colorTol = clamp(colorTolerance, 0.015, 0.50);
    const float spStrength = saturate(spatialStrength);

    // 1. 3x3 edge-aware neighborhood stats + depth plane gradient + closest-depth MV dilation.
    const float zLeft  = gsDepth[SharedIdx(centerLoc + int2(-1,  0))];
    const float zRight = gsDepth[SharedIdx(centerLoc + int2( 1,  0))];
    const float zUp    = gsDepth[SharedIdx(centerLoc + int2( 0, -1))];
    const float zDown  = gsDepth[SharedIdx(centerLoc + int2( 0,  1))];

    float zGrad = 0.0;
    int2 bestMvOffset = int2(0, 0);
    if (hasDepth)
    {
        const float dxL = zLeft  >= 0.0 ? RelDepthDiff(centerZ, zLeft)  : 0.0;
        const float dxR = zRight >= 0.0 ? RelDepthDiff(centerZ, zRight) : 0.0;
        const float dyU = zUp    >= 0.0 ? RelDepthDiff(centerZ, zUp)    : 0.0;
        const float dyD = zDown  >= 0.0 ? RelDepthDiff(centerZ, zDown)  : 0.0;
        // Take min of opposite-side slopes so true silhouette edges don't inflate zGrad,
        // while smooth sloped planes (ground, tilted walls) get exact slope compensation!
        zGrad = max(min(dxL, dxR), min(dyU, dyD));

        // Closest-depth velocity dilation (canonical depth: larger Z = nearer foreground).
        const float zDilateThresh = clamp(depthEdgeFloor, 0.002, 0.10);
        float bestZ = centerZ;
        if (zLeft  > bestZ && RelDepthDiff(centerZ, zLeft)  > zDilateThresh) { bestZ = zLeft;  bestMvOffset = int2(-1,  0); }
        if (zRight > bestZ && RelDepthDiff(centerZ, zRight) > zDilateThresh) { bestZ = zRight; bestMvOffset = int2( 1,  0); }
        if (zUp    > bestZ && RelDepthDiff(centerZ, zUp)    > zDilateThresh) { bestZ = zUp;    bestMvOffset = int2( 0, -1); }
        if (zDown  > bestZ && RelDepthDiff(centerZ, zDown)  > zDilateThresh) { bestZ = zDown;  bestMvOffset = int2( 0,  1); }
    }

    float3 m1 = resYcc;
    float3 m2 = resYcc * resYcc;
    float  wSum = 1.0;
    float  rawContrast = 0.0;
    const float rawEdgeScale = max(0.035, 0.15 * rawLuma);
    const float depthEdgeScale = max(depthTol * 0.5, 0.006);

    [unroll] for (int dy = -1; dy <= 1; ++dy)
    {
        [unroll] for (int dx = -1; dx <= 1; ++dx)
        {
            if (dx == 0 && dy == 0) continue;
            const uint nIdx = SharedIdx(uint2(int2(centerLoc) + int2(dx, dy)));
            const float3 nRaw = gsRawYcc[nIdx];
            const float3 nRes = gsResYcc[nIdx];
            const float  nZ   = gsDepth[nIdx];

            const float rawDist = dot(abs(nRaw - rawYcc), float3(1.0, 1.5, 1.5));
            rawContrast = max(rawContrast, rawDist);

            const float wRaw = exp(-rawDist / rawEdgeScale);
            const float wZ   = (hasDepth && nZ >= 0.0) ? exp(-RelDepthDiff(centerZ, nZ) / depthEdgeScale) : 1.0;
            const float wSp  = (dx == 0 || dy == 0) ? 0.5 : 0.25;
            const float w    = wSp * wRaw * wZ;
            m1 += w * nRes;
            m2 += w * (nRes * nRes);
            wSum += w;
        }
    }

    const float3 meanRes = m1 / wSum;
    const float3 varRes  = max(m2 / wSum - meanRes * meanRes, 0.0);
    const float3 sigmaLocal = sqrt(varRes);

    // Gentle firefly pre-clamping on isolated 1-pixel generative spikes on coherent surfaces.
    float3 cleanRes = resYcc;
    if (wSum > 1.5 && spStrength > 0.01)
    {
        const float ffMul = clamp(fireflyClamp, 1.0, 8.0);
        const float3 ffSpan = max(ffMul * sigmaLocal, float3(0.06, 0.04, 0.04));
        const float3 ffClamped = clamp(resYcc, meanRes - ffSpan, meanRes + ffSpan);
        cleanRes = lerp(resYcc, ffClamped, 0.70 * spStrength);
    }

    // 2. Motion vector fetch (from NR's own motion texture).
    const float2 uv = (float2(p) + 0.5) * invWorkSize;
    const int2 mvPixel = clamp(int2(p) + bestMvOffset, int2(0, 0), extent - 1);
    float2 mvUv = 0.0;
    const bool mvValid = LoadMotionUv((float2(mvPixel) + 0.5) * invWorkSize, mvUv);
    const float2 prevUv = uv + mvUv + float2(rasterOffsetUvX, rasterOffsetUvY);
    const float  mvPixels = mvValid ? length(mvUv * workSize) : 0.0;
    const bool   inBounds = mvValid && all(prevUv >= 0.0) && all(prevUv < 1.0) &&
                            mvPixels < max(workSize.x, workSize.y);

    // 3. Depth-plane + raw-color validated temporal reprojection.
    float3 prevSlow = cleanRes;
    float3 prevFast = cleanRes;
    float  prevHistLen = 0.0;
    float  prevTempVar = 0.0;
    float  reprojTrust = 0.0;
    bool   usedCatmullRom = false;
    uint   reason = WhyReset;

    if ((flags & kFlagHistoryValid) == 0u)
    {
        reason = WhyReset;
    }
    else if (!mvValid)
    {
        reason = WhyMotion;
    }
    else if (!inBounds)
    {
        reason = WhyBounds;
    }
    else
    {
        const float2 prevPos = prevUv * workSize - 0.5;
        const int2   base    = int2(floor(prevPos));
        const float2 fracPos = prevPos - floor(prevPos);

        // Slope-aware depth tolerance + contrast-aware raw-color tolerance.
        const float slopeScale  = clamp(depthSlopeScale, 0.0, 6.0);
        const float cScale      = clamp(contrastScale, 0.0, 4.0);
        const float hudThresh   = clamp(hudThreshold, 0.0, 0.15);
        const float effDepthTol = clamp(max(depthTol, slopeScale * zGrad), 0.006, 0.25);
        const float effColorTol = max(0.025, colorTol * (0.45 + 0.85 * rawLuma + cScale * rawContrast));

        float3 slowSum = 0.0, fastSum = 0.0;
        float  lenSum = 0.0, varSum = 0.0, mvSum = 0.0, depthWeightSum = 0.0, weightSum = 0.0;
        float3 minSlow = 1e6, maxSlow = -1e6;
        float  minTapTrust = 1.0;
        uint   validTaps = 0u;

        [unroll] for (uint i = 0u; i < 4u; ++i)
        {
            const int2 offset = int2(i & 1u, (i >> 1u) & 1u);
            const float bw = (offset.x != 0 ? fracPos.x : 1.0 - fracPos.x) *
                             (offset.y != 0 ? fracPos.y : 1.0 - fracPos.y);
            if (bw <= 1e-5) continue;

            const int2 q = base + offset;
            if (any(q < 0) || any(q >= extent))
            {
                minTapTrust = 0.0;
                continue;
            }

            const float  pDepth = gDepthHistIn.Load(int3(q, 0));
            const float4 pRaw   = gTex6.Load(int3(q, 0));
            if (!IsFinite4(pRaw))
            {
                minTapTrust = 0.0;
                continue;
            }

            float dTrust = 1.0;
            if (hasDepth)
            {
                if (!IsFinite1(pDepth) || pDepth < 0.0)
                    dTrust = 0.0;
                else
                {
                    const float relZ = RelDepthDiff(centerZ, pDepth);
                    dTrust = saturate(1.0 - smoothstep(0.40 * effDepthTol, effDepthTol, relZ));
                }
            }
            depthWeightSum += bw * dTrust;

            const float rawDiff = dot(abs(rawYcc - pRaw.rgb), float3(1.0, 1.25, 1.25));
            const float cTrust  = saturate(1.0 - smoothstep(0.35 * effColorTol, effColorTol, rawDiff));
            const float tapTrust = dTrust * cTrust;
            minTapTrust = min(minTapTrust, tapTrust);

            const float w = bw * tapTrust;
            if (w > 1e-5)
            {
                const float4 pSlow = gTex4.Load(int3(q, 0));
                const float4 pFast = gTex5.Load(int3(q, 0));
                if (IsFinite4(pSlow) && IsFinite4(pFast) && pSlow.a > 0.0)
                {
                    slowSum   += w * pSlow.rgb;
                    lenSum    += w * pSlow.a;
                    fastSum   += w * pFast.rgb;
                    varSum    += w * max(pFast.a, 0.0);
                    mvSum     += w * max(pRaw.a, 0.0);
                    minSlow    = min(minSlow, pSlow.rgb);
                    maxSlow    = max(maxSlow, pSlow.rgb);
                    weightSum += w;
                    ++validTaps;
                }
                else
                {
                    minTapTrust = 0.0;
                }
            }
        }

        if (weightSum > 0.05)
        {
            const float invW = 1.0 / weightSum;
            prevSlow    = slowSum * invW;
            prevFast    = fastSum * invW;
            prevHistLen = lenSum  * invW;
            prevTempVar = varSum  * invW;
            reprojTrust = saturate(weightSum);

            // Soft motion discontinuity check (catches severe MV errors without hurting acceleration).
            const float prevMvPx = mvSum * invW;
            const float mvLimit = max(motionTolerance, 2.0) + clamp(motionJumpScale, 0.0, 2.0) * max(mvPixels, prevMvPx);
            const float mvJump = abs(mvPixels - prevMvPx);
            if (mvJump > mvLimit)
                reprojTrust *= saturate(1.0 - (mvJump - mvLimit) / max(mvLimit, 1.0));

            if (reprojTrust < saturate(weightSum) * 0.75)
                reason = WhyMotionJump;
            else
                reason = WhyAccepted;

            // Upgrade interior moving surfaces to 5-tap Catmull-Rom to prevent bilinear detail blur!
            const float crTrust = clamp(catmullTrust, 0.10, 1.00);
            if (validTaps == 4u && minTapTrust > crTrust && mvPixels > 0.05 &&
                all(prevUv > 2.0 * invWorkSize) && all(prevUv < 1.0 - 2.0 * invWorkSize))
            {
                const float3 cr = SampleSlowCatmullRom5(prevUv, workSize, invWorkSize);
                if (IsFinite3(cr))
                {
                    prevSlow = clamp(cr, minSlow, maxSlow);
                    usedCatmullRom = true;
                    if (reason == WhyAccepted)
                        reason = WhyCatmullRom;
                }
            }
        }
        else
        {
            reason = (hasDepth && depthWeightSum <= 0.05) ? WhyDepth : WhyRawColor;
        }

        // FinishedPicture static 2D HUD protection:
        // If 3D motion moved significantly, 3D reprojection failed raw match, AND the unwarped
        // pixel at (p) is identical to last frame's raw color, it's a static HUD overlay -> no warp!
        if ((flags & kFlagFinishedPicture) != 0u && hudThresh > 0.0 && mvPixels > 0.75 && reprojTrust < 0.25)
        {
            const float3 stillRaw = gTex6.Load(int3(p, 0)).rgb;
            if (IsFinite3(stillRaw) && dot(abs(rawYcc - stillRaw), float3(1.0, 1.25, 1.25)) < hudThresh)
            {
                reprojTrust = 0.0;
                reason = WhyHud;
            }
        }
    }

    // 4. NRD RELAX/REBLUR Dual-History Antilag + SVGF Variance Tracking.
    const float dt       = clamp(deltaSeconds, 0.001, 0.25);
    const float tauSlow  = clamp(historySeconds, 0.016, 0.50);
    const float tauFast  = min(tauSlow * 0.20, 0.030);
    const float resp     = saturate(response);
    const float nFloor   = clamp(noiseFloor, 0.002, 0.10);

    float3 newSlow = cleanRes;
    float3 newFast = cleanRes;
    float  newHistLen = 1.0;
    float  newTempVar = dot(varRes, float3(1.0, 0.5, 0.5));

    if (reprojTrust > 0.05)
    {
        // Fast history tracks genuine changes rapidly (~2-4 frames).
        const float fastDecay = exp(-dt / max(tauFast, 1e-4));
        const float fastAlpha = max(1.0 - fastDecay * reprojTrust, 1.0 / (prevHistLen + 1.0));
        newFast = lerp(prevFast, cleanRes, fastAlpha);

        // Post-update residual vs fast history cleanly separates random noise / 1-frame jumps
        // from genuine sustained shifts:
        // - 1-frame jump or boiling noise: |cleanRes - newFast| >= |newFast - prevSlow| -> antilag ~ 1.0
        // - Genuine sustained shift (2+ frames): |newFast - prevSlow| >> |cleanRes - newFast| -> antilag drops!
        const float3 postInnov = abs(cleanRes - newFast);
        const float postInnovSq = postInnov.x * postInnov.x + 0.5 * (postInnov.y * postInnov.y + postInnov.z * postInnov.z);
        newTempVar = lerp(prevTempVar, postInnovSq, max(fastAlpha, 0.25));

        const float3 fastSlowDiff = abs(newFast - prevSlow);
        const float  diffMag = max(fastSlowDiff.x, max(fastSlowDiff.y, fastSlowDiff.z));
        const float  postMag = max(postInnov.x, max(postInnov.y, postInnov.z));
        const float  spatialVarScalar = dot(varRes, float3(1.0, 0.5, 0.5));
        const float  noiseSigma = max(postMag, 0.55 * sqrt(max(prevTempVar + spatialVarScalar, 0.0))) + nFloor;
        const float  antilagThresh = (lerp(2.4, 0.65, resp) * noiseSigma + 0.008) * clamp(antiLagGain, 0.25, 3.0);
        const float  antilag = 1.0 - saturate(resp * 1.15) * smoothstep(antilagThresh, antilagThresh * 1.6, diffMag);

        // Broad-illumination stability boost on flat, settled, near-still surfaces (crushes static breathing).
        // Under active motion, stop boosting tauSlow and shrink the minimum clamp floor so thin NR halos shed quickly.
        const float stillness    = 1.0 - smoothstep(0.25, 1.50, mvPixels);
        const float motionFactor = smoothstep(0.35, 2.00, mvPixels);
        const float settled      = smoothstep(6.0, 14.0, prevHistLen);
        const float flatSurface  = (1.0 - smoothstep(0.03, 0.12, rawContrast)) * smoothstep(0.75, 0.95, reprojTrust) * settled * stillness;
        const float effTauSlow   = lerp(tauSlow * lerp(1.0, 0.65, motionFactor), min(tauSlow * 2.2, 0.55), flatSurface * antilag);

        newHistLen = min(prevHistLen * reprojTrust * lerp(0.10, 1.0, antilag) + 1.0, 64.0);
        const float maxBlend = exp(-dt / effTauSlow) * reprojTrust * lerp(0.05, 1.0, antilag);
        const float slowBlend = min(maxBlend, (newHistLen - 1.0) / max(newHistLen, 1.0));

        // Soft variance-guided history rectification around fast history (NRD RELAX style).
        const float3 minClampFloor = lerp(float3(0.025, 0.018, 0.018), float3(0.008, 0.006, 0.006), motionFactor);
        const float3 clampRad = max(lerp(3.5, 1.6, resp) * (sigmaLocal + sqrt(max(newTempVar, 0.0))), minClampFloor);
        const float3 rectifiedSlow = lerp(newFast, clamp(prevSlow, newFast - clampRad, newFast + clampRad),
                                          lerp(0.20, 1.0, antilag));
        newSlow = lerp(cleanRes, rectifiedSlow, slowBlend);
        if (antilag < 0.75)
            reason = WhyAntiLag;
    }

    // Combined variance for spatial A-Trous pass (boosts newly disoccluded pixels for History Fix!).
    const float spatialVar = dot(varRes, float3(1.0, 0.5, 0.5));
    const float historyFactor = saturate((newHistLen - 1.0) / 4.0);
    const float combinedVar = lerp(max(spatialVar, 0.0025), newTempVar, historyFactor);

    gOut0[p]     = float4(newSlow, newHistLen);
    gOut1[p]     = float4(newFast, newTempVar);
    gOut2[p]     = float4(rawYcc,  mvPixels);
    gOutDepth[p] = hasDepth ? centerZ : -1.0;
    gOut4[p]     = float4(newSlow, combinedVar);
    if (reasonMode != 0u)
        gOutReason[p] = reason;
}

// Pass 2 / Pass 3: Variance-Guided Joint-Bilateral A-Trous Spatial Residual Filter + Compose.
// Filters ONLY the NR residual using noise-free game raw color + depth + variance as guides.
// Never blurs the underlying game image or clean settled NR micro-details.
[numthreads(16, 16, 1)]
void CSReconstructSpatial(uint3 id : SV_DispatchThreadID)
{
    const uint2 p = id.xy;
    if (p.x >= workWidth || p.y >= workHeight)
        return;

    const int2 extent = int2(workWidth, workHeight);
    const float4 centerIn = gTex4.Load(int3(p, 0));
    float3 filteredRes = IsFinite3(centerIn.rgb) ? centerIn.rgb : 0.0;
    float  filteredVar = (IsFinite1(centerIn.a) && centerIn.a > 0.0) ? centerIn.a : 0.0;

    const float  histLen   = gTex2.Load(int3(p, 0)).a;
    const float3 cRawYcc   = gTex3.Load(int3(p, 0)).rgb;
    const float  cDepth    = gDepthHistIn.Load(int3(p, 0));
    const bool   hasDepth  = (flags & kFlagHasDepth) != 0u && cDepth >= 0.0;

    // Automatic NRD History-Fix boost on newly disoccluded pixels (histLen <= 3).
    const float disoccBoost = saturate(1.0 - (max(histLen, 1.0) - 1.0) / 3.0);
    const float effSpatial  = max(saturate(spatialStrength), 0.35 * disoccBoost);
    const int   step        = int(max(stepSize, 1u));

    if (effSpatial > 0.01 && IsFinite3(cRawYcc))
    {
        const float rawLuma  = max(abs(cRawYcc.x), 0.10);
        const float sigmaZ   = max(clamp(depthTolerance, 0.005, 0.25) * 0.5, 0.008);
        const float sigmaRaw = lerp(0.030, 0.085, effSpatial) * (0.5 + rawLuma);
        const float sigmaRes = max(sqrt(max(filteredVar, 0.0)) * lerp(1.0, 3.0, effSpatial), 0.006);
        const float sigmaChr = max(sigmaRes, 0.015);

        float3 resSum = filteredRes;
        float  varSum = filteredVar;
        float  wTotal = 1.0;

        [unroll] for (int dy = -1; dy <= 1; ++dy)
        {
            [unroll] for (int dx = -1; dx <= 1; ++dx)
            {
                if (dx == 0 && dy == 0) continue;
                const int2 q = int2(p) + int2(dx, dy) * step;
                if (any(q < 0) || any(q >= extent)) continue;

                float wZ = 1.0;
                if (hasDepth)
                {
                    const float qDepth = gDepthHistIn.Load(int3(q, 0));
                    if (qDepth < 0.0) continue;
                    wZ = exp(-RelDepthDiff(cDepth, qDepth) / sigmaZ);
                    if (wZ < 0.01) continue;
                }

                const float3 qRaw = gTex3.Load(int3(q, 0)).rgb;
                if (!IsFinite3(qRaw)) continue;
                const float rawDist = dot(abs(cRawYcc - qRaw), float3(1.0, 1.5, 1.5));
                const float wRaw = exp(-rawDist / sigmaRaw);
                if (wRaw < 0.01) continue;

                const float4 qIn = gTex4.Load(int3(q, 0));
                if (!IsFinite4(qIn)) continue;
                const float3 dRes = abs(filteredRes - qIn.rgb);
                const float wRes = exp(-dRes.x / sigmaRes - 0.5 * (dRes.y + dRes.z) / sigmaChr);

                const float kWeight = (dx == 0 || dy == 0) ? 0.5 : 0.25;
                const float w = kWeight * wZ * wRaw * wRes;
                resSum += w * qIn.rgb;
                varSum += (w * w) * max(qIn.a, 0.0);
                wTotal += w;
            }
        }

        const float invW = 1.0 / wTotal;
        filteredRes = lerp(filteredRes, resSum * invW, effSpatial);
        filteredVar = varSum * invW * invW;
    }

    if ((flags & kFlagFinalPass) == 0u)
    {
        gOut0[p] = float4(filteredRes, filteredVar);
        return;
    }

    // Final composition onto raw proxy RGB (preserves 100% of game sharpness!).
    const float4 rawSample   = gTex0.Load(int3(p, 0));
    const float4 freshSample = gTex1.Load(int3(p, 0));

    const float3 freshResRgb = (IsFinite3(freshSample.rgb) && IsFinite3(rawSample.rgb))
                               ? (freshSample.rgb - rawSample.rgb) : 0.0;
    const float3 reconResRgb = YCoCgToRgb(filteredRes);
    const float3 blendedRgb  = rawSample.rgb + lerp(freshResRgb, reconResRgb, saturate(strength));
    float3 finalRgb          = IsFinite3(blendedRgb) ? blendedRgb
                               : (IsFinite3(freshSample.rgb) ? freshSample.rgb : rawSample.rgb);

    if (reasonMode != 0u)
    {
        const uint reason = gReasonIn.Load(int3(p, 0));
        const bool show = (reasonFocus == 0u) || (reason == reasonFocus);
        const float3 rc = V2ReasonColour(reason);
        finalRgb = (reasonMode == 2u)
            ? (show ? rc : 0.0)
            : lerp(finalRgb, rc, show ? saturate(reasonOpacity) : 0.0);
    }

    gOut0[p] = float4(finalRgb, IsFinite1(freshSample.a) ? freshSample.a : 1.0);
}
