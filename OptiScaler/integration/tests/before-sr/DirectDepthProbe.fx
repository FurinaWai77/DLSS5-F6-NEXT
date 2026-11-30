texture DepthInput : DEPTH;
uniform bool DepthReady < source = "bufready_depth"; >;
uniform bool DepthReversed < source = "hoyoshade_depth_reversed"; >;
uniform bool DepthFlipped < source = "hoyoshade_depth_y_flipped"; >;
sampler DepthSampler { Texture = DepthInput; MinFilter = POINT; MagFilter = POINT; };
void VS(uint id : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD)
{
    uv = float2((id << 1) & 2, id & 2);
    position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 PS(float4 position : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    if (!DepthReady || DepthReversed != (RESHADE_DEPTH_INPUT_IS_REVERSED != 0) ||
        DepthFlipped != (RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN != 0)) return float4(0, 0, 0, 1);
    const float raw = tex2D(DepthSampler, uv).x;
#if RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN
    uv.y = 1.0 - uv.y;
#endif
    float scene = tex2D(DepthSampler, uv).x;
#if RESHADE_DEPTH_INPUT_IS_REVERSED
    scene = 1.0 - scene;
#endif
    return float4(raw, scene, 1, 1);
}
technique DirectDepthProbe { pass { VertexShader = VS; PixelShader = PS; } }
