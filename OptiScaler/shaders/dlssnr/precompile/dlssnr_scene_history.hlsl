// Scene-domain history after final resolve; independent of exposure group reductions.
#define DLSSNR_SCENE_HISTORY
#include "dlssnr_params.hlsli"
#include "dlssnr_game_colour.hlsli"
#include "dlssnr_scene_signal.hlsli"
Texture2D<float4> gSource : register(t0);
Texture2D<float4> gModel : register(t1);
Texture2D<float4> gOriginal : register(t2);
Texture2D<float4> gDepth : register(t3);
Texture2D<float4> gSceneRaw : register(t4);
Texture2D<float4> gPreviousVisibility : register(t5);
Texture2D<float4> gSceneMotion : register(t6);
Texture2D<float4> gMotionChange : register(t7);
RWTexture2D<float4> gTarget : register(u0);
RWTexture2D<float4> gKeep : register(u1);
SamplerState gLinear : register(s0);

float SurfaceDepth(float2 uv)
{
    uv += float2(gDepthPhaseX, gDepthPhaseY);
    if (any(uv < 0.0) || any(uv >= 1.0)) return -1.0;
    uint2 address = uint2(gDepthBaseX, gDepthBaseY) + uint2(uv * float2(gDepthWidth, gDepthHeight));
    float raw = gDepth.Load(int3(address, 0)).r;
    if ((asuint(raw) & 0x7f800000u) == 0x7f800000u || raw < 0.0 || raw > 1.0) return -1.0;
    return gDepthInverted != 0u ? raw : 1.0 - raw;
}

float4 SceneVisibility(float2 uv, out float3 source)
{
    uint2 rawSize;
    gSceneRaw.GetDimensions(rawSize.x, rawSize.y);
    const float3 original = gSceneRaw.Load(int3(uint2(uv * rawSize), 0)).rgb;
    source = gOriginalIsGameColour != 0u ? DecodeGameColour(original) : original;
    const float2 motionUv = uv + float2(gMotionPhaseX, gMotionPhaseY);
    if (any(motionUv < 0.0) || any(motionUv >= 1.0) || gGuideWidth == 0u || gGuideHeight == 0u) return float4(0,0,0,-2);
    const float2 size = float2(gGuideWidth, gGuideHeight);
    const uint2 address = uint2(gMotionBaseX, gMotionBaseY) + uint2(motionUv * size);
    const float2 motion = gSceneMotion.Load(int3(address,0)).rg * float2(gMvScaleX,gMvScaleY) * (float2(gWidth,gHeight) / size);
    if (!all((asuint(motion) & 0x7f800000u) != 0x7f800000u) || any(abs(motion) > float2(gWidth,gHeight))) return float4(0,0,0,-2);
    if (!all((asuint(source) & 0x7f800000u) != 0x7f800000u)) return float4(0,0,0,-1);
    return float4(motion, NrSceneLuma(NrSourceGuide(source)), SurfaceDepth(uv));
}

bool LightSpanContains(float centre, float2 span, float depth, float margin)
{
    return NrDepthDistance(centre, depth) <= (depth < centre ? span.x : span.y) + margin;
}

uint SceneVisibilityReason(float2 uv, float4 key, float3 common, int2 cell)
{
    if (key.w < 0.0) return key.w == -2.0 ? NrInvalidSceneMotion : NrSceneVisibilityVeto;
    const float2 oldUv = uv + key.xy / float2(gWidth,gHeight) + float2(gSceneRasterOffsetUvX,gSceneRasterOffsetUvY);
    if (any(oldUv < 0.0) || any(oldUv >= 1.0)) return 6u;
    const float2 pos = oldUv * float2(gWidth,gHeight) - 0.5;
    const int2 base = int2(floor(pos));
    const float2 phase = frac(pos);
    const float speed = length(key.xy);
    const float motionLimit = NrSceneMotionLimit(gSceneMotionTolerance);
    const float fallback = max(1.25, speed * 0.20);
    const float depthLimit = NrSceneDepthLimit(gSurfaceTolerance);
    const float strict = min(depthLimit, 0.02);
    [unroll] for (uint tap=0u; tap<4u; ++tap)
    {
        const int2 offset = int2(tap & 1u, tap >> 1u);
        const float2 factors = lerp(1.0 - phase, phase, float2(offset));
        if (factors.x*factors.y <= 0.015625) continue;
        const int2 address = base + offset;
        if (any(address < 0) || any(address >= int2(gWidth,gHeight))) return 6u;
        const float4 old = gPreviousVisibility.Load(int3(address,0));
        if (old.w == -2.0) return NrInvalidSceneMotion;
        if (old.w < 0.0 || !all((asuint(old) & 0x7f800000u) != 0x7f800000u)) return NrSceneVisibilityVeto;
        const float depthDelta = NrDepthDistance(key.w,old.w);
        const float appearance = abs(key.z-old.z);
        if (depthDelta >= depthLimit || appearance > 0.065) return NrSceneVisibilityVeto;
        bool explained;
        const float vectorDelta = NrSceneMotionError(key.xy, old.xy, common, explained);
        if (depthDelta > 0.025)
        {
            if (appearance > 0.025 || vectorDelta > max(0.65, speed * 0.08)) return NrSceneVisibilityVeto;
            if (old.w > key.w || depthDelta >= 0.10)
            {
                const float centre = gSource.Load(int3(cell, 0)).a;
                const float2 span = NrLightFootprint(gModel.Load(int3(cell, 0)).w);
                if (centre < 0.0 || span.x + span.y <= 0.0 ||
                    !LightSpanContains(centre, span, key.w, strict) ||
                    !LightSpanContains(centre, span, old.w, strict)) return NrSceneVisibilityVeto;
            }
        }
        if (vectorDelta >= (explained ? motionLimit : min(motionLimit, fallback))) return 5u;
    }
    return 0u;
}

