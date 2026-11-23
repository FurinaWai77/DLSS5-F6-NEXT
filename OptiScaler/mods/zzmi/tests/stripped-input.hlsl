cbuffer Frame : register(b3, space1) { float4 offset; }

float4 main(float3 position : POSITION, float3 previous : TEXCOORD4) : SV_Position
{
    return float4(position + offset.xyz, previous.x);
}
