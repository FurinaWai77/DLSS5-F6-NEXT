texture SourceColor : COLOR;
texture SourceDepth : DEPTH;
sampler ColorSampler { Texture = SourceColor; MinFilter = POINT; MagFilter = POINT; };
sampler DepthSampler { Texture = SourceDepth; MinFilter = POINT; MagFilter = POINT; };

void VS(uint vertex : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD)
{
    uv = float2((vertex << 1) & 2, vertex & 2);
    position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PS(float4 position : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    return float4(tex2D(ColorSampler, uv).r, tex2D(DepthSampler, uv).r, 0, 1);
}

technique ExternalColorDepth { pass { VertexShader = VS; PixelShader = PS; } }
