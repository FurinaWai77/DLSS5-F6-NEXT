void VS(uint id : SV_VertexID, out float4 position : SV_Position)
{
    float2 uv = float2((id << 1) & 2, id & 2);
    position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PS() : SV_Target { return float4(1, 0, 1, 1); }

// Added during reload, then disabled by the core during its first render.
technique ReloadProbe < enabled = true; timeout = 1; >
{
    pass { VertexShader = VS; PixelShader = PS; }
}
