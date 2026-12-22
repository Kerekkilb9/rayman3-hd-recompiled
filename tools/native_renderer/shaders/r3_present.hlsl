// Final pass: the scene (t0) through the gamma curve of the title (table of 256 values per channel in b0, computed from
// the ramp that D3D loads into the display output). The scene has its own resolution and is scaled to the window here
// (bilinear, with Load), with black bars outside of the picture.

Texture2D<float4> r3Scene : register(t0);

cbuffer R3Present : register(b0, space1) {
    float4 r3Lut[256];  // rgb: output for the inputs 0..255
    float4 r3Gamma;  // x = 1: curve on
    float4 r3Map;  // scene pixel = window pixel * xy + zw
    float4 r3Rect;  // area of the picture in the window: x0, y0, x1, y1
};

struct R3PresentV2P {
    float4 pos : SV_Position;
};

R3PresentV2P VSMain(uint vid : SV_VertexID) {
    R3PresentV2P o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

float4 PSMain(R3PresentV2P i) : SV_Target {
    if (any(i.pos.xy < r3Rect.xy) || any(i.pos.xy >= r3Rect.zw)) return float4(0, 0, 0, 1);
    uint sw, sh;
    r3Scene.GetDimensions(sw, sh);
    const float2 p = i.pos.xy * r3Map.xy + r3Map.zw - 0.5;  // texel centers of the scene are whole numbers
    const float2 f = frac(p);
    const int2 a = clamp(int2(floor(p)), int2(0, 0), int2(sw - 1, sh - 1));
    const int2 b = min(a + 1, int2(sw - 1, sh - 1));
    const float3 c00 = r3Scene.Load(int3(a.x, a.y, 0)).rgb, c10 = r3Scene.Load(int3(b.x, a.y, 0)).rgb;
    const float3 c01 = r3Scene.Load(int3(a.x, b.y, 0)).rgb, c11 = r3Scene.Load(int3(b.x, b.y, 0)).rgb;
    float3 c = lerp(lerp(c00, c10, f.x), lerp(c01, c11, f.x), f.y);
    if (r3Gamma.x > 0.5) {
        uint3 v = uint3(saturate(c) * 255.0 + 0.5);
        c = float3(r3Lut[v.r].r, r3Lut[v.g].g, r3Lut[v.b].b);
    }
    return float4(c, 1);
}
