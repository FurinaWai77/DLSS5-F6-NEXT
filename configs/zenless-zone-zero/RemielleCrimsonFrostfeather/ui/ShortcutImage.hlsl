// Backbuffer quad for the author's Remielle shortcut image.
struct Vertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

#ifdef VERTEX_SHADER
cbuffer F6IniParameters : register(b0)
{
    float4 IniParams[88];
};

Vertex main(uint vertex : SV_VertexID)
{
    const float4 rectangle = IniParams[87];
    Vertex result;
    result.uv = float2(1 - (vertex >> 1), vertex & 1);
    const float2 screen = rectangle.zw + rectangle.xy * result.uv;
    result.position = float4(screen * float2(2, -2) + float2(-1, 1), 0, 1);
    return result;
}
#endif

#ifdef PIXEL_SHADER
Texture2D<float4> ShortcutImage : register(t100);

float4 main(Vertex input) : SV_Target
{
    uint width, height;
    ShortcutImage.GetDimensions(width, height);
    if (!width || !height) discard;
    const uint2 size = uint2(width, height);
    const uint2 pixel = min(uint2(input.uv * size), size - 1);
    return ShortcutImage.Load(int3(pixel, 0));
}
#endif
