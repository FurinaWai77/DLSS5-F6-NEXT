// SPDX-License-Identifier: GPL-3.0-or-later
#include "../shaders/dlssnr/precompile/dlssnr_pq.hlsli"

Texture2D<float4> picture : register(t0);
Texture3D<float4> outputLut : register(t1);
Texture2D<float> uiMask : register(t2);
SamplerState linearClamp : register(s0);

cbuffer Parameters : register(b0) {
    float peakNits, gameNits, exposure, saturation;
    float highlights, shadows, contrast, gamma;
    float strength, blowout, lutStrength, uiNits;
    float uiGamma, contrastHigh, contrastLow, filmic;
    uint pq, lutSize, hasMask;
};

float4 VS(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0, 1);
}

float MaxChannel(float3 v) {
    return max(v.r, max(v.g, v.b));
}

float3 ExpandScene(float3 code) {
    float3 light = pow(saturate(code), gamma);
    float m = MaxChannel(light);
    float3 hue = light / max(m, 1e-7);
    float luma = dot(hue, float3(0.2126, 0.7152, 0.0722));
    float3 chroma = max(0.0, lerp(luma.xxx, hue, saturation));
    chroma /= max(1.0, MaxChannel(chroma));

    // A pivoted power curve, followed by an exposure adjustment that keeps
    // black and white fixed. Avoid clipping a range of highlights to one code.
    float slope = contrast * (m < 0.18 ? contrastLow : contrastHigh);
    float x = m < 0.18 ? 0.18 * pow(m / 0.18, slope)
                       : 1.0 - 0.82 * pow(saturate((1.0 - m) / 0.82), slope);
    float gain = exposure * lerp(shadows, highlights, x);
    x = saturate(x * gain / max(1.0 + (gain - 1.0) * x, 1e-6));
    x = lerp(m, x, strength);
    chroma = lerp(hue, chroma, strength);
    chroma = lerp(chroma, 1.0, blowout * strength * smoothstep(0.4, 1.0, x));

    // The composited image has no scene values beyond SDR white. Preserve
    // relative channel ratios while allocating headroom to the brightest codes.
    float toe = x * x;
    float nits = gameNits * x + (peakNits - gameNits) * toe * toe * filmic;
    float3 scene = nits * chroma;
    if (lutSize > 1 && lutStrength > 0) {
        // The output LUT is defined over display-referred BT.709, gamma 2.2.
        float3 coord = pow(saturate(scene / peakNits), 1.0 / 2.2);
        coord = (coord * (lutSize - 1) + 0.5) / lutSize;
        float3 mapped = saturate(outputLut.SampleLevel(linearClamp, coord, 0).rgb);
        scene = lerp(scene, peakNits * pow(mapped, 2.2), lutStrength);
    }
    return scene;
}

float4 PS(float4 pos : SV_Position) : SV_Target {
    int3 pixel = int3(pos.xy, 0);
    float4 input = picture.Load(pixel);
    if (!pq) return input;
    float3 nits = ExpandScene(input.rgb);
    if (hasMask) {
        float3 paper = uiNits * pow(saturate(input.rgb), uiGamma);
        nits = lerp(nits, paper, saturate(uiMask.Load(pixel)));
    }
    return float4(EncodePQ(mul(kBt709To2020, nits) / 80.0), input.a);
}