float CompactLightCorrection(float2 uv, float3 fresh, float3 source, float depth)
{
    uint2 work;
    gModel.GetDimensions(work.x, work.y);
    const float3 raw = NrSourceGuide(source);
    const float pixelEdit = NrSceneEdit(NrSceneLuma(fresh), NrSceneLuma(source));
    if (!all((asuint(raw) & 0x7f800000u) != 0x7f800000u)) return 0.0;
    const float2 pos = uv * work - 0.5;
    const int2 base = int2(floor(pos));
    const float2 phase = frac(pos);
    const float limit = NrSceneDepthLimit(gSurfaceTolerance), strict = min(limit, 0.02);
    const float colourLimit = NrSceneColourLimit(gColourStrength);
    float delta = 0.0, mass = 0.0;
    [unroll] for (uint tap = 0u; tap < 4u; ++tap)
    {
        const int2 offset = int2(tap & 1u, tap >> 1u);
        const float2 factors = lerp(1.0 - phase, phase, float2(offset));
        const float weight = factors.x * factors.y;
        if (weight <= 0.0) continue;
        const int2 address = clamp(base + offset, 0, int2(work) - 1);
        const float4 context = gSource.Load(int3(address, 0));
        const float4 correction = gModel.Load(int3(address, 0));
        const float2 span = NrLightFootprint(correction.w);
        if (context.a < 0.0) continue;
        const float relative = NrDepthDistance(depth, context.a);
        const float difference = NrGuideDistance(raw, context.rgb);
        if (relative >= strict)
        {
            if (relative >= limit || difference >= min(colourLimit, 0.06) ||
                !LightSpanContains(context.a, span, depth, strict) ||
                (span.x + span.y) <= 0.0) continue;
        }
        const float support = weight * (1.0 - smoothstep(colourLimit, 2.0 * colourLimit, difference));
        mass += support;
        const float movement = correction.w < 0.0 ? 0.85 : 0.0;
        const float textureMix = max(movement, smoothstep(0.025, 0.15, abs(correction.x)) * 0.5);
        delta += support * (correction.x + textureMix * correction.y * clamp(correction.z - pixelEdit, -0.35, 0.35));
        if (all(offset == int2(phase >= 0.5)) && support > 0.0 && correction.y == 0.0) return 0.0;
    }
    return delta / max(mass, 0.5);
}

float3 SceneCorrection(uint2 pixel, float2 uv)
{
    uint2 work;
    gSource.GetDimensions(work.x, work.y);
    if (all(work == uint2(gWidth, gHeight)))
        return gModel.Load(int3(pixel, 0)).rgb - gSource.Load(int3(pixel, 0)).rgb;
    float centre = SurfaceDepth(uv);
    if (centre < 0.0 || gDepthWidth == 0u || gDepthHeight == 0u) return 0.0;
    float2 pos = uv * float2(work) - 0.5;
    float2 phase = frac(pos);
    float3 delta = 0.0;
    float mass = 0.0;
    bool behindEdge = false;
    [unroll] for (uint tap = 0; tap < 4; ++tap)
    {
        int2 offset = int2(tap & 1u, tap >> 1u);
        int2 addr = clamp(int2(floor(pos)) + offset, 0, int2(work) - 1);
        float2 weights = lerp(1.0 - phase, phase, float2(offset));
        const float weight = weights.x * weights.y;
        if (weight <= 0.0) continue;
        float depth = SurfaceDepth((float2(addr) + 0.5) / float2(work));
        float limit = clamp(gSurfaceTolerance, 1e-6, 0.03) * max(max(centre, depth), 1e-6);
        if (depth < 0.0 || abs(centre - depth) >= limit)
        {
            behindEdge = behindEdge || depth > centre;
            continue;
        }
        const float4 model = gModel.Load(int3(addr, 0));
        const float4 source = gSource.Load(int3(addr, 0));
        if (!all((asuint(model) & 0x7f800000u) != 0x7f800000u) ||
            !all((asuint(source) & 0x7f800000u) != 0x7f800000u) || model.a < 0.0 || source.a < 0.0)
            continue;
        mass += weight;
        delta += weight * (model.rgb - source.rgb);
    }
    return delta / max(mass, behindEdge ? 0.8 : 0.25);
}

