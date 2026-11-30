uniform bool MXAO_DEBUG_VIEW_ENABLE = false;
texture DepthInput : DEPTH;
sampler DepthSampler { Texture = DepthInput; MinFilter = POINT; MagFilter = POINT; };
#ifdef F6_PREVIEW_RING_COLOR
texture ColorInput : COLOR;
sampler ColorSampler { Texture = ColorInput; MinFilter = POINT; MagFilter = POINT; };
#endif

void VS(uint vertex : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD)
{
    uv = float2((vertex << 1) & 2, vertex & 2);
    position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PS(float4 position : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    float sourceRed = 0;
#ifdef F6_PREVIEW_RING_COLOR
    sourceRed = tex2D(ColorSampler, uv).r;
#endif
    return float4(MXAO_DEBUG_VIEW_ENABLE ? 0.75 : 0.25, tex2D(DepthSampler, uv).x, sourceRed, 1);
}

technique PreviewProbe { pass { VertexShader = VS; PixelShader = PS; } }
