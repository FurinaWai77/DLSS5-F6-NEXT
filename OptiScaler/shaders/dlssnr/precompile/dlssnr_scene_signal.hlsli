#ifndef DLSSNR_SCENE_SIGNAL_INCLUDED
#define DLSSNR_SCENE_SIGNAL_INCLUDED

float NrSceneLuma(float3 colour) { return dot(colour, float3(0.2126, 0.7152, 0.0722)); }
float3 NrSourceGuide(float3 colour) { return colour / (1.0 + abs(colour)); }
float NrGuideDistance(float3 current, float3 previous)
{
    const float3 error = abs(current - previous);
    return max(error.r, max(error.g, error.b));
}
float NrDepthDistance(float current, float previous)
{
    return abs(current - previous) / max(max(current, previous), 1e-7);
}
float NrSceneColourLimit(float setting) { return clamp(setting, 0.008, 0.5); }
float NrSceneDepthLimit(float setting) { return clamp(setting, 1e-5, 0.40); }
float NrSceneMotionLimit(float setting) { return clamp(setting, 0.05, 64.0); }

float NrSceneMotionError(float2 current, float2 previous, float3 common, out bool explained)
{
    const float2 change = current - previous;
    const float original = length(change);
    const float local = length(change - common.xy);
    explained = common.z > 0.0 && local < original && local < 1.25 + 0.10 * length(common.xy);
    return explained ? local : original;
}
float NrSceneEdit(float fresh, float raw)
{
    return log2(max(fresh, 1.0 / 1024.0) / max(raw, 1.0 / 1024.0));
}
uint NrPackDepthSpan(float span)
{
    return uint(min(31.0, span < 0.125 ? floor(max(0.0, span) * 128.0) : 16.0 + floor((span - 0.125) * 48.0)));
}
float NrUnpackDepthSpan(uint span)
{
    return span < 16u ? span / 128.0 : 0.125 + (span - 16u) / 48.0;
}
float NrPackLightFootprint(float2 span, bool moving)
{
    const float packed = float(1u + NrPackDepthSpan(span.x) + 32u * NrPackDepthSpan(span.y));
    return moving ? -packed : packed;
}
float2 NrLightFootprint(float packed)
{
    const uint bits = uint(max(0.0, abs(packed) - 1.0));
    return float2(NrUnpackDepthSpan(bits & 31u), NrUnpackDepthSpan(bits >> 5u));
}

static const uint NrInvalidSceneMotion = 15u;
static const uint NrSceneVisibilityVeto = 16u;

#endif