bool SceneSample(float2 uv, out float3 raw, out float3 fresh)
{
    raw = 0.0; fresh = 0.0;
    uint2 extent, sourceExtent;
    gModel.GetDimensions(extent.x, extent.y);
    gOriginal.GetDimensions(sourceExtent.x, sourceExtent.y);
    if (all(extent == uint2(gWidth, gHeight)) && all(sourceExtent == extent))
    {
        raw = gOriginal.SampleLevel(gLinear, uv, 0).rgb;
        fresh = gModel.SampleLevel(gLinear, uv, 0).rgb;
        if (gOriginalIsGameColour != 0u) raw = DecodeGameColour(raw);
        fresh = DecodeGameColour(fresh);
        return all((asuint(raw) & 0x7f800000u) != 0x7f800000u) &&
               all((asuint(fresh) & 0x7f800000u) != 0x7f800000u);
    }
    float centre = SurfaceDepth(uv);
    if (centre < 0.0) return false;
    const float2 samplePos = uv * extent - 0.5;
    const int2 base = int2(floor(samplePos));
    const float2 phase = frac(samplePos);
    float mass = 0.0;
    [unroll] for (uint tap = 0; tap < 4; ++tap)
    {
        const int2 offset = int2(tap & 1u, tap >> 1u);
        const float2 tapWeight = lerp(1.0 - phase, phase, float2(offset));
        const float weight = tapWeight.x * tapWeight.y;
        if (weight <= 0.0) continue;
        const int2 addr = clamp(base + offset, 0, int2(extent) - 1);
        const float2 tapUv = (float2(addr) + 0.5) / extent;
        const float depth = SurfaceDepth(tapUv);
        float limit = clamp(gSurfaceTolerance, 1e-6, 0.03) * max(max(centre, depth), 1e-6);
        if (depth < 0.0 || abs(centre - depth) >= limit) continue;
        const float3 rawTap = gOriginal.SampleLevel(gLinear, tapUv, 0).rgb;
        const float3 freshTap = gModel.Load(int3(addr, 0)).rgb;
        const float3 decodedRaw = gOriginalIsGameColour != 0u ? DecodeGameColour(rawTap) : rawTap;
        const float3 decodedFresh = DecodeGameColour(freshTap);
        if (!all((asuint(decodedRaw) & 0x7f800000u) != 0x7f800000u) ||
            !all((asuint(decodedFresh) & 0x7f800000u) != 0x7f800000u)) continue;
        raw += weight * decodedRaw;
        fresh += weight * decodedFresh;
        mass += weight;
    }
    if (mass < 0.25) { raw = 0.0; fresh = 0.0; return false; }
    raw /= mass; fresh /= mass;
    return true;
}

float3 VisibilityColour(uint reason)
{
    if (reason == 0u) return float3(0.1, 0.9, 0.2);
    if (reason == 12u) return float3(0.1, 0.25, 0.75);
    if (reason == 1u) return 0.22.xxx;
    if (reason == 8u) return float3(1.0, 0.9, 0.0);
    if (reason == 9u || reason == 3u) return float3(1.0, 0.35, 0.0);
    if (reason == 5u) return float3(1.0, 0.0, 1.0);
    if (reason == 6u) return float3(1.0, 0.05, 0.05);
    if (reason == 10u) return float3(0.0, 0.85, 0.9);
    if (reason == NrInvalidSceneMotion) return 0.82.xxx;
    if (reason == NrSceneVisibilityVeto) return float3(0.63, 0.2, 0.025);
    return float3(0.65, 0.0, 0.15);
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gWidth || id.y >= gHeight) return;
    const float2 uv = (float2(id.xy) + 0.5) / float2(gWidth, gHeight);
#ifndef DLSSNR_SCENE_IN_PLACE
    if (gMode == 20u)
    {
        float3 source;
        gTarget[id.xy] = SceneVisibility(uv,source);
        return;
    }
    if (gMode == 18u || gMode == 21u)
#else
    if (gMode == 19u)
#endif
    {
        float3 source;
        const float4 key = SceneVisibility(uv,source);
        uint2 extent;
        gModel.GetDimensions(extent.x, extent.y);
        const int2 cell = min(int2(uv * extent), int2(extent) - 1);
        const float4 acceleration = gMotionChange.Load(int3(cell, 0));
        const uint visibility = SceneVisibilityReason(uv, key, acceleration.xyz, cell);
#ifndef DLSSNR_SCENE_IN_PLACE
        if (gMode == 21u)
        {
            const uint compactReason = uint(acceleration.w);
            const uint reason = visibility == NrInvalidSceneMotion || compactReason == 0u || compactReason == 12u ?
                (visibility != 0u ? visibility : compactReason) : compactReason;
            gTarget[id.xy] = float4(VisibilityColour(reason), 1.0);
            return;
        }
#endif
        gKeep[id.xy] = key;
        if (visibility != 0u)
        {
#ifndef DLSSNR_SCENE_IN_PLACE
            gTarget[id.xy] = gOriginal.Load(int3(id.xy,0));
#endif
            return;
        }
#ifdef DLSSNR_SCENE_IN_PLACE
        const float4 current = gTarget[id.xy];
#else
        const float4 current = gOriginal.Load(int3(id.xy, 0));
#endif
        const float3 sceneColour = DecodeGameColour(current.rgb);
        const float delta = CompactLightCorrection(uv, sceneColour, source, key.w);
#ifdef DLSSNR_SCENE_IN_PLACE
        if (delta == 0.0) return;
#else
        if (delta == 0.0) { gTarget[id.xy] = current; return; }
#endif
        const float3 adjusted = EncodeGameColour(sceneColour * exp2(clamp(delta, -3.0, 3.0)));
        gTarget[id.xy] = all((asuint(adjusted) & 0x7f800000u) != 0x7f800000u) ? float4(adjusted, current.a) : current;
        return;
    }
    // A fixed signed log scene domain has no exposure stamp and no highlight
    // pole. Only the original and the FINAL resolved frame enter this pair.
    // Neither the model's lossy proxy curve nor WhitePoint is inverted here.
#ifndef DLSSNR_SCENE_IN_PLACE
    if (gMode == 15u)
    {
        float3 raw, fresh;
        if (!SceneSample(uv, raw, fresh))
        {
            gTarget[id.xy] = float4(0, 0, 0, -1);
            gKeep[id.xy] = float4(0, 0, 0, -1);
            return;
        }
        gTarget[id.xy] = float4(sign(raw) * log2(1.0 + abs(raw)), 1.0);
        gKeep[id.xy] = float4(sign(fresh) * log2(1.0 + abs(fresh)), 1.0);
        return;
    }
    if (gMode == 16u)
#else
    if (gMode == 17u)
#endif
    {
        float3 delta = SceneCorrection(id.xy, uv);
        // Exponent-bit checks survive optimized FXC/DXC finite-math folding.
        const bool valid = all((asuint(delta) & 0x7f800000u) != 0x7f800000u);
        [branch] if (!valid || all(delta == 0.0))
        {
#ifndef DLSSNR_SCENE_IN_PLACE
            gTarget[id.xy] = gOriginal.Load(int3(id.xy, 0));
#endif
            return;
        }
#ifdef DLSSNR_SCENE_IN_PLACE
        // Each invocation owns this pixel. Neighbour taps only read the
        // separate history SRVs, so no invocation sees another's write.
        const float4 current = gTarget[id.xy];
#else
        const float4 current = gOriginal.Load(int3(id.xy, 0));
#endif
        const float3 scene = DecodeGameColour(current.rgb);
        const float3 encoded = sign(scene) * log2(1.0 + abs(scene));
        const float bound = log2(max(1.0, gMaxRatio));
        delta = clamp(delta, -bound, bound);
        const float3 adjusted = encoded + delta;
        const float3 corrected = sign(adjusted) * (exp2(abs(adjusted)) - 1.0);
        const bool finite = all((asuint(corrected) & 0x7f800000u) != 0x7f800000u);
        if (finite) gTarget[id.xy] = float4(EncodeGameColour(corrected), current.a);
#ifndef DLSSNR_SCENE_IN_PLACE
        else gTarget[id.xy] = current;
#endif
    }

}
